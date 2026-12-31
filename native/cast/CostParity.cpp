#include "PCH.h"
#include "CostParity.h"
#include "Config.h"
#include "Followers.h"
#include "MainThread.h"
#include "Runtime.h"
#include "State.h"
#include "Vocabulary.h"
#ifdef MFO_DEV_SELFTEST
#include "selftest/SelfTest.h"   // g_devNoDeduct
#endif
#include <cmath>
#include <chrono>
#include <mutex>
#include <unordered_map>

namespace MFO::CostParity {

    namespace {
        using Clock = std::chrono::steady_clock;

        std::atomic<bool> g_active{ false };
        Curve             g_pc, g_np;   // written once at kDataLoaded, read-only afterwards

        // Leaf mutex over everything below.
        std::mutex g_mx;
        // (caster << 32 | spell) -> when MFO's own direct deduct last billed it.
        std::unordered_map<std::uint64_t, Clock::time_point> g_directBill;
        // caster -> the share his last direct stream beat left to the engine (NoteShare).
        struct Share { RE::FormID spell = 0; float share = 0.0f; };
        std::unordered_map<RE::FormID, Share> g_share;
        // Rate limit for the per-key log line.
        std::unordered_map<std::uint64_t, Clock::time_point> g_lastLog;
        // (caster << 32 | spell) -> P / E as the main thread last measured it (1 where parity does not apply): GateCost. A
        // RATIO, not P, so a perk or fortify that moves the engine cost moves the gate with it. P / E itself moves with the
        // school skill (a fortify ending leaves the old ratio too high), so GateCost asks for a re-measure of an old entry.
        struct Ratio {
            float             r = 1.0f;
            Clock::time_point at{}, asked{};     // last measured / last re-measure posted
            bool              pending = false;   // a posted re-measure has not run yet
        };
        std::unordered_map<std::uint64_t, Ratio> g_ratio;
        constexpr auto kRatioOld = std::chrono::seconds(5);
        constexpr auto kAskGap   = std::chrono::seconds(3);

#ifdef MFO_DEV_SELFTEST
        std::vector<DevEvent> g_devEvents;   // guarded by g_mx
        std::uint32_t         g_devSeq = 0;
        void DevNote(RE::FormID a_c, RE::FormID a_s, DevRoad a_road, bool a_applies, float a_p, float a_e, float a_spent, float a_sec,
                     const char* a_release = nullptr) {
            DevEvent e;
            e.atMs = std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count();
            e.caster = a_c; e.spell = a_s; e.road = a_road; e.applies = a_applies;
            e.parity = a_p; e.engine = a_e; e.spent = a_spent; e.sec = a_sec; e.release = a_release;
            std::scoped_lock lk(g_mx);
            e.seq = ++g_devSeq;
            g_devEvents.push_back(e);
            if (g_devEvents.size() > 64) g_devEvents.erase(g_devEvents.begin(), g_devEvents.begin() + 32);
        }
#endif

        struct Channel {
            RE::FormID  caster = 0, spell = 0;
            Clock::time_point paidThrough, lastSeen;
        };
        std::vector<Channel> g_channels;

        // A direct bill, then a sink event for the same pair inside this window is skipped. (Field logs: direct CastSpellImmediate raises
        // no TESSpellCastEvent, so in practice this window only ever swallows a genuine animated recast; MFO-B612.)
        constexpr auto kDedupeWindow = std::chrono::seconds(3);
        // Tick runs once per Followers::Refresh (kPumpMs 133 x kDiagEveryNth 4 = ~532 ms). One Tick never bills more than 2 periods.
        constexpr float kMaxBillSec  = 1.1f;
        constexpr auto kLogEvery     = std::chrono::seconds(5);

        std::uint64_t Key(RE::FormID c, RE::FormID s) { return (static_cast<std::uint64_t>(c) << 32) | s; }

        struct Parity {
            float engine = 0, parity = 0, skill = 0, playerF = 0, npcF = 0;
            RE::ActorValue school = RE::ActorValue::kNone;
        };

        // EP 0x26 (kModSpellCost) is HandleEntryPoint(ep, owner, spell, &cost): the engine's own call in CalculateCost
        // (id 11321 @0x14C1F0) is `mov ecx,0x26; mov rdx,<caster>; mov r8,<spell>; lea r9,[cost]; call 0x140385F30` (0x14C2B8-0x14C2C8).
        // Two object arguments (owner, spell) and the value pointer: it is NOT the 4-argument EP 0x1D shape.
        float PerkStep(RE::Actor* a_caster, RE::SpellItem* a_spell, float a_value) {
            float v = a_value;
            RE::BGSEntryPoint::HandleEntryPoint(RE::BGSEntryPoint::ENTRY_POINT::kModSpellCost, a_caster,
                                                static_cast<RE::MagicItem*>(a_spell), &v);
            return v;
        }

        // Compute P for (follower, spell). False = parity does not apply (the caller uses the engine cost).
        bool Compute(RE::Actor* a_caster, RE::SpellItem* a_spell, Parity& o) {
            if (!Active() || !a_caster || !a_spell) return false;
            o.engine = a_spell->CalculateMagickaCost(a_caster);
            // The engine nulls the caster for the curve on a power or lesser power (0x14C234, GetSpellType 2/3): no curve, nothing to top up.
            const auto type = a_spell->GetSpellType();
            if (type == RE::MagicSystem::SpellType::kPower || type == RE::MagicSystem::SpellType::kLesserPower) return false;
            o.school = a_spell->GetAssociatedSkill();   // vfunc 0x66 (0x330): the engine's own school getter, 0x14FF30 / the autocalc loop
            const int sv = static_cast<int>(o.school);
            if (sv < 6 || sv > 23) return false;        // the engine applies the curve only to the skill actor values 6..23
            auto* avo = a_caster->AsActorValueOwner();
            if (!avo) return false;
            const int skill = static_cast<int>(avo->GetActorValue(o.school));
            o.skill   = static_cast<float>(skill < 0 ? 0 : skill);
            o.playerF = Factor(g_pc, skill);
            o.npcF    = Factor(g_np, skill);
            // Nothing to charge when the player's curve is not the costlier one at this skill, or the NPC factor is too small to divide by.
            if (!(o.npcF > 1.0e-4f) || !(o.playerF > o.npcF + 1.0e-6f)) return false;
            if (!(o.engine > 0.0f)) return false;
            // The entry point's affine form on this caster and spell: perk(v) = a*v + b (Multiply, Add; a Set gives a = 0).
            const float p1 = PerkStep(a_caster, a_spell, 1.0f);
            const float p2 = PerkStep(a_caster, a_spell, 101.0f);
            const float a  = (p2 - p1) / 100.0f;
            const float b  = p1 - a;
            if (!(std::fabs(a) > 1.0e-6f)) return false;   // a Set-value perk makes the cost independent of the curve
            const float x = (o.engine - b) / a;             // the NPC-curved, pre-perk cost
            float P = a * (x * o.playerF / o.npcF) + b;
            if (P < 0.0f) P = 0.0f;
            if (!(P > o.engine + 1.0e-3f)) return false;
            o.parity = P;
            return true;
        }

        // MAIN THREAD. Compute, remembered for the gates off the main thread.
        bool Evaluate(RE::Actor* a_caster, RE::SpellItem* a_spell, Parity& o) {
            const bool applies = Compute(a_caster, a_spell, o);
            if (!a_caster || !a_spell) return applies;
            const auto key = Key(a_caster->GetFormID(), a_spell->GetFormID());
            std::scoped_lock lk(g_mx);
            auto& e = g_ratio[key];
            e.r  = applies ? o.parity / o.engine : 1.0f;   // Compute refuses engine <= 0
            e.at = Clock::now();
            return applies;
        }

        bool LogDue(std::uint64_t a_key) {
            std::scoped_lock lk(g_mx);
            const auto now = Clock::now();
            auto& t = g_lastLog[a_key];
            if (t != Clock::time_point{} && now - t < kLogEvery) return false;
            t = now;
            return true;
        }

        // Deduct `a_delta` magicka, never below 0. WORKER (the same domain as every direct deduct).
        float Deduct(RE::Actor* a_actor, float a_delta) {
            auto* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
            if (!avo || !(a_delta > 0.0f)) return 0.0f;
            const float pool  = avo->GetActorValue(RE::ActorValue::kMagicka);
            const float spend = std::clamp(a_delta, 0.0f, std::max(0.0f, pool));
            if (spend > 0.0f)
                avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka, -spend);
            return spend;
        }

        // Is `a_spell` still channelling in either hand of `a_actor`?
        bool Channelling(RE::Actor* a_actor, RE::FormID a_spell) {
            for (const auto src : { RE::MagicSystem::CastingSource::kLeftHand, RE::MagicSystem::CastingSource::kRightHand }) {
                auto* mc = a_actor->GetMagicCaster(src);
                if (!mc || !mc->currentSpell || mc->currentSpell->GetFormID() != a_spell) continue;
                if (mc->state.get() == RE::MagicCaster::State::kCasting) return true;
            }
            return false;
        }
    }


    namespace {
        // MAIN THREAD (MainThread::Post). Re-resolve by FormID, re-check the follower is still tracked, compute P and deduct `a_sec`
        // seconds of (P - E). `a_sec` 0 = a one-shot (fire-and-forget) top-up of exactly P - E. a_label names the road in the log.
        void BillOnMain(RE::FormID a_casterID, RE::FormID a_spellID, float a_sec, const char* a_label, RE::FormID a_logAs = 0) {
            const RE::FormID named = a_logAs ? a_logAs : a_spellID;   // the log and the dev counter only, never the money
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_casterID);
            auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(a_spellID);
            if (!actor || !spell) return;
            if (!Followers::IsTrackedFast(a_casterID)) return;   // dismissed between the post and now
            Parity p;
#ifdef MFO_DEV_SELFTEST
            const bool devApplies = Evaluate(actor, spell, p);
            if (!devApplies) {
                DevNote(a_casterID, named, a_sec > 0.0f ? DevRoad::AnimatedSlice : DevRoad::AnimatedOnce, false, 0.0f, p.engine, 0.0f, a_sec);
                return;
            }
#else
            if (!Evaluate(actor, spell, p)) return;
#endif
            const float delta = p.parity - p.engine;
            const float spent = Deduct(actor, a_sec > 0.0f ? delta * a_sec : delta);
#ifdef MFO_DEV_SELFTEST
            DevNote(a_casterID, named, a_sec > 0.0f ? DevRoad::AnimatedSlice : DevRoad::AnimatedOnce, true, p.parity, p.engine, spent, a_sec);
#endif
            if (LogDue(Key(a_casterID, a_spellID) ^ 0x8000000000000000ull))
                spdlog::info("[costparity] {:08X} animated {} ({:08X}) {}: skill {:.0f} in {}, player cost {:.2f}, engine cost {:.2f}, "
                             "delta {:.2f}{} -- topped up {:.2f}", a_casterID, spell->GetName() ? spell->GetName() : "?", named,
                             a_label, p.skill, static_cast<int>(p.school), p.parity, p.engine, delta,
                             a_sec > 0.0f ? std::format("/s x {:.2f}s", a_sec) : std::string(), spent);
        }
    }

    bool Active() { return g_active.load(std::memory_order_relaxed); }

    void Reset() {
        std::scoped_lock lk(g_mx);
        g_directBill.clear();
        g_share.clear();
        g_lastLog.clear();
        g_ratio.clear();
        g_channels.clear();
    }

    void StartupCheck() {
        g_active = false;
        if (!Config::g_followerSpellCostParity.load()) {
            spdlog::info("[costparity] bFollowerSpellCostParity=0 -- followers pay the engine cost unchanged");
            return;
        }
        auto* gsc = RE::GameSettingCollection::GetSingleton();
        if (!gsc) {
            spdlog::error("[costparity] GameSettingCollection unavailable -- followers pay the engine cost unchanged");
            return;
        }
        // Six GMSTs. A missing one refuses the whole feature: never run on a guessed constant.
        const char* missing = nullptr;
        auto get = [&](const char* a_name) -> float {
            auto* st = gsc->GetSetting(a_name);
            if (!st) { if (!missing) missing = a_name; return 0.0f; }
            return st->GetFloat();
        };
        Curve pc, np;
        pc.base = get("fMagicCasterPCSkillCostBase"); pc.mult = get("fMagicCasterPCSkillCostMult"); pc.scale = get("fMagicPCSkillCostScale");
        np.base = get("fMagicCasterSkillCostBase");   np.mult = get("fMagicCasterSkillCostMult");   np.scale = get("fMagicSkillCostScale");
        if (missing) {
            spdlog::error("[costparity] GMST {} not found -- the cost curves cannot be compared; followers pay the engine cost "
                          "unchanged", missing);
            return;
        }
        if (!std::isfinite(pc.base * 100.0f) || !std::isfinite(np.base * 100.0f) || pc.base < 0.0f || np.base < 0.0f) {
            spdlog::error("[costparity] a Base GMST is negative or not finite (player {}, NPC {}) -- followers pay the engine "
                          "cost unchanged", pc.base, np.base);
            return;
        }
        // SEAT SELF-CHECK (the TradePerks.cpp:49-59 pattern): the worker-posted roads call HandleEntryPoint, so refuse on any runtime
        // whose HandleEntryPoint row did not verify against OUR unpacked executables.
        if (!Runtime::Known()) {
            spdlog::error("[costparity] runtime {} is not a supported build ({}) -- INACTIVE, followers pay the engine cost unchanged",
                          REL::Module::get().version().string("."), Runtime::GateReason());
            return;
        }
        {
            REL::Relocation<void*> ep{ REL::RelocationID(23073, 23526) };
            if (!Runtime::SeatVerified(ep.address(), "TradePerks.BGSEntryPoint.HandleEntryPoint")) {
                spdlog::error("[costparity] seat TradePerks.BGSEntryPoint.HandleEntryPoint did not verify -- INACTIVE, followers pay the "
                              "engine cost unchanged");
                return;
            }
        }
        g_pc = pc; g_np = np;
        spdlog::info("[costparity] player curve: Base {:.4f} Scale {:.3f} Mult {:.3f}; NPC curve: Base {:.4f} Scale {:.3f} Mult {:.3f}",
                     pc.base, pc.scale, pc.mult, np.base, np.scale, np.mult);
        for (const int sk : { 0, 25, 50, 75, 100 }) {
            const float pf = Factor(pc, sk), nf = Factor(np, sk);
            spdlog::info("[costparity] skill {:3d}: player factor {:.3f}, NPC factor {:.3f}, NPC pays {:.0f}% of the player{}",
                         sk, pf, nf, pf > 0.0f ? 100.0f * nf / pf : 0.0f,
                         pf > nf + 1.0e-6f ? "" : " (nothing to charge at this skill)");
        }
        g_active = true;
        spdlog::info("[costparity] ACTIVE: a managed follower is charged the PLAYER-curve cost (his own skill in the spell's school, "
                     "then his own cost perks) wherever the player curve is costlier; direct casts are charged it, animated casts "
                     "are topped up by the difference");
    }

    float Cost(RE::Actor* a_caster, RE::SpellItem* a_spell) {
        if (!a_caster || !a_spell) return 0.0f;
#ifdef MFO_DEV_SELFTEST
        if (a_caster->GetFormID() == SelfTest::g_devNoDeduct.load()) return 0.0f;   // magicka.direct: no hand deduction on this trial
#endif
        const float engine = a_spell->CalculateMagickaCost(a_caster);
        if (!Active() || !Followers::IsTrackedFast(a_caster->GetFormID())) return engine;
        Parity p;
        const auto key = Key(a_caster->GetFormID(), a_spell->GetFormID());
        {   // MFO bills this cast itself: the sink's top-up must not bill it again (applies or not, the engine did not charge it)
            std::scoped_lock lk(g_mx);
            g_directBill[key] = Clock::now();
        }
#ifdef MFO_DEV_SELFTEST
        if (!Evaluate(a_caster, a_spell, p)) {
            DevNote(a_caster->GetFormID(), a_spell->GetFormID(), DevRoad::Direct, false, 0.0f, engine, 0.0f, 0.0f);
            return engine;
        }
        DevNote(a_caster->GetFormID(), a_spell->GetFormID(), DevRoad::Direct, true, p.parity, p.engine, 0.0f, 0.0f);
#else
        if (!Evaluate(a_caster, a_spell, p)) return engine;
#endif
        // a concentration charge is logged by DirectOwed, which knows what the engine's channel takes of it
        if (a_spell->GetCastingType() != RE::MagicSystem::CastingType::kConcentration && LogDue(key))
            spdlog::info("[costparity] {:08X} direct {} ({:08X}): skill {:.0f} in {}, player cost {:.2f}, engine cost {:.2f}, "
                         "delta {:.2f} -- charged the player cost", a_caster->GetFormID(),
                         a_spell->GetName() ? a_spell->GetName() : "?", a_spell->GetFormID(), p.skill,
                         static_cast<int>(p.school), p.parity, p.engine, p.parity - p.engine);
        return p.parity;
    }

    float DirectOwed(RE::Actor* a_caster, RE::SpellItem* a_spell, RE::FormID a_proxy, bool a_engineShare, DirectRate* a_out) {
        if (!a_caster || !a_spell) return 0.0f;
        DirectRate r;
#ifdef MFO_DEV_SELFTEST
        {
            std::scoped_lock lk(g_mx);
            r.devMark = g_devSeq;
        }
#endif
        r.price = Cost(a_caster, a_spell);
        bool channel = false;
        if (a_engineShare) {
            auto* mc  = a_caster->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
            auto* cur = mc ? mc->currentSpell : nullptr;
            if (cur && mc->state.get() == RE::MagicCaster::State::kCasting &&
                cur->GetCastingType() == RE::MagicSystem::CastingType::kConcentration &&
                ChannelIs(cur->GetFormID(), a_spell->GetFormID(), a_proxy)) {
                channel  = true;
                r.engine = cur->CalculateMagickaCost(a_caster);
            }
        }
        r.owed = OwedRate(r.price, r.engine, channel);
        if (a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration &&
            LogDue(Key(a_caster->GetFormID(), a_spell->GetFormID()) ^ 0x4000000000000000ull))
            spdlog::info("[costparity] {:08X} direct {} ({:08X}): price {:.2f}/s, {} {:.2f}/s -- charged the difference {:.2f}/s",
                         a_caster->GetFormID(), a_spell->GetName() ? a_spell->GetName() : "?", a_spell->GetFormID(), r.price,
                         channel ? "the engine's channel takes" : "no live engine channel, it takes", r.engine, r.owed);
        if (a_out) *a_out = r;
        return r.owed;
    }

    void NoteShare(RE::FormID a_caster, RE::FormID a_spell, float a_share) {
        std::scoped_lock lk(g_mx);
        g_share[a_caster] = { a_spell, a_share };
    }

    float TakeShare(RE::FormID a_caster, RE::FormID a_spell) {
        std::scoped_lock lk(g_mx);
        const auto it = g_share.find(a_caster);
        if (it == g_share.end() || it->second.spell != a_spell) return 0.0f;
        const float share = it->second.share;
        g_share.erase(it);
        return share;
    }

    float Price(RE::Actor* a_caster, RE::SpellItem* a_spell) {
        if (!a_caster || !a_spell) return 0.0f;
        const float engine = a_spell->CalculateMagickaCost(a_caster);
        if (!Active() || !Followers::IsTrackedFast(a_caster->GetFormID())) return engine;
        Parity p;
        return Evaluate(a_caster, a_spell, p) ? p.parity : engine;
    }

    float CappedCost(RE::Actor* a_caster, float a_engine, float a_price) {
        if (!a_caster || !(a_price > a_engine)) return a_price;   // parity off / not applying: no pool read
        // the gates refuse a cast that would end below the reserve floor (fMagickaReserve): cap at what a full pool may spend above it
        const float usable = Vocab::VitalMax(a_caster, RE::ActorValue::kMagicka) * (1.0f - Config::g_magickaReserve.load());
        return CapToPool(a_engine, a_price, usable);
    }

    float GateCost(RE::Actor* a_caster, RE::SpellItem* a_spell) {
        if (!a_caster || !a_spell) return 0.0f;
        const float engine = a_spell->CalculateMagickaCost(a_caster);
        if (!Active()) return engine;
        const RE::FormID casterID = a_caster->GetFormID(), spellID = a_spell->GetFormID();
        float ratio = 1.0f;
        bool  ask = false;
        {
            std::scoped_lock lk(g_mx);
            auto& e = g_ratio[Key(casterID, spellID)];
            ratio = e.r;
            const auto now = Clock::now();
            // No pump (VR) = Post drops it: never mark it pending.
            ask = MainThread::IsInstalled() && !e.pending && now - e.at > kRatioOld && now - e.asked > kAskGap;
            if (ask) { e.pending = true; e.asked = now; }
        }
        // Actor-value reads and a cache write only. A save drains it (INVARIANTS #83 rule 8); a load drops it (MainThread::Clear)
        // and Reset() then erases the entry, so `pending` cannot stick.
        if (ask)
            MainThread::Post([casterID, spellID]() {
                {
                    std::scoped_lock lk(g_mx);
                    if (const auto it = g_ratio.find(Key(casterID, spellID)); it != g_ratio.end()) it->second.pending = false;
                }
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(casterID);
                auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(spellID);
                if (actor && spell) Price(actor, spell);
            });
        return CappedCost(a_caster, engine, RatioPrice(engine, ratio));
    }

    void OnObservedCast(RE::FormID a_casterID, RE::FormID a_spellID, RE::FormID a_logAs) {
        if (!Active()) return;
        // WORKER bookkeeping only: the managed test, the dedupe stamp and the channel list. Every engine evaluation (Compute =
        // CalculateMagickaCost + HandleEntryPoint) and the magicka write are posted to the MAIN thread (house rule: the perk entry
        // point is main-thread only; every other MFO magicka deduct is a main-thread post).
        auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(a_spellID);
        if (!spell) return;
        // Managed = tracked, and MFO not switched off for him. No record (a summon or a runtime follower) counts as managed (Q41).
        if (const auto it = g_followers.find(a_casterID); it != g_followers.end() && !it->second.mfoEnabled) return;
        const auto key = Key(a_casterID, a_spellID);
        const auto now = Clock::now();
        {
            std::scoped_lock lk(g_mx);
            if (const auto it = g_directBill.find(key); it != g_directBill.end() && now - it->second < kDedupeWindow)
                return;   // MFO's direct road already billed this cast
        }
        if (spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) {
            std::scoped_lock lk(g_mx);
            for (auto& c : g_channels)
                if (c.caster == a_casterID && c.spell == a_spellID) {
                    // The same spell opened again (the previous channel may have ended between two Ticks): restart the clocks so the
                    // idle gap is never billed.
                    c.paidThrough = now; c.lastSeen = now;
                    return;
                }
            g_channels.push_back({ a_casterID, a_spellID, now, now });
            return;   // Tick bills it per second from here
        }
        MainThread::Post([a_casterID, a_spellID, a_logAs]() { BillOnMain(a_casterID, a_spellID, 0.0f, "fire-and-forget", a_logAs); });
    }

    void Tick() {
        // WORKER. Time bookkeeping only; the liveness read, Compute and the deduct happen in ONE main-thread job per Tick.
        struct Bill { RE::FormID caster, spell; float sec; };
        std::vector<Bill> bills;
        {
            std::scoped_lock lk(g_mx);
            if (g_channels.empty()) return;
            const auto now = Clock::now();
            auto* ui = RE::UI::GetSingleton();
            const bool paused = !ui || ui->GameIsPaused();   // a menu / the board: the engine charges nothing, neither do we
            for (auto& c : g_channels) {
                if (paused) { c.paidThrough = now; continue; }   // drop the paused span instead of billing it afterwards
                const float sec = std::min(kMaxBillSec,
                                           std::max(0.0f, std::chrono::duration<float>(now - c.paidThrough).count()));
                c.paidThrough = now;
                if (sec > 0.0f) bills.push_back({ c.caster, c.spell, sec });
            }
        }
        if (bills.empty()) return;
        MainThread::Post([bills = std::move(bills)]() {
            std::vector<std::pair<RE::FormID, RE::FormID>> ended;
            for (const auto& b : bills) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(b.caster);
                if (!actor || !Followers::IsTrackedFast(b.caster) || !Channelling(actor, b.spell)) {
                    ended.emplace_back(b.caster, b.spell);   // gone, dismissed, or no longer channelling: close it, bill nothing for this slice
                    continue;
                }
                BillOnMain(b.caster, b.spell, b.sec, "concentration");
            }
            if (ended.empty()) return;
            std::scoped_lock lk(g_mx);
            g_channels.erase(std::remove_if(g_channels.begin(), g_channels.end(), [&](const Channel& c) {
                for (const auto& e : ended) if (e.first == c.caster && e.second == c.spell) return true;
                return false; }), g_channels.end());
        });
    }

#ifdef MFO_DEV_SELFTEST
    std::vector<DevEvent> DevEvents() {
        std::scoped_lock lk(g_mx);
        return g_devEvents;
    }

    void DevNoteSpent(RE::FormID a_caster, RE::FormID a_spell, const DirectRate& a_rate, float a_spent, float a_sec,
                      const char* a_release) {
        {
            std::scoped_lock lk(g_mx);
            for (auto it = g_devEvents.rbegin(); it != g_devEvents.rend() && it->seq > a_rate.devMark; ++it)
                if (it->road == DevRoad::Direct && it->caster == a_caster && it->spell == a_spell) {
                    it->spent = a_spent;
                    it->sec   = a_sec;
                    it->release = a_release;
                    return;
                }
        }
        // Cost() wrote none (parity off, or the hand deduction switched off for a trial): the billed seconds still count
        DevNote(a_caster, a_spell, DevRoad::Direct, false, a_rate.price, a_rate.engine, a_spent, a_sec, a_release);
    }
#endif
}
