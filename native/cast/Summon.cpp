// cast/Summon.cpp -- SUMMONS: liveness (CasterHasLiveSummon) and the one-shot
// conjure (CastSummonOnce + its main-thread SummonOnMain).
// Split out of the old native/Actuation*.cpp by the wave-1 subsystem-folder split
// (2026-09-24): a pure move, proven function by function with tools/splitcheck.
#include "Actuation_internal.h"
#include "MainThread.h"   // NoteLiveRead (INVARIANTS #84)
#include "CostParity.h"   // ClickUp 1dfcuabcr0c: the direct deduct charges the player-curve cost
#include "ComposedCast.h"   // the Composed Forced Cast executor -- replaces the deleted
                            // HealAnimFill package route at the two cast plug-ins below
#include "CastBounds.h"     // Reset the MFO-executed-cast bound beside ConcProxy::Reset()
#include "Runtime.h"        // CastPathsVerified(): the ONE exact-version gate the cast paths share
#include "apmf/APMFBridge.h"     // feat/cast-gambit-concentration (Task 1): ClaimOffenseCast for a
                            // non-heal (Offense/Buff) CONCENTRATION stream -- ComposedCast::Try
                            // above is HEAL-ONLY by design, so offense/buff concentration needs
                            // its OWN direct claim call here rather than a widened Try() gate.

namespace MFO::Actuation {

    // ── SUMMON LIVENESS (v1.1.1) ────────────────────────────────────────────
    // A conjured familiar/atronach (SummonCreatureEffect) or a reanimated corpse
    // (ReanimateEffect) is a COMMANDED ACTOR, not a lingering caster-side magic
    // effect. The OOC cast routes' already-active guards read a magic effect on
    // the cast TARGET (HasMagicEffect / effect-duration scan on `tgt`), which for a
    // self-delivered summon is never the caster and never carries the summon
    // effect -- so the guard misses it entirely and a "cast [summon]" gambit re-
    // summons every cadence (marth, field-confirmed). The authoritative signal is
    // the COMMANDED ACTOR: scan the caster's own active effects for a summon/
    // reanimate effect THIS spell created and check its commandedActor still
    // resolves to a live actor. PER-SPELL (ae->spell == a_spell) so distinct
    // conjures track independently (a Twin Souls pair of different summons is
    // naturally allowed); keyed on the LIVE actor so a killed/expired/despawned
    // summon (handle gone or dead) frees an immediate recast. A non-summon spell
    // (candlelight/flesh/heal) carries no such archetype -> always false, so those
    // paths stay byte-identical. Reads the active-effect list only (no mutation).
    bool CasterHasLiveSummon(RE::Actor* a_caster, RE::SpellItem* a_spell) {
        if (!a_caster || !a_spell) return false;
        // INVARIANTS #84: the main-built effect mirror on the worker (iaus/EffectMirror.h), the live list read in place on the main
        // thread. The same test per effect: this spell's summon / reanimate effect whose commanded actor resolves, alive, not deleted.
        const auto fx = EffectMirror::Get(a_caster);
        // Not yet (never for a party member inside a tick: the tick gate): answer "a live summon is up", the answer that casts
        // NOTHING. Every caller reads true as "do not recast"; false here would let an unread caster stack a second creature.
        if (!fx) return true;
        for (const auto& f : fx->fx) {
            if (f.spell != a_spell) continue;
            if (!f.summon && !f.reanimate) continue;   // this spell's effect here is not a summon/reanimate
            if (f.commandedLive) return true;          // a live commanded summon from this spell is up
        }
        return false;
    }

    // CARD G5 (Actuation.h). MAIN THREAD: the process's commandedActors array and the handles in it.
    std::vector<RE::FormID> LiveCommandedActors(RE::Actor* a_caster) {
        std::vector<RE::FormID> out;
        auto* proc = a_caster ? a_caster->GetActorRuntimeData().currentProcess : nullptr;
        if (!proc || !proc->middleHigh) return out;
        for (const auto& d : proc->middleHigh->commandedActors) {
            auto cmd = d.commandedActor.get();   // HOLD the NiPointer
            if (cmd && !cmd->IsDead() && !cmd->IsDeleted()) out.push_back(cmd->GetFormID());
        }
        return out;
    }

    namespace {
        // ── THREADING (review of 78f9631) ──────────────────────────────────
        // Every ENGINE read a summon decision needs -- the caster's active-
        // effect list, commanded-actor handles, the process's commandedActors
        // array, the GMSTs and the perk entry point -- runs on the TRUE MAIN
        // thread, inside ONE posted closure that re-checks and then casts or
        // skips. The worker only decides "this rule wants to summon", applies
        // the cheap competence/magicka gates, and reads back the main thread's
        // last verdict (g_summon, leaf mutex) so it does not post every eval.
        //
        // The WORKER RESULT IS ALWAYS a transparent NoOp: the summon holds no
        // hand and no channel, so it must never occupy the tick or wall off
        // the rules below it. Whether it actually cast is the main thread's
        // [summon] line. Nothing double-casts: the main closure itself refuses
        // while the spell is live or LANDING, and a second queued closure sees
        // the first one's lastCast.
    }
        std::mutex                                     g_summonMx;   // leaf: never held across an engine call
        std::unordered_map<std::uint64_t, SummonState> g_summon;     // RecastKey(follower, spell)
    namespace {

        // A main verdict of Live/Landing/Limit is trusted this long before the
        // worker asks again. It bounds how late a killed summon is noticed.
        constexpr float kSummonVerdictFreshSec = 1.0f;
        // Worker-side post throttle (WORKER-SERIAL, #4): at most one queued
        // check per (follower, spell) per this many seconds.
        constexpr float kSummonPostEverySec    = 0.5f;
    }
        std::unordered_map<std::uint64_t, SelfClock::time_point> g_summonPosted;
    namespace {
        // Added to fMagicSummonMaxAppearTime for the fallback floor (before
        // the effect exists on the caster).
        constexpr float kSummonAppearMarginSec = 1.0f;

        float SecSince(SelfClock::time_point a_t, SelfClock::time_point a_now) {
            if (a_t.time_since_epoch().count() == 0) return 1.0e9f;
            return std::chrono::duration<float>(a_now - a_t).count();
        }

        // MAIN THREAD. GMST read by name; the fallback is the engine default.
        float GmstFloat(const char* a_name, float a_default) {
            auto* gsc = RE::GameSettingCollection::GetSingleton();
            auto* s   = gsc ? gsc->GetSetting(a_name) : nullptr;
            return s ? s->GetFloat() : a_default;
        }
        std::int32_t GmstInt(const char* a_name, std::int32_t a_default) {
            auto* gsc = RE::GameSettingCollection::GetSingleton();
            auto* s   = gsc ? gsc->GetSetting(a_name) : nullptr;
            return s ? s->GetSInt() : a_default;
        }

        // MAIN THREAD. The caster's summon limit, computed EXACTLY as the
        // engine's add-commanded-actor function does (1.6.1170 0x717800 id
        // 40056, 1.5.97 0x683D70 id 38993; both disassembled): limit =
        // (float)iMaxSummonedCreatures, then HandleEntryPoint(0x44
        // kModCommandedActorLimit, caster, spell, &limit) (RELOCATION_ID(23073,
        // 23526) -> 1.5.97 0x32ECE0 / 1.6.1170 0x385F30, the call target at
        // 0x683E11 / 0x7178EC), then round half-up (trunc + (frac >= 0.5)).
        int SummonLimit(RE::Actor* a_caster, RE::SpellItem* a_spell) {
            float limit = static_cast<float>(
                static_cast<std::uint32_t>(GmstInt("iMaxSummonedCreatures", 1)));
            RE::BGSEntryPoint::HandleEntryPoint(
                RE::BGSEntryPoint::ENTRY_POINT::kModCommandedActorLimit, a_caster,
                static_cast<RE::MagicItem*>(a_spell), &limit);
            const int t = static_cast<int>(limit);
            return t + ((limit - static_cast<float>(t)) >= 0.5f ? 1 : 0);
        }

        // MAIN THREAD. The engine SKIPS the cap when bit 1 of +0x340 of the
        // object at the global RELOCATION_ID(516851, 403330) is set: the add-
        // commanded-actor fn (RELOCATION_ID(38993, 40056)) does `mov rax,[rip+g];
        // mov ecx,[rax+0x340]; shr ecx,1; test cl,1` (1.5.97 0x683DC1 -> global
        // 0x2F266F8, 1.6.1170 0x7178A1 -> 0x317ABA8). MFO mirrors it. The read is
        // gated on the F1 self-check `ripref` row (Actuation.SummonCap.*: the
        // function holds exactly that instruction + use site at its verified RVA
        // and the RIP target is the library's answer for the global). If the row
        // did not verify, the flag is NOT read and MFO caps (conservative),
        // after one loud [selfcheck] line per seat.
        bool SummonCapSkipped() {
            static const bool verified = [] {
                // No table for this build -> never even resolve the ids (a missing
                // id is FATAL in the fork); cap, loudly, like a failed row.
                if (!Runtime::SelfCheckResult().Covered()) {
                    spdlog::error("[summon] the engine's skip-cap flag is NOT read on this build (no "
                                  "self-check table) -- MFO always applies the summon limit");
                    return false;
                }
                const REL::Relocation<std::uintptr_t> fn{ REL::RelocationID(38993, 40056) };
                const REL::Relocation<std::uintptr_t> gl{ REL::RelocationID(516851, 403330) };
                // A row with a byte check verifies base + rva + bytesOffset: the
                // `mov rax,[rip+g]` itself (+0x51 on 1.5.97, +0xA1 on 1.6.1170, +0xA1
                // on 1.7.104: 0x72A370+0xA1, the same 15 bytes with its own RIP
                // displacement, row kRows_1_7_104 / Docs/VERIFIED-ADDRESSES.md).
                // G1: picked by EXACT build, never the IsAE() bucket. Covered()
                // above already means one of the four; anything else refuses.
                const std::uintptr_t inFn = Runtime::IsVerifiedAE1_6()    ? 0xA1u
                                          : Runtime::IsVerified1_5_97()   ? 0x51u
                                          : Runtime::IsVerified1_7_104()  ? 0xA1u
                                                                          : 0u;
                if (!inFn) {
                    spdlog::error("[summon] the engine's skip-cap flag is NOT read on this build (runtime not "
                                  "supported) -- MFO always applies the summon limit");
                    return false;
                }
                const std::uintptr_t refAt = fn.address() + inFn;
                const bool okFn = Runtime::SeatVerified(refAt, "Actuation.SummonCap.AddCommandedActor");
                const bool okGl = Runtime::SeatVerified(gl.address(), "Actuation.SummonCap.SkipFlagGlobal");
                if (!(okFn && okGl))
                    spdlog::error("[summon] the engine's skip-cap flag is NOT read on this build (self-check row "
                                  "not verified) -- MFO always applies the summon limit");
                return okFn && okGl;
            }();
            if (!verified) return false;
            static const REL::Relocation<std::uintptr_t> gl{ REL::RelocationID(516851, 403330) };
            const auto* obj = *reinterpret_cast<const std::uint8_t* const*>(gl.address());
            if (!obj) return false;
            return ((*reinterpret_cast<const std::uint32_t*>(obj + 0x340) >> 1) & 1u) != 0;
        }

        // MAIN THREAD. Is this ActiveEffect a summon still APPEARING? A live
        // (not inactive/dispelled) SummonCreatureEffect whose commanded handle
        // does not resolve yet, younger than fMagicSummonMaxAppearTime (the
        // engine's own appear window, read in the SummonCreatureEffect update).
        bool SummonAppearing(RE::ActiveEffect* a_ae, float a_appearSec) {
            auto* se = skyrim_cast<RE::SummonCreatureEffect*>(a_ae);
            if (!se) return false;
            if (a_ae->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled))
                return false;
            if (se->commandedActor.get()) return false;   // resolved -> live or dead, not appearing
            return a_ae->elapsedSeconds < a_appearSec;
        }

    }   // namespace (reopened below)

    // MAIN THREAD ONLY. THE FACTS A SUMMON RULE NEEDS BEFORE IT CASTS (86e3e89w7 S1: split out of the old SummonGate, the same
    // engine reads, counted instead of stopping at the first hit). Judged by SummonRule::Judge against the asking row's count.
    // Reads only; the one lock is g_summonMx (leaf), taken to copy our own cast stamps, never across an engine call.
    SummonRule::SummonFacts SummonFactsOf(RE::Actor* f, RE::SpellItem* sp) {
        SummonRule::SummonFacts out;
        if (!f || !sp) return out;   // ownLive -1: Judge answers Live (nothing to cast for)
        const auto  a_id      = f->GetFormID();
        const auto  a_spellID = sp->GetFormID();
        const auto  now       = SelfClock::now();
        const float appear    = GmstFloat("fMagicSummonMaxAppearTime", 4.0f);
        SummonState st{};
        {
            std::lock_guard lk(g_summonMx);
            if (const auto it = g_summon.find(RecastKey(a_id, a_spellID)); it != g_summon.end()) st = it->second;
        }
        // 1. PER SPELL: this spell's live creatures, by the SAME test CasterHasLiveSummon makes (the effect mirror, read live
        //    on the main thread; an unread caster is -1, "cast nothing"), counted.
        if (const auto fx = EffectMirror::Get(f); !fx) {
            out.ownLive = -1;
        } else {
            out.ownLive = 0;
            for (const auto& e : fx->fx)
                if (e.spell == sp && (e.summon || e.reanimate) && e.commandedLive) ++out.ownLive;
        }
        // 2. LANDING: read the engine. This spell's SummonCreatureEffects on the caster (any state), the ones still appearing,
        //    and the other spells' appearing ones; the fallback floor after our own last cast (appear time + margin) is a fact
        //    (castYoung + the own-effect count at that cast), judged in SummonRule::Judge step 4.
        int otherAppearing = 0;
        std::vector<RE::FormID> otherSpellsWithEffect;
        if (auto* mt = f->AsMagicTarget()) {
            MainThread::NoteLiveRead(__FUNCTION__);   // INVARIANTS #84: a live list, main thread only (self-checked)
            if (auto* list = mt->GetActiveEffectList()) {
                for (auto* ae : *list) {
                    if (!ae || !ae->spell) continue;
                    if (!skyrim_cast<RE::SummonCreatureEffect*>(ae)) continue;
                    const bool mine = ae->spell == sp;
                    if (mine) {
                        ++out.ownEffects;
                        out.youngestOwnAgeSec = std::min(out.youngestOwnAgeSec, ae->elapsedSeconds);
                    } else {
                        otherSpellsWithEffect.push_back(ae->spell->GetFormID());
                    }
                    if (SummonAppearing(ae, appear)) {
                        if (mine) ++out.ownAppearing;
                        else      ++otherAppearing;
                    }
                }
            }
        }
        out.castYoung        = SecSince(st.lastCast, now) < appear + kSummonAppearMarginSec;
        out.ownEffectsAtCast = st.ownEffectsAtCast;
        // 3. THE LIST'S SUMMON LIMIT. listed = EVERY commandedActors entry,
        //    the raw count the engine itself compares (1.5.97 0x683E45 /
        //    1.6.1170 0x7178F5 read [middleHigh+0x110] and never check
        //    liveness; Reanimate thralls count too). Counting only live ones
        //    would let MFO cast into a dead-but-listed slot and the engine
        //    would then evict a LIVE older summon. pending = OTHER summon
        //    spells this follower cast that are still appearing (engine
        //    effect), or whose effect does not exist yet but were cast inside
        //    the fallback floor. A lower-ranked summon already out keeps its
        //    slot until it dies -- that is the list's rule.
        if (auto* proc = f->GetActorRuntimeData().currentProcess; proc && proc->middleHigh)
            out.listed = static_cast<int>(proc->middleHigh->commandedActors.size());
        int pendingFloor = 0;
        {
            std::lock_guard lk(g_summonMx);
            for (const auto& [k, s] : g_summon) {
                if (static_cast<RE::FormID>(k >> 32) != a_id) continue;
                const auto other = static_cast<RE::FormID>(k & 0xFFFFFFFFu);
                if (other == a_spellID) continue;
                if (SecSince(s.lastCast, now) >= appear + kSummonAppearMarginSec) continue;
                if (std::find(otherSpellsWithEffect.begin(), otherSpellsWithEffect.end(), other) !=
                    otherSpellsWithEffect.end())
                    continue;   // its effect exists: counted by the engine read instead
                ++pendingFloor;
            }
        }
        out.otherPending = otherAppearing + pendingFloor;
        out.limit        = SummonLimit(f, sp);
        out.noCap        = SummonCapSkipped();
        return out;
    }

    // MAIN THREAD ONLY. THE THREE QUESTIONS A SUMMON RULE ASKS BEFORE IT CASTS, without casting
    // (feat/mfo-claim-road-summon-ally-rowless): is this spell's creature live (86e3e89w7: are as many live as the row wants), is
    // it still LANDING, is the list at its summon LIMIT. SummonOnMain makes the direct cast on Clear; the animated claim road
    // (cast/BuffRoad.cpp's main-thread up-read, a_want 1 until slice S3) uses the verdict as its "up" test.
    SummonGateInfo SummonGate(RE::Actor* f, RE::SpellItem* sp, int a_want) {
        SummonGateInfo out;
        out.facts = SummonFactsOf(f, sp);
        switch (SummonRule::Judge(out.facts, a_want)) {
        case SummonRule::Verdict::Live:    out.v = SummonGateVerdict::Live; break;
        case SummonRule::Verdict::Landing: out.v = SummonGateVerdict::Landing; break;
        case SummonRule::Verdict::Limit:   out.v = SummonGateVerdict::Limit; break;
        case SummonRule::Verdict::Clear:   out.v = SummonGateVerdict::Clear; break;
        }
        out.live = out.facts.listed; out.pending = out.facts.otherPending; out.limit = out.facts.limit; out.noCap = out.facts.noCap;
        return out;
    }

    int SummonLimitNow(RE::Actor* a_caster, RE::SpellItem* a_spell) {
        if (!a_caster || !a_spell) return 0;
        return SummonLimit(a_caster, a_spell);
    }

    namespace {

        // MAIN THREAD. The whole decision + cast for one summon rule.
        // a_substrate: the WORKER decided this summon takes the out-of-combat substrate road (SubstrateRoadFor,
        // cast/SubstrateRoad.cpp: bSubstrateCasts ON, the out-of-combat table, Harbinger's substrate available, the
        // buff claim road serves the summon). false = today's direct one-shot, unchanged.
        // a_want (86e3e89w7 S1): the asking row's summon count, captured by value in the posted closure (1 = today).
        void SummonOnMain(RE::FormID a_id, RE::FormID a_spellID, int a_rule,
                          const std::string& a_table, const std::string& a_target, bool a_substrate, int a_want) {
            auto* f  = RE::TESForm::LookupByID<RE::Actor>(a_id);
            auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(a_spellID);
            if (!f || !sp) return;
            const auto  key    = RecastKey(a_id, a_spellID);
            const auto  now    = SelfClock::now();
            const char* name   = sp->GetName() ? sp->GetName() : "?";
            const char* fname  = f->GetName() ? f->GetName() : "?";
            const float appear = GmstFloat("fMagicSummonMaxAppearTime", 4.0f);

            // The facts behind the verdict are stored WITH it (one lock), so a worker asking with another row's count re-judges
            // exactly what this verdict saw. A cast also stamps the own-effect count at the cast (the cast floor, SummonRule.h).
            SummonRule::SummonFacts facts{};
            auto setVerdict = [&](SummonVerdict a_v) {
                std::lock_guard lk(g_summonMx);
                auto& s = g_summon[key];
                s.verdict = a_v; s.verdictAt = now;
                s.facts   = facts;
                if (a_v == SummonVerdict::Cast) { s.lastCast = now; s.ownEffectsAtCast = facts.ownEffects; }
            };
            SummonState st{};
            {
                std::lock_guard lk(g_summonMx);
                st = g_summon[key];
            }
            auto skipLog = [&](const char* a_why) {
                if (SecSince(st.lastSkipLog, now) < 10.0f) return;
                {
                    std::lock_guard lk(g_summonMx);
                    g_summon[key].lastSkipLog = now;
                }
                spdlog::info("[summon] {:08X} {} ({:08X}) rule {} ({}, target {}): skipped -- {}",
                             a_id, name, a_spellID, a_rule, a_table, a_target, a_why);
            };

            // 1-3. PER SPELL live / LANDING / THE LIST'S SUMMON LIMIT: SummonGate (the claim road's
            // up-read asks the SAME three questions without casting).
            const auto gate = SummonGate(f, sp, a_want);
            facts = gate.facts;
            if (gate.v == SummonGateVerdict::Live) {
                setVerdict(SummonVerdict::Live);
                if (a_want <= 1) skipLog("this spell's creature is still alive");
                else
                    skipLog(std::format("this spell's creatures are up as the row wants ({} live, row count {}{})", facts.ownLive,
                                        a_want == SummonRule::kSummonCountMax ? std::string("max") : std::to_string(a_want),
                                        a_want == SummonRule::kSummonCountMax ? std::format(" = limit {}", facts.limit) : std::string{})
                                .c_str());
                return;
            }
            if (gate.v == SummonGateVerdict::Landing) {
                setVerdict(SummonVerdict::Landing);
                skipLog("this spell's creature is still appearing");
                return;
            }
            const int  live  = gate.live, pending = gate.pending, limit = gate.limit;
            const bool noCap = gate.noCap;
            if (gate.v == SummonGateVerdict::Limit) {
                setVerdict(SummonVerdict::Limit);
#ifdef MFO_DEV_SELFTEST
                {
                    std::lock_guard lk(g_summonMx);
                    ++g_summon[key].devLimitVerdicts;
                }
#endif
                if (SecSince(st.lastLimitLog, now) >= 10.0f) {
                    {
                        std::lock_guard lk(g_summonMx);
                        g_summon[key].lastLimitLog = now;
                    }
                    spdlog::info("[summon] {:08X} {} ({:08X}) rule {} ({}, target {}): skipped -- "
                                 "summon limit reached (listed {} + appearing {} >= limit {})",
                                 a_id, name, a_spellID, a_rule, a_table, a_target, live, pending, limit);
                }
                return;
            }
            // 4. CAST ONCE, by the caster, on the direct road: CastSpellImmediate
            //    (kInstant) on the caster, magicka deducted by hand (it spends
            //    none), clamped to the pool.
            //    fix/mfo-can-act: first, can he act NOW (right before the apply)? A
            //    downed caster conjures nothing and spends nothing; Failed, so the
            //    worker re-asks after the verdict ages out.
            if (const char* why = CannotActReason(f)) {
                setVerdict(SummonVerdict::Failed);
                NoteRefusedApply(a_id, "summon", why, a_spellID, a_id);
                return;
            }
            // 4a. THE SUBSTRATE ROAD (slice S3): the follower's own AI casts the summon with the animation; Harbinger
            //     holds the substrate and closes it on the fire. MAIN thread (FileSubstrateCast is main-safe for a
            //     self recipient). Filed = Cast (the verdict's landing window then covers the charge); anything else
            //     = Failed, a no-cast this lap (the worker re-asks after the verdict ages out), NEVER the direct cast.
            //     FileSubstrateCast never answers NotTaken (that is SubstrateRoadFor's, decided on the worker).
            if (a_substrate) {
                if (FileSubstrateCast(f, sp, f, "ooc-summon") != SubstrateTry::Filed) {
                    setVerdict(SummonVerdict::Failed);
                    return;
                }
                setVerdict(SummonVerdict::Cast);
                spdlog::info("[summon] {:08X} {} {} ({:08X}) rule {} ({}, target {}): road=substrate-claim, filed "
                             "(the follower's own AI casts it; summons listed {} + appearing {} of limit {}{})",
                             a_id, fname, name, a_spellID, a_rule, a_table, a_target, live, pending, limit,
                             noCap ? ", cap skipped by the engine flag" : "");
                return;
            }
            auto* caster = f->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
            auto* avo    = f->AsActorValueOwner();
            const float pool = avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f;
            const float cost = CostParity::Cost(f, sp);   // parity: the player-curve cost (CostParity.h)
            // The gate is capped at his full pool like the worker's (CostParity::CappedCost); the charge below is not.
            if (!caster || (avo && pool < CostParity::CappedCost(f, sp->CalculateMagickaCost(f), cost))) {
                setVerdict(SummonVerdict::Failed);
                spdlog::info("[summon] {:08X} {} ({:08X}) rule {} ({}, target {}): not cast -- {}",
                             a_id, name, a_spellID, a_rule, a_table, a_target,
                             caster ? "magicka ran short before the cast" : "no instant magic caster");
                return;
            }
            auto preexisting = SnapshotSummonActors(f, a_spellID);   // before the cast: see SummonProbe.cpp
            CastBreadcrumb("summon", f, sp, f->GetFormID());   // [cast-call], flushed: a freeze's last line names this call
            caster->CastSpellImmediate(sp, false, f, 1.0f, false, 0.0f, f);
            const float spend = avo ? std::min(cost, pool) : 0.0f;
            if (avo && spend > 0.0f)
                avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka, -spend);
            setVerdict(SummonVerdict::Cast);
#ifdef MFO_DEV_SELFTEST
            {
                std::lock_guard lk(g_summonMx);
                ++g_summon[key].devCasts;
            }
#endif
            ProbeSummonLanding(a_id, a_spellID, appear, std::move(preexisting));   // passive [summon-probe] (cast/SummonProbe.cpp)
            spdlog::info("[summon] {:08X} {} {} ({:08X}) rule {} ({}, target {}): road=direct, cast once "
                         "(magicka -{:.0f}; summons listed {} + appearing {} of limit {}{}{})",
                         a_id, fname, name, a_spellID, a_rule, a_table, a_target, spend,
                         live, pending, limit, noCap ? ", cap skipped by the engine flag" : "",
                         a_want <= 1 ? std::string{}
                                     : std::format("; row count {}, this spell live {} before the cast",
                                                   a_want == SummonRule::kSummonCountMax ? std::string("max") : std::to_string(a_want),
                                                   facts.ownLive));
        }
    }

    Outcome CastSummonOnce(RE::Actor* a_follower, RE::SpellItem* a_spell, int a_rule,
                           const char* a_table, std::string_view a_target, int a_want) {
        if (!Runtime::CastPathsVerified())
            return { Result::FailedOther,
                     "cast control is verified on 1.6 and 1.5.97 only (this runtime uses the follower's own AI casting)", true };
        if (!a_follower || !a_spell) return { Result::FailedOther, "no summon spell", true };
        if (!MainThread::IsInstalled())
            return { Result::FailedOther, "summon needs the main-thread pump", true };
        if (!a_follower->HasSpell(a_spell))
            return { Result::FailedSkill, "follower does not know this spell", true };
        // [archetype] (feat/mfo-spell-archetype-probe, passive): the ONE place every summon dispatch
        // passes through (Fire.cpp combat table, Service.cpp logistics, Auto.cpp AUTO), once per
        // (follower, spell) per session. Reads form data only.
        NoteArchetypeRoad(a_follower, a_spell, ArchRoad::Summon);

        const auto id      = a_follower->GetFormID();
        const auto spellID = a_spell->GetFormID();
        const auto key     = RecastKey(id, spellID);
        const auto now     = SelfClock::now();

        // The main thread's last verdict for this (follower, spell). A fresh
        // Live / Landing / Limit answers without posting again.
        // 86e3e89w7 S1: a cached LIVE is RE-JUDGED with THIS row's count (the facts are stored with the verdict; Judge is pure,
        // no engine call, under the leaf lock): another row with a smaller count may have decided it. Clear = this row wants
        // more than the facts show, so it asks the main thread, which reads the engine again and re-judges before any cast
        // (no double cast: the closure's own facts decide). Want 1 on facts that judged Live at want 1 is Live again, exactly
        // as before. Cast / Landing / Limit are kept as they are (none depends on the count's "enough" step).
        {
            std::lock_guard lk(g_summonMx);
            if (auto it = g_summon.find(key); it != g_summon.end() &&
                SecSince(it->second.verdictAt, now) < kSummonVerdictFreshSec) {
                switch (it->second.verdict) {
                case SummonVerdict::Live:
                    switch (SummonRule::Judge(it->second.facts, a_want)) {
                    case SummonRule::Verdict::Live:    return { Result::NoOp, "summon still live", true };
                    case SummonRule::Verdict::Landing: return { Result::NoOp, "summon appearing", true };
                    case SummonRule::Verdict::Limit:   return { Result::NoOp, "summon limit reached", true };
                    case SummonRule::Verdict::Clear:   break;   // this row wants more: ask the main thread below
                    }
                    break;
                case SummonVerdict::Landing: return { Result::NoOp, "summon appearing", true };
                case SummonVerdict::Limit:   return { Result::NoOp, "summon limit reached", true };
                case SummonVerdict::Cast:    return { Result::NoOp, "summon cast", true };
                default: break;
                }
            }
        }

        // COMPETENCE IS NOT PERMISSION (DESIGN §5.3): the same magicka + reserve
        // gate CastOn / CastSelfDirect apply (the same worker-side AV reads they
        // make). Transparent: fall to the next rule.
        if (auto* avo = a_follower->AsActorValueOwner()) {
            const float cost = CostParity::GateCost(a_follower, a_spell);
            const float have = avo->GetActorValue(RE::ActorValue::kMagicka);
            if (cost > have)
                return { Result::FailedSkill,
                         std::format("insufficient magicka (needs {:.0f})", cost), true };
            const float reserve = Config::g_magickaReserve.load();
            if (reserve > 0.0f) {
                const float mx = avo->GetPermanentActorValue(RE::ActorValue::kMagicka) +
                    a_follower->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary,
                                                      RE::ActorValue::kMagicka);
                if (mx > 0.0f && (have - cost) < reserve * mx)
                    return { Result::FailedSkill,
                             std::format("magicka reserve (floor {:.0f})", reserve * mx), true };
            }
        }

        if (SecSince(g_summonPosted[key], now) < kSummonPostEverySec)
            return { Result::NoOp, "summon check queued", true };
        g_summonPosted[key] = now;
        // SUBSTRATE S1 / R5: with Harbinger present the combat table sends a summon to the buff claim road
        // (Fire.cpp / Auto.cpp -> CastOn's self fork) whenever ChooseBuffRoad answers Claim, so a summon that
        // reaches THIS direct one-shot in combat is a summon the claim road declined (no combat controller: an
        // own-OOC follower in a party fight; ABI < 19; an ambiguous row; bCastSelf off; Harbinger absent). It stays
        // direct (the substrate, slice S3, is what gives the no-controller follower a controller) and the field
        // log names it (cast/Unanimated.cpp). Combat table only; the out-of-combat service is a no-op here.
        // anim-residue plan A1: a summon whose only missing gate is his own controller (a party fight, own combat off) is HELD, not
        // conjured unanimated (cast/PartyGap.cpp). Transparent, asked again every lap. Combat table only (the reader is false off it).
        if (HoldOwnControllerOnlyGap(a_follower, a_spell, nullptr, "summon-oneshot"))
            return { Result::NoOp, "summon held: party fight, no combat controller (animated road only)", true };
        NoteUnanimatedRoadWhy(a_follower, "summon-oneshot", a_spell, nullptr);
        // SUBSTRATE S3: decided HERE on the worker (ChooseBuffRoad is worker-serial), only for the out-of-combat
        // table (g_firingRule == kNoRule); the main thread files the pair. false = today's road, unchanged.
        bool held = false;
        const bool substrate = SubstrateRoadFor(a_follower, a_spell, a_follower, g_firingRule == kNoRule, held);
        if (held)   // party combat on or settling (worker-only state, read HERE, never on main): not cast this lap
            return { Result::NoOp, "summon held: party combat on or settling (substrate road)", true };
        MainThread::Post([id, spellID, a_rule, table = std::string(a_table ? a_table : "?"),
                          target = std::string(a_target), substrate, a_want] {
            SummonOnMain(id, spellID, a_rule, table, target, substrate, a_want);
        });
        // Optimistic and TRANSPARENT on purpose (see the threading note above):
        // the main thread decides and logs whether this cast.
        return { Result::NoOp, "summon dispatched to the main thread", true };
    }

#ifdef MFO_DEV_SELFTEST
    DevSummonView DevReadSummon(RE::FormID a_follower, RE::FormID a_spell) {
        DevSummonView v;
        std::lock_guard lk(g_summonMx);   // leaf: a copy, nothing else under it
        const auto it = g_summon.find(RecastKey(a_follower, a_spell));
        if (it == g_summon.end()) return v;
        const auto& s   = it->second;
        v.casts         = s.devCasts;
        v.limitVerdicts = s.devLimitVerdicts;
        v.lastVerdict   = static_cast<int>(s.verdict);
        v.ownLive       = s.facts.ownLive;
        v.ownEffects    = s.facts.ownEffects;
        v.listed        = s.facts.listed;
        v.limit         = s.facts.limit;
        return v;
    }

    // Zeroes the two dev counters for (follower, spell). MAIN thread only (the fixture-add closure, the same closure that claims
    // the summon slot), under the same leaf lock DevReadSummon and the Summon.cpp increments (main) take. Per RUN baseline: the
    // counters are otherwise per session, and the tests compare absolute counts.
    void DevResetSummon(RE::FormID a_follower, RE::FormID a_spell) {
        std::lock_guard lk(g_summonMx);
        const auto it = g_summon.find(RecastKey(a_follower, a_spell));
        if (it == g_summon.end()) return;   // no entry = counters already zero
        it->second.devCasts         = 0;
        it->second.devLimitVerdicts = 0;
    }
#endif

}
