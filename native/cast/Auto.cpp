// cast/Auto.cpp -- the AUTO fan-out (CastAuto): its pacing state, the
// beneficial-recast window, the per-target gate (ShouldApplyTo) and the
// hands-free applier (ApplyEffectFromTo), plus IsSummonSpell (inlined here).
// Split out of the old native/Actuation*.cpp by the wave-1 subsystem-folder split
// (2026-09-24): a pure move, proven function by function with tools/splitcheck.
#include "Actuation_internal.h"
#include "CostParity.h"   // ClickUp 1dfcuabcr0c: the direct deduct charges the player-curve cost
#include <unordered_set>
#include "ComposedCast.h"   // the Composed Forced Cast executor -- replaces the deleted
                            // HealAnimFill package route at the two cast plug-ins below
#include "CastBounds.h"     // Reset the MFO-executed-cast bound beside ConcProxy::Reset()
#include "Runtime.h"        // CastPathsVerified(): the ONE exact-version gate the cast paths share
#include "apmf/APMFBridge.h"     // feat/cast-gambit-concentration (Task 1): ClaimOffenseCast for a
                            // non-heal (Offense/Buff) CONCENTRATION stream -- ComposedCast::Try
                            // above is HEAL-ONLY by design, so offense/buff concentration needs
                            // its OWN direct claim call here rather than a widened Try() gate.

namespace MFO::Actuation {

        // AUTO fan-out pacing: last broadcast per follower, so a rule that keeps
        // winning every ~133 ms tick re-fans only once per fCastCooldown instead
        // of every tick (no thrash, no magicka spike). Worker-serial, no lock
        // (the g_followers discipline #4); cleared with g_selfCast on revert.
        std::unordered_map<RE::FormID, SelfClock::time_point> g_autoCast;

        // M2 (ClickUp 86e3d6dp0): the last fan of a CONCENTRATION spell per
        // (caster, target, spell), so the next fan bills the seconds the stream
        // actually channeled since (see ConcFanChargeSec) instead of one flat cast.
        // Worker-serial like g_autoCast; cleared with it on revert.
        std::map<std::tuple<RE::FormID, RE::FormID, RE::FormID>, SelfClock::time_point> g_autoConcFan;

        // fix #3/#6: BENEFICIAL DURATION recast suppression. Keyed on
        // (casterFormID<<32 | spellID): the last time this caster fired this
        // beneficial buff, plus the JITTERED window it must wait before re-firing.
        // A light applied hands-free (Magelight/Candlelight) never registers as
        // "already active", so the already-active gate never caught it and MFO
        // respammed it as fast as magicka regenerated (deck 2026-08-18). This map
        // is the second layer: even an undetectable light is held off until near
        // its own authored expiry, and the per-fire jitter keeps the recast beat
        // human (never a fixed cadence). Worker-serial, no lock (same #4 discipline
        // as g_autoCast/g_selfCast); cleared with them on revert. INSTANT
        // beneficial spells (authoredDuration 0) and concentration streams are
        // never entered here -- they must re-fire on demand.
        std::unordered_map<std::uint64_t, BeneficialRecast> g_beneficialRecast;

    namespace {
        // The spell's own authored duration = the longest effectItem.duration over
        // its effects (0 = an instant spell -> exempt from recast suppression).
        float AuthoredDuration(RE::SpellItem* a_spell) {
            float d = 0.0f;
            if (!a_spell) return d;
            for (auto* eff : a_spell->effects) {
                if (!eff) continue;
                const float dur = static_cast<float>(eff->effectItem.duration);
                if (dur > d) d = dur;
            }
            return d;
        }

        // A jittered fraction of the authored duration, recomputed per fire so the
        // recast beat is never a robotic constant (marth: "needs a larger more
        // variable delay to look more human"). Worker-serial context -> a
        // function-local static RNG is safe (single-threaded access). The window is
        //   authoredDuration * fBeneficialRecastFrac * (1 +/- fBeneficialRecastJitter).
        float JitteredRecastWindow(float a_authoredDuration) {
            static std::mt19937 rng{ std::random_device{}() };
            const float frac   = Config::g_beneficialRecastFrac.load();
            const float jitter = std::clamp(Config::g_beneficialRecastJitter.load(), 0.0f, 0.95f);
            std::uniform_real_distribution<float> dist(-jitter, jitter);
            return a_authoredDuration * frac * (1.0f + dist(rng));
        }

        // M2 (86e3d6dp0): seconds to bill for ONE AUTO fan of a concentration spell.
        // The fan pins a REAL effect for a_window seconds and re-fans every
        // fCastCooldown, so a flat one-second charge per fan billed ~1 s per ~4 s
        // channeled (the 4x under-charge DirectTarget warns about). First fan of a
        // stream (none recorded, or the last one lapsed past a_window): one second,
        // as the direct road's first beat. Later fans: the gap since the last fan,
        // which the pinned effect covered (billed up to a_window). The tail after
        // the final fan is NOT billed (no settle on this road): the same residual
        // the one-per-fan charge always had, now bounded by one window.
        // Worker-serial (g_autoConcFan).
        float ConcFanChargeSec(RE::FormID a_caster, RE::FormID a_target, RE::FormID a_spell,
                               float a_window, float a_interval, SelfClock::time_point a_now) {
            if (g_autoConcFan.size() > 32) {
                for (auto it = g_autoConcFan.begin(); it != g_autoConcFan.end();)
                    it = (a_now - it->second > std::chrono::seconds(10)) ? g_autoConcFan.erase(it) : std::next(it);
            }
            auto& last = g_autoConcFan[{ a_caster, a_target, a_spell }];
            float sec = kConcApplyPeriod;
            if (last != SelfClock::time_point{}) {
                const float gap = std::chrono::duration<float>(a_now - last).count();
                // F-b: AUTO re-fans at the first tick at/after a_interval (fCastCooldown),
                // so a normally paced fan lands a little PAST a_interval -- and a 4 s
                // interval is not <= the 4 s utility window. Lapse = longer than the
                // pacing interval plus a 1 s tick margin (or the window, if larger).
                // The bill is capped at a_window: the pinned effect covers no more.
                if (gap <= std::max(a_window, a_interval + 1.0f))
                    sec = std::clamp(gap, 0.0f, a_window);
            }
            last = a_now;
            return sec;
        }

        // Apply a_spell's effect FROM a caster TO an arbitrary target, hands-free
        // (CastSpellImmediate, kInstant), and deduct what the caster still owes
        // (§56: the call itself takes nothing; a concentration channel it leaves
        // casting is paid by the engine, CostParity::DirectOwed). This is
        // ApplySelfEffect generalised to a non-self target so AUTO can heal an
        // ally / damage a foe with the SAME proven mechanism -- effect + magicka
        // only, NO equip and NO channel (animation deferred, ENGINE_NOTES §0.13).
        // Runs on the main thread. The already-active / DoT-recast decision is
        // made WORKER-SIDE by ShouldApplyTo before the post (F2/F3/F4) -- it owns
        // the "is this target worth a cast?" gate for BOTH allies and enemies, so
        // this must NOT re-apply the old blanket already-active skip here: that
        // would defeat the hostile DoT burst-vs-tail recast the worker approved.
        // a_share: one per fan, shared by its posts. One instant caster, so ONE engine
        // channel: only the first target that reaches its deduct is charged less by it.
        // a_hostile only tunes the log label. (Sole caller: CastAuto's fan-out. A summon never comes here: CastSummonOnce casts it itself on the main thread.)
        void ApplyEffectFromTo(RE::FormID a_casterID, RE::FormID a_targetID,
                               RE::FormID a_spellID, bool a_hostile, float a_chargeSec,
                               const std::shared_ptr<CostParity::FanShare>& a_share) {
            MainThread::Post([a_casterID, a_targetID, a_spellID, a_hostile, a_chargeSec, a_share] {
                auto* caster = RE::TESForm::LookupByID<RE::Actor>(a_casterID);
                auto* target = RE::TESForm::LookupByID<RE::Actor>(a_targetID);
                auto* sp     = RE::TESForm::LookupByID<RE::SpellItem>(a_spellID);
                if (!caster || !target || !sp) return;
                // fix/mfo-can-act: re-check, right before the apply, that the CASTER
                // can act (field 0928c: a bleeding-out Jesper fanned Close Greater
                // Wounds at himself and two downed allies) and, for a heal on someone
                // else, its normal reach + a synchronous LoS measure. Refused = no
                // cast, no magicka (the deduct below never runs).
                if (const char* why = CannotActReason(caster)) {
                    NoteRefusedApply(a_casterID, "AUTO", why, a_spellID, a_targetID);
                    return;
                }
                if (RefuseHealApplyOnMain(caster, target, sp, "AUTO")) return;
                auto* avo  = caster->AsActorValueOwner();
                auto* inst = caster->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
                if (!inst) return;   // F4: no caster -> no cast, so do NOT deduct magicka
                NoteArchetypeRoad(caster, sp, ArchRoad::Direct);   // [archetype] probe (passive)
                const float before = avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f;
                const bool  heal     = !a_hostile && SpellHealsHealth(sp);
                const float hpBefore = Vocab::HealthPct(target);   // [heal-obs]: read BEFORE the cast
                // READ-BACK (feat/mfo-animheal-p0, 1m(a)): the same rule as
                // ApplyTargetEffect (cast/Direct.cpp) -- landed only when an effect of the
                // spell is on the recipient after the cast; decidable on this tick for a
                // concentration attach and any duration effect, not for an instant heal,
                // and only for a kSelf / kTargetActor delivery (DeliveryAppliesInCall).
                HealAttach attach = HealAttach::Instant;
                if (sp->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) {
                    // FORCED CONCENTRATION under AUTO: ONE sustained REAL effect per
                    // fanned target (the 6s/4s window bridges the fCastCooldown re-fan).
                    // AUTO does NOT proxy a conc-Self spell: the proxy channel needs a
                    // slot for its DURATION but AUTO has no per-target stream/reconcile
                    // to OWN and later FREE a slot, so proxying here would leak the
                    // 2-slot cap. A conc-Self spell fanned to a NON-self target is
                    // skipped for that target (single-target CastTargetDirect delivers
                    // conc-Self heals; FF and natively-aimed conc heals fan normally).
                    if (sp->GetDelivery() == RE::MagicSystem::Delivery::kSelf && target != caster)
                        return;   // AUTO-fanned conc-Self on an ally -> skip (no proxy leak)
                    const float window =
                        CasterConsent::ClassifySpell(sp) == CasterConsent::SpellKind::Heal
                            ? kConcHealCap : kConcUtilityHold;
                    attach = HealAttach::Present;   // the live effect was found and re-armed
                    if (!SustainConcentrationEffect(target, sp, window)) {
                        CastBreadcrumb("auto-direct", caster, sp, a_targetID);   // [cast-call], flushed
                        inst->CastSpellImmediate(sp, false, target, 1.0f, false, 0.0f, caster);
                        if (SustainConcentrationEffect(target, sp, window)) {
                            spdlog::info("[cast] {:08X} conc effect ATTACHED on {:08X} "
                                         "(AUTO, spell {:08X}, window {:.0f}s)",
                                         a_casterID, a_targetID, a_spellID, window);
                        } else {
                            // Only a delivery that applies inside the call is decidable
                            // now (DeliveryAppliesInCall); any other keeps its charge.
                            attach = DeliveryAppliesInCall(sp) ? HealAttach::Absent : HealAttach::Instant;
                        }
                    }
                } else {
                    CastBreadcrumb("auto-direct", caster, sp, a_targetID);   // [cast-call], flushed
                    inst->CastSpellImmediate(sp, false, target, 1.0f, false, 0.0f, caster);
                    if (HasDurationEffect(sp) && DeliveryAppliesInCall(sp))
                        attach = SpellEffectPresentOn(target, sp) ? HealAttach::Present : HealAttach::Absent;
                }
                if (attach == HealAttach::Absent && !a_hostile) {
                    if (std::uint32_t held = 0; ReadbackWarnDue(a_casterID, a_spellID, ReadbackWarn::NotLanded, held))
                        spdlog::warn("[cast] {:08X} {} AUTO BENEFICIAL {} ({:08X}) -> {:08X} -- NOT LANDED: no "
                                     "effect of it on the recipient after the cast; {} (+{} held in 5s)",
                                     a_casterID, caster->GetName() ? caster->GetName() : "?",
                                     sp->GetName() ? sp->GetName() : "?", a_spellID, a_targetID, NotLandedCharge(sp), held);
                    if (heal) HealObsNote(caster, target, sp, sp, "AUTO", hpBefore, attach);
                    return;
                }
                CostParity::DirectRate rate;   // AUTO never casts a proxy, so no proxy id
                const float owed  = CostParity::DirectOwed(caster, sp, 0, a_share->Offer(), &rate);
                a_share->Charged(rate.engine);
                // M2: a concentration fan bills a_chargeSec x the per-second rate (1 for
                // everything else). #6: clamp to the current pool so a deduct never drives
                // magicka negative (AUTO validates N casts against ONE worker snapshot).
                const float spend = avo ? std::min(owed * a_chargeSec, before) : 0.0f;
                if (avo && spend > 0.0f)
                    avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage,
                                           RE::ActorValue::kMagicka, -spend);
#ifdef MFO_DEV_SELFTEST
                CostParity::DevNoteSpent(a_casterID, a_spellID, rate, spend, a_chargeSec);
#endif
                const float after = avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f;
                spdlog::info("[cast] {:08X} {} AUTO {} {} ({:08X}) -> {:08X} -- effect applied, "
                             "magicka {:.0f}->{:.0f} (price {:.1f}, engine takes {:.1f}, MFO owes {:.1f} x {:.1f} s = {:.1f})",
                             a_casterID, caster->GetName() ? caster->GetName() : "?",
                             a_hostile ? "HOSTILE" : "BENEFICIAL",
                             sp->GetName() ? sp->GetName() : "?", a_spellID, a_targetID,
                             before, after, rate.price, rate.engine, rate.owed, a_chargeSec, spend);
                if (heal) {
                    NoteHealLanded(a_targetID, a_casterID, a_spellID);   // [bleed]
                    HealObsNote(caster, target, sp, sp, "AUTO", hpBefore, attach);
                }
            });
        }

        // A detrimental Health effect = damage (an instant hit OR a per-second DoT).
        bool IsDamageEffect(RE::EffectSetting* a_mgef) {
            if (!a_mgef) return false;
            if (a_mgef->data.primaryAV != RE::ActorValue::kHealth) return false;
            return a_mgef->IsDetrimental() || a_mgef->IsHostile();
        }

        // WORKER-SIDE per-target gate for the AUTO fan-out (F2/F3/F4). Decides,
        // BEFORE any main-thread post, whether this cast should actually land on
        // the target -- so an all-covered fan-out returns a transparent NoOp
        // instead of burning the tick + suppression window on posts that every
        // one of them would skip. Mirrors ApplyEffectFromTo's own already-active
        // guard, applied to allies AND enemies (F3): an INSTANT spell leaves no
        // lingering effect, never matches HasMagicEffect, and so ALWAYS fires; a
        // duration buff/DoT/debuff already on the target is skipped.
        //
        // HOSTILE DURATION refinement (F4): do not blanket-skip an active DoT.
        // Decompose the spell -- burst = Sigma magnitude of INSTANT (duration==0)
        // damage effects, dotRate = Sigma magnitude of DURATION damage effects
        // (per second) -- read the target's remaining DoT time, and recast when
        //   burst >= dotRate * timeRemaining * fDotRecastBurstRatio.
        // Pure-burst always fires (dotRate==0 -> RHS 0), pure-DoT waits, a
        // big-burst+small-tail spell re-lands as the tail decays. Reads the
        // target's effect list on the worker, same discipline as the enumeration
        // that calls it (PickFoe/PickAlly context).
        bool ShouldApplyTo(RE::Actor* a_target, RE::SpellItem* a_spell, bool a_hostile) {
            if (!a_target || !a_spell) return false;
            // #5: CONCENTRATION spells (Healing Hands, damage streams) are meant to
            // re-apply continuously while the need holds -- the already-active skip
            // AND the burst-vs-tail DoT math both misfire on a stream, which is the
            // inconsistent healing/concentration behaviour marth reported. Never
            // let this gate block a concentration cast; the caller's own need gate
            // (the heal HP-threshold in CastAuto) still decides WHETHER it is wanted.
            if (a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration)
                return true;

            // INVARIANTS #84: the target's effects from the main-built mirror (iaus/EffectMirror.h; every high-process actor is
            // mirrored each tick), never the live list on the worker. Not yet (a target the mirror has not seen: asked for now, the
            // next tick has it) = do NOT apply this lap; the fan re-asks next lap. Never "not affected" from an unread target.
            const auto fx = EffectMirror::Get(a_target);
            if (!fx) return false;
            auto* ei   = a_spell->GetCostliestEffectItem();
            auto* mgef = ei ? ei->baseEffect : nullptr;
            // #6a: ROBUST already-active detection. HasMagicEffect(costliest
            // baseEffect) MISSES light-archetype spells (Magelight/Candlelight
            // applied via CastSpellImmediate never register that effect), so it
            // returned true every cooldown and MFO respammed the light as fast as
            // magicka regenerated (deck 2026-08-18). So ALSO scan the target's
            // active-effect list for an effect cast by THIS spell that still has
            // remaining duration -- a light that never registers via HasMagicEffect
            // is caught here and treated as active, same as HasMagicEffect true.
            bool active = (mgef && fx->HasMagicEffect(mgef));   // the ENGINE's own MagicTarget::HasMagicEffect answer, asked on main
            if (!active) {
                for (const auto& f : fx->fx) {
                    if (f.spell != a_spell) continue;
                    if ((f.duration - f.elapsed) > 0.0f) { active = true; break; }
                }
            }
            // Not currently affected (covers EVERY instant spell) -> apply.
            if (!active) return true;
            // Already affected. Beneficial / allies: do not re-stack -> skip.
            // Only a hostile DURATION spell gets the burst-vs-tail recast test.
            if (!a_hostile) return false;

            float burst = 0.0f, dotRate = 0.0f;
            for (auto* eff : a_spell->effects) {
                if (!eff || !IsDamageEffect(eff->baseEffect)) continue;
                const float mag = eff->effectItem.magnitude;
                if (eff->effectItem.duration == 0) burst   += mag;   // instant hit
                else                               dotRate += mag;   // per-second DoT
            }
            // No DoT component -> nothing to wait out, always recast.
            if (dotRate <= 0.0f) return true;

            // DoT time still to be delivered = max (duration - elapsed) across the
            // spell's active effects on this target.
            float timeRemaining = 0.0f;
            for (const auto& f : fx->fx) {
                if (f.spell != a_spell) continue;
                const float rem = f.duration - f.elapsed;
                if (rem > timeRemaining) timeRemaining = rem;
            }
            const float ratio = Config::g_dotRecastBurstRatio.load();
            return burst >= dotRate * timeRemaining * ratio;
        }

        // The hostile AUTO set: the foes in the follower's OWN combat group, alive, loaded, hostile, inside the chase
        // radius, that this cast would actually affect (ShouldApplyTo: an instant spell always, a duration DoT only
        // when not already covered). FormIDs only (the F1 rule: the caller uses them after the group's read lock is
        // released). Shared by the claim series (R10) and the direct fan below, so the two never disagree on who is
        // a target. a_concSelf: a conc-Self spell lands only on the caster under AUTO, so no foe is a target.
        std::vector<RE::FormID> HostileAutoFoes(RE::Actor* a_follower, RE::SpellItem* a_spell, bool a_concSelf) {
            std::vector<RE::FormID> out;
            const float radius = Confidence::ChaseRadius(a_follower);
            auto& rt = a_follower->GetActorRuntimeData();
            if (auto* cc = rt.combatController; cc && cc->combatGroup) {
                const auto selfPos = a_follower->GetPosition();
                RE::BSReadLockGuard lk(cc->combatGroup->lock);
                for (const auto& t : cc->combatGroup->targets) {
                    auto  ptr = t.targetHandle.get();
                    auto* foe = ptr.get();
                    if (!foe || foe == a_follower) continue;
                    if (APMFBridge::IsSubstrateAnchor(foe->GetFormID())) continue;   // Harbinger's anchor is never a foe (v26)
                    if (a_concSelf) continue;   // SEV-3: a conc-Self spell lands only on the caster under AUTO -- no foe is a real target
                    if (foe->IsDead() || foe->IsDisabled() || !foe->Is3DLoaded()) continue;
                    if (t.flags.any(RE::CombatTarget::Flags::kTargetLost)) continue;
                    if (!foe->IsHostileToActor(a_follower)) continue;   // brawl gate (#34)
                    if (selfPos.GetDistance(foe->GetPosition()) > radius) continue;
                    // F2/F3/F4: only a foe this cast will actually affect. Filtering here (worker, foe ptr still
                    // valid) means an all-covered set NoOps transparently in the callers.
                    if (!ShouldApplyTo(foe, a_spell, true)) continue;
                    // G10 (cast/WillWork.cpp, MFO-B580): a foe the spell can never affect (level cap, undead-only
                    // conditions) is not a target. Unknown (not measured yet) keeps the foe, as Fire's rule does;
                    // the call is also the prefetch.
                    if (WillWork(a_follower, a_spell, foe).verdict == WillWorkVerdict::No) continue;
                    out.push_back(foe->GetFormID());
                }
            }
            return out;
        }
    }

    // ── SUMMON = ONE-SHOT CONJURE (fix/mfo-summon-oneshot) ──────────────────
    // See Actuation.h. A summon used to ride whatever road its target setting
    // picked: SELF went through CastSelfDirect, which registered it as a
    // self-CHANNEL in g_selfCast and took a left-hand cast lock. The summon
    // guard then (correctly) skipped the live summon, so the channel's
    // lastFired never refreshed, SelfCastReconcile called it stale ~3 s later
    // and SelfCastEndActor DISPELLED the summon -- recast, dispel, recast
    // (deck 2026-09-24, Jesper: 23 Matrons in one fight). A summon is not a
    // channel. It is cast once, by the caster, and MFO never ends it: it is
    // never registered in g_selfCast / g_targetCast (so no reconcile, combat-
    // end or cleanup path can dispel it) and takes no hand lock.
    bool IsSummonSpell(RE::SpellItem* a_spell) {
        if (!a_spell) return false;
        for (auto* eff : a_spell->effects) {
            if (eff && eff->baseEffect &&
                eff->baseEffect->GetArchetype() == RE::EffectArchetypes::ArchetypeID::kSummonCreature)
                return true;
        }
        return false;
    }

    // AUTO TARGET INFERENCE for act.cast_target (marth). The board's default
    // target pick ("Auto", Subject::Self on a cast-target row) no longer just
    // falls back to the player -- it INFERS the set from the spell's nature
    // and fans the cast out, one direct effect-application per member, each
    // paying the spell's full magicka cost (N targets = N x cost), reserve-
    // floored and paced by fCastCooldown so it neither thrashes nor spikes.
    // A MANUAL pick (Player / Ally: Nearest / a specific follower) or a
    // selector-chosen target still takes the single-target CastOn path
    // unchanged -- AUTO only fills the "nobody obvious" default.
    //
    // PUBLIC: called from BOTH Fire (combat) and Logistics::ServiceFollower (out
    // of combat), so an authored "always -> Candlelight (Auto)" lights the
    // follower while exploring, and OOC heals/buffs reach the party. Out of
    // combat the hostile branch finds no combat group and NoOps cleanly.
    //
    // ROUTING (classification via CasterConsent::ClassifySpell; delivery is NOT
    // consulted -- MFO applies effects directly, so no spell is "self-only"):
    //   hostile (Offense) -> every nearby enemy (own combat group, chase radius)
    //   beneficial        -> the WHOLE PARTY within shared radius who NEEDS it --
    //                        every active follower + the player, the CASTER
    //                        INCLUDED as one of N (a self-delivery Candlelight thus
    //                        lights everyone). Heals filtered to HP<full; the
    //                        already-active guard skips anyone already covered.
    //
    // The fan-out uses the DIRECT effect applier (ApplyEffectFromTo), the same
    // proven hands-free mechanism as the self-cast, rather than the foe cast
    // PACKAGE: the package is a single-holder (one MFO_CastPackage on alias 0,
    // MAP §2) and cannot address N targets at once, and it is declined outright
    // on package-locked custom followers. Direct application costs magicka per
    // cast, touches only actors (follower-agnostic), and needs no animation
    // (deferred project-wide). Friendly fire is structurally impossible: the
    // effect is placed on the CHOSEN actor, never launched as a projectile.
    // The AUTO gate for a nature-undeclared spell (see CastAuto): true + one deduped [auto] WARN per
    // (follower, spell). Also read by Fire and the logistics service for an Auto rule a selector named a
    // target for (marth 2026-10-06: "Auto doesnt even show up for these spells, since it doesnt know what
    // to auto"): such a rule never casts, whatever its condition picked.
    bool AutoNatureUndeclared(RE::Actor* a_follower, RE::SpellItem* a_spell) {
        if (!a_follower || !a_spell || !SpellNatureUndeclared(a_spell)) return false;
        const auto id = a_follower->GetFormID();
        const auto spellID = a_spell->GetFormID();
        // once per follower + spell per session. Locked: the callers run on the job worker today (combat
        // Fire / CastAuto and the logistics service), the lock keeps the set honest if a caller ever moves.
        static std::mutex                        s_undeclaredMx;
        static std::unordered_set<std::uint64_t> s_undeclaredLog;
        bool first = false;
        {
            std::scoped_lock lk(s_undeclaredMx);
            first = s_undeclaredLog.insert((static_cast<std::uint64_t>(id) << 32) | spellID).second;
        }
        if (first)
            spdlog::warn("[auto] {} ({:08X}): nature undeclared in the spell record -- set the rule's target "
                         "to Enemy, Ally or Self", a_spell->GetName() ? a_spell->GetName() : "?", spellID);
        return true;
    }

    Outcome CastAuto(RE::Actor* a_follower, RE::FormID a_spellID, float a_healThreshold) {
            // RUNTIME GATE (Runtime::CastPathsVerified(): exactly 1.6.1170 or 1.5.97, G1, or 1.7.104, F2b)
            // -- mirrors CastOn / CastSelfDirect (the former T#67 SE crash gate; see
            // CastSelfDirect's comment for the Docs/ADDRESS-TABLE-2026-09-15.md rows
            // every 1.5.97 value on this path comes from).
            if (!Runtime::CastPathsVerified())
                return { Result::FailedOther,
                         "cast control is verified on 1.6 and 1.5.97 only (this runtime uses the follower's own AI casting)", true };
            auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(a_spellID);
            if (!spell)
                return { Result::FailedOther,
                         std::format("spell {:08X} not in load order", a_spellID), true };

            const auto id      = a_follower->GetFormID();
            const auto kind    = CasterConsent::ClassifySpell(spell);
            const bool hostile = (kind == CasterConsent::SpellKind::Offense);

            // NATURE UNDECLARED (marth 2026-10-06: "for a spell whose nature can't be read from the record, AUTO
            // does not cast and asks for a target"). An Apocalypse leech curse (non-hostile effects, Script, Aimed)
            // classifies as a Buff, and the buff series below put Lamb of Mara on the caster himself. AUTO never
            // guesses: a transparent NoOp and one loud line per (follower, spell). NEVER a fall back to self. The
            // rule's TARGET picks who instead (Vocab::Subject): "Enemy (gambit target)" = the follower's commanded
            // foe (CommandedEnemy, cast/Fire.cpp), "Self" = the caster, an ally by name / Ally: Nearest / the
            // player. A foe or ally SELECTOR condition also names its target and never reaches AUTO (Fire's
            // autoPick), so "Foe: undead -> Lamb of Mara" casts at the undead foe the selector chose.
            if (AutoNatureUndeclared(a_follower, spell))
                return { Result::NoOp, "auto: spell nature undeclared in its record (pick Enemy, Ally or Self)", true };

            // ── AUTO HEAL ON THE ANIMATED CLAIM ROAD: A SERIES OF REAL CASTS ─────
            // (animheal phase 2, 2026-09-30, marth: "lowest-HP eligible recipient
            // first, one real cast at a time"; the fan becomes a series.) With
            // Harbinger present and a combat controller (ComposedCast::
            // ChooseHealRoad) a heal is cast by the follower's own AI, one real cast
            // with one hand, so it cannot land on N allies at once. Pick ONE
            // recipient and hand it to the single-target road (CastOn), which owns
            // everything a claimed heal needs: the per-lap reach / LoS / full re-judge,
            // the LEFT hand lock with its carried-rank preemption, Loadout::Prepare's
            // left-hand yield, the claim, the stream cap. So AUTO and an explicit
            // heal rule cannot drift apart.
            //   * the pick is the LOWEST health fraction under the rule's own
            //     threshold, among the party, the player and the caster (a Self-delivery
            //     spell as target 0, any other delivery with his own FormID as the
            //     target, substrate S1 R2), each inside the heal's reach with line of sight (HealInReach
            //     plus PickAlly's 3 s trust of a recent Occluded);
            //   * a cast IN FLIGHT on the standing claim's recipient finishes first
            //     (D8): the pick stays on him until the engine is done;
            //   * between casts CastOn's hand lock decides: the same rule re-aims at
            //     the new lowest only once the incumbent's cast has FIRED (or the
            //     incumbent is lost -- dead, out of reach, full), so two allies
            //     trading the lowest slot never restart the claim before a cast lands;
            //   * nobody needs it -> this rule's standing claim is released, a
            //     transparent NoOp.
            // Out of combat, or with Harbinger absent, the fan / conc series below
            // stay exactly as they were (the direct road, D1, labelled).
            // COMBAT TABLE ONLY (MFO-B175 / MFO-B173): g_firingRule is a real rule index
            // only inside Fire(); the OOC Logistics caller reaches here with kNoRule. A
            // claim made there is unranked (it cannot preempt anything and anything
            // preempts it), is read by Logistics as "not acted", and the party-OOC
            // teardown would End it every service. Out of combat the heal stays on the
            // direct road below, as it always was (this note is also why
            // Actuation_internal.h's "reached only from Fire()" invariant holds again).
            if (!hostile && kind == CasterConsent::SpellKind::Heal && g_firingRule != kNoRule &&
                ComposedCast::ChooseHealRoad(a_follower, spell, nullptr) ==
                    ComposedCast::HealRoad::Claim) {
                NoteArchetypeRoad(a_follower, spell, ArchRoad::HealClaim);   // [archetype] probe (passive)
                const float ceiling = std::min(a_healThreshold, Vocab::kHealFull);
                // the caster is a candidate for EVERY delivery: a non-Self heal at him is a claim too (substrate S1 R2)
                // ... unless its self-flip claim FIRED but NEVER LANDED this fight (HealSelfFlipBarred): then his road is the
                // direct stream, which re-pins the pick on him, so he is left out
                const bool  selfOk  = spell->GetDelivery() == RE::MagicSystem::Delivery::kSelf ||
                                      !HealSelfFlipBarred(id, a_spellID);
                std::vector<RE::FormID> sightWant;
                RE::Actor* lowest   = nullptr;
                float      lowestHp = ceiling;   // strictly under the rule's ceiling
                int        outOfReach = 0;
                auto probe = [&](RE::Actor* m) {
                    if (!m || m->IsDead() || m->IsDisabled() || !m->Is3DLoaded()) return;
                    const float hp = Vocab::HealthPct(m);
                    if (hp >= lowestHp) return;
                    if (m == a_follower) {
                        if (!selfOk) return;
                    } else {
                        // The STANDING claim's recipient is judged for reach only (marth
                        // 2026-09-30b: line of sight never drops it, the heal waits charged).
                        // EITHER hand's standing claim (feat/mfo-perhand-heal).
                        bool incumbent = false;
                        for (const std::int32_t h : { APMFBridge::kApmfHandLeft, APMFBridge::kApmfHandRight })
                            incumbent = incumbent || (APMFBridge::GetHealCastSpell(id, h) == a_spellID &&
                                                      APMFBridge::GetHealCastTarget(id, h) == m->GetFormID());
                        // THE SHARED RADIUS TEST (WithinSharedRadius, with MaintainCompanion's release): the standing claim's
                        // recipient is kept out to radius + margin, a new one is named only inside radius (no flap at the edge).
                        if (!WithinSharedRadius(a_follower, m, incumbent)) return;
                        sightWant.push_back(m->GetFormID());
                        if (incumbent ? HealRecipientUnreachable(a_follower, m, spell)
                                      : (!HealInReach(a_follower, m, spell) ||
                            Sightline::CheckWithin(id, m->GetFormID(), kHealLosTrustSec, Sightline::Basis::Own) ==
                                Sightline::Verdict::Occluded)) {
                            ++outOfReach;
                            return;
                        }
                    }
                    lowestHp = hp; lowest = m;
                };
                // SEV-1 discipline: the lock-guarded FormID snapshot, never g_active (#4).
                if (auto snap = Followers::ActiveSnapshot())
                    for (const RE::FormID fid : *snap)
                        probe(RE::TESForm::LookupByID<RE::Actor>(fid));
                probe(RE::PlayerCharacter::GetSingleton());
                if (!sightWant.empty()) Sightline::Want(id, std::move(sightWant), Sightline::Basis::Own);

                // D8, PER HAND (feat/mfo-perhand-heal): a cast the engine is running on a
                // hand's recipient finishes before that hand serves anyone else. A DIFFERENT
                // lowest recipient no longer waits for it: CastOn's heal road gives him the
                // other hand (or, with no free hand, holds him without re-pointing the cast,
                // ResolveCastHand), and maintains the running claim meanwhile. With nobody
                // else below the ceiling, the running cast's recipient is this lap's pick.
                RE::Actor* pick = lowest;
                for (const std::size_t h : { kHandLeft, kHandRight }) {
                    if (pick) break;
                    const std::int32_t ah = h == kHandLeft ? APMFBridge::kApmfHandLeft : APMFBridge::kApmfHandRight;
                    if (APMFBridge::GetHealCastSpell(id, ah) == a_spellID &&
                        CastInFlightOnHand(a_follower, h, a_spellID, APMFBridge::GetHealCastProxy(id, ah))) {
                        const auto t = APMFBridge::GetHealCastTarget(id, ah);
                        pick = t == 0 ? a_follower : RE::TESForm::LookupByID<RE::Actor>(t);
                    }
                }
                // THE RULE ONLY STARTS A HEAL (ClickUp 86e3m36qr): a standing claim whose recipient is not full
                // yet stays this lap's pick although nobody is below the ceiling any more.
                if (!pick) pick = HealHeldRecipient(a_follower, a_spellID);
                if (!pick) {
                    ReleaseOwnHealClaim(a_follower, kHandLeft, a_spellID, "AUTO: nobody in reach needs this heal now");
                    ReleaseOwnHealClaim(a_follower, kHandRight, a_spellID, "AUTO: nobody in reach needs this heal now");
                    return { Result::NoOp,
                             outOfReach ? std::format("auto heal: {} in need, none in the spell's reach", outOfReach)
                                        : std::string("auto heal: nobody below threshold"),
                             true };
                }
                auto out = CastOn(a_follower, a_spellID, pick, /*a_rangeGate=*/false);
                out.reason = std::format("auto heal (lowest first) at {:08X}: {}", pick->GetFormID(), out.reason);
                return out;
            }

            // AUTO BENEFICIAL BUFF ON THE ANIMATED CLAIM ROAD: A SERIES, LOWEST HP FIRST
            // (feat/mfo-claim-road-summon-ally-rowless; Harbinger's brief: "an AUTO beneficial fan as N claims,
            // lowest HP first"). The heal series' shape (above) for a duration buff: one real cast with one
            // hand, so ONE recipient is picked and handed to the single-target road (CastOn -> its self / ally
            // buff fork, cast/BuffRoad.cpp), which owns the hand lock, the already-up transparency, the
            // never-fired bound and the claim. The fan below is the DIRECT road and stays for everything
            // else: out of combat, a summon, a hostile spell, an INSTANT beneficial spell (nothing an up-read
            // could see, so a series would re-claim its first recipient forever), a concentration spell, and
            // a world where the road is not a claim (Harbinger absent or older, rowApprox, aimed Light ...).
            //   * the road is judged for ANOTHER recipient (the player is the probe: an ally needs the
            //     strictest gate, the buff seats), so one lap never splits a party across two roads;
            //   * candidates: the party, the player and the caster, alive and loaded, inside the shared radius,
            //     an ally inside the spell's reach with line of sight (HealInReach is the reach+LoS test, not
            //     heal-only), and NOT already carrying the buff (BuffUpTransparent: the main-thread latch; a
            //     pending read skips the actor this lap, never a guess);
            //   * the pick is the LOWEST health fraction; the STANDING claim's recipient keeps the pick until
            //     its buff lands (BuffRefreshGate ends the claim), so two allies trading the lowest slot never
            //     restart the claim before a cast fires;
            //   * nobody needs it -> a transparent NoOp.
            if (!hostile && g_firingRule != kNoRule && kind == CasterConsent::SpellKind::Buff &&
                !SpellHealsHealth(spell) && spell->GetCastingType() != RE::MagicSystem::CastingType::kConcentration &&
                !IsSummonSpell(spell) && AuthoredDuration(spell) > 0.0f && Config::g_castSelf.load() &&
                ChooseBuffRoad(a_follower, spell, /*a_log=*/false, RE::PlayerCharacter::GetSingleton()) ==
                    BuffRoad::Claim) {
                const float radius  = Config::g_sharedRadius.load();
                const auto  selfPos = a_follower->GetPosition();
                RE::Actor*  pick    = nullptr;
                // ONE SERIES, ONE ROAD (review F1; marth 2026-10-05: "a self cast is valid if its needed, just
                // needs to be animated"): the caster is a candidate like any ally, and his own cast is an animated
                // claim (a kSelf buff at self, an aimed / touch / target-actor buff with his own FormID as the
                // target, driving Harbinger's self-flip proxy). Only a buff that cannot be animated at him (a
                // kTargetLocation non-placement buff, a rowApprox row: ChooseBuffRoad logs the `[buff] ... DIRECT road` reason) leaves him out, because his road
                // would be the direct self stream, which re-locks every lap and pins the pick on him all fight.
                const bool casterOk = ChooseBuffRoad(a_follower, spell, /*a_log=*/false, nullptr) == BuffRoad::Claim;
                if (!casterOk) {
                    // one deduped line per (caster, spell); ChooseBuffRoad's own `[buff]` line names the reason
                    static std::unordered_map<std::uint64_t, SelfClock::time_point> s_exclLog;
                    auto& last = s_exclLog[(static_cast<std::uint64_t>(id) << 32) | a_spellID];
                    const auto t = SelfClock::now();
                    if (std::chrono::duration<float>(t - last).count() >= 15.0f) {
                        last = t;
                        ChooseBuffRoad(a_follower, spell, /*a_log=*/true, nullptr);
                        spdlog::info("[buff] {:08X} {:08X}: caster excluded from the AUTO buff series (his own road is "
                                     "not a claim, see the reason above)", id, a_spellID);
                    }
                }
                // the standing claim's recipient (the LEFT lock of THIS spell), while it is still a member.
                // STICKY ONLY WHILE THE CLAIM IS LIVE (review F1): a lock alone also names a dead claim or a
                // direct-road lock, which would pin one recipient for a whole buff duration.
                if (const auto lk = g_castLock.find(id);
                    lk != g_castLock.end() && lk->second.hand[kHandLeft].spell == a_spellID &&
                    APMFBridge::IsOwnedCastActiveOnHand(id, APMFBridge::kApmfHandLeft) &&
                    CastLockClaimStamp(id, kHandLeft, a_spellID) != std::chrono::steady_clock::time_point{}) {
                    const RE::FormID held = lk->second.hand[kHandLeft].target;
                    auto* cur = held == 0 ? a_follower : RE::TESForm::LookupByID<RE::Actor>(held);
                    if (cur && (cur != a_follower || casterOk) && !cur->IsDead() && !cur->IsDisabled() && cur->Is3DLoaded() &&
                        (cur == a_follower || selfPos.GetDistance(cur->GetPosition()) <= radius))
                        pick = cur;
                }
                RE::Actor* low   = nullptr;
                float      lowHp = 2.0f;
                std::vector<RE::FormID> sightWant;
                auto probe = [&](RE::Actor* m) {
                    if (pick || !m || m->IsDead() || m->IsDisabled() || !m->Is3DLoaded()) return;
                    if (m == a_follower && !casterOk) return;
                    if (m != a_follower) {
                        if (selfPos.GetDistance(m->GetPosition()) > radius) return;
                        sightWant.push_back(m->GetFormID());
                        if (!HealInReach(a_follower, m, spell)) return;
                    }
                    const float hp = Vocab::HealthPct(m);
                    if (hp >= lowHp) return;
                    if (BuffUpTransparent(a_follower, spell, m == a_follower ? nullptr : m)) return;   // up, or read pending
                    lowHp = hp; low = m;
                };
                // SEV-1 discipline: the lock-guarded FormID snapshot, never g_active (#4).
                if (!pick) {
                    if (auto snap = Followers::ActiveSnapshot())
                        for (const RE::FormID fid : *snap)
                            probe(RE::TESForm::LookupByID<RE::Actor>(fid));
                    probe(RE::PlayerCharacter::GetSingleton());
                    probe(a_follower);   // the caster is one of N (a no-op when the snapshot held him)
                    if (!sightWant.empty()) Sightline::Want(id, std::move(sightWant), Sightline::Basis::Own);
                    pick = low;
                }
                if (!pick)
                    return { Result::NoOp, "auto buff: nobody in reach needs it (or the up-reads are pending)", true };
                // MFO-B230 R3-2: inside the series a landed buff's claim ends WITHOUT taking the spell back.
                struct SeriesScope { SeriesScope() { g_autoBuffSeries = true; } ~SeriesScope() { g_autoBuffSeries = false; } };
                Outcome out = [&] { SeriesScope scope; return CastOn(a_follower, a_spellID, pick, /*a_rangeGate=*/false); }();
                out.reason = std::format("auto buff (lowest first) at {:08X}: {}", pick->GetFormID(), out.reason);
                return out;
            }

            // AUTO HOSTILE ON THE ANIMATED CLAIM ROAD: A SERIES OF REAL CASTS, ONE FOE AT A TIME
            // (combat-substrate slice S1, R10; marth 2026-10-12: "AUTO on attack spells: one foe at a time,
            // animated", the way AUTO heals already work). The fan below put one CastSpellImmediate on EVERY foe
            // in one tick, which plays no animation (ENGINE_NOTES §0.8 / §0.13). The follower casts with one hand
            // at one target, so this picks ONE foe and hands it to the single-target road (CastOn), which owns
            // everything a claimed offense cast needs: the hand plan and lock with its carried-rank preemption, the
            // owned ch.8b claim (fire-and-forget) or the concentration claim, Loadout::Prepare, the magicka and
            // reserve gates, the line-of-sight and line-of-fire holds. So AUTO and an explicit cast_target rule
            // cannot drift apart.
            //   * the foes are HostileAutoFoes (own combat group, hostile, inside the chase radius, not already
            //     covered by a DoT of this spell), then those inside the spell's own range and not Occluded;
            //   * a foe the STANDING claim or lock for this spell already names keeps the pick (CastOn holds a
            //     different target off while its hand lock stands, so re-picking would only stall the lap); the
            //     lock is dropped by CastOn when the cast has fired, and the next lap picks the next foe;
            //   * otherwise the NEAREST foe (the one the follower is most likely already facing);
            //   * nobody to hit -> a transparent NoOp, exactly as the fan returned.
            // Combat table only (g_firingRule: the claim needs the fight's controller and a ranked lock), a
            // non-Self delivery (a Self-delivery offense spell, a cloak, has no foe to aim at: it keeps the fan and
            // the UNANIMATED line), and Harbinger's claim road in use. Out of combat, with Harbinger absent or the
            // claim road switched off, the fan below is the documented direct degrade, labelled.
            if (hostile && g_firingRule != kNoRule && spell->GetDelivery() != RE::MagicSystem::Delivery::kSelf &&
                a_follower->GetActorRuntimeData().combatController &&
                APMFBridge::Available() && APMFBridge::OffenseCastClaimSupported() && Config::g_apmfCast.load() &&
                !Config::g_legacyCastHybrid.load() && Config::g_equipToCast.load()) {
                const auto foes = HostileAutoFoes(a_follower, spell, /*a_concSelf=*/false);
                if (foes.empty())
                    return { Result::NoOp, "auto-cast: no enemies in range", true };
                Sightline::Want(id, foes, Sightline::Basis::Own);
                const float range   = spell->GetRange();   // 0 = unset: fails open, as CastOn's own range gate
                const auto  selfPos = a_follower->GetPosition();
                auto usable = [&](RE::Actor* foe) {
                    if (!foe) return false;
                    if (range > 0.0f && selfPos.GetDistance(foe->GetPosition()) > range) return false;
                    return Sightline::Check(id, foe->GetFormID(), Sightline::Basis::Own) != Sightline::Verdict::Occluded;
                };
                RE::Actor* pick = nullptr;
                // the standing claim's foe: the lock of THIS spell on either hand, while he is still a candidate
                if (const auto lk = g_castLock.find(id); lk != g_castLock.end()) {
                    for (const std::size_t h : { kHandLeft, kHandRight }) {
                        const auto& l = lk->second.hand[h];
                        if (pick || l.spell != a_spellID || l.target == 0) continue;
                        if (std::find(foes.begin(), foes.end(), l.target) == foes.end()) continue;
                        if (auto* cur = RE::TESForm::LookupByID<RE::Actor>(l.target); usable(cur)) pick = cur;
                    }
                }
                if (!pick) {
                    float best = std::numeric_limits<float>::max();
                    for (const RE::FormID fid : foes) {
                        auto* foe = RE::TESForm::LookupByID<RE::Actor>(fid);
                        if (!usable(foe)) continue;
                        const float d = selfPos.GetDistance(foe->GetPosition());
                        if (d < best) { best = d; pick = foe; }
                    }
                }
                if (!pick)
                    return { Result::NoOp, "auto hostile: no enemy in the spell's range and sight", true };
                auto out = CastOn(a_follower, a_spellID, pick, /*a_rangeGate=*/true);
                out.reason = std::format("auto hostile (one foe at a time) at {:08X}: {}", pick->GetFormID(), out.reason);
                return out;
            }

            // AUTO ALLY-HEAL, CONCENTRATION -> SEQUENTIAL MOST-HURT (marth). A
            // concentration heal starts an ENGINE channel on the follower's caster,
            // and one caster sustains only ONE channel at a time -- so AUTO cannot fan
            // a concentration heal to N allies. Pick the SINGLE most-hurt hurt member
            // below the threshold (player OR teammate OR self) and serve THAT one via
            // the safe single-target path (CastTargetDirect proxy / CastSelfDirect for
            // self) -- owner-keyed slot, InterruptCast on release, all hardening
            // intact. When that recipient tops off (heal-full RELEASE, slot frees), the
            // next-most-hurt is served next tick, so over a few seconds every hurt ally
            // is topped. This runs EVERY service tick with NO g_autoCast cooldown gate:
            // the stream self-paces at ~1 s and must refresh each tick or it goes
            // stale. (FF/instant heals and non-heal buffs still fan below -- an instant
            // apply has no channel, so N targets at once is fine.) The 99.95% boundary
            // (Vocab::kHealFull) means a topped-off member is not re-selected.
            if (!hostile &&
                spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration &&
                ((kind == CasterConsent::SpellKind::Heal) || SpellHealsHealth(spell))) {
                // HYSTERESIS (anti-oscillation): committing to ONE recipient per beat
                // and re-picking the lowest-HP each tick would THRASH between two
                // similarly-hurt allies -- each ~1 s beat heals one a few HP above the
                // other, flipping the pick and dispel+interrupt+re-casting the channel
                // every second. So STICK with the follower's current heal recipient
                // while it is still below the ceiling, and only SWITCH when it tops off
                // OR another member is more than kHealSwitchMargin (15%) more hurt (a
                // critical drop worth interrupting for). Finish one, then the next.
                constexpr float kHealSwitchMargin = 0.15f;
                const float radius  = Config::g_sharedRadius.load();
                const float ceiling = std::min(a_healThreshold, Vocab::kHealFull);
                const auto  selfPos = a_follower->GetPosition();
                RE::Actor*  neediest = nullptr;
                float       lowest   = ceiling;   // only members strictly under the ceiling
                // NORMAL REACH (fix/mfo-can-act, marth 2026-09-29): a heal on someone
                // else reaches only as far as the player's own cast of the spell, with
                // line of sight (HealInReach) -- not the whole fSharedRadius with none.
                // The radius stays the outer party bound. Candidates are Want()ed so
                // the LoS cache is warm next lap (Unknown passes, as everywhere).
                std::vector<RE::FormID> sightWant;
                auto probe = [&](RE::Actor* m) {
                    if (!m || m->IsDead() || m->IsDisabled() || !m->Is3DLoaded()) return;
                    if (selfPos.GetDistance(m->GetPosition()) > radius) return;
                    if (m != a_follower) {
                        sightWant.push_back(m->GetFormID());
                        if (!HealInReach(a_follower, m, spell)) return;
                    }
                    const float hp = Vocab::HealthPct(m);
                    if (hp < lowest) { lowest = hp; neediest = m; }
                };
                // SEV-1: iterate the lock-guarded FormID snapshot, not the live
                // g_active handle vector -- a concurrent Followers::Refresh can
                // reallocate it under this worker read (#4). See Sightline/CasterConsent.
                if (auto snap = Followers::ActiveSnapshot())
                    for (const RE::FormID fid : *snap)
                        probe(RE::TESForm::LookupByID<RE::Actor>(fid));
                probe(RE::PlayerCharacter::GetSingleton());
                if (!sightWant.empty()) Sightline::Want(id, std::move(sightWant), Sightline::Basis::Own);
                // Prefer the CURRENT stream's recipient if it is still hurt and no one
                // else is dramatically worse (the hysteresis above) -- and still in
                // reach (fix/mfo-can-act).
                RE::Actor* target = neediest;
                if (auto it = g_targetCast.find(id);
                    it != g_targetCast.end() && it->second.spell == a_spellID) {
                    if (auto* cur = RE::TESForm::LookupByID<RE::Actor>(it->second.target);
                        cur && !cur->IsDead() && Vocab::HealthPct(cur) < ceiling &&
                        HealInReach(a_follower, cur, spell) &&
                        (!neediest || Vocab::HealthPct(cur) - lowest <= kHealSwitchMargin))
                        target = cur;   // keep serving the current recipient
                }
                if (!target)
                    return { Result::NoOp, "auto conc-heal: nobody below threshold", true };
                // Task 3 (feat/mfo-cast-port): forward THIS firing rule's own
                // heal-below ceiling to the APMF-claimed path as a whole-percent
                // stop threshold (APMF_API::MakeStopPct) -- the ONE call site in
                // the tree where a real per-gambit heal threshold is in scope at
                // a CastSelfDirect/CastTargetDirect call (every other caller has
                // no numeric threshold and passes the default 0, i.e. "stop at
                // full"). `ceiling` is already clamped to Vocab::kHealFull above,
                // so a rule with no health-below condition (ceiling == 1.0, the
                // "Always -> Heal (Auto)" default) rounds to 100 -- same
                // full-restoration behaviour as passing 0.
                const std::uint32_t stopPct =
                    static_cast<std::uint32_t>(std::clamp(ceiling, 0.0f, 1.0f) * 100.0f + 0.5f);
                // SUBSTRATE PENDING LATCH (slice S3, review F2 on 733c20cc): out of combat, no concentration stream
                // starts beside a standing substrate pair (its controller would open the concentration claim branch).
                if (g_firingRule == kNoRule && APMFBridge::SubstrateCastPending(a_follower->GetFormID()))
                    return { Result::NoOp, "auto conc-heal: a substrate cast is pending for this follower", true };
                const auto r = (target == a_follower)
                                   ? CastSelfDirect(a_follower, spell, stopPct)
                                   : CastTargetDirect(a_follower, spell, target, stopPct);
                switch (r) {
                case SelfCast::Applied:   return { Result::Fired, "auto conc-heal (most-hurt served)" };
                case SelfCast::Refreshed: return { Result::NoOp,  "auto conc-heal (paced)", true };
                // Fable SEV-2 (2026-09-06): the SHIPPED DEFAULT rule ("Always ->
                // Heal (Auto)") reached this switch with a Held folded into
                // Applied and reported `[eval] fired: auto conc-heal (most-hurt
                // served)` for a spell that was never delivered -- and bought the
                // Scheduler's suppression window on that no-op. CastAuto has no
                // ResolveCastHand/HandFree/HoldCastLock gate of its own, so the
                // hold is fully reachable here; this is the site the field
                // configuration under diagnosis (AUTO heal + a kSelf heal) hits.
                // Transparent NoOp with its OWN label: nothing fired, the rules
                // below this one get their tick, and no lock is stamped.
                case SelfCast::Held:      return { Result::NoOp,
                                                   "auto conc-heal (held off -- another heal owns the claim)",
                                                   true };
                default:                  return { Result::NoOp,  "auto conc-heal (declined)", true };
                }
            }

            // NOTE (marth, verified in the field): AUTO does NOT collapse a
            // self-delivery spell to the caster. MFO applies effects DIRECTLY to
            // the target actor (ApplyEffectFromTo -> CastSpellImmediate on that
            // actor), bypassing the engine's delivery system entirely -- the same
            // way act.cast_player already lands a self-delivery Candlelight on the
            // PLAYER. So the spell's authored delivery does NOT limit who MFO can
            // place the effect on: a beneficial spell fans to the WHOLE PARTY
            // (every teammate + the player who needs it, the caster included as
            // one of N), each via the direct applier. There is no delivery gate.

            // PACING: one broadcast per fCastCooldown per follower. The rule keeps
            // winning every tick; between cooldowns AUTO is a TRANSPARENT NoOp so
            // lower rules can still run.
            const auto  now      = SelfClock::now();
            const float interval = std::max(1.0f, Config::g_castCooldown.load());
            if (auto it = g_autoCast.find(id); it != g_autoCast.end() &&
                std::chrono::duration<float>(now - it->second).count() < interval)
                return { Result::NoOp, "auto-cast cooling down", true };

            // fix #3/#6: BENEFICIAL DURATION recast suppression -- ADDITIVE to the
            // fCastCooldown pace above, NOT a replacement. A beneficial buff with an
            // authored duration (a light, ward, fortify) must not re-fire until it
            // is near its own real expiry, so even a light that never registers as
            // "already active" (the Magelight spam) is held off, on a jittered/human
            // beat. HOSTILE spells, INSTANT beneficial spells (authoredDuration 0,
            // e.g. instant heals) and CONCENTRATION streams (Healing Hands) are NOT
            // suppressed here -- they re-fire on demand.
            const bool concentration =
                spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
            const float authoredDur  = AuthoredDuration(spell);
            const bool  suppressible = !hostile && !concentration && authoredDur > 0.0f;
            const auto  recastKey    = RecastKey(id, a_spellID);
            if (suppressible) {
                if (auto it = g_beneficialRecast.find(recastKey); it != g_beneficialRecast.end() &&
                    std::chrono::duration<float>(now - it->second.lastCast).count() < it->second.windowSec)
                    return { Result::NoOp, "beneficial recast suppressed (buff still up)", true };
            }

            // Running magicka budget on the WORKER (the real deducts are posted to
            // main and have not run yet): read once, subtract each planned cast,
            // and STOP the moment the next cast would breach the reserve floor or
            // empty the pool. §5.3 -- competence is not permission.
            auto* avo = a_follower->AsActorValueOwner();
            if (!avo) return { Result::FailedOther, "no magicka pool", true };
            float       budget  = avo->GetActorValue(RE::ActorValue::kMagicka);
            const float cost    = CostParity::GateCost(a_follower, spell);
            const float reserve = Config::g_magickaReserve.load();
            const float mx      = avo->GetPermanentActorValue(RE::ActorValue::kMagicka) +
                a_follower->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary,
                                                  RE::ActorValue::kMagicka);
            const float floor   = (reserve > 0.0f && mx > 0.0f) ? reserve * mx : 0.0f;
            // F-a: the budget check and deduct use the SAME per-target bill as the real
            // deduct (cost x chargeSec, M2), so a reserve floor holds on a long fan.
            auto affordable = [&](float a_sec) { return cost * a_sec <= budget && (budget - cost * a_sec) >= floor; };

            // AUTO-fan budget honesty (SEV-3): a CONCENTRATION + Self spell fanned
            // to a NON-caster is SILENTLY SKIPPED by ApplyEffectFromTo (it would leak
            // a ConcProxy slot AUTO cannot later FREE -- see its comment), so the
            // ONLY target such a spell can actually land on under AUTO is the caster
            // himself. Pre-FILTER those dead targets out during enumeration (below),
            // alongside the SpellHealsHealth heal-gate, so fired/budget count REAL
            // applications and never charge for a target the apply drops on the floor.
            const bool concSelf =
                spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration &&
                spell->GetDelivery()    == RE::MagicSystem::Delivery::kSelf;

            // SUMMONS ARE NEVER FANNED OUT (fix/mfo-summon-no-fanout). A summon
            // effect only ever conjures for its own caster, so the fan-out below
            // (one CastSpellImmediate per ally + the player, all in one tick)
            // conjured N creatures on the caster at once -- the lead for the
            // Serana freeze. A spell with a Summon Creature effect is cast ONCE,
            // by the caster, on the same direct road (ApplyEffectFromTo). Bound
            // weapons (kBoundWeapon) and Reanimate (kReanimate) are other
            // archetypes and never match. (fix/mfo-summon-oneshot: both gambit
            // dispatchers now send every summon to CastSummonOnce BEFORE they
            // reach CastAuto; this is the same single path, kept so no future
            // CastAuto caller can fan a summon out.)
            // (feat/mfo-claim-road-summon-ally-rowless) In combat, with the animated buff claim road
            // chosen for it (cast/BuffRoad.cpp), the summon is that road's claim, via CastOn's self fork.
            if (IsSummonSpell(spell)) {
                if (g_firingRule != kNoRule && Config::g_castSelf.load() &&
                    ChooseBuffRoad(a_follower, spell, /*a_log=*/true) == BuffRoad::Claim)
                    return CastOn(a_follower, a_spellID, a_follower, /*a_rangeGate=*/false);
                return CastSummonOnce(a_follower, spell, -1, "auto", "auto", g_firingSummonWant);   // 86e3e89w7: the firing row's count (1 outside Fire())
            }

            // ENUMERATE the inferred set (worker-safe reads, same context/precedent
            // as Evaluator::PickFoe / PickAlly which run on this same tick). F1:
            // collect FormIDs, NEVER raw Actor* -- the fan-out below runs AFTER the
            // combat-group read-lock releases, and a stored pointer could dangle if
            // the main thread tears the actor down in that window (UAF). Every
            // post-lock use is FormID-only (LookupByID at apply time).
            std::vector<RE::FormID> targets;
            float radius = 0.0f;
            int   outOfReach = 0;   // fix/mfo-can-act: hurt allies a heal could not reach
            if (hostile) {
                radius = Confidence::ChaseRadius(a_follower);
                targets = HostileAutoFoes(a_follower, spell, concSelf);
                // F7: warm the LoS cache for the foes we will try to hit, so the
                // apply loop's Sightline::Check stops being fail-open Unknown
                // forever (the verdict lands a frame later; walls do not move).
                if (!targets.empty()) Sightline::Want(id, targets, Sightline::Basis::Own);
            } else {
                // WHOLE PARTY: every active follower + the player within range who
                // NEEDS it -- the CASTER INCLUDED (he is one of N, so a self-buff
                // like Candlelight still lights him too). The already-active guard
                // in ApplyEffectFromTo skips anyone who already has the effect; a
                // health-restoring spell is filtered PER TARGET to the firing rule's
                // HP threshold below (#2). No delivery gate.
                radius = Config::g_sharedRadius.load();
                const auto selfPos = a_follower->GetPosition();
                // Field #2: drive the per-target need gate off the SPELL'S EFFECTS,
                // not solely ClassifySpell. A restore-health spell the classifier
                // does not tag kHeal was bypassing the gate and fanning to the whole
                // party -- a full-HP player got healed because a DIFFERENT ally was
                // hurt. Treat the spell as a heal if EITHER classified Heal OR it
                // carries any heal effect, so ANY health-restoring spell heals only
                // those who actually need it (player and followers alike, below).
                const bool heal = (kind == CasterConsent::SpellKind::Heal) ||
                                  SpellHealsHealth(spell);
                // NORMAL REACH for a HEAL on someone else (fix/mfo-can-act, marth
                // 2026-09-29): HealInReach, the radius stays the outer bound; a
                // non-heal buff (Candlelight) keeps the radius alone. Want()ed below.
                std::vector<RE::FormID> sightWant;
                auto consider = [&](RE::Actor* ally) {
                    if (!ally) return;
                    // SEV-3: a conc-Self spell only lands on the caster under AUTO
                    // (ApplyEffectFromTo drops it for anyone else), so never enumerate
                    // another ally for it -- that keeps fired/budget honest below.
                    if (concSelf && ally != a_follower) return;
                    if (ally->IsDead() || ally->IsDisabled() || !ally->Is3DLoaded()) return;
                    if (selfPos.GetDistance(ally->GetPosition()) > radius) return;
                    // #2: heal only allies whose status matches the FIRING gambit's
                    // own condition, not everyone below full. a_healThreshold is the
                    // firing rule's health-below fraction (1.0 = the old blanket
                    // "anyone below full" when the rule carries no health gate, e.g.
                    // "Always -> Heal (Auto)" or the Logistics caller's default). A
                    // "Self: Health < 30% -> Heal (Auto)" rule thus heals only allies
                    // under 30%. Non-heal buffs skip this entirely (heal==false), so
                    // Candlelight still fans to the whole party.
                    // HEAL boundary fix: clamp the TOP so a 100% heal threshold means
                    // STRICTLY below full -- a topped-off ally (>= 99.95%) is skipped,
                    // else the fan re-heals a full party forever (see Vocab::kHealFull).
                    if (heal && Vocab::HealthPct(ally) >= std::min(a_healThreshold, Vocab::kHealFull)) return;
                    if (heal && ally != a_follower) {
                        sightWant.push_back(ally->GetFormID());
                        if (!HealInReach(a_follower, ally, spell)) { ++outOfReach; return; }
                    }
                    // F2/F3: skip anyone already carrying a duration buff from
                    // this spell (an instant heal leaves no effect and re-fires),
                    // so an all-covered party fans to nobody -> transparent NoOp.
                    if (!ShouldApplyTo(ally, spell, false)) return;
                    targets.push_back(ally->GetFormID());
                };
                // SEV-1: read the lock-guarded FormID SNAPSHOT, never the live
                // g_active handle vector -- a concurrent Followers::Refresh (death/
                // loot sink on another job worker) can reallocate it under us (#4).
                // Matches Sightline/CasterConsent's off-domain read pattern.
                if (auto snap = Followers::ActiveSnapshot())
                    for (const RE::FormID fid : *snap)
                        consider(RE::TESForm::LookupByID<RE::Actor>(fid));
                consider(RE::PlayerCharacter::GetSingleton());
                if (!sightWant.empty()) Sightline::Want(id, std::move(sightWant), Sightline::Basis::Own);
            }

            if (targets.empty())
                return { Result::NoOp,
                         hostile ? "auto-cast: no enemies in range"
                         : outOfReach ? std::format("auto-cast: {} in need, none in the spell's reach", outOfReach)
                                      : std::string("auto-cast: nobody needs it"),
                         true };

            // THE SUBSTRATE ROAD, OUT OF COMBAT (bSubstrateCasts, substrate round R3 = slice S3; cast/SubstrateRoad.cpp).
            // A real cast is ONE cast at ONE recipient, so the beneficial fan becomes a series (the combat claim
            // series' shape): the candidates are tried in NEED order -- a heal by lowest health fraction, anything
            // else in the set's order (the party snapshot, then the player) -- and the first one the road can serve
            // gets this lap's pair. A recipient out of reach or still paced is passed over (Skipped), so one
            // unservable ally never starves the rest (review F4 on 733c20cc); a follower-wide no (Refused: the
            // latch, sneaking, magicka, Prepare, Harbinger's refusal) ends the lap. The next lap, after the
            // fCastCooldown pace, serves whoever still needs it. The jittered recast window is NOT armed on this road (g_subPace
            // paces it per recipient and fire-aware). NotTaken for EVERY candidate = the fan below,
            // unchanged; any other mix is a transparent no-cast, never the fan beside the road. Hostile (round R4)
            // and concentration (slice S5) never ask; nor does the combat table (g_firingRule).
            if (!hostile && !concentration && g_firingRule == kNoRule && Config::g_substrateCasts.load()) {
                const bool healSet = kind == CasterConsent::SpellKind::Heal || SpellHealsHealth(spell);
                std::vector<std::pair<float, RE::Actor*>> order;
                for (const auto tgtID : targets)
                    if (auto* a = RE::TESForm::LookupByID<RE::Actor>(tgtID))
                        order.emplace_back(healSet ? Vocab::HealthPct(a)
                                           // a non-heal recipient whose last window closed UNFIRED goes first
                                           : SubstrateLastWindowUnfired(id, a_spellID, tgtID) ? -1.0f : 0.0f, a);
                std::stable_sort(order.begin(), order.end(),
                                 [](const auto& x, const auto& y) { return x.first < y.first; });
                bool allNotTaken = !order.empty();
                for (const auto& [hp, cand] : order) {
                    const auto r = TrySubstrateCast(a_follower, spell, cand, /*a_oocTable=*/true, "ooc-auto");
                    if (r == SubstrateTry::NotTaken) continue;
                    allNotTaken = false;
                    if (r == SubstrateTry::Skipped) continue;                 // this recipient only: try the next
                    if (r == SubstrateTry::Refused)
                        return { Result::NoOp, "auto: substrate cast not filed this lap (pending / sneaking / magicka / "
                                               "Prepare / refused)", true };
                    // Filed
                    g_autoCast[id] = now;
                    // No g_beneficialRecast here: a filed pair may close UNFIRED, and a follower+spell window would then
                    // starve the recipient a whole lap. The per-recipient, fire-aware g_subPace paces this road.
                    spdlog::info("[cast] {:08X} {} AUTO BENEFICIAL {} ({:08X}) -> {:08X} -- substrate claim filed "
                                 "(one of {} in need; road=substrate-claim)",
                                 id, a_follower->GetName() ? a_follower->GetName() : "?",
                                 spell->GetName() ? spell->GetName() : "?", a_spellID, cand->GetFormID(),
                                 targets.size());
                    return { Result::Fired, "auto: substrate claim filed" };
                }
                if (!allNotTaken)
                    return { Result::NoOp, "auto: no recipient the substrate road can serve this lap (reach / pacing)", true };
            }

            // THE DIRECT FAN IS THE UNANIMATED RESIDUE (substrate S1): every cast below is a CastSpellImmediate with no
            // hand animation. Combat table only (the helper is a no-op off it); one line per (follower, spell).
            // anim-residue plan A1: a non-heal beneficial fan whose only missing gate is his own controller (a party fight, own combat
            // off) is HELD, not fanned unanimated (cast/PartyGap.cpp). The player is the probe recipient, as in the claim series above.
            // Transparent, asked again every lap. Heals and hostile fans are never held here (the reader answers false for them); an AUTO
            // concentration fan has no claim even with a controller (until A4), so it is not "only the controller" and is not held.
            if (!hostile && !concentration && HoldOwnControllerOnlyGap(a_follower, spell, RE::PlayerCharacter::GetSingleton(), "auto-fan"))
                return { Result::NoOp, "auto buff held: party fight, no combat controller (animated road only)", true };
            if (g_firingRule != kNoRule) {
                // the reasons that ask the road choosers use the Why form: gate + rate limit first (review SEV-4)
                if (hostile && spell->GetDelivery() == RE::MagicSystem::Delivery::kSelf)
                    NoteUnanimatedRoad(a_follower, "auto-fan", spell,
                                       "a Self-delivery offense spell has no foe to aim at: AUTO fans its effect onto each foe");
                else if (hostile)
                    NoteUnanimatedRoadWhy(a_follower, "auto-fan", spell, nullptr);
                else if (concentration)
                    NoteUnanimatedRoad(a_follower, "auto-fan", spell,
                                       "AUTO fans a concentration spell that is not a heal (no claim series for it)");
                else if (authoredDur <= 0.0f)
                    NoteUnanimatedRoad(a_follower, "auto-fan", spell,
                                       "AUTO fans an instant beneficial spell (the claim series needs a duration to read back)");
                else
                    NoteUnanimatedRoadWhy(a_follower, "auto-fan", spell, RE::PlayerCharacter::GetSingleton());
            }

            int fired = 0, skipped = 0;
            const auto share = std::make_shared<CostParity::FanShare>();   // read and written on MAIN only
            for (const auto tgtID : targets) {
                if (hostile && Sightline::Check(id, tgtID, Sightline::Basis::Own) == Sightline::Verdict::Occluded) {
                    ++skipped; continue;                    // no line of sight -- fail-open on Unknown
                }
                const bool isConc = spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
                const float chargeSec = isConc
                    ? ConcFanChargeSec(id, tgtID, a_spellID,
                                       CasterConsent::ClassifySpell(spell) == CasterConsent::SpellKind::Heal
                                           ? kConcHealCap : kConcUtilityHold, interval, now)
                    : 1.0f;
                if (!affordable(chargeSec)) { ++skipped; break; }   // insufficient magicka -> stop the fan-out
                ApplyEffectFromTo(id, tgtID, a_spellID, hostile, chargeSec, share);
                budget -= cost * chargeSec;
                ++fired;
            }

            if (fired == 0)
                return { Result::NoOp, "auto-cast: all targets skipped (magicka/LoS)", true };
            g_autoCast[id] = now;
            // fix #3/#6: a beneficial duration buff just landed -- arm its jittered
            // recast window so it is not re-fired until near real expiry.
            if (suppressible)
                g_beneficialRecast[recastKey] = { now, JitteredRecastWindow(authoredDur) };
            spdlog::info("[cast] {:08X} {} AUTO {} {} ({:08X}) -- fanned to {} target(s), {} skipped "
                         "(radius {:.0f}, cost {:.0f} each){}",
                         id, a_follower->GetName() ? a_follower->GetName() : "?",
                         hostile ? "HOSTILE" : "BENEFICIAL",
                         spell->GetName() ? spell->GetName() : "?", a_spellID,
                         fired, skipped, radius, cost,
                         outOfReach ? std::format(", {} out of reach", outOfReach) : std::string{});
            return { Result::Fired, "auto-cast fan-out" };
    }
}
