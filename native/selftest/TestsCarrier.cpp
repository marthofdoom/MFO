// THE CARRIER ROW DRIVER (DEV BUILDS ONLY; M-C0 of _agentlogs/mfo/hc1-plan.md, section 9 step 3 and the table of 11.2).
// Harbinger ABI v50 (kCastFlag_CarrierRow): a cast claim with the bit drives a POOL COPY of its spell that seat 0 keys on the Script row.
// These tests watch it run in ONE Deck session before M-C1 builds the book on it. Any follower, anywhere: each test lends the spell (and a
// pool of magicka, a foe), asks the bridge to carry it (APMFBridge::DevSetCarrier, apmf/DevCarrier.cpp: the one request builder then writes
// the bit), judges, and the runner takes it all back (the wish too: Runner Finish -> DevClearCarriers).
// Every test ends in ONE line, written before the runner's own verdict line:
//     [carrier] RESULT <id>: PASS|FAIL|SKIP|INFO | <follower> | <what was observed>
// WHAT MFO CAN SEE, AND WHAT IT CANNOT. MFO sees: the claim it filed (with or without the bit, refused or not: DevReadCarrier), the proxy
// Harbinger minted for it (GetOffenseCastProxy), the engine's TESSpellCastEvent for the source or for a copy of it (a copy = another SpellItem
// whose effects are the source's by pointer), the effect on him (EffectMirror), his magicka. It CANNOT see Harbinger's seat lines
// ([ch.8b carrier], [carrier P1/P2], [ctcensus], [ch.8b zero], the capacity WARN); every RESULT names the APMF.log line that answers the
// rest, so the Deck log pair is read together. No verdict is drawn from a timer alone: a window that ends without the observation says so.
// A "copy cast" counted here is an engine cast event of the copy, i.e. the Script caster's start (the carrier's whole point).
// THREADS: the cast sink runs on any thread and touches only its leaf-locked deque (no engine call, no log under it). Steps are WORKER
// reads (the same reads TestsDrive.cpp makes: pool, permanent magicka, the effect mirror); the spell cost and the spell-list read are
// MainThread::Post'ed (CalculateMagickaCost walks perks; HasSpell walks the actor's list). The one mid-run write (the permanent lend of
// carrier.capacity_neg) is PostMagickaLend (main thread, on the run's ledger).
// TO ADD A TEST: a Pre / Fix / Step (most use the shared Window driver below) and one Register line; its row in Docs/SELFTEST.md section 4.
#include "selftest/SelfTest_internal.h"
#include "CasterConsent.h"
#include "Followers.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"
#include "cast/CostParity.h"
#include "iaus/EffectMirror.h"

#include <cmath>
#include <deque>
#include <optional>

namespace MFO::SelfTest {

    namespace {
        // ── tunables, one table ──────────────────────────────────────────────────────────────────
        struct Tuning {
            float fireWait      = 25.0f;    // the follower's OWN combat seconds (c.inCombat, summed per window; wall time spent out of combat does not count) after the claim is filed with no cast = that attempt did not fire
            int   nativeNoClaimMax = 3;     // carrier.native_first: windows in which MFO's own row filed no claim at all, then the INFO (12-07 review F2)
            float noClaimWait   = 40.0f;    // a NATIVE window: his own combat seconds with no claim filed at all = NoFire (pairs then moves on to its carried half)
            int   attempts      = 2;        // a claim that never fired is retried once (MFO's never-fired hold-off is cleared), then judged
            float settle        = 2.0f;     // after a cast: the effect mirror may be a tick old
            float capWatch      = 15.0f;    // capacity_neg half 1: combat seconds the filed claim is watched for a cast (> the 6.5 s never-fired cap)
            float denyRead      = 2.0f;     // deny_leftover: seconds after the claim ended that his spell list is read
            float denyWatch     = 10.0f;    // deny_leftover: seconds after the claim ended that no copy cast may happen
            float holdWanted    = 10.0f;    // conc_self: the plan's "held 10 s"
            float maxDuration   = 60.0f;    // pairs / deny_leftover: the longest buff picked (the native cast must expire before the carried one)
            float lendMax       = 9000.0f;  // the ledger keeps x10 in 100000
            float lendMarginMin = 30.0f;    // a lend clears the cost by at least this ...
            float lendMarginPct = 0.10f;    // ... or this share of it
            float capMarginMin  = 40.0f;    // capacity_neg: his permanent magicka must sit this far below the cost (well clear of rounding)
            float capCostMax    = 4000.0f;  // capacity_neg: dearest spell considered
            float parityTolMin  = 7.0f;     // attribution: |drop - expected| allowed: this + 10% of the cost (regen over the 2 s read)
        };
        constexpr Tuning kT{};

        // Skyrim.esm local ids (tools/esp_inspect.py on Skyrim.esm, 2026-11-30): SPEL Oakflesh, WardLesser, DetectLife; NPC_
        // EncBandit01MagicArgonianM (a spell-casting foe for the ward: feat/anim-test-carrier2's kCasterFoe, its notes there).
        constexpr RE::FormID kOakflesh = 0x0005AD5C, kWardLesser = 0x00013018, kDetectLife = 0x000211EE, kCasterFoe = 0x000C3C9F;

        double NowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
        TempRow Row(const char* a_cond, const char* a_act, RE::FormID a_form = 0) {
            TempRow r;
            r.cond = a_cond; r.act = a_act; r.form = a_form;
            return r;
        }
        RE::SpellItem* Sp(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::SpellItem>(a_id) : nullptr; }
        float Pool(RE::Actor* a) { auto* avo = a ? a->AsActorValueOwner() : nullptr; return avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f; }
        float Perm(RE::Actor* a) { auto* avo = a ? a->AsActorValueOwner() : nullptr; return avo ? avo->GetPermanentActorValue(RE::ActorValue::kMagicka) : 0.0f; }
        float Duration(RE::SpellItem* sp) {
            float d = 0.0f;
            for (auto* e : sp->effects) if (e) d = std::max(d, static_cast<float>(e->effectItem.duration));
            return d;
        }
        // A COPY of a_src: another SpellItem whose effect list holds the source's base effects in order (Harbinger's pool copy shares the
        // effects by pointer). Form data only.
        bool CopyOf(RE::FormID a_id, RE::SpellItem* a_src) {
            if (!a_src || a_id == 0 || a_id == a_src->GetFormID()) return false;
            auto* sp = Sp(a_id);
            if (!sp || sp->effects.size() != a_src->effects.size() || sp->effects.empty()) return false;
            for (std::uint32_t i = 0; i < sp->effects.size(); ++i) {
                auto* a = sp->effects[i];
                auto* b = a_src->effects[i];
                if (!a || !b || a->baseEffect != b->baseEffect) return false;
            }
            return true;
        }

        // ── the engine's cast events (any thread, leaf lock) ────────────────────────────────────────
        struct Fired { RE::FormID caster = 0, spell = 0; double ms = 0; };
        std::mutex        g_fireMx;   // leaf
        std::deque<Fired> g_fires;
        class CastSink final : public RE::BSTEventSink<RE::TESSpellCastEvent> {
        public:
            static CastSink* GetSingleton() { static CastSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* a_e, RE::BSTEventSource<RE::TESSpellCastEvent>*) override {
                if (!a_e || !a_e->object) return RE::BSEventNotifyControl::kContinue;
                const RE::FormID id = a_e->object->GetFormID();
                if (!Followers::IsTrackedFast(id)) return RE::BSEventNotifyControl::kContinue;
                std::lock_guard lk(g_fireMx);
                g_fires.push_back({ id, a_e->spell, NowMs() });
                while (g_fires.size() > 256) g_fires.pop_front();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        std::vector<Fired> FiresSince(RE::FormID a_caster, double a_ms) {
            std::vector<Fired> out;
            std::lock_guard    lk(g_fireMx);
            for (const auto& f : g_fires) if (f.caster == a_caster && f.ms >= a_ms) out.push_back(f);
            return out;
        }

        // ── main-thread reads (posted; a step polls the answer) ─────────────────────────────────────
        // Real costs for him (MagicItem::CalculateMagickaCost walks his perks), what he is CHARGED (CostParity::Price: the gates
        // judge it, so the lends are sized by it) and whether he knows a form (his spell list).
        struct MainRead {
            bool                         done = false;
            double                       atMs = 0;
            std::map<RE::FormID, float>  cost;    // the engine cost E
            std::map<RE::FormID, float>  price;   // the charged cost P
            std::map<RE::FormID, bool>   knows;
        };
        std::mutex                                g_readMx;   // leaf
        std::unordered_map<RE::FormID, MainRead> g_reads;    // follower -> the newest finished read
        std::unordered_map<RE::FormID, bool>     g_readBusy;
        void RequestRead(RE::FormID a_follower, std::vector<RE::FormID> a_cost, std::vector<RE::FormID> a_knows) {
            {
                std::lock_guard lk(g_readMx);
                if (g_readBusy[a_follower]) return;
                g_readBusy[a_follower] = true;
            }
            MainThread::Post([a_follower, cost = std::move(a_cost), knows = std::move(a_knows)]() {
                MainRead r;
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_follower)) {
                    for (const auto id : cost)
                        if (auto* sp = Sp(id)) {
                            r.cost[id]  = sp->CalculateMagickaCost(a);
                            r.price[id] = CostParity::Price(a, sp);
                        }
                    for (const auto id : knows) if (auto* sp = Sp(id)) r.knows[id] = a->HasSpell(sp);
                }
                r.done = true;
                r.atMs = NowMs();
                std::lock_guard lk(g_readMx);
                g_reads[a_follower]     = std::move(r);
                g_readBusy[a_follower] = false;
            });
        }
        bool ReadSince(RE::FormID a_follower, double a_ms, MainRead& a_out) {
            std::lock_guard lk(g_readMx);
            const auto      it = g_reads.find(a_follower);
            if (it == g_reads.end() || !it->second.done || it->second.atMs < a_ms) return false;
            a_out = it->second;
            return true;
        }

        // ── the load order's spells, scanned once (form data only, worker) ───────────────────────────
        // Self buffs the carrier can serve (not placement, not heal: Harbinger's bit does nothing for those), by shape:
        //   native: fire-and-forget, one exact native row (Armor / Cloak / Invisibility / Light), a duration;
        //   mixed:  fire-and-forget, an ambiguous row holding both Armor and Script;
        //   conc:   concentration, one exact native row (Ward included, kept last);
        //   zero:   a native member with an effect of magnitude > 0 whose keyed MGEF aiScore is 0 (the explained-zero lift's case).
        struct Pools {
            bool                    done = false;
            std::vector<RE::FormID> native, mixed, conc, zero;
        };
        Pools g_pools;   // WORKER-ONLY
        bool ServedNativeRow(Actuation::EngineRow r) {
            using R = Actuation::EngineRow;
            return r == R::Armor || r == R::Cloak || r == R::Invisibility || r == R::Light;
        }
        void ScanPools() {
            if (g_pools.done) return;
            g_pools.done = true;
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) return;
            using R       = Actuation::EngineRow;
            const auto bit = [](R r) { return 1u << static_cast<std::uint32_t>(r); };
            std::vector<RE::FormID> wards;
            for (auto* sp : dh->GetFormArray<RE::SpellItem>()) {
                if (!sp || sp->data.spellType != RE::MagicSystem::SpellType::kSpell || sp->effects.empty() || !Vocab::IsCastableSpell(sp)) continue;
                if (sp->GetDelivery() != RE::MagicSystem::Delivery::kSelf) continue;
                if (CasterConsent::ClassifySpell(sp) != CasterConsent::SpellKind::Buff) continue;
                if (Actuation::IsSummonSpell(sp) || Actuation::CastRoadUnsupported(sp)) continue;
                const auto a = Actuation::ClassifyArchetype(sp);
                if (a.anyHostile || a.twoHanded || a.spawnHazard) continue;
                const bool ff = sp->GetCastingType() == RE::MagicSystem::CastingType::kFireAndForget;
                const bool cc = sp->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
                if (ff && !a.rowApprox && ServedNativeRow(a.row) && Duration(sp) >= 5.0f) {
                    g_pools.native.push_back(sp->GetFormID());
                    const int k = a.keyedEffect;
                    bool magnitude = false, zero = k >= 0 && k < static_cast<int>(sp->effects.size());
                    for (auto* e : sp->effects) if (e && e->effectItem.magnitude > 0.0f) magnitude = true;
                    if (zero) {
                        auto* e = sp->effects[static_cast<std::uint32_t>(k)];
                        zero    = e && e->baseEffect && e->baseEffect->data.aiScore == 0.0f;
                    }
                    if (magnitude && zero) g_pools.zero.push_back(sp->GetFormID());
                } else if (ff && a.rowApprox && (a.rowMask & bit(R::Armor)) && (a.rowMask & bit(R::Script)) && Duration(sp) >= 5.0f) {
                    g_pools.mixed.push_back(sp->GetFormID());
                } else if (cc && !a.rowApprox && a.row == R::Ward) {
                    wards.push_back(sp->GetFormID());
                } else if (cc && !a.rowApprox && ServedNativeRow(a.row)) {
                    g_pools.conc.push_back(sp->GetFormID());
                }
            }
            for (const auto w : wards) g_pools.conc.push_back(w);   // a ward only when the list has no other self concentration buff
            spdlog::info("[carrier] spell scan: {} native-row self buff(s), {} mixed Armor/Script, {} self concentration (wards last), {} zero-aiScore",
                         g_pools.native.size(), g_pools.mixed.size(), g_pools.conc.size(), g_pools.zero.size());
        }
        // The pick among a pool: fits his lend cap and (a_short) the shortest duration, else the cheapest. 0 = none.
        RE::FormID Pick(const std::vector<RE::FormID>& a_pool, const MainRead& a_r, bool a_short, float a_maxDuration = 1e9f) {
            RE::FormID best = 0;
            float      bk   = 1e30f;
            for (const auto id : a_pool) {
                const auto it = a_r.cost.find(id);
                auto*      sp = Sp(id);
                const auto pit = a_r.price.find(id);
                if (!sp || it == a_r.cost.end() || pit == a_r.price.end() || !(it->second > 0.0f) || pit->second * 3.0f > kT.lendMax) continue;
                if (Duration(sp) > a_maxDuration) continue;
                const float key = a_short ? Duration(sp) * 10000.0f + it->second : it->second;
                if (key < bk) { bk = key; best = id; }
            }
            return best;
        }

        // ── one cast window: a spell, carried or not, watched ───────────────────────────────────────
        struct Win {
            RE::FormID spell = 0;
            bool       carry = false;
            bool       open = false;       // started
            double     startMs = 0, filedMs = 0, firstCopyMs = 0, firstSrcMs = 0, upSinceMs = 0, endMs = 0;
            double     longestUpMs = 0;
            RE::FormID proxy = 0;          // GetOffenseCastProxy while the claim stood (first non-zero)
            RE::FormID copySeen = 0;       // the copy form the engine cast
            int        srcCasts = 0, copyCasts = 0, attempts = 0;
            bool       up = false, upEver = false, upViaCopy = false;
            APMFBridge::DevCarrierStats base{};      // rebased by Attempt() on a retry (the attempt's deltas)
            APMFBridge::DevCarrierStats runBase{};   // the window's counts at Open, NEVER rebased: Facts() reports the whole window
            double     lastMs = 0, combatMs = 0, combatFiledMs = 0;   // his own combat seconds: since the window opened / since the claim was filed
        };
        std::string Hex(RE::FormID a) { return std::format("{:08X}", a); }
        std::string Name(RE::FormID a) { return std::format("'{}' ({})", FormName(a), Hex(a)); }

        // a_first: the run's first window of this spell. Its counts start at zero (the pair was watched from the Fix, before the rows existed,
        // and the previous run's end cleared the counts), so a claim filed before the first step still counts. A later window starts from
        // the counts at its own open.
        void Open(Ctx& c, Win& w, bool a_first) {
            w.open    = true;
            w.startMs = NowMs();
            w.base    = a_first ? APMFBridge::DevCarrierStats{} : APMFBridge::DevReadCarrier(c.id, w.spell);
            w.runBase = w.base;
            w.lastMs  = w.startMs;
            w.attempts = 1;
            APMFBridge::DevSetCarrier(c.id, w.spell, w.carry);
        }
        APMFBridge::DevCarrierStats Delta(Ctx& c, const Win& w) {
            auto s = APMFBridge::DevReadCarrier(c.id, w.spell);
            s.filed -= w.base.filed; s.refused -= w.base.refused; s.plain -= w.base.plain;
            return s;
        }
        // The whole-window counts (Facts): from the window's open, not from the last retry.
        APMFBridge::DevCarrierStats RunDelta(Ctx& c, const Win& w) {
            auto s = APMFBridge::DevReadCarrier(c.id, w.spell);
            s.filed -= w.runBase.filed; s.refused -= w.runBase.refused; s.plain -= w.runBase.plain;
            return s;
        }
        // His own combat seconds (the actor's IsInCombat(), NOT c.inCombat: that one includes the runner's spawn grace, Runner.cpp), summed per
        // call; a gap longer than 2 s between calls counts as 2 s. Read on the worker like Runner.cpp:456 builds c.inCombat (same Ctx, same call).
        void TickCombat(Ctx& c, Win& w) {
            const double now = NowMs();
            if (w.lastMs > 0 && c.follower && c.follower->IsInCombat()) {
                const double dt = std::min(now - w.lastMs, 2000.0);
                w.combatMs += dt;
                if (w.filedMs != 0) w.combatFiledMs += dt;
            }
            w.lastMs = now;
        }
        // Every 0.5 s while the window is open: the claim, the proxy, the casts and the effect.
        void Observe(Ctx& c, Win& w) {
            if (!w.open) return;
            auto*      src = Sp(w.spell);
            const auto d   = Delta(c, w);
            const double now = NowMs();
            if (w.filedMs == 0 && (w.carry ? d.filed : d.plain) > 0) w.filedMs = now;
            // the proxy is adopted only when it is a copy of THIS window's spell (review F1 of 1c254fcc: with two windows on the one LEFT claim, the
            // first-nonzero proxy could be the other window's copy)
            if (const auto p = APMFBridge::GetOffenseCastProxy(c.id, APMFBridge::kApmfHandLeft); p && !w.proxy && CopyOf(p, src)) w.proxy = p;
            w.srcCasts = w.copyCasts = 0;
            for (const auto& f : FiresSince(c.id, w.startMs)) {
                if (f.spell == w.spell) { ++w.srcCasts; if (!w.firstSrcMs) w.firstSrcMs = f.ms; }
                else if ((w.proxy && f.spell == w.proxy) || CopyOf(f.spell, src)) {
                    ++w.copyCasts;
                    if (!w.firstCopyMs) w.firstCopyMs = f.ms;
                    if (!w.copySeen) w.copySeen = f.spell;
                }
            }
            bool up = false, viaCopy = false;
            if (const auto fx = EffectMirror::Get(c.follower); fx && src) {
                for (const auto& f : fx->fx) {
                    if (!f.Live() || !f.spell) continue;
                    const auto id = f.spell->GetFormID();
                    if (id == w.spell) up = true;
                    else if ((w.proxy && id == w.proxy) || CopyOf(id, src)) up = viaCopy = true;
                }
            }
            if (up && !w.up) w.upSinceMs = now;
            if (up) w.longestUpMs = std::max(w.longestUpMs, now - w.upSinceMs);
            w.up = up;
            w.upEver = w.upEver || up;
            w.upViaCopy = w.upViaCopy || viaCopy;
        }
        bool HasFired(const Win& w) { return w.carry ? w.copyCasts > 0 : w.srcCasts > 0; }
        // The attempt bound: filed, then fireWait seconds in combat with no cast. The first time, MFO's per-fight never-fired hold-off
        // (cast/BuffRoad.cpp, 6.5 s) is cleared so the rule files again (said in the facts); the second time the window is judged.
        enum class Att { Waiting, Retried, Exhausted };
        Att Attempt(Ctx& c, Win& w) {
            if (HasFired(w)) return Att::Waiting;
            if (w.filedMs == 0) {   // a native window whose row never files must still end (12-07: it waited forever, the carried half never opened)
                if (!w.carry && w.combatMs >= kT.noClaimWait * 1000.0) return Att::Exhausted;
                return Att::Waiting;
            }
            if (w.combatFiledMs < kT.fireWait * 1000.0) return Att::Waiting;
            if (w.attempts >= kT.attempts) return Att::Exhausted;
            ++w.attempts;
            w.filedMs = 0;
            w.combatMs = w.combatFiledMs = 0;
            w.base    = APMFBridge::DevReadCarrier(c.id, w.spell);
            Actuation::EndFightBuffBounds(c.id);
            spdlog::info("[carrier] {:08X} {}: attempt {} did not fire in {:.0f} s: MFO's never-fired hold-off cleared, attempt {} starts", c.id,
                         Name(w.spell), w.attempts - 1, kT.fireWait, w.attempts);
            return Att::Retried;
        }
        std::string Facts(Ctx& c, const Win& w) {
            const auto d = RunDelta(c, w);   // the whole window's claim counts, not the last attempt's
            return std::format("{} {}: claims filed WITH the bit {} (refused {}), WITHOUT {}; copy form matched (CopyOf this spell) via the proxy {}; engine casts: source {}, copy {}{}; effect {} (via the copy {}, "
                               "longest up {:.1f} s); attempts {}",
                               Name(w.spell), w.carry ? "CARRIED" : "native (no bit)", d.filed, d.refused, d.plain, w.proxy ? Hex(w.proxy) : "none seen",
                               w.srcCasts, w.copyCasts, w.copySeen ? " (" + Hex(w.copySeen) + ")" : std::string{}, w.upEver ? "UP" : "never up",
                               w.upViaCopy ? "yes" : "no", w.longestUpMs / 1000.0, w.attempts);
        }
        // The window's own verdict once it fired or was exhausted: nullopt = keep going.
        // NeverUp: it fired and the settle time passed, but its effect was never seen up (review F2 of 1c254fcc)
        enum class WV { Running, Ok, NoFire, WrongRoad, Refused, NeverUp };
        bool IsWard(RE::FormID a_spell) {
            auto* sp = Sp(a_spell);
            return sp && Actuation::ClassifyArchetype(sp).row == Actuation::EngineRow::Ward;
        }
        WV Judge(Ctx& c, Win& w) {
            TickCombat(c, w);
            Observe(c, w);
            const auto d = Delta(c, w);
            if (w.carry && d.refused > 0 && d.filed == 0) return WV::Refused;
            if (w.carry && w.srcCasts > 0 && w.copyCasts == 0 && d.filed > 0) return WV::WrongRoad;   // the SOURCE cast while the carrier claim stood
            if (!w.carry && d.filed > 0) return WV::WrongRoad;                                          // a native window filed with the bit
            if (HasFired(w) && w.upEver && NowMs() - (w.carry ? w.firstCopyMs : w.firstSrcMs) >= kT.settle * 1000.0) return WV::Ok;
            if (HasFired(w) && !w.upEver && NowMs() - (w.carry ? w.firstCopyMs : w.firstSrcMs) >= kT.settle * 1000.0) return WV::NeverUp;
            if (Attempt(c, w) == Att::Exhausted) return WV::NoFire;
            return WV::Running;
        }

        // The verdict of a window that fired but whose effect was never seen up. A ward is never "up" in the effect mirror (the plan says so),
        // so for a ward that is INFO: the cast is proven, the effect is not observable. Any other spell's purpose needs the effect: FAIL.
        Step NeverUpStep(const Win& w, const std::string& a_facts, const std::string& a_prefix = {}) {
            const int casts = w.carry ? w.copyCasts : w.srcCasts;
            const auto what = std::format("{}fired {} time(s) through {} {}, the effect was NEVER observed up (settle {:.0f} s elapsed): {}", a_prefix, casts,
                                          w.carry ? "its copy" : "the source", w.carry && w.copySeen ? Hex(w.copySeen) : Hex(w.spell), kT.settle, a_facts);
            return IsWard(w.spell) ? Step::Info("a ward, whose effect the mirror cannot show up, so the cast is the proof and the effect is not judged: " + what)
                                   : Step::Fail("the effect is what this test needs and it was never seen: " + what);
        }

        // ── per-run state (worker only; a follower runs one test at a time) ──────────────────────────
        struct Run {
            std::vector<Win> w;
            std::size_t      cur = 0;
            int              phase = 0;
            double           phaseMs = 0;
            float            cost = 0, permAtStart = 0;
            std::string      note;
            // attribution
            std::deque<std::pair<double, float>> pool;   // (ms, magicka) samples
            // deny_leftover
            double releaseMs = 0;
            bool   readAsked = false, copyKnownAfter = false, readDone = false;
            int    castsAfter = 0;
        };
        std::unordered_map<RE::FormID, Run> g_runs;   // WORKER-ONLY
        std::unordered_map<RE::FormID, int> g_nativeNoClaim;   // WORKER-ONLY: native_first windows per follower with no claim filed by MFO; cleared with g_runs on load
        Run& R(Ctx& c) { return g_runs[c.id]; }

        Step Done(Ctx& c, const char* a_id, Step a_s, const char* a_word = nullptr) {
            const char* word = a_word ? a_word : a_s.v == Verdict::Pass ? "PASS" : a_s.v == Verdict::Fail ? "FAIL" : a_s.v == Verdict::Info ? "INFO" : "RETRY";
            if (a_s.evidence.size() > 1400) a_s.evidence.resize(1400);
            spdlog::info("[carrier] RESULT {}: {} | {:08X} '{}' | {}", a_id, word, c.id, c.follower && c.follower->GetName() ? c.follower->GetName() : "?",
                         a_s.evidence);
            return a_s;
        }
        Step Skip(Ctx& c, const char* a_id, std::string a_why) { return Done(c, a_id, Step::Info("SKIP: " + std::move(a_why)), "SKIP"); }
        // Every test but carrier.served starts here: the resolved Harbinger must serve the bit. Returns the SKIP step when it does not.
        std::optional<Step> NotServed(Ctx& c, const char* a_id) {
            if (const char* why = APMFBridge::DevCarrierUnservedWhy())
                return Skip(c, a_id, std::format("the carrier row is not served: {} (Harbinger ABI {}, castSeats 0x{:X})", why, APMFBridge::AbiVersion(),
                                                 APMFBridge::CastSeatCoverage()));
            return std::nullopt;
        }

        // The lend for a run that must cast a_cost a few times: his PERMANENT magicka is raised to clear it with a margin (the engine's item
        // admission reads only that), so the pool holds three casts.
        float PermLendFor(RE::Actor* a, float a_cost) {
            const float want = std::max(a_cost * 3.0f, a_cost + std::max(kT.lendMarginMin, a_cost * kT.lendMarginPct));
            return std::clamp(std::ceil(want - Perm(a)), 0.0f, kT.lendMax);
        }

        // ── the shared Pre / Fix for a one-pool pick ────────────────────────────────────────────────
        // set[0] = the spells, in window order; n[0] = the lend (permanent), n[1] = the lend (temporary); b[1] = a ward is among them.
        const char* NeedRead(Ctx& c, const std::vector<RE::FormID>& a_ids, MainRead& a_out) {
            if (ReadSince(c.id, NowMs() - 30000.0, a_out) &&
                std::all_of(a_ids.begin(), a_ids.end(), [&](RE::FormID id) { return a_out.cost.contains(id) || !Sp(id); }))
                return nullptr;
            RequestRead(c.id, a_ids, {});   // a read for another test's spells, or none yet: ask (a busy read drops the ask; Pre polls again)
            return "the main-thread cost read of the candidate spells (posted; a second)";
        }
        const char* PickPre(Ctx& c, const std::vector<RE::FormID>& a_pool, bool a_short, float a_maxDur, const char* a_none) {
            if (c.inCombat) return "out of combat (the runner starts its own fight)";
            ScanPools();
            if (a_pool.empty()) { c.s->set[0].clear(); c.s->note = a_none; return nullptr; }   // the step SKIPs with the reason
            MainRead r;
            if (const char* why = NeedRead(c, a_pool, r)) return why;
            const auto id = Pick(a_pool, r, a_short, a_maxDur);
            if (!id) { c.s->set[0].clear(); c.s->note = std::string(a_none) + " (none within the lend cap / duration bound)"; return nullptr; }
            c.s->set[0] = { id };
            c.s->n[2]   = r.price[id];
            return nullptr;
        }
        // a_carry: the wish is set HERE, before the rows exist, so no claim of the spell is ever filed without it by accident (the first
        // step's Open sets it again, a no-op). The runner's Finish clears it whatever the end.
        void SpellFix(Ctx& c, FixtureRequest& r, bool a_wardFoe, bool a_carry) {
            for (const auto id : c.s->set[0]) {
                r.spells.push_back(id);
                r.rows.push_back(Row(Vocab::kCondAlways, Vocab::kActCastSelf, id));
                APMFBridge::DevSetCarrier(c.id, id, a_carry);   // the wish (or none), and the pair is watched
            }
            const float maxCost = static_cast<float>(c.s->n[2]);
            r.rows.push_back(Row(Vocab::kCondFoeAny, Vocab::kActAttack));
            r.spawn.on       = true;
            r.spawn.respawns = 6;
            if (a_wardFoe) r.spawn.baseLocal = kCasterFoe;   // a ward needs a spell-casting foe (feat/anim-test-carrier2, field 11-24c)
            r.magickaLend = PermLendFor(c.follower, maxCost);
            r.fillMagicka = true;
        }

        // The single-window tests: the window opens on the first step and is judged by Judge(); a_label says what PASS means.
        // a_knownNo: a window that filed and did not fire is this known engine refusal (INFO with the reason), not a FAIL.
        Step OneWindow(Ctx& c, const char* a_id, bool a_carry, const char* a_harbingerLines, const char* a_knownNo = nullptr) {
            auto& s = *c.s;
            if (s.set[0].empty()) return Skip(c, a_id, s.note.empty() ? std::string("no spell of the shape in this load order") : s.note);
            if (a_carry) if (auto ns = NotServed(c, a_id)) return *ns;
            auto& run = R(c);
            if (!s.b[0]) {
                s.b[0] = true;
                run    = Run{};
                run.w  = { Win{ s.set[0][0], a_carry } };
                Open(c, run.w[0], true);
            }
            auto&      w = run.w[0];
            const auto v = Judge(c, w);
            s.note       = Facts(c, w);
            switch (v) {
            case WV::Ok:
                return Done(c, a_id, Step::Pass(std::format("{} through {}: {}. APMF.log: {}", w.carry ? "the COPY fired" : "the spell fired natively",
                                                            w.carry ? "the carrier row" : "its own row", s.note, a_harbingerLines)));
            case WV::Refused:
                return Done(c, a_id, Step::Fail("Harbinger REFUSED every claim with the bit (kInvalidHandle): " + s.note + ". APMF.log's RequestCast WARN names why"));
            case WV::WrongRoad:
                return Done(c, a_id, Step::Fail(std::string(w.carry ? "the SOURCE was cast while the carrier claim stood (not the copy): "
                                                                    : "a native window filed the carrier bit (the dev wish leaked): ") + s.note));
            case WV::NoFire:
                if (RunDelta(c, w).plain + RunDelta(c, w).filed <= 0)
                    return Done(c, a_id, Step::Fail(std::format("no claim filed in {:.0f} combat seconds: {}. APMF.log: {}", kT.noClaimWait, s.note, a_harbingerLines)));
                if (a_knownNo)
                    return Done(c, a_id, Step::Info(std::format("NOT FIRED in {} attempt(s) of {:.0f} s each, {}: {}. APMF.log: {}", w.attempts, kT.fireWait,
                                                                a_knownNo, s.note, a_harbingerLines)));
                return Done(c, a_id, Step::Fail(std::format("NOT FIRED in {} attempt(s) of {:.0f} s each: {}. APMF.log: {}", w.attempts, kT.fireWait, s.note,
                                                            a_harbingerLines)));
            case WV::NeverUp: return Done(c, a_id, NeverUpStep(w, s.note + ". APMF.log: " + a_harbingerLines));
            default: break;
            }
            if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
            return Step::Continue();
        }
        Step AnyTimeout(Ctx& c) {
            return Step::Retry("the window ended before a verdict (no claim filed, or the fight never settled): " + c.s->note);
        }

        // ── carrier.served ──────────────────────────────────────────────────────────────────────────
        const char* ServedPre(Ctx&) { return nullptr; }
        Step ServedStep(Ctx& c) {
            const auto  abi   = APMFBridge::AbiVersion();
            const auto  seats = APMFBridge::CastSeatCoverage();
            const char* why   = APMFBridge::DevCarrierUnservedWhy();
            const auto  facts = std::format("Harbinger ABI {}, castSeats 0x{:X} (CarrierRow bit 19 {}, Script bit 9 {})", abi, seats,
                                            (seats & APMF_API::kCastSeat_CarrierRow) ? "SET" : "clear", (seats & APMF_API::kCastSeat_Script) ? "set" : "clear");
            if (!why)
                return Done(c, "carrier.served", Step::Pass(facts + ". APMF.log at start: '[ch.8b carrier] armed (ABI v50)'; with [CastSeats] EnableCarrierRow=0 "
                                                                    "the bit is clear and this test SKIPs"));
            if (abi >= 50 && seats == 0 && c.elapsed < 10.0f) return Step::Continue();   // the coverage dry run retries every 5 s
            return Skip(c, "carrier.served", std::string(why) + ": " + facts);
        }

        // ── carrier.native_first (Oakflesh, NO bit) ─────────────────────────────────────────────────
        const char* NativePre(Ctx& c) {
            if (c.inCombat) return "out of combat (the runner starts its own fight)";
            const auto o = VanillaForm(kOakflesh);
            if (!o) return "the Skyrim.esm Oakflesh resolvable";
            MainRead r;
            if (const char* why = NeedRead(c, { o }, r)) return why;
            c.s->set[0] = { o };
            c.s->n[2]   = r.price[o];
            return nullptr;
        }
        // the caster foe (kCasterFoe, as the ward tests) outlasts the party where the Mudcrab died before the follower cast (12-06 Deck RETRY)
        void NativeFix(Ctx& c, FixtureRequest& r) { SpellFix(c, r, true, false); }
        // A native window in which MFO filed no claim: RETRY, capped per follower (kT.nativeNoClaimMax) so a repeating race cannot spawn fights forever;
        // at the cap the result is an INFO that says so.
        Step NoClaim(Ctx& c, const Win& w, const std::string& why) {
            const int n = ++g_nativeNoClaim[c.id];
            if (n >= kT.nativeNoClaimMax)
                return Done(c, "carrier.native_first",
                            Step::Info(std::format("MFO's own row never filed a claim in {} windows (engine cast seen: {}): {}{}", n, w.srcCasts > 0 ? "yes" : "no", why, c.s->note)));
            return Step::Retry(why + c.s->note);
        }
        Step NativeStep(Ctx& c) {
            constexpr const char* kId = "carrier.native_first";
            auto& s = *c.s;
            auto& run = R(c);
            if (!s.b[0]) {
                s.b[0] = true;
                run    = Run{};
                run.w  = { Win{ s.set[0][0], false } };
                Open(c, run.w[0], true);
            }
            auto&      w = run.w[0];
            const auto v = Judge(c, w);
            s.note       = Facts(c, w);
            constexpr const char* kLook = "Armor 0x0F YES/NO numbers: not available to MFO (Harbinger keeps them, no API reads them), see APMF.log '[t2a row verdict]' (cumulative YES / NO) and '[t2a row equip]' for Oakflesh (11-30c: NO in 3 of 4 windows), '[ctcensus]'";
            if (v == WV::Ok) {
                // plan 11.2: "no flag on the claim, the Armor seat answers as today" needs MFO's OWN native claim (plain > 0). An engine-only cast with
                // no claim filed (the 12-07 reversed-row shape: Oakflesh cast by the engine AI alone) never exercised the road: RETRY, not PASS and
                // not FAIL (nothing is wrong with the road; the subject was never run). The runner re-runs it after its backoff.
                if (RunDelta(c, w).plain <= 0) return NoClaim(c, w, "the engine cast it with NO claim filed by MFO (claims WITHOUT the bit: 0), so the claim road was not exercised: ");
                return Done(c, kId, Step::Pass(std::format("no bit on the claim, the Armor road fired as today: {}. APMF.log: {}", s.note, kLook)));
            }
            if (v == WV::WrongRoad) return Done(c, kId, Step::Fail("the native claim carried the bit (the dev wish leaked): " + s.note));
            // no claim and no cast: MFO's own row never filed, which is what this test must prove it does (review F1): not the Oakflesh INFO
            if (v == WV::NoFire && RunDelta(c, w).plain <= 0) return NoClaim(c, w, "no claim filed by MFO's own row in the window: ");
            if (v == WV::NoFire)
                return Done(c, kId, Step::Info(std::format("NOT FIRED natively in {} attempt(s) (the 11-30c Oakflesh NO shape, not the carrier's: no bit was set): {}. "
                                                           "APMF.log: {}", w.attempts, s.note, kLook)));
            if (v == WV::NeverUp) return Done(c, kId, NeverUpStep(w, s.note + ". APMF.log: " + kLook));
            if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
            return Step::Continue();
        }

        // ── carrier.pairs: one native-row self buff, cast natively, then carried ─────────────────────
        // The pairs pick, in preference order, ONE table (12-07: Invisibility won the shortest-duration pick and the engine was never seen to build
        // an Invisibility caster; Armor / Light are the rows it is observed to build). A row not listed is never picked. To add or reorder: edit this.
        constexpr Actuation::EngineRow kPairsRowPreference[] = { Actuation::EngineRow::Armor, Actuation::EngineRow::Light, Actuation::EngineRow::Cloak };
        const char* PairsPre(Ctx& c) {
            ScanPools();
            const char* none = "no Armor / Light / Cloak native-row self buff of 5 to 60 s (Invisibility is excluded: the engine was never seen to build its caster)";
            for (const auto row : kPairsRowPreference) {
                std::vector<RE::FormID> pool;
                for (const auto id : g_pools.native) if (auto* sp = Sp(id); sp && Actuation::ClassifyArchetype(sp).row == row) pool.push_back(id);
                if (pool.empty()) continue;
                if (const char* why = PickPre(c, pool, true, kT.maxDuration, none)) return why;   // waiting on the cost read
                if (!c.s->set[0].empty()) return nullptr;                                           // picked in this row
            }
            c.s->set[0].clear();
            c.s->note = none;
            return nullptr;
        }
        void PairsFix(Ctx& c, FixtureRequest& r) { if (!c.s->set[0].empty()) SpellFix(c, r, false, false); }   // the native half first
        Step PairsStep(Ctx& c) {
            constexpr const char* kId = "carrier.pairs";
            auto& s = *c.s;
            if (s.set[0].empty()) return Skip(c, kId, s.note);
            if (auto ns = NotServed(c, kId)) return *ns;
            auto& run = R(c);
            if (!s.b[0]) {
                s.b[0] = true;
                run    = Run{};
                run.w  = { Win{ s.set[0][0], false }, Win{ s.set[0][0], true } };
                Open(c, run.w[0], true);
            }
            auto& a = run.w[0];
            auto& b = run.w[1];
            constexpr const char* kLook = "the two '[carrier P2] start' lines (native caster type vs Script; same start and fire tags = parent plan 2.3), "
                                          "'[ch.8b seat 0] ... carrier', '[ctcensus] FIRED via Script'";
            if (run.phase == 0) {
                const auto v = Judge(c, a);
                s.note       = "native: " + Facts(c, a);
                if (v == WV::WrongRoad) return Done(c, kId, Step::Fail("the native half carried the bit (the dev wish leaked): " + s.note));
                if (v == WV::Ok || v == WV::NoFire || v == WV::NeverUp) {
                    run.phase   = 1;
                    run.phaseMs = NowMs();
                    run.note    = s.note + (v == WV::NoFire ? " (NOT FIRED natively)" : v == WV::NeverUp ? " (fired natively, effect never seen up)" : "");
                }
                if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
                return Step::Continue();
            }
            if (run.phase == 1) {   // the native buff must expire: an up buff is transparent and nothing would be claimed
                Observe(c, a);
                if (a.up) { s.note = run.note + "; waiting for the native buff to expire"; return Step::Continue(); }
                run.phase = 2;
                Open(c, b, false);
            }
            const auto v = Judge(c, b);
            s.note       = run.note + " | carried: " + Facts(c, b);
            const bool nativeFired = a.srcCasts > 0;
            switch (v) {
            case WV::Ok:
                return Done(c, kId, nativeFired ? Step::Pass("both casts of the one spell ran: " + s.note + ". APMF.log: " + kLook)
                                                : Step::Info("the CARRIED cast ran but the native one never fired, so there is no pair to compare: " + s.note +
                                                             ". APMF.log: " + kLook));
            case WV::Refused: return Done(c, kId, Step::Fail("Harbinger REFUSED the carrier claim: " + s.note));
            case WV::WrongRoad: return Done(c, kId, Step::Fail("the SOURCE was cast while the carrier claim stood: " + s.note));
            case WV::NoFire: return Done(c, kId, Step::Fail("the CARRIED cast NEVER FIRED: " + s.note + ". APMF.log: " + kLook));
            case WV::NeverUp: return Done(c, kId, NeverUpStep(b, s.note + ". APMF.log: " + kLook));
            default: break;
            }
            if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
            return Step::Continue();
        }

        // ── carrier.mixed_buff: Lesser Ward carried + a mixed Armor / Script buff carried ───────────
        const char* MixedPre(Ctx& c) {
            if (c.inCombat) return "out of combat (the runner starts its own fight)";
            ScanPools();
            const auto ward = VanillaForm(kWardLesser);
            if (!ward) return "the Skyrim.esm Lesser Ward resolvable";
            std::vector<RE::FormID> ask = g_pools.mixed;
            ask.push_back(ward);
            MainRead r;
            if (const char* why = NeedRead(c, ask, r)) return why;
            // a mixed buff under 30 s first (it lands in the offensive list, plan T10), else any
            RE::FormID mixed = Pick(g_pools.mixed, r, true, 30.0f);
            if (!mixed) mixed = Pick(g_pools.mixed, r, false);
            c.s->set[0] = mixed ? std::vector<RE::FormID>{ mixed, ward } : std::vector<RE::FormID>{ ward };   // the F&F row first: a ward is never "up"
            c.s->n[2]   = std::max(r.price[ward], mixed ? r.price[mixed] : 0.0f);
            c.s->note   = mixed ? std::string{} : std::format("no mixed Armor / Script self buff in this load order ({} scanned): the ward half only",
                                                              g_pools.native.size() + g_pools.mixed.size());
            return nullptr;
        }
        void MixedFix(Ctx& c, FixtureRequest& r) { SpellFix(c, r, true, true); }
        Step MixedStep(Ctx& c) {
            constexpr const char* kId = "carrier.mixed_buff";
            auto& s = *c.s;
            if (auto ns = NotServed(c, kId)) return *ns;
            auto& run = R(c);
            if (!s.b[0]) {
                s.b[0]  = true;
                run     = Run{};
                run.note = s.note;
                for (const auto id : s.set[0]) run.w.push_back(Win{ id, true });
                for (auto& w : run.w) Open(c, w, true);
            }
            std::string facts;
            int ok = 0, bad = 0, info = 0;
            std::string badWhy, infoWhy;
            for (auto& w : run.w) {
                const auto v = Judge(c, w);
                facts += (facts.empty() ? "" : " | ") + Facts(c, w);
                if (v == WV::Ok) ++ok;
                else if (v == WV::NeverUp && IsWard(w.spell)) {
                    ++info;
                    infoWhy += std::format("{} fired {} time(s) through the copy {}, its effect was never observed up (a ward never is; the cast is the proof); ", Name(w.spell),
                                           w.copyCasts, Hex(w.copySeen));
                } else if (v != WV::Running) {
                    ++bad;
                    badWhy += std::format("{} {}; ", Name(w.spell), v == WV::NoFire ? "NEVER FIRED" : v == WV::Refused ? "REFUSED" : v == WV::NeverUp ? "fired but its effect was NEVER seen up" : "cast the SOURCE");
                }
            }
            s.note = facts + (run.note.empty() ? "" : " | " + run.note);
            constexpr const char* kLook = "'[ch.8b seat 0] ... carrier' per copy, '[t2a carrier equip]' Script 0x06 YES, a SpellFire tag; the ward: the Ward item's NO "
                                          "(753 of 753 on 11-30c) must not matter for the carried copy";
            if (ok + bad + info == static_cast<int>(run.w.size())) {
                if (bad) return Done(c, kId, Step::Fail(badWhy + s.note + ". APMF.log: " + kLook));
                if (info) return Done(c, kId, Step::Info(infoWhy + std::format("{} other window(s) fired and landed: ", ok) + s.note + ". APMF.log: " + kLook));
                return Done(c, kId, Step::Pass("every carried buff fired through its copy and landed: " + s.note + ". APMF.log: " + kLook));
            }
            if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
            return Step::Continue();
        }

        // ── carrier.conc_rowless (Detect Life, NO bit: ServeRowless) and carrier.conc_self (S5, carried) ─
        const char* RowlessPre(Ctx& c) {
            if (c.inCombat) return "out of combat (the runner starts its own fight)";
            const auto d = VanillaForm(kDetectLife);
            if (!d) return "the Skyrim.esm Detect Life resolvable";
            MainRead r;
            if (const char* why = NeedRead(c, { d }, r)) return why;
            c.s->set[0] = { d };
            c.s->n[2]   = r.price[d] * 10.0f;   // a concentration cost is per second: a 10 s hold
            return nullptr;
        }
        void RowlessFix(Ctx& c, FixtureRequest& r) { SpellFix(c, r, false, false); }
        Step RowlessStep(Ctx& c) {
            // Field 1222b: the engine's Script caster refuses the item at its "applies to target" check. Harbinger admits a CARRIED copy past
            // that check, not a rowless claim's own spell (APMF_API.h, ABI v50), and nothing on MFO's side can.
            return OneWindow(c, "carrier.conc_rowless", false,
                             "'[ch.8b seat 0] ... rowless ... Script' (ServeRowless, unchanged), the Script item line, '[carrier P1] Script timer' (0.00 s so far)",
                             "the engine refuses the rowless Script item (seat 0x0F NO, applies-to-target 0x81E290: a Harbinger limit)");
        }
        const char* ConcPre(Ctx& c) {
            const char* why = PickPre(c, (ScanPools(), g_pools.conc), false, 1e9f, "no self concentration buff with a native row");
            if (!why && !c.s->set[0].empty()) c.s->n[2] *= 10.0f;   // per second: a 10 s hold
            return why;
        }
        void ConcFix(Ctx& c, FixtureRequest& r) {
            if (c.s->set[0].empty()) return;
            auto* sp = Sp(c.s->set[0][0]);
            SpellFix(c, r, sp && Actuation::ClassifyArchetype(sp).row == Actuation::EngineRow::Ward, true);
        }
        Step ConcStep(Ctx& c) {
            constexpr const char* kId = "carrier.conc_self";
            auto st = OneWindow(c, kId, true, "the Script item line, held then stopped by the claim, '[carrier P1] Script timer', the capacity line "
                                              "(concentration: 'not judged' or a decoded verdict)");
            // The hold is reported, never judged here: MFO's own concentration stream cap (cast/BuffRoad.cpp, 8-15 s) ends a stream.
            if (st.v == Verdict::Pass && !g_runs[c.id].w.empty()) {
                const double held = g_runs[c.id].w[0].longestUpMs / 1000.0;
                spdlog::info("[carrier] {} {:08X}: longest continuous hold {:.1f} s ({} the plan's {:.0f} s)", kId, c.id, held,
                             held >= kT.holdWanted ? "meets" : "SHORT of", kT.holdWanted);
            }
            return st;
        }

        // ── carrier.zero_lift (review F1 of 6433cd5) ─────────────────────────────────────────────────
        const char* ZeroPre(Ctx& c) {
            return PickPre(c, (ScanPools(), g_pools.zero), false, 1e9f,
                           "no native-row self buff with magnitude whose keyed effect's MGEF aiScore is 0 in this load order");
        }
        void ZeroFix(Ctx& c, FixtureRequest& r) { if (!c.s->set[0].empty()) SpellFix(c, r, false, true); }
        Step ZeroStep(Ctx& c) {
            return OneWindow(c, "carrier.zero_lift", true,
                             "'[ch.8b zero] ... EXPLAINED ... row 22 term aiScore ... LIFTED' for the copy, never kEquipPrefState_ZeroScore");
        }

        // ── carrier.capacity_neg: below PERMANENT capacity (temporary lend only) -> no item; then a permanent lend -> fired ──
        const char* CapPre(Ctx& c) {
            if (c.inCombat) return "out of combat (the runner starts its own fight)";
            ScanPools();
            if (g_pools.native.empty()) { c.s->set[0].clear(); c.s->note = "no native-row self buff in this load order"; return nullptr; }
            MainRead r;
            if (const char* why = NeedRead(c, g_pools.native, r)) return why;
            const float perm = Perm(c.follower);
            RE::FormID  best = 0;
            float       bc   = 0.0f;
            float       dearest = 0.0f;
            for (const auto id : g_pools.native) {   // the cheapest spell that is still well above his permanent magicka
                const auto it = r.cost.find(id);
                if (it == r.cost.end()) continue;
                dearest = std::max(dearest, it->second);
                if (it->second < perm + kT.capMarginMin || it->second > kT.capCostMax) continue;
                if (!best || it->second < bc) { best = id; bc = it->second; }
            }
            if (!best) {
                c.s->set[0].clear();
                c.s->note = std::format("no native-row self buff costs between his permanent magicka {:.0f} + {:.0f} and {:.0f} (the dearest costs him {:.0f})", perm,
                                        kT.capMarginMin, kT.capCostMax, dearest);
                return nullptr;
            }
            c.s->set[0] = { best };
            c.s->n[2]   = bc;
            c.s->n[3]   = perm;
            c.s->n[4]   = r.price[best];   // the pool half 1 lends for is the gate's (charged) cost
            return nullptr;
        }
        void CapFix(Ctx& c, FixtureRequest& r) {
            if (c.s->set[0].empty()) return;
            const RE::FormID id   = c.s->set[0][0];
            const float      cost = static_cast<float>(c.s->n[2]);
            r.spells.push_back(id);
            r.rows.push_back(Row(Vocab::kCondAlways, Vocab::kActCastSelf, id));
            r.rows.push_back(Row(Vocab::kCondFoeAny, Vocab::kActAttack));
            APMFBridge::DevSetCarrier(c.id, id, true);
            r.spawn.on       = true;
            r.spawn.respawns = 6;
            const float maxPool = Perm(c.follower) + c.follower->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagicka);
            // TEMPORARY only: his pool affords the cast, his permanent magicka (what the engine's item admission reads) stays below it
            r.magickaLendTemp = std::clamp(std::ceil(static_cast<float>(c.s->n[4]) * 2.0f - maxPool), 0.0f, kT.lendMax);
            r.fillMagicka     = true;
        }
        Step CapStep(Ctx& c) {
            constexpr const char* kId = "carrier.capacity_neg";
            auto& s = *c.s;
            if (s.set[0].empty()) return Skip(c, kId, s.note);
            if (auto ns = NotServed(c, kId)) return *ns;
            auto&       run  = R(c);
            const float cost = static_cast<float>(s.n[2]);
            if (!s.b[0]) {
                s.b[0]          = true;
                run             = Run{};
                run.cost        = cost;
                run.permAtStart = Perm(c.follower);
                run.w           = { Win{ s.set[0][0], true } };
                if (run.permAtStart >= cost)
                    return Done(c, kId, Step::Fail(std::format("setup: his permanent magicka {:.0f} is not below the cost {:.0f} at the start (something raised it)",
                                                               run.permAtStart, cost)));
                Open(c, run.w[0], true);
            }
            auto& w = run.w[0];
            constexpr const char* kLook1 = "Harbinger's carrier line is the WARN 'NO ITEM WILL BE BUILT (magicka capacity: permanent P < real cost C)', "
                                           "'[ctcensus] ... NOT BUILT', zero '[carrier P1] item' lines for the copy";
            if (run.phase == 0) {   // half 1: filed with the bit, no cast for capWatch seconds of combat
                Observe(c, w);
                const auto d = Delta(c, w);
                s.note = std::format("half 1 (permanent {:.0f} < cost {:.0f}, temporary lend only, pool {:.0f}): {}", Perm(c.follower), cost, Pool(c.follower),
                                     Facts(c, w));
                if (d.refused > 0 && d.filed == 0) return Done(c, kId, Step::Fail("Harbinger REFUSED the carrier claim at the call: " + s.note));
                if (w.srcCasts + w.copyCasts > 0 || w.upEver)
                    return Done(c, kId, Step::Fail("half 1 CAST below his permanent capacity (the engine built an item the disassembly says it refuses): " + s.note +
                                                   ". APMF.log: " + kLook1));
                if (w.filedMs == 0) {
                    if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended before the carrier claim was filed; " + s.note);
                    return Step::Continue();
                }
                if (NowMs() - w.filedMs < kT.capWatch * 1000.0) return Step::Continue();
                run.note  = s.note;
                run.phase = 1;
                const float lend = std::clamp(std::ceil(cost + std::max(kT.lendMarginMin, cost * kT.lendMarginPct) - Perm(c.follower)), 0.0f, kT.lendMax);
                PostMagickaLend(c.token, kId, c.id, lend, /*permanent=*/true);
                return Step::Continue();
            }
            if (run.phase == 1) {   // the permanent lend lands
                LendAck ack;
                {
                    std::lock_guard lk(g_mx);
                    if (auto it = g_lendAcks.find(c.token); it != g_lendAcks.end()) ack = it->second;
                }
                if (!ack.done) return Step::Continue();
                if (!ack.ok) return Done(c, kId, Step::Fail("half 1 held (no item, no cast) but the permanent lend for half 2 did not land: " + ack.note + " | " + run.note));
                // a fresh window: MFO's never-fired hold-off of half 1 is cleared so the rule files again (said here, never silent)
                Actuation::EndFightBuffBounds(c.id);
                w      = Win{ s.set[0][0], true };
                Open(c, w, false);
                run.phase = 2;
                run.note += " | half 2: " + ack.note + "; MFO's never-fired hold-off cleared";
            }
            const auto v = Judge(c, w);
            s.note       = run.note + " | half 2 (permanent " + std::format("{:.0f}", Perm(c.follower)) + "): " + Facts(c, w);
            switch (v) {
            case WV::NeverUp:   // the half-2 question is that the copy fired once the capacity cleared the cost; the effect is not what it asks (the facts say "never up")
            case WV::Ok:
                return Done(c, kId, Step::Pass("half 1: filed, no item, no cast below permanent capacity; half 2: the same spell, permanent lend, the copy fired: " +
                                               s.note + ". APMF.log half 1: " + kLook1 + "; half 2: the carrier line without the WARN, '[ctcensus] FIRED via Script'"));
            case WV::Refused: return Done(c, kId, Step::Fail("half 2: Harbinger REFUSED the carrier claim: " + s.note));
            case WV::WrongRoad: return Done(c, kId, Step::Fail("half 2: the SOURCE was cast while the carrier claim stood: " + s.note));
            case WV::NoFire: return Done(c, kId, Step::Fail("half 2 NEVER FIRED with permanent magicka above the cost: " + s.note));
            default: break;
            }
            if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
            return Step::Continue();
        }

        // ── carrier.deny_leftover: the carrier claim ends; the copy must leave him and never be cast after ──
        const char* DenyPre(Ctx& c) {
            return PickPre(c, (ScanPools(), g_pools.native), true, kT.maxDuration, "no native-row self buff of 5 to 60 s");
        }
        void DenyFix(Ctx& c, FixtureRequest& r) { if (!c.s->set[0].empty()) SpellFix(c, r, false, true); }
        Step DenyStep(Ctx& c) {
            constexpr const char* kId = "carrier.deny_leftover";
            auto& s = *c.s;
            if (s.set[0].empty()) return Skip(c, kId, s.note);
            if (auto ns = NotServed(c, kId)) return *ns;
            auto& run = R(c);
            if (!s.b[0]) {
                s.b[0] = true;
                run    = Run{};
                run.w  = { Win{ s.set[0][0], true } };
                Open(c, run.w[0], true);
            }
            auto& w = run.w[0];
            constexpr const char* kLook = "'[castproxy]' unref line for the copy, any '[t2a carrier]' 0x0F on the copy answers NO";
            if (run.phase == 0) {   // the carried cast fires and lands: the buff road then releases the claim (the cast landed)
                // the release time is stamped at the release itself, the first step after the copy's first cast that finds the claim gone
                // (review F4 of 1c254fcc: stamping after the 2 s settle made the after-release cast count start late)
                Observe(c, w);
                if (run.releaseMs == 0 && w.firstCopyMs > 0 &&
                    !(APMFBridge::IsOwnedCastActiveOnHand(c.id, APMFBridge::kApmfHandLeft) &&
                      APMFBridge::GetOffenseCastProxy(c.id, APMFBridge::kApmfHandLeft) != 0))
                    run.releaseMs = NowMs();
                const auto v = Judge(c, w);
                s.note       = Facts(c, w);
                if (v == WV::Refused) return Done(c, kId, Step::Fail("Harbinger REFUSED the carrier claim: " + s.note));
                if (v == WV::WrongRoad) return Done(c, kId, Step::Fail("the SOURCE was cast while the carrier claim stood: " + s.note));
                if (v == WV::NoFire) return Done(c, kId, Step::Fail("the carried cast NEVER FIRED, so no claim end to watch: " + s.note));
                if (v != WV::Ok && v != WV::NeverUp) {   // the question is the copy's life after the claim, not the effect (the facts say "never up")
                    if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
                    return Step::Continue();
                }
                run.phase = 1;
            }
            if (run.phase == 1) {   // the claim ends
                if (APMFBridge::IsOwnedCastActiveOnHand(c.id, APMFBridge::kApmfHandLeft) &&
                    APMFBridge::GetOffenseCastProxy(c.id, APMFBridge::kApmfHandLeft) != 0)
                    return Step::Continue();
                if (run.releaseMs == 0) run.releaseMs = NowMs();   // normally stamped at the release itself (phase 0 below), this is the fallback
                run.phase     = 2;
                // the wish goes too, so a later re-claim (the buff expired) would be native: a copy cast after this is a leftover
                APMFBridge::DevSetCarrier(c.id, w.spell, false);
            }
            const RE::FormID copy = w.copySeen ? w.copySeen : w.proxy;
            run.castsAfter = 0;
            for (const auto& f : FiresSince(c.id, run.releaseMs)) if (f.spell == copy) ++run.castsAfter;
            const double since = (NowMs() - run.releaseMs) / 1000.0;
            if (since >= kT.denyRead && !run.readDone) {   // asked every step until an answer that holds the copy arrives (a busy read drops the ask)
                run.readAsked = true;
                MainRead r;
                if (ReadSince(c.id, run.releaseMs + kT.denyRead * 1000.0, r) && r.knows.contains(copy)) {
                    run.readDone       = true;
                    run.copyKnownAfter = r.knows[copy];
                } else RequestRead(c.id, {}, { copy });
            }
            s.note = std::format("{}; claim ended {:.1f} s ago; copy {} {} his spell list {:.0f} s after the end; copy casts after the end {}", Facts(c, w), since,
                                 Hex(copy), run.readDone ? (run.copyKnownAfter ? "STILL IN" : "not in") : "(read pending)", kT.denyRead, run.castsAfter);
            if (run.castsAfter > 0) return Done(c, kId, Step::Fail("the COPY was cast after its claim ended: " + s.note + ". APMF.log: " + kLook));
            if (run.readDone && run.copyKnownAfter) return Done(c, kId, Step::Fail("the copy was still taught 2 s after its claim ended: " + s.note + ". APMF.log: " + kLook));
            if (run.readDone && since >= kT.denyWatch)
                return Done(c, kId, Step::Pass("the claim ended, the copy left his spell list and was never cast again: " + s.note + ". APMF.log: " + kLook));
            return Step::Continue();
        }

        // ── carrier.attribution: one carried cast, the magicka it cost him ──────────────────────────
        const char* AttrPre(Ctx& c) {
            // Only a buff whose effect is not already on him: the cast-on row skips one that reads as up, so nothing would ever be claimed.
            ScanPools();
            std::vector<RE::FormID> pool;
            std::string             up;
            for (const auto id : g_pools.native) {
                const auto n = UpEffectNote(c.follower, Sp(id));
                if (!n) return "a readable list of his active effects";
                if (n->empty()) pool.push_back(id);
                else if (up.empty()) up = *n;
            }
            static std::unordered_map<RE::FormID, std::string> said;   // once per follower and text
            if (!up.empty() && said[c.id] != up) spdlog::info("[selftest] carrier.attribution {:08X}: {}", c.id, said[c.id] = up);
            return PickPre(c, pool, false, 1e9f, "no native-row self buff that is not already up on him");
        }
        void AttrFix(Ctx& c, FixtureRequest& r) { if (!c.s->set[0].empty()) SpellFix(c, r, false, true); }
        Step AttrStep(Ctx& c) {
            constexpr const char* kId = "carrier.attribution";
            auto& s = *c.s;
            if (s.set[0].empty()) return Skip(c, kId, s.note);
            if (auto ns = NotServed(c, kId)) return *ns;
            auto& run = R(c);
            if (!s.b[0]) {
                s.b[0] = true;
                run    = Run{};
                run.w  = { Win{ s.set[0][0], true } };
                Open(c, run.w[0], true);
            }
            auto& w = run.w[0];
            const double now = NowMs();
            run.pool.emplace_back(now, Pool(c.follower));
            while (run.pool.size() > 64) run.pool.pop_front();
            if (run.phase == 0) {
                const auto v = Judge(c, w);
                s.note       = Facts(c, w);
                if (v == WV::Refused) return Done(c, kId, Step::Fail("Harbinger REFUSED the carrier claim: " + s.note));
                if (v == WV::WrongRoad) return Done(c, kId, Step::Fail("the SOURCE was cast while the carrier claim stood: " + s.note));
                if (v == WV::NoFire) return Done(c, kId, Step::Fail("the carried cast NEVER FIRED, nothing to bill: " + s.note));
                if (!w.firstCopyMs || now - w.firstCopyMs < 2000.0) {
                    if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended first; " + s.note);
                    return Step::Continue();
                }
                run.phase = 1;
            }
            MainRead r;
            if (!ReadSince(c.id, w.firstCopyMs, r) || !r.cost.contains(w.spell) || !r.cost.contains(w.copySeen)) {
                RequestRead(c.id, { w.spell, w.copySeen }, {});   // asked every step until an answer that holds both (a busy read drops the ask)
                return Step::Continue();
            }
            // the drop: the last sample before the copy's cast event to the lowest within 2 s after it
            float pre = -1.0f, post = 1e30f;
            for (const auto& [ms, v] : run.pool) {
                if (ms <= w.firstCopyMs) pre = v;
                else if (ms <= w.firstCopyMs + 2000.0) post = std::min(post, v);
            }
            const float E  = r.cost[w.spell], Ec = r.cost[w.copySeen];
            std::string bills;
            float       parityP = -1.0f;
            for (const auto& e : CostParity::DevEvents()) {
                if (e.caster != c.id || e.atMs < w.firstCopyMs - 500.0 || e.atMs > w.firstCopyMs + 3000.0) continue;
                bills += std::format("{} bill spell {} applies {} P {:.1f} E {:.1f} spent {:.1f}; ", e.road == CostParity::DevRoad::Direct ? "direct" : "animated",
                                     e.spell == w.spell ? "SOURCE" : e.spell == w.copySeen ? "COPY" : Hex(e.spell), e.applies ? "yes" : "no", e.parity, e.engine, e.spent);
                if (e.applies && (e.spell == w.spell || e.spell == w.copySeen)) parityP = e.parity;
            }
            if (pre < 0.0f || post > 1e29f) return Done(c, kId, Step::Retry("no pool sample around the cast; " + Facts(c, w)));
            const float drop     = pre - post;
            const float expected = parityP > 0.0f ? parityP : E;
            const float tol      = kT.parityTolMin + 0.1f * expected;
            s.note = std::format("{}; magicka drop {:.1f} (pool {:.1f} -> {:.1f}); source cost for him E {:.1f}, copy cost Ec {:.1f}{}; expected {:.1f} +/- {:.1f}; "
                                 "parity bills: {}", Facts(c, w), drop, pre, post, E, Ec, parityP > 0.0f ? std::format(", parity P {:.1f}", parityP) : std::string{},
                                 expected, tol, bills.empty() ? "none (parity off for this cast, or not billed)" : bills);
            if (bills.find("COPY") != std::string::npos)
                return Done(c, kId, Step::Fail("the cast was billed under the COPY's id, not the source's (no GetCastProxy mapping on the parity road): " + s.note));
            if (std::abs(drop - expected) <= tol)
                return Done(c, kId, Step::Pass("the carried cast cost him the source's cost: " + s.note + ". APMF.log: the cast logged under the SOURCE's name"));
            if (std::abs(drop - Ec) <= tol && std::abs(Ec - E) > 2.0f * tol)
                return Done(c, kId, Step::Fail("the carried cast cost the COPY's cost, not the source's (APMF-B206: keywords not copied?): " + s.note));
            return Done(c, kId, Step::Info("the drop matched neither cost within the tolerance (regen, a second cast, or a fortify moved the pool): " + s.note));
        }

        // ── carrier.save: a human step ──────────────────────────────────────────────────────────────
        const std::vector<ManualItem> kManual = {
            { "carrier.save", "hc1-plan 11.2 (M-C0)", "a save and a reload cannot be driven from the DLL, and tools/esscheck.py runs on the .ess",
              "save while a carrier claim is live (during carrier.pairs' carried half), reload: APMF.log 'PreSaveSweep' CLEAN, tools/esscheck.py finds no pool "
              "form in the .ess, after the load the claim is gone and nothing is taught (no '[castproxy]' teach line before a new claim)" },
        };
    }

    std::optional<std::string> UpEffectNote(RE::Actor* a_actor, RE::SpellItem* a_spell) {
        auto* ei   = a_spell ? a_spell->GetCostliestEffectItem() : nullptr;
        auto* mgef = ei ? ei->baseEffect : nullptr;
        if (!mgef) return std::string{};
        const auto fx = EffectMirror::Get(a_actor);
        if (!fx) return std::nullopt;
        for (const auto& f : fx->fx)
            if (f.base == mgef) {
                const char* name = f.spell ? f.spell->GetName() : nullptr;
                return std::format("'{}' reads as up on him from source {:08X} '{}', duration {:.1f}s, elapsed {:.1f}s{}", a_spell->GetName(),
                                   f.spell ? f.spell->GetFormID() : 0u, name && *name ? name : "?", f.duration, f.elapsed, f.Live() ? "" : " (inactive)");
            }
        return std::string{};
    }

    std::uint32_t CastsSince(RE::FormID a_caster, RE::FormID a_spell, double a_sinceMs) {
        std::uint32_t   n = 0;
        std::lock_guard lk(g_fireMx);
        for (const auto& f : g_fires) if (f.caster == a_caster && f.spell == a_spell && f.ms >= a_sinceMs) ++n;
        return n;
    }

    // The carrier reader (CopyOf above) exported: a_id is a COPY of a_src (Harbinger's pool copy, FF000Axx: same base effects in order).
    bool IsCopyOfSpell(RE::FormID a_id, RE::FormID a_src) {
        return CopyOf(a_id, a_src ? RE::TESForm::LookupByID<RE::SpellItem>(a_src) : nullptr);
    }
    // CastsSince for the base form OR any carrier copy of it (a carrier-row claim has the engine fire the COPY, 12-07d).
    std::uint32_t CastsSinceOrCopy(RE::FormID a_caster, RE::FormID a_spell, double a_sinceMs) {
        auto* src = a_spell ? RE::TESForm::LookupByID<RE::SpellItem>(a_spell) : nullptr;
        std::uint32_t   n = 0;
        std::lock_guard lk(g_fireMx);
        for (const auto& f : g_fires)
            if (f.caster == a_caster && f.ms >= a_sinceMs && (f.spell == a_spell || CopyOf(f.spell, src))) ++n;
        return n;
    }

    void RegisterCarrierSinks() {
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESSpellCastEvent>(CastSink::GetSingleton());
            spdlog::info("[selftest] passive spell-cast sink registered (the carrier tests' engine cast signal)");
        }
    }

    void ClearCarrierState() {
        {
            std::lock_guard lk(g_fireMx);
            g_fires.clear();
        }
        {
            std::lock_guard lk(g_readMx);
            g_reads.clear();
            g_readBusy.clear();
        }
        {
            std::lock_guard lk(g_mx);
            g_lendAcks.clear();
        }
        g_runs.clear();
        g_nativeNoClaim.clear();
        APMFBridge::DevClearCarriers(0);
    }

    const std::vector<ManualItem>& CarrierManualItems() { return kManual; }

    void RegisterCarrier() {
        const char* ref = "M-C0 hc1-plan 11.2";
        Register({ "carrier.served", ref, "any follower: reads Harbinger's carrier capability (ABI >= 50, castSeats bit 19)", 20.0f, ServedPre, nullptr, ServedStep, nullptr });
        Register({ "carrier.native_first", ref, "(any follower) Oakflesh lent, NO carrier bit: the Armor road answers as today (a spawned fight)", 120.0f, NativePre,
                   NativeFix, NativeStep, AnyTimeout });
        Register({ "carrier.pairs", ref, "(any follower) one native-row self buff found at runtime, cast natively, then carried (a spawned fight)", 240.0f, PairsPre,
                   PairsFix, PairsStep, AnyTimeout });
        Register({ "carrier.mixed_buff", ref, "(any follower) Lesser Ward carried + a mixed Armor / Script self buff found at runtime carried, a spell-casting foe",
                   150.0f, MixedPre, MixedFix, MixedStep, AnyTimeout });
        Register({ "carrier.conc_rowless", ref, "(any follower) Detect Life lent, NO bit (rowless, served Script), its own window", 120.0f, RowlessPre, RowlessFix,
                   RowlessStep, AnyTimeout });
        Register({ "carrier.conc_self", ref, "(any follower) a self concentration non-heal buff with a native row found at runtime, carried, its own window",
                   120.0f, ConcPre, ConcFix, ConcStep, AnyTimeout });
        Register({ "carrier.zero_lift", ref, "(any follower) a native-row self buff with magnitude whose MGEF aiScore is 0, carried (SKIP when the list has none)",
                   120.0f, ZeroPre, ZeroFix, ZeroStep, AnyTimeout });
        Register({ "carrier.capacity_neg", ref, "(any follower) a native-row self buff costing more than his PERMANENT magicka: temporary lend -> no item; "
                                               "then a permanent lend -> fired", 180.0f, CapPre, CapFix, CapStep, AnyTimeout });
        Register({ "carrier.deny_leftover", ref, "(any follower) a carried self buff fires and its claim ends: the copy leaves his spell list, never cast again",
                   150.0f, DenyPre, DenyFix, DenyStep, AnyTimeout });
        Register({ "carrier.attribution", ref, "(any follower) one carried cast: his magicka drop equals the SOURCE's cost for him", 150.0f, AttrPre, AttrFix,
                   AttrStep, AnyTimeout });
    }

}
