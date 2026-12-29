#pragma once
#include "PCH.h"
#include "Evaluator.h"
#include "CostParity.h"   // re-exported: other subsystems price spells through it (Price / GateCost)

// Actuation. DESIGN.md §4.5 Tier A. The ONLY module that mutates actor state.
// Main thread only.

namespace MFO::Actuation {

    enum class Result : std::uint8_t {
        Fired,          // the action executed
        NoOp,           // deliberately nothing. A BLANK reason means truly nothing
                        // (act.wait, no rule matched); a non-blank reason is a
                        // decision MFO made and IS logged on transition.
        FailedSkill,    // the follower could not afford/execute it -> fall through
        FailedOther,
    };

    struct Outcome {
        Result      result = Result::NoOp;
        std::string reason;   // for the board / log when it did not fire

        // THE OUTCOME TAXONOMY (GAMBIT_FLOWS §2). `transparent` marks an outcome
        // the combat scan may fall PAST to try the rules below -- the dividing
        // line is activity vs state:
        //   TRANSPARENT: the rule's goal already holds (equip "already holding
        //     that category"), or it provably cannot run this tick (insufficient
        //     magicka, reserve floor, no weapon carried, no potion, cast
        //     cooldown, two-handed debounce, gear debt). A window, not a wall.
        //   OPAQUE (false): the outcome IS an ongoing activity that legitimately
        //     occupies the tick -- act.wait (the authored suppress idiom),
        //     attack "already on that target" (FFXII: lines below an active
        //     Attack never run), and the cast-grace hold (the wait IS the cast
        //     happening; firing lower rules mid-grace re-opens the §0.6
        //     confound). Fired outcomes are opaque by definition.
        // Defaults false so any path that forgets to tag stays a wall -- the
        // pre-fall-through behaviour, safe in direction.
        bool        transparent = false;
        // Card G9: a Fired outcome that only STARTED the action (the power attack's "closing to melee" leg: the
        // target latch is committed, the swing has not happened). A per-rule cooldown does not start on it
        // (Scheduler.cpp), or the swing it was closing for would itself be cooled out. False everywhere else.
        bool        approach = false;
    };

    // Execute a chosen action on a follower. Returns what happened so the
    // scheduler can suppress on a real Fire and record a reason on a failure
    // (§5.3 -- a rule that could not run says why, it is not silent).
    Outcome Fire(RE::Actor* a_follower, const Eval::Choice& a_choice);

    // ── HAND INDICES ────────────────────────────────────────────────────────
    // 0 = left, 1 = right, everywhere in the Actuation family (the per-hand cast
    // lock's two slots, CastInFlightOnHand's `a_hand`). MOVED here from
    // Actuation_internal.h (2026-09-09) with its enumerators and values unchanged; named HandIndex (MFO-B10) --
    // it now has to be nameable from ComposedCast.cpp, which is NOT one of the
    // three Actuation TUs and so may not include that internal header. The same
    // numbering as RE::Actor::SlotTypes::kLeftHand/kRightHand, deliberately: the
    // array index is what CastInFlightOnHand ultimately reads.
    enum HandIndex : std::size_t { kHandLeft = 0, kHandRight = 1, kHandCount = 2 };

    // ── "THE ENGINE STARTED THIS CAST AND HAS NOT FINISHED IT" ───────────────
    // THE one definition of in-flight in this codebase (F8, 2026-09-08). True
    // when the follower's own MagicCaster for `a_hand` is in a live cast state
    // AND the spell it currently has selected is `a_spell` -- or `a_proxy`, the
    // delivery-flip form APMF minted for that claim, since a proxied claim never
    // has the original spell selected. Read straight off the actor's already-built
    // caster array: no virtual call, no allocation, safe from the job worker.
    // Full reasoning, symbol verification and the state table live on the
    // DEFINITION in Actuation_Hands.cpp -- read it there, it was not copied here.
    //
    // PUBLIC since 2026-09-09 (it was file-local to Actuation_Hands.cpp): the heal
    // claim path lives in ComposedCast.cpp and needs exactly this question
    // answered before it releases an incumbent claim. A SECOND liveness test was
    // the alternative and is explicitly refused -- one definition, one answer.
    bool CastInFlightOnHand(RE::Actor* a_follower, std::size_t a_hand,
                            RE::FormID a_spell, RE::FormID a_proxy);

    // CHARGED AND WAITING (field 2026-09-30): CastInFlightOnHand's own reads (spell or
    // proxy selected, caster built) AND the caster is in MagicCaster::State::kReady,
    // the fork's state 3, which Harbinger's census names "Charged" (CastObserve.cpp
    // CasterStateName). A spell the engine has fully charged and is HOLDING, not yet
    // casting and not concluding. An offense charge held on an unsighted foe sits
    // here for as long as the claim stands, and CastInFlightOnHand alone calls that
    // "in flight". Racy plain loads, same as CastInFlightOnHand (definition in
    // cast/Hands.cpp). Worker-safe.
    bool CastChargedWaitingOnHand(RE::Actor* a_follower, std::size_t a_hand,
                                  RE::FormID a_spell, RE::FormID a_proxy);

    // WHEN THE CAST LOCK ON `a_hand` CLAIMED `a_spell` (MFO-B190): the lock's
    // `lastSeen`, which a refresh in flight and a heal repair lap never re-stamp, so
    // it is the claim's start. Returns the clock epoch (time_point{}) when the hand
    // has no lock for that spell (the direct roads hold none). Worker-serial, no
    // lock, like every cast-lock reader (#4); ComposedCast's [cfc] watch is the
    // caller and runs on the same worker.
    // A standing cast claim on that hand for a_spell (lock names the source spell AND Harbinger's claim stands); a_target = its target
    // (the follower for a self claim). cast/CastOn.cpp. Worker-serial, like CastLockClaimStamp.
    bool CastClaimStandingOnHand(RE::FormID a_follower, std::size_t a_hand, RE::FormID a_spell, RE::FormID& a_target);
    std::chrono::steady_clock::time_point CastLockClaimStamp(RE::FormID a_follower, std::size_t a_hand,
                                                             RE::FormID a_spell);

    // What one hand has out of a_spell, for a caller that owns a gambit rank (scheduler/ExploitRow.cpp). cast/CastOn.cpp. Worker-serial.
    struct CastOut {
        int        rule = -1;         // the rank that owns the hand's cast lock naming a_spell; -1 = no lock names it
        RE::FormID target = 0;        // the lock's recipient (the follower for a self cast)
        bool       claim = false;     // Harbinger's claim behind that lock stands (CastClaimStandingOnHand)
        bool       casting = false;   // his caster is in a live cast state with it (CastInFlightOnHand, the proxy included)
        std::int64_t firedMs = -1;    // ms since the claim last fired (observed, newer than the lock's claim stamp); -1 = not yet
    };
    [[nodiscard]] CastOut CastOutOnHand(RE::Actor* a_follower, std::size_t a_hand, RE::FormID a_spell);
    // Release what rank a_rule holds with a_spell: the hand's offense claim, its [cfc] watch and its cast lock (the road the in-flight refresh's own
    // releases take in cast/CastOn.cpp). Both hands of a dual claim. A lock another rank owns is not touched. Worker-serial.
    // Called only for a choice that carries Eval::Choice::displaces (act.exploit), at the last moment before that choice acts.
    void ReleaseRuleCast(RE::FormID a_follower, RE::FormID a_spell, int a_rule);
    // ASK BEFORE DISPLACING, for the same callers: why a_spell would be refused at a_target although it cannot take the place of a_displaces yet
    // (CastOn's never-started hold; Harbinger's dry run on the hand rank a_rule holds). nullptr = nothing known against it. Read only.
    [[nodiscard]] const char* DisplaceRefusal(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_target, RE::FormID a_displaces, int a_rule);

    // Drop the LEFT cast lock IF it names `a_spell` (MFO-B179): the twin of
    // ReleaseOwnHealClaim's own lock clear for a caller that has already ended the
    // claim through ComposedCast::End and cannot reach the ledger. Idempotent. The
    // right hand's lock is never touched. Worker-serial (#4).
    void ClearLeftCastLockIf(RE::FormID a_follower, RE::FormID a_spell);

    // End EVERY hand's heal claim (feat/mfo-perhand-heal) and drop each hand's lock that
    // names it, logging each per-hand end once ([heal-hand]). ComposedCast::ChooseHealRoad's
    // road switch (kill switch / controller gone) is the caller. Worker-serial (#4).
    void ReleaseHealClaimsAllHands(RE::FormID a_follower, const char* a_why);
    // SELF-FLIP "FIRED BUT NEVER LANDED" bound (substrate S1 review F1, cast/HealObs.cpp): true once a non-Self-delivery heal
    // claimed at its own caster has fired repeatedly with no landing evidence; ChooseHealRoad then answers DirectNoSeat for
    // that (caster, spell) until the cast rule lapses or the fight ends. HealSelfFlipFightOver clears a caster's record (combat end / dismiss).
    bool HealSelfFlipBarred(RE::FormID a_caster, RE::FormID a_spell);
    // Ends the barred spell's heal claim(s) at its own caster on every hand (+ the lock naming it); ChooseHealRoad's bar branch.
    void ReleaseSelfHealClaimsForSpell(RE::FormID a_follower, RE::FormID a_spell, const char* a_why);
    void HealSelfFlipFightOver(RE::FormID a_caster);
    // HEAL CLAIMS LAST UNTIL THE RECIPIENT IS FULL (ClickUp 86e3m36qr; cast/HealRoad.cpp). HealSustainLap:
    // once per follower per combat tick, replays the heal lap for a standing claim no rule asked for this
    // tick; returns the bitmask (1 << hand) of heals still standing. ReleaseUnheldCastHands: Scheduler's
    // "no cast rule held" release for the hands NOT in that mask. HealHandsCombatEnded: closes every heal
    // record at combat end ([heal-hold] ... combat-ended). Worker-serial (#4).
    unsigned HealSustainLap(RE::Actor* a_follower, const std::vector<int>& a_matchedRules);
    void ReleaseUnheldCastHands(RE::FormID a_follower, unsigned a_keepMask);
    void HealHandsCombatEnded(RE::FormID a_follower);
    // Does a heal stand on a_hand (a live claim, or the re-stream gap's lock)? The ch.24 approach
    // sweep's "its heal ended outside the heal road" test. Worker only; takes the bridge's g_mx
    // inside, so the caller must not hold g_mx.
    bool HealStandsOnHand(RE::FormID a_follower, std::size_t a_hand);

    // PER-HAND FIRE EVIDENCE (feat/mfo-perhand-heal, review R2-1; cast/HealRoad.cpp). A passive
    // anim-graph sink counts each actor's MLh_/MRh_SpellFire_Event on the event thread.
    // HandFireWatch (worker) (re)attaches it to a_follower's graphs via MainThread::Post, at
    // most every 2 s. HandFireTake (worker; mutex) reports and CONSUMES which hands fired
    // within a_windowMs since the last take, and returns whether any SpellFire event was
    // ever seen for that follower.
    void HandFireWatch(RE::Actor* a_follower);
    bool HandFireTake(RE::FormID a_follower, std::uint32_t a_windowMs, bool& a_left, bool& a_right);

    // End a_follower's direct HEAL streams (MFO-B176): the self stream and the
    // on-target stream, each only when its spell is Heal-kind. ComposedCast::
    // Try calls it when a heal claim is minted (Claimed return, MFO-B192), so one actor never
    // runs a direct heal stream beside a heal claim ("ONE ROAD PER ACTOR"; the
    // claim -> direct half is ChooseHealRoad's own End). It is the streams' own
    // switch end: settle, then the dispel + kInstant interrupt posted to the MAIN
    // thread (FormIDs only, re-resolved there), then the registry entry is dropped.
    // a_why names the switch in the [heal] line. Worker-serial (#4). A no-op when
    // no heal stream stands.
    void EndDirectHealStreams(RE::FormID a_follower, const char* a_why);

    // Is a_follower's LEFT heal lock in its stream-cap re-stream gap (MFO-B177)? The
    // cap released the heal claim and the rule re-claims next lap; the lock keeps
    // the heal's rank until then (CastLock::restreamAt). ComposedCast::HealTakesLeft
    // reads it so MFO's non-gambit left automation keeps deferring across that one
    // lap. Worker-serial (#4).
    bool HealRestreamGap(RE::FormID a_follower);

    // P2 (fix/mfo-heal-starve-retreat). OwnCastInFlight: the follower's own cast is in a live
    // cast state on either hand whose cast lock names the spell (CastInFlightOnHand, the one
    // definition of in flight; no new engine read). ReleaseHealClaimForRetreat: end a standing
    // heal claim and drop its left lock, so the retreat fill does not leave it to the
    // FacetExpiry sweep (returns true when one stood; logs it). Both worker-serial (#4).
    bool OwnCastInFlight(RE::Actor* a_follower);
    bool ReleaseHealClaimForRetreat(RE::Actor* a_follower);

    // THE CAST-TARGET RESOLUTION LADDER (#68). Resolves WHO a cast_target row
    // aims at: a live selector target -> a named specific follower -> Subject
    // Player/NearestAlly -> the PLAYER fallback (a_outIsFallbackPlayer marks that
    // last rung so a caller's range check can WAIVE it). Public so BOTH the
    // combat Fire path and the out-of-combat Logistics cast_target path resolve a
    // manual target identically -- a logistics "Cast on target, Target=Ally: Nearest
    // ally" rule fires instead of being silently dropped. Main-thread / worker.
    // Rung 0 (before the selector): Subject::Caster -> the follower; Subject::Enemy ->
    // CommandedEnemy, which may be nullptr (no commanded foe): the caller skips the rule.
    RE::Actor* ResolveCastTarget(RE::Actor* a_follower, const Eval::Choice& a_choice,
                                 bool& a_outIsFallbackPlayer);
    // The "Enemy (gambit target)" subject: the follower's commanded target (Targeting::Current),
    // alive, enabled and hostile to him, else nullptr. Worker-safe (Targeting::Current is locked).
    RE::Actor* CommandedEnemy(RE::Actor* a_follower);

    // FORCED SELF-CAST — the UNIVERSAL direct trigger (Docs/SPEC-self-cast-forced.md).
    // Fires an authored `act.cast_self` (concentration OR fire-and-forget) as a
    // REAL cast on the follower himself, bypassing the alias/package machinery
    // entirely so it drives BOTH vanilla and package-locked custom-framework
    // followers (Lucien/Inigo, prio-80 quests that decline MFO's alias). NEVER
    // equips the spell: CastSpellImmediate (kInstant) applies the effect hands-
    // free (a held light spell let the follower's AI spam-cast it -> light-limit
    // CTD; the animation/equip scaffolding was removed, deferred to a polish
    // pass). Deducts the follower's real magicka (§5.3, §56). The caller re-fires
    // it every tick while the rule wins; SelfCastReconcile releases when it goes
    // false. Main-thread / worker context. Callers: CastOn (combat) + CastAuto +
    // Logistics (out-of-combat).
    //
    // Returns which happened THIS call, so a caller paced by its own scan can
    // tell a real apply from a mere channel-refresh (F3: a Refreshed tick must
    // NOT count as an action that suppresses the rules below it):
    //   Declined  — did not fire (off-AE / unaffordable / null); transparent.
    //   Refreshed — the rule is winning and the channel is kept alive, but no
    //               effect/magicka was applied this tick (fCastCooldown pacing).
    //   Applied   — the effect landed and magicka was spent this tick.
    //   Held      — the APMF heal-claim path (ComposedCast::Try) HELD this spell
    //               off: a DIFFERENT spell's live claim owns the follower's
    //               single heal slot, so nothing was claimed, nothing was
    //               applied, and no magicka was spent. TRANSPARENT, and it must
    //               never be reported as Fired or re-stamp the Task-2 hand lock
    //               with this spell (Fable SEV-2, 2026-09-06 -- it used to come
    //               back as Applied and did exactly both). See
    //               ComposedCast::TryResult / ComposedCast::HeldOffBy.
    // a_stopPct (default 0 = unused): a whole percent 1..100 of the target's
    // (here, the follower's own) PERMANENT actor value at which a claimed
    // APMF-driven concentration heal's native channel should stop -- forwarded
    // to ComposedCast::Try -> APMFBridge::ClaimHealCast (APMF_API::MakeStopPct).
    // ONLY meaningful on the ComposedCast (APMF-claimed) path; the kInstant
    // fallback below is unaffected -- its own re-selection each tick already
    // stops targeting an ally once above the calling rule's threshold. Callers
    // with no numeric threshold in scope pass the default (matches the prior
    // full-restoration behaviour byte-for-byte).
    enum class SelfCast : std::uint8_t { Declined, Refreshed, Applied, Held };
    SelfCast CastSelfDirect(RE::Actor* a_follower, RE::SpellItem* a_spell,
                            std::uint32_t a_stopPct = 0);

    // ON-TARGET DIRECT FORCE — CastSelfDirect generalized to a NON-self target
    // (player / ally / foe). The KNOWN-WORKING, package-lock-proof delivery for a
    // concentration cast: CastSpellImmediate straight onto the target + magicka
    // deduct, NO package, so it beats a package-locked custom follower's §4.6 alias
    // lock (Lucien 2F00591F's on-player heal that the package route [pkg]-DECLINED
    // every tick). Registers one per-follower stream; a CONCENTRATION spell
    // attaches its REAL effect once and SUSTAINS it with a synthesized duration
    // (the engine channels the authored magnitude itself -- all archetypes),
    // with a ~1 s kConcApplyPeriod beat deducting the per-second cost and
    // re-arming the effect's window; an FF spell keeps the fCastCooldown beat.
    // Time-bounded + released by TargetCastReconcile. Returns
    // Applied/Refreshed/Declined/Held (same semantics as CastSelfDirect). LoS +
    // line-of-fire gate hostile offense on EVERY apply. Callers: Logistics OOC
    // cast dispatch AND combat ConcentrationCast -- BOTH primary; concentration
    // delivery touches no package anywhere. A self target is refused (use
    // CastSelfDirect). Worker-serial state; the engine apply posts to main.
    // a_stopPct: see CastSelfDirect's doc above -- same forwarding, same
    // default, but here it is a percent of a_target's permanent actor value
    // (the ally being healed), not the follower's own.
    SelfCast CastTargetDirect(RE::Actor* a_follower, RE::SpellItem* a_spell,
                              RE::Actor* a_target, std::uint32_t a_stopPct = 0);

    // CAST-ROAD SELECTION: IS THIS A RESTORATION CAST? (fix/mfo-combat-restoration-
    // direct, 2026-09-21 -- Deck 2026-09-21, Jesper 750012C6.) A RESTORATION cast is
    // any spell that does NOT harm a foe (CasterConsent::ClassifySpell != Offense)
    // AND either restores Health (a beneficial Health effect -- the same read
    // ClassifySpell's Heal kind and CastAuto's SpellHealsHealth make) OR belongs to
    // the Restoration school (any effect whose associatedSkill is kRestoration:
    // wards, Turn-Undead-free utility). A Restoration-school spell that harms a foe
    // (Sun Fire, Turn Undead) is an OFFENSE cast and is NOT restoration here --
    // offensive spells keep the AI-fired road.
    //
    // WHY A ROAD IS CHOSEN BY THIS: on the COMBAT table a restoration cast takes
    // the DIRECT road (CastSelfDirect / CastTargetDirect: CastSpellImmediate,
    // MainThread::Post'd, the bounded delivery the OOC logistics heal has always
    // used -- 22/22 delivered that session) and NEVER the ch.8b AI-fired heal claim
    // (ComposedCast::Try). The AI-fired road holds one hand with a claim naming
    // the gambit's spell while the engine's kMultipleCast re-deliberation keeps
    // selecting a DIFFERENT heal (Healing Hands against a Fast Healing claim ->
    // `t2c CheckCast DENIED`, 3x InterruptCast, `[cfc] claim live 7607 ms`), and
    // the idle-hand floor closes the OTHER hand while that claim stands -- so the
    // dagger cannot be armed either and the follower stands frozen through the
    // fight. Read by CastOn (Actuation.cpp), CastSelfDirect and CastTargetDirect.
    // Effect-list read only, no vfunc, worker-safe.
    bool IsRestorationSpell(RE::SpellItem* a_spell);

    // Does the ON-TARGET direct-force registry (CastTargetDirect's own stream
    // table) hold a LIVE stream for exactly this (follower, spell, target)? This is
    // the honest "which road delivered it" read for a CastTargetDirect Applied:
    // the direct road always creates/refreshes this entry, an APMF claim never
    // touches it. Logistics.cpp's OOC cast label reads it instead of inferring
    // the road from heal-claim liveness (which mislabelled a direct Healing Hands
    // as "APMF claimed" because ANOTHER rule's claim was live on the follower).
    // Worker-serial, same registry discipline as CastTargetDirect.
    bool TargetStreamLive(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target);
    // The SELF twin (I4 review F1): does the direct SELF-stream registry (CastSelfDirect's g_selfCast; CastTargetDirect
    // declines a self target and sends it there) hold a stream of exactly a_spell for a_follower? Worker-serial, the
    // same registry discipline as CastSelfDirect. A pure read.
    bool SelfStreamLive(RE::FormID a_follower, RE::FormID a_spell);
    // SELF-BUFF RECAST LOCKOUT (fix/mage-buff-loop). A fire-and-forget Buff whose effect leaves no active effect carrying its
    // own spell (a SelfHazard / ScriptRider shape: Circle of Strength, Mystic Wind) is invisible to the book's activeOn read
    // and to HasMagicEffect, so IAUS re-chose it every lap. ApplySelfEffect (MAIN thread) records a successful self-apply
    // here, for the costliest effect's authored duration (a 5 s floor when it is 0, the book's own refresh period).
    // SelfBuffRecastLocked (ANY thread, leaf mutex, no engine call) is read by iaus/Candidates.cpp, which drops the
    // candidate while it is true. ClearSelfBuffLocks: a_follower 0 = every follower (ClearSelfCasts), else one follower
    // (combat end / dismissal, Iaus::Candidates::CombatEnded). The same lock makes SelfCastReconcile / the spell switch
    // leave a still-living fire-and-forget buff alone (cast/DirectSelf.cpp).
    void NoteSelfBuffApplied(RE::FormID a_follower, RE::SpellItem* a_spell);
    bool SelfBuffRecastLocked(RE::FormID a_follower, RE::FormID a_spell);
    void ClearSelfBuffLocks(RE::FormID a_follower);
    // WORKER, once per tick (SelfCastReconcile): posts the item-7 `[buff-readback]` read of each apply that is ~1 s old.
    void PumpSelfBuffReadback();
    // WORKER (ChooseBuffRoad's state is worker-serial). Would a buff of a_spell cast at a_recipient (any actor other than
    // a_follower) take the animated ch.8b CLAIM road (ChooseBuffRoad == Claim)? IAUS offers an ally a Self-delivery buff
    // only where this is true (iaus/Generate.cpp via Candidates.cpp), because the claim's delivery-flip proxy is the road
    // that lands a Self spell on someone else in combat.
    // A CONCENTRATION Self buff at another recipient answers true where MFO's ConcProxy can be minted (CastOn's concentration
    // fork serves it: Harbinger's concentration claim in combat, else the ConcProxy stream), 1dfcuabd309.
    bool BuffServedAtAlly(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient);
    // WORKER. Does a SUMMON of a_spell, cast by a_follower now, take the ANIMATED claim road (Fire.cpp's SummonGo::Claim: the claim road answers Claim
    // and bCastSelf is on)? Then the summon holds a hand, a claim and a lock like any cast, so the combat scan counts it as a cast rule and the IAUS
    // cast family keeps it (field 11-24c: it was released the same millisecond it was filed). False for a non-summon, the one-shot road and a deferred pick.
    bool SummonHoldsCastChannel(RE::Actor* a_follower, RE::SpellItem* a_spell);
    // WORKER. M4 F3, the SELF BLAST twin: true = an IAUS pick of a_spell is a self blast that holds NO cast channel this lap (deferred, bCastSelf off, a never-fired
    // hold-off): the scan must not count it as a cast. False for every other spell (null included). IAUS picks only: a gambit's blast keeps its stream road.
    bool BlastWithoutCastChannel(RE::Actor* a_follower, RE::SpellItem* a_spell);
    // WORKER. M4 F1: the self blast whose claim stands on his LEFT hand (0 = none), and what to do with it when its candidate is not open this lap
    // (Iaus::Prune::StandingBlastVerdict): released at once, or, with the charge in flight, left to the engine (MFO never cuts a charge here) and named on a line.
    RE::FormID StandingSelfBlast(RE::FormID a_follower);
    // WORKER. MFO-B872 11: the same claim, filed by an IAUS pick and live (apmf/CastGuardBits.h BlastStands): while true his ch.25 guard also asks the self blast bits.
    bool       SelfBlastGuardStands(RE::FormID a_follower);
    void       ServiceStandingBlast(RE::Actor* a_follower, RE::FormID a_spell, bool a_open);
    // WORKER (cast/HealRoad.cpp, 1dfcuabd309). The heal twin: would a Self-delivery HEAL of a_spell cast at a_recipient (any
    // actor other than a_follower) be served by a proxy road? True when the heal claim road is open
    // (ComposedCast::HealClaimRoadOpen: Harbinger's delivery-flip proxy), or for a CONCENTRATION heal where MFO's ConcProxy can
    // be minted (CastOn's concentration fork). A fire-and-forget Self heal off the claim road is false (no road lands it on
    // another actor). A pure read, no log.
    bool HealServedAtAlly(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient);
    // The CLAIM road (I4 review F1): does a standing Harbinger heal claim of a_follower, on either hand, name exactly
    // (a_spell, a_recipient)? a_recipient 0 or the follower himself = a SELF claim (the bridge reports a self claim's
    // target as 0). The same two reads Evaluator's PickAlly makes for the incumbent recipient
    // (APMFBridge::GetHealCastSpell / GetHealCastTarget per hand). Worker; takes the bridge's g_mx inside, so the
    // caller must not hold it. A pure read. False when Harbinger is absent (no claim can stand).
    bool HealClaimLive(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_recipient);

    // ── CAN THIS ACTOR ACT? (fix/mfo-can-act, field 0928c, 2026-09-29) ──────────
    // Field 2026-09-28 21:06-21:07 (MFO.log.1): Jesper, BLEEDING OUT (HP ~0, stamina
    // ~0, magicka full), fired rule 0's instant Close Greater Wounds on himself,
    // Serana and the player, and streamed Fast Healing at a downed Serana, reviving
    // both within seconds. No cast or drink road asked whether the CASTER could act.
    // marth: healing a downed ally is fine, from a caster who CAN act.
    //
    // Returns nullptr when a_actor can act, else a short static reason. Every read is
    // a PLAIN MEMBER LOAD (no vfunc, no relocated call), so it is safe on the job
    // worker, inside the combat group's lock and on the main thread alike. Verified
    // against the fork at fde0f3ae (registry baseline 038638a) and BOTH unpacked
    // executables:
    //  * LIFE STATE = ActorState1 bits 21-24 (include/RE/A/ActorState.h:114, reached
    //    through AsActorState(): the ActorState base 0xB8 SE / 0xC0 1.6.629+). The
    //    engine reads the same field: 1.5.97 `[actor+0xC0] >> 21 & 0xF` compared to
    //    2 / 3 / 6 / 8 (26 sites), 1.6.1170 `[actor+0xC8] & 0x1E00000` compared to
    //    0x400000 / 0x600000 / 0xC00000 / 0xE00000 / 0x1000000 (144 sites) -- dead,
    //    unconscious, restrained, essential-down, bleedout. Only the named
    //    down states are "cannot act" (an ALLOWLIST, fix/mfo-lifestate; kAlive and
    //    kReanimate (a raised thrall acts) act, and so does an unnamed value): dying, dead, unconscious,
    //    restrained, recycle, essential-down, bleedout (ActorState::IsBleedingOut is
    //    exactly the last two).
    //  * KNOCK STATE = ActorState1 bits 25-27 (:115). Anything but kNormal (queued,
    //    explode / out + their lead-ins, down, get-up, wait-for-task-queue) is a
    //    knockdown or ragdoll in progress. 1.5.97 `>> 25 & 7` (4 sites), 1.6.1170
    //    `& 0xE000000` (6 sites). Actor::IsInRagdollState is NOT used: it is a
    //    relocated engine call (RELOCATION_ID 36492 / 37491, Actor.cpp:813), not a
    //    field read, and would need its own self-check row.
    //  * PARALYSED = Actor boolBits bit 31 kParalyzed (Actor.h:186; runtime data
    //    0xE0 SE / 0xE8 AE, Actor.h:699). Both executables read bit 31 of exactly
    //    that dword (30 sites each: `mov r,[r+0xE0|0xE8]; shr r,0x1f`).
    //  * KILL MOVE = Actor boolFlags bit 14 kIsInKillMove through the fork's own
    //    inline Actor::IsInKillMove() (Actor.h:585; boolFlags 0x1FC SE / 0x204 AE,
    //    7 `shr r,0xe` sites each).
    // Not in it: stagger (a stagger does not stop a cast in the engine either) and
    // disabled / not loaded (every caller already handles those).
    // a_countPendingKnock (review C3 on 91b17a3): false = a knock that is only
    // QUEUED (kQueued / kWaitForTaskQueue, momentary, may never become a knockdown)
    // does not count. The stream reconciles pass false, so a queued knock may skip a
    // lap (the scan / apply gates use the default) but never dispels, interrupts or
    // frees a live heal stream.
    // fix/mfo-lifestate: an UNNAMED life state (raw value outside kAlive..kBleedout, 0-8)
    // is NOT a down state. The give idle and the lockpick idle flip a follower to one
    // (hp 100%), and 1b3af00's `default: "not alive"` stopped deposits and picks. Logs
    // the raw value ONCE per actor per value (cast/CanAct.cpp), thread-safe.
    void NoteUnknownLifeState(RE::FormID a_actor, std::uint32_t a_raw);
    // The ALLOWLIST: only the named down states below block. kRecycle (5) is the engine's
    // dead-body recycle, so it blocks too. Unknown values pass (see above).
    inline const char* CannotActReason(const RE::Actor* a_actor, bool a_countPendingKnock = true) {
        if (!a_actor) return "gone";
        if (const auto* st = a_actor->AsActorState()) {
            switch (st->GetLifeState()) {
            case RE::ACTOR_LIFE_STATE::kAlive:
            case RE::ACTOR_LIFE_STATE::kReanimate:      break;
            case RE::ACTOR_LIFE_STATE::kBleedout:       return "bleedout";
            case RE::ACTOR_LIFE_STATE::kEssentialDown:  return "essential down";
            case RE::ACTOR_LIFE_STATE::kUnconcious:     return "unconscious";
            case RE::ACTOR_LIFE_STATE::kRestrained:     return "restrained";
            case RE::ACTOR_LIFE_STATE::kDying:          return "dying";
            case RE::ACTOR_LIFE_STATE::kDead:           return "dead";
            case RE::ACTOR_LIFE_STATE::kRecycle:        return "recycle";
            default:
                NoteUnknownLifeState(a_actor->GetFormID(), static_cast<std::uint32_t>(st->GetLifeState()));
                break;
            }
            switch (st->GetKnockState()) {
            case RE::KNOCK_STATE_ENUM::kNormal:
                break;
            case RE::KNOCK_STATE_ENUM::kQueued:
            case RE::KNOCK_STATE_ENUM::kWaitForTaskQueue:
                if (a_countPendingKnock) return "knock queued";
                break;
            default:
                return "knocked down";
            }
        }
        if (a_actor->GetActorRuntimeData().boolBits.all(RE::Actor::BOOL_BITS::kParalyzed))
            return "paralysed";
        if (a_actor->IsInKillMove()) return "kill move";
        return nullptr;
    }
    inline bool CanAct(const RE::Actor* a_actor) { return CannotActReason(a_actor) == nullptr; }

    // MAIN-THREAD REFUSAL LOG. A cast / drink apply that re-checked CanAct on the main
    // thread (the state can change between the worker's decision and the post) and
    // found the caster down logs ONCE per caster until he can act again (NoteLifeState
    // re-arms it). No magicka is spent on a refused apply. Any thread (mutex).
    void NoteRefusedApply(RE::FormID a_caster, const char* a_road, const char* a_why,
                          RE::FormID a_spell, RE::FormID a_target);

    // [bleed] -- a passive, transition-only log of a follower's LIFE STATE (down /
    // up), with HP, and on the way up which MFO heal (or MFO potion) landed on him
    // last. Worker, called once per own service from the Scheduler. Re-arms the
    // NoteRefusedApply line when he can act again. NoteHealLanded records an MFO
    // heal the moment it is applied (main thread, or the worker for a potion; mutex).
    void NoteLifeState(RE::Actor* a_follower);
    void NoteHealLanded(RE::FormID a_target, RE::FormID a_caster, RE::FormID a_spell);

    // ── NORMAL REACH FOR A HEAL ON ANOTHER ACTOR (marth 2026-09-29) ─────────────
    // A heal on an ally reaches only as far as the player's own cast of that spell
    // would, with line of sight -- not the flat fSharedRadius (3000 u) with none.
    // The reach, from the spell's own record (plain field reads, worker-safe):
    //  * Aimed / Target Actor / Target Location: the spell's own Range (SPIT) when
    //    set; else the projectile range of its effects (the longest
    //    EffectSetting::data.projectileBase->data.range) -- vanilla and Mysticism
    //    Healing Hands / Heal Other carry Range 0 and projectile 0x12FDC, range 10000;
    //    else no cap of its own (the candidate radius still applies).
    //  * Self / Touch (marth 2026-09-29, option B): the reach of HEAL OTHER
    //    (Skyrim.esm 0x00012FD2), the aimed ally heal, by the same rule -- Range 0,
    //    projectile range 10000 in Skyrim.esm and in Mysticism's override. A Self
    //    spell reaches nobody but its caster when the player casts it; MFO places Self
    //    heals on allies (ConcProxy, AUTO) and they reach as far as Heal Other would.
    //    A self-heal on the caster himself is never reach-checked.
    // HealReach returns the reach in units (a very large number = no cap of its own).
    // a_src (optional) receives where the reach came from ("spell range" / "projectile range" /
    // "none"); a record value under 300 units is treated as no data.
    float HealReach(RE::SpellItem* a_spell, const char** a_src = nullptr);
    // WORKER: in reach = distance <= HealReach AND the Sightline cache does not say
    // Occluded (Unknown passes: the fail-open every other LoS gate here takes; the
    // caller Want()s the pair). Always true for a_target == a_caster.
    bool HealInReach(RE::Actor* a_caster, RE::Actor* a_target, RE::SpellItem* a_spell);
    // Is the heal recipient beyond the spell's reach (HealReach)? REACH ONLY: line of sight
    // never drops a standing claim's recipient (marth 2026-09-30b). Declared here so
    // Evaluator's PickAlly applies the same incumbent test; defined in cast/Hands.cpp.
    bool HealRecipientUnreachable(RE::Actor* a_follower, RE::Actor* a_victim, RE::SpellItem* a_spell);
    // MAIN THREAD, right before an apply: true = REFUSE this heal on a_target (the
    // caster is beyond HealReach or Sightline::MeasureNow, a synchronous LoS measure,
    // says Occluded); logs the refusal (deduped per caster/target, 5 s). False for a
    // spell that does not restore Health (HealsHealth) and for a_target == a_caster.
    bool RefuseHealApplyOnMain(RE::Actor* a_caster, RE::Actor* a_target,
                               RE::SpellItem* a_spell, const char* a_road);
    // Does a_spell restore Health (any beneficial Health effect)? The same read
    // CastAuto's heal gate makes (SpellHealsHealth), public for logistics.
    bool HealsHealth(RE::SpellItem* a_spell);

    // ── [heal-obs] (feat/mfo-animheal-p0, phase 0a) ─────────────────────────────
    // A passive, rate-limited observation of ONE heal apply, so "denied but logged as
    // applied" cannot hide (principle 7). Called on the MAIN thread by every direct
    // heal apply right after its CastSpellImmediate: it records the road, caster,
    // recipient, distance, the Sightline verdict, the recipient's HP BEFORE the cast
    // (a_hpBefore, read by the caller before casting), whether the effect was present
    // right after the cast (a_attach), and whether MFO held a ch.8b cast claim on the
    // caster (Harbinger's pre-d41ed43 actor-wide fallback). About 1 s later the worker
    // sweep (HealObsSweep) posts a main-thread read of the recipient's HP, whether the
    // effect is STILL present, and -- for a concentration stream -- whether the
    // caster's instant channel is still running, then logs ONE line. At most one
    // observation per (caster, recipient) every 3 s. No behaviour change.
    enum class HealAttach : std::uint8_t { Present, Absent, Instant };
    void HealObsNote(RE::Actor* a_caster, RE::Actor* a_target, RE::SpellItem* a_spell,
                     RE::SpellItem* a_castForm, const char* a_road, float a_hpBefore,
                     HealAttach a_attach);

    // [heal-obs] ON THE CLAIM ROAD (animheal phase 2). There is no MFO apply to
    // observe there: the follower's own AI casts. So the observation starts at the
    // engine's own FIRE of the claimed heal (Diagnostics.cpp's TESSpellCastEvent sink,
    // on the job worker, right after ComposedCast::NoteObservedCast): when the fired
    // form is the standing heal claim's spell or its delivery-flip proxy, one
    // HealObsNote with road=claim is posted to the main thread, recipient = the
    // claim's own target (0 = the caster). The "HP before" is the recipient's health
    // on the claim's last lap before the fire (HealObsClaimLap, stamped by CastOn's
    // per-lap recipient check), because by the time the event reaches MFO an instant
    // heal has already landed. Worker-serial callers; the shared state is under the
    // [heal-obs] mutex.
    void HealObsClaimLap(RE::FormID a_caster, RE::FormID a_recipient, float a_hp);
    void HealObsNoteClaimFire(RE::FormID a_caster, RE::FormID a_firedForm);

    // MFO's own ConcProxy forms (the delivery-flipped 0xFF copies, minted at runtime,
    // kept for the session, re-minted after a load): every one minted so far. ANY
    // thread (an atomic mirror). Published on the follower's ch.8 allow-list so
    // Harbinger's instant-caster gate admits MFO's own direct concentration heals
    // (feat/mfo-animheal-p0, 1m(c)).
    std::vector<RE::FormID> ConcProxyForms();

    // SAVE / LOAD INTEGRITY of the ConcProxy forms (fix/save-integrity-mfo, INVARIANTS #82,
    // cast/ProxySave.cpp). A save must never hold one: the engine writes a form id for a
    // caster's current spell and for an active effect's spell, and on load an 0xFF id
    // resolves to whatever live runtime form holds it then (the 11-14 Harbinger crash class).
    //   ConcProxyPreSaveSweep: plugin.cpp's kSaveGame message, which SKSE sends BEFORE the
    //     engine writes any record. Interrupts every caster channeling a pool form, then keys
    //     every active effect of a pool form to its real source spell for the save.
    //   ConcProxySaveWrittenCheck: the co-save save callback (AFTER the records, same save
    //     call). WARNs if anything still named a pool form when the records were written, then
    //     keys the effects back to their proxy (MFO's sustain finds them by the proxy).
    //   ConcProxyLoadRepair: kPostLoadGame (and once more on the first pump). A caster whose
    //     current spell is a DESTROYED form is reset without reading through the pointer; an
    //     active effect with a destroyed spell is reported (not repairable).
    // All three MAIN THREAD; the direct member reads / writes run on the three exact builds only.
    void ConcProxyPreSaveSweep();
    void ConcProxySaveWrittenCheck();
    void ConcProxyLoadRepair(const char* a_when);

    // Per-tick reconcile for the forced self-cast channels: RELEASES a channel
    // when its rule goes stale (or the follower unloads) by dispelling any
    // lingering ward/buff effect so it cannot persist as a stuck gameplay effect.
    // NO time cap -- a long self-buff lives its full authored duration while the
    // rule keeps winning. There is NO equip/stow/animation to undo (never holds
    // the spell). Worker context; marshals the dispel to the main thread. Call
    // once per tick, right before Loadout::Tick.
    void SelfCastReconcile();

    // Per-tick reconcile for the ON-TARGET direct-force streams (CastTargetDirect):
    // RELEASES a stream when its rule goes stale / the follower or target unloads /
    // the per-kind time cap elapses (hostile 1-4s, heal 6s, utility 4s). DISPELS only
    // a lingering STICKY buff (ward/fortify) off the target -- a heal/damage is
    // release-only and re-streams uninterrupted. Call once per tick, beside
    // SelfCastReconcile. Worker context; marshals any dispel to the main thread.
    void TargetCastReconcile();

    // Drop every self-cast (and AUTO fan-out pacing) channel on revert/load. No
    // engine call -- the world is being replaced, and the self-cast holds no
    // equip/debt to undo (mirrors ClearForcedWeapons).
    void ClearSelfCasts();

    // AUTO TARGET INFERENCE for act.cast_target. The board's default "Auto" pick
    // (Subject::Self, no subject actor, no selector target) infers WHO from the
    // spell and fans the cast out: hostile -> every nearby enemy; beneficial ->
    // the WHOLE PARTY who needs it (every active follower + the player, the caster
    // included). Delivery type is NOT consulted -- MFO applies effects directly to
    // each target (ApplyEffectFromTo), so a self-delivery buff lands on allies too.
    // Per-cast magicka (reserve-floored, insufficient-skip), already-active guard,
    // one broadcast per fCastCooldown. Called from BOTH Fire (combat) and Logistics
    // (out of combat); out of combat the hostile branch finds no enemies and NoOps.
    // Returns Fired when at least one cast landed, else a transparent NoOp/decline.
    //
    // #2: a_healThreshold narrows the BENEFICIAL HEAL fan to only allies whose
    // health matches the FIRING gambit's own condition, instead of the old blanket
    // "everyone below full". Fire passes the firing rule's health-below threshold
    // (a fraction in [0,1]) when its condition carries one; otherwise it stays 1.0
    // (heal anyone below full -- the prior behaviour), which the Logistics caller
    // also keeps via the default. It is a HEAL-only narrowing: buffs with no status
    // condition (Candlelight) fan to the whole party regardless.
    Outcome CastAuto(RE::Actor* a_follower, RE::FormID a_spellID, float a_healThreshold = 1.0f);
    // True (+ one deduped [auto] WARN) when a_spell is SpellNatureUndeclared: an AUTO-target rule with it
    // never casts, even when a selector named a target (cast/Auto.cpp; Fire, logistics service).
    bool AutoNatureUndeclared(RE::Actor* a_follower, RE::SpellItem* a_spell);

    // G10, "SPELL WILL WORK" (cast/WillWork.cpp). Can a_spell, cast by a_caster, affect a_target at all?
    //   No      -> the answer is KNOWN: every effect of the spell is blocked on this target (a level cap
    //              of Calm / Frenzy / Demoralize / Rally / Turn Undead / Reanimate below the target's level,
    //              or the effect's own CTDA conditions false for (target, caster), "undead only" or
    //              "not undead"). `reason` names the first blocked effect. Fire passes the rule over.
    //   Yes     -> at least one effect can (or the spell carries no gate at all).
    //   Unknown -> not measured yet / mirror stale / no pump (VR). The caller does NOT skip.
    // Reads live actor state (TESCondition, the perk entry point), so the measurement runs on the MAIN
    // thread (MainThread::Post); the worker only reads a mutex-guarded mirror keyed (caster, spell, target).
    // A call is also the prefetch: an unmeasured triple posts its measurement and answers Unknown (fire).
    // A pure read; never mutates.
    // WillWorkClassLevelBonus is the hook for class passives that add levels (card C6): returns 0 today.
    enum class WillWorkVerdict : std::uint8_t { Yes, No, Unknown };
    struct WillWorkResult { WillWorkVerdict verdict = WillWorkVerdict::Unknown; std::string reason; };
    WillWorkResult WillWork(RE::Actor* a_caster, RE::SpellItem* a_spell, RE::Actor* a_target);
    float WillWorkClassLevelBonus(RE::Actor* a_caster, RE::SpellItem* a_spell, const RE::Effect* a_effect);
    // The level cap of ONE effect of a level-capped archetype (Calm / Frenzy / Demoralize / Rally / Turn Undead / Reanimate): its magnitude through
    // EP 0x1D (a_target = the target the perks are asked about; null = not called, the record magnitude) plus the class bonus. WillWork's own
    // reader; iaus/Fills.cpp reads it too, so generation and the gate agree. MAIN THREAD. LevelCappedEffect: is a_effect one of those (form data only)?
    bool  LevelCappedEffect(const RE::Effect* a_effect);
    float WillWorkLevelCap(RE::Actor* a_caster, RE::SpellItem* a_spell, const RE::Effect* a_effect, RE::Actor* a_target);
    // THE ZERO-EFFECT HOLD. A cast of a Stagger / Disarm / TargetEffect / Paralyze spell fired and left no effect on the target:
    // that (spell, target) is held off for the fight (WillWork answers No). NoEffectNoteFired is called from the offense claim's
    // refresh lap when a fire is observed (worker, idempotent per claim); the settle check runs on the main thread. NoEffectHeld is
    // the reader (any thread). NoEffectClear(follower) ends with the fight (ClearCastLock), NoEffectClearAll on revert / load.
    void NoEffectNoteFired(RE::Actor* a_caster, RE::SpellItem* a_spell, RE::Actor* a_target, std::int64_t a_fireAgeMs);
    // The Disarm need, ONE reader (WillWork's need and NoEffect's reading): the FormID of the weapon in the target's RIGHT hand when the
    // engine's Disarm could take it (a TESObjectWEAP, not bare hands, kCantDrop clear, the target not essential: engine AE 0x678BD0), else 0.
    // MAIN THREAD.
    RE::FormID DisarmableRightWeapon(RE::Actor* a_target);
    bool NoEffectHeld(RE::FormID a_caster, RE::FormID a_spell, RE::FormID a_target);
    void NoEffectClear(RE::FormID a_caster);
    void NoEffectClearAll();
    void  WillWorkClear();   // drops the mirror (tests / load)

    // CARD G7, "CORPSE: WITHIN" (cast/Corpse.cpp): the corpse a `cond.corpse_within -> act.cast_target` rule should
    // raise, or an empty handle. A candidate is a dead, loaded, non-teammate humanoid (race keyword ActorTypeNPC)
    // within a_units of a_follower (0 = the whole 4096-unit scan). With a_spell != 0 a corpse the spell cannot raise
    // (WillWork No, or not measured yet this lap) and one whose claim never fired this fight are skipped. The
    // highest-level corpse left wins, nearest on a tie. WORKER-SAFE: the high-actor walk runs on the main thread
    // (one MainThread::Post per follower); this reads its mirror (1 s refresh, 5 s trust). No fresh measurement, or
    // no pump (VR) = empty (fail closed). A pure read; never mutates.
    RE::ActorHandle PickCorpse(RE::Actor* a_follower, float a_units, RE::FormID a_spell);
    void            CorpseClear();   // drops the mirror (tests / load)

    // SUMMON LIVENESS (v1.1.1). A conjured familiar/atronach or a reanimated corpse
    // is a separate COMMANDED ACTOR, not a caster-side magic effect, so the OOC
    // cast routes' already-active guards (which read a magic effect on the cast
    // TARGET) never see it: the recast suppression never arms and a "cast [summon]"
    // gambit re-summons every cadence (marth, field). Returns true when a_caster
    // already commands a LIVE summon created by a_spell -- scanned caster-side via
    // the SummonCreatureEffect/ReanimateEffect commandedActor, PER-SPELL and keyed
    // on the live actor (a killed/expired/despawned summon frees an immediate
    // recast). False for every non-summon spell (no summon/reanimate archetype), so
    // candlelight/buff/heal pacing is untouched. Worker/main context, list read only.
    bool CasterHasLiveSummon(RE::Actor* a_caster, RE::SpellItem* a_spell);

    // CARD G5 (cond.self_has_summon / cond.self_no_summon) and G6 (cond.foe_attacking_my_summon). MAIN THREAD
    // ONLY. The FormIDs of the LIVE actors a_caster commands right now: every entry of the process's
    // commandedActors array (the list SummonGate's limit count reads) whose handle resolves to an actor that is
    // not dead and not deleted. A dead-but-listed slot is NOT counted here (it holds the engine's limit slot, but
    // no creature fights for him). Conjured creatures and Reanimate thralls both count. Empty when he has no
    // middle-high process. The worker never calls this: it reads SelfStatus's mirror of the answer.
    std::vector<RE::FormID> LiveCommandedActors(RE::Actor* a_caster);

    // SUMMON = ONE-SHOT CONJURE (fix/mfo-summon-oneshot, deck 2026-09-24). True
    // when any effect of a_spell has the kSummonCreature archetype (bound weapons
    // and Reanimate never match).
    bool IsSummonSpell(RE::SpellItem* a_spell);
    // THE single summon path for every target setting (self / player / foe /
    // AUTO) on both tables: the combat Fire dispatch and the Logistics OOC
    // service call it before any other cast road. WORKER side: competence +
    // magicka gates, the main thread's last verdict (fresh 1 s), a 0.5 s post
    // throttle, then ONE MainThread::Post. MAIN side (every engine read lives
    // there): skip while THIS spell's creature is alive (per spell) or still
    // APPEARING (engine effect younger than fMagicSummonMaxAppearTime with no
    // resolved handle; fallback floor = that + 1 s after our own cast), skip
    // when listed commanded actors (raw count, as the engine) + other summons
    // appearing >= the caster's summon limit (iMaxSummonedCreatures +
    // kModCommandedActorLimit perks, round half-up, exactly as the engine; not
    // when the engine's skip-cap flag is set, read behind its self-check rows), else cast ONCE by the
    // caster on the direct road (CastSpellImmediate kInstant, magicka deducted).
    // Never a self/target stream, no hand lock, so no MFO reconcile, combat-end
    // or cleanup path ends the summon. ALWAYS returns a transparent result: the
    // main thread's [summon] line says whether it cast. WORKER only.
    // SUBSTRATE S3 (bSubstrateCasts ON, out-of-combat table only): the main thread files the substrate pair
    // (FileSubstrateCast below) instead of the direct cast; `road=substrate-claim` on its [summon] line.
    // a_want (86e3e89w7 S1, per-gambit summon count): how many creatures of a_spell the asking ROW wants up at once, 1..7 or
    // SummonRule::kSummonCountMax ("as many as the list allows" = the list's limit). The main thread skips while that many of
    // THIS spell's creatures are alive (instead of "any"), and the list's limit still caps it (effective cap = min(row count,
    // limit)). 1 = one per spell, the behaviour before the count, case by case (cast/SummonRule.h Judge). Required, so every
    // caller decides: the combat Fire dispatch passes its Choice's count, the logistics service its Choice's, CastAuto the
    // firing row's ambient (1 outside Fire()).
    Outcome CastSummonOnce(RE::Actor* a_follower, RE::SpellItem* a_spell, int a_rule,
                           const char* a_table, std::string_view a_target, int a_want);

    // 86e3e89w7: the caster's summon limit for a_spell right now, exactly as the engine computes it (iMaxSummonedCreatures +
    // kModCommandedActorLimit perks, round half-up; cast/Summon.cpp SummonLimit). MAIN THREAD ONLY (a GMST + perk entry point
    // read). 0 for a null actor / spell. Readers: the summon.count_* self-tests (limit lift); later the board snapshot (S4b).
    int SummonLimitNow(RE::Actor* a_caster, RE::SpellItem* a_spell);

#ifdef MFO_DEV_SELFTEST
    // DEV BUILDS ONLY (the summon.count_* self-tests). A copy of the summon ledger's entry for (follower, spell): the direct
    // one-shot casts made, the Limit verdicts decided, the last verdict (0 none, 1 cast, 2 live, 3 landing, 4 limit, 5 failed)
    // and the facts behind it. Any thread: copied under the ledger's leaf lock, no engine read. Zeroed by ClearSelfCasts and, per run, by DevResetSummon.
    struct DevSummonView {
        std::uint32_t casts = 0, limitVerdicts = 0;
        int           lastVerdict = 0;
        int           ownLive = -1, ownEffects = 0, listed = 0, limit = 0;
    };
    DevSummonView DevReadSummon(RE::FormID a_follower, RE::FormID a_spell);
    void          DevResetSummon(RE::FormID a_follower, RE::FormID a_spell);   // main thread: zero this pair's counters (a run's baseline)
#endif

    // ── THE OUT-OF-COMBAT SUBSTRATE ROAD (substrate round R3 = slice S3; cast/SubstrateRoad.cpp) ──────────────
    // With Config::g_substrateCasts ON and Harbinger's substrate available (ABI >= 27, IsSubstrateAvailable), an
    // OUT-OF-COMBAT heal / buff / summon (fire-and-forget only) is cast by the follower's own AI with the real
    // animation: MFO files a ch.27 combat substrate beside a ch.8b cast claim (apmf/Substrate.cpp owns the pair
    // and its state machine). The converted sites: logistics/Service.cpp's self (CastSelfDirect) and posted
    // immediate branches, CastAuto's beneficial fan (cast/Auto.cpp, one recipient per cast) and CastSummonOnce's
    // main-thread cast (cast/Summon.cpp). Concentration (slice S5) and hostile casts (round R4) are NOT converted.
    //   NotTaken  today's road, unchanged: the switch is OFF, Harbinger is absent / too old / reports the substrate
    //             unavailable (logged once per session), the caller is the combat table, or the spell is not one
    //             the claim road serves (a rate-limited [substrate] line names why).
    //   Filed     the pair is filed: this lap's action. MFO equips nothing (Harbinger's substrate owns the equip).
    //   Skipped   a TRANSPARENT no-cast for THIS RECIPIENT, never the direct road: out of reach, the pacing window
    //             is open, or the spell's effect is still up on him. AUTO tries its next recipient.
    //   Refused   a TRANSPARENT no-cast for EVERY recipient this lap, never the direct road: a pair already stands
    //             for him (the PENDING latch), the player is sneaking (marth 2026-10-19 Q6), he cannot act, does not
    //             know the spell, cannot afford it, party combat is on or settling (SubstrateRoadFor a_held), or
    //             Harbinger REFUSED the open.
    enum class SubstrateTry : std::uint8_t { NotTaken, Filed, Skipped, Refused };
    // WORKER only (ChooseBuffRoad's state is worker-serial). Does this cast take the substrate road? a_oocTable is
    // false for every combat-table caller (g_firingRule set): the combat table never files a substrate. a_held = true
    // (with false): the road is right but party combat is on or settling, so NOT CAST this lap, never the direct road.
    bool SubstrateRoadFor(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient, bool a_oocTable,
                          bool& a_held);
    // WORKER, or MAIN for a self recipient (the summon). Files the pair after the per-cast gates.
    SubstrateTry FileSubstrateCast(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient,
                                   const char* a_site);
    // WORKER only: did the last substrate pair filed for (follower, spell, recipient) close without Harbinger's pair
    // firing? False when none was filed. AUTO tries such a recipient first on the next lap.
    bool SubstrateLastWindowUnfired(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_recipient);
    // WORKER only: SubstrateRoadFor, then FileSubstrateCast. a_site is a string literal (it is kept in the log).
    SubstrateTry TrySubstrateCast(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient,
                                  bool a_oocTable, const char* a_site);

    // (CONCENTRATION delivery is DIRECT FORCE everywhere -- Docs/CAST-DELIVERY.md.
    // COMBAT: CastOn's concentration fork -> ConcentrationCast -> CastTargetDirect
    // (self -> CastSelfDirect); the v1.0.58-65 package stream is REMOVED -- it
    // §4.6-declined every tick for package-locked custom followers while the
    // consent hooks denied their own AI, a total lockout. OUT OF COMBAT: the
    // Logistics dispatch calls CastTargetDirect directly. Same channel registry,
    // same 1 s concentration beat, same bounds, both contexts.)

    // ── T#76: EQUIP FORCE-HOLD lifecycle ──────────────────────────────────────
    // While an equip-melee/ranged gambit's condition holds TRUE, the fired
    // weapon is FORCE-equipped (ActorEquipManager forceEquip=true = the engine's
    // prevent-removal lock) so the follower's own combat AI cannot auto-unequip
    // it to re-arm a spell -- the dagger<->spell thrash a both-hands caster still
    // showed after v1.0.62's "both hands satisfy the category" NoOp. The hold is
    // RELEASED when the gambit's condition goes FALSE (Scheduler reconciles every
    // combat tick), on combat end, on death, on dismissal, and on revert -- a
    // weapon left force-locked forever is a WORSE bug (the follower can never cast
    // again), so release is the critical correctness path. Gated by
    // bWeaponStyleControl; with it off, EquipWeapon does a plain EquipObject and
    // records nothing. Worker/main-thread only, same discipline as Fire.

    // Release the force-hold NOW: force-unequip the held weapon (forceEquip=true
    // on the UNequip clears the prevent-removal lock) and drop the record.
    // Idempotent (no record -> no-op). Combat end / death / dismissal.
    //
    // a_standDown -- "NOBODY EVER SEES AN UNARMED FOLLOWER" (marth 2026-09-22:
    // *"a fix so that no one ever sees an unarmed follower, they sheathe weapons.
    // Not unequip."*). The force-unequip is KEPT and is not removed, but NOT for the
    // reason this comment first gave: "a plain unequip is REFUSED against a forced
    // item" is FALSE (corrected 2026-09-22 from disassembly -- `UnequipObject`'s
    // dispatcher clears `ExtraCannotWear` unconditionally before it reads the force
    // byte; see the call site in Actuation.cpp and Docs/ENGINE_NOTES.md). It is kept
    // because it is harmless, because every release path in this file passes the same
    // shape, and because the lock must be gone before the AI may re-arm. What an
    // UNEQUIPPED weapon costs is VISIBILITY: it stops being drawn
    // on the body at all, where a SHEATHED one is still worn on the hip/back. That is
    // what the field saw ("weapons vanishing and returning", Cicero, three times in
    // one dragon fight). So on a STAND-DOWN release -- the fight is over, the hold is
    // simply finished, and no specific item has to leave the hand -- the same
    // weapon(s) are RE-EQUIPPED non-forced (the AI is free to swap them from then on)
    // and the follower is sheathed. The lock is still cleared; only the empty-handed
    // end state is not.
    //
    // Pass false (the default, and every pre-existing call site's behaviour) when the
    // item genuinely has to leave the hand: death/disable teardown, a category flip
    // mid-fight, the kill switch, dismissal.
    //
    // a_leaving (weighting W1, review of e06a54f SEV-4): MFO is LEAVING this follower (dismissal / the
    // MFO-OFF edge, Followers::ReleaseHeldState, which releases the ch.17 claim FIRST). Under Harbinger
    // ABI >= 22 a released silver hold's main weapon is then re-armed with the direct non-forced equip
    // (the documented Loadout::Restore exception: nothing will ever declare a placement for him).
    void ReleaseForcedWeapon(RE::Actor* a_follower, bool a_standDown = false, bool a_leaving = false);
    // CASTING CLASS STAND-DOWN (marth 2026-11-13, "casting classes stay on spells"): call it just BEFORE ReleaseForcedWeapon(a_standDown)
    // for a follower whose class casts. A weapon the posture layer or an equip gambit put in his hands for the fight is taken out again
    // (queued, non-forced) and what he held when the hold began (a weapon or shield) is asked back as a ch.17 placement, so the next
    // fight starts on his spells and the engine does not draw the dagger. Weighting road only (Harbinger places the hold); a legacy
    // force-hold and a hold with no ledger are left to ReleaseForcedWeapon. Worker-serial.
    void StandDownCasterHands(RE::Actor* a_follower);
    // IAUS card I6, review F1: the combat SOURCE changed for a_follower (the toggle edge). The weapon stays, but
    // the RANK its hold carries belongs to the old source: a table row index (0-254) would outrank every IAUS
    // heal (>= 1000) on the left hand (LeftHoldRule -> HealClaimTakesLeftFrom) until the new source re-stamped
    // it. Sets the forced-weapon hold's rank and the shield top-up's rank to "unranked" (it outranks nothing).
    // Nothing is unequipped and no entry is added or removed. Harmless in either direction: the new source's
    // equip stamps its own rank on the first lap its order fires or is satisfied. Worker (#4), under g_forcedMx.
    void UnrankForcedHold(RE::FormID a_follower);

    // SILVER SWITCH-BACK (ClickUp 86e3p2gp9, cast/EquipSilver.cpp). Called by the Scheduler on
    // every combat lap, just BEFORE ReconcileForcedWeapon: a_held = an act.equip_silver rule's
    // condition held this lap (fired, satisfied, in its window, cannot act); a_knownFalse = it is
    // KNOWN not to (the scan ran to the end, or the rule sat above the stop). After 2 s of
    // known-false the silver weapon leaves the main hand and the main weapon it replaced comes
    // back: as the force-hold it was (an equip gambit's), else re-armed non-forced. No open
    // silver episode -> no-op. Worker-serial, like Fire.
    // a_mainHoldReleasable (review F3): no equip rule holds and that is KNOWN (equipCondKnownFalse, before its dwell);
    // then a main weapon that was an equip-gambit hold is re-armed non-forced, not restored as a hold.
    void ReconcileSilver(RE::Actor* a_follower, bool a_held, bool a_knownFalse, bool a_mainHoldReleasable);
    // The silver AMMO the open silver-ammo episode of a_follower has nocked (0 = no ammo episode). Read by the
    // equip-authority declaration (logistics/EquipAuthority.cpp, rule 2) on the worker; the episode map has its own lock.
    RE::FormID SilverAmmoEpisode(RE::FormID a_follower);
    // A silver switch (weapon or ammo) is open for a_follower: it is switched back by ReconcileSilver. act.exploit reads it (CombatScan.cpp).
    bool SilverEpisodeOpen(RE::FormID a_follower);

    // The ledger as it stands NOW for a_follower: {right, left} hold FormIDs, 0 =
    // no hold in that hand (ABI v9, Fable F1 on 7857446). Read under g_forcedMx,
    // any worker-serial reader. THE OOC declaration road's source for the
    // scope: Logistics::ServiceFollower runs on ANY out-of-combat service (the
    // T#76 two-tick debounce guards only ReleaseForcedWeapon), so a one-tick
    // IsInCombat flap with holds passed as 0/0 would declare `owned=Armor`, drop
    // the hand entries, and leave a STANDING hold unowned for the rest of the
    // fight (nothing re-declares until the next equip event). Passing the ledger
    // on every road keeps the scope following the ledger; ReleaseForcedWeapon
    // erasing it then makes the next OOC tick declare Armor-only on its own.
    std::pair<RE::FormID, RE::FormID> ForcedHoldFor(RE::FormID a_follower);

    // ── WEIGHTING PHASE 1, W1 (cast/EquipWeigh.cpp) ─────────────────────────────────────────
    // marth 2026-10-12: "Direct equip is going. Harbinger has all the responsibility now."
    // True when Harbinger serves ch.26 (ABI >= 22) and the ch.17 equip authority is supported
    // (APMFBridge::EquipPreferenceSupported). Then NO MFO road makes a direct weapon / shield /
    // torch EquipObject: each one becomes a ONE-SHOT PLACEMENT declared through ch.17 (below)
    // and, in combat, the ledger's choice is a ch.26 preference. False: today's roads (the
    // documented degrade: APMF absent, ABI < 22, bApmfEquipAuthority off). Any thread.
    // ALSO requires Config::g_weighWeapons (INI bWeighWeapons, default OFF: batch D).
    bool WeighingEquips();
    // Config re-read hook: if weighing is now off, release ch.26 claims and drop pending placements. Worker.
    void ReconcileWeighSwitch();
    // The ch.17 hand for a placement of a_item: a one-hander (a staff included) names its hand
    // (a_leftHand), everything else is kEquipSlot_Default (a two-hander, a bow, a shield, a torch).
    std::uint8_t PlacementSlotFor(const RE::TESForm* a_item, bool a_leftHand);
    // ONE-SHOT PLACEMENT: put a_form in a_slot through Harbinger's ch.17 equip pass (the item is
    // added to the next declaration with its hand owned, until it is seen in the hand, the item
    // is gone, or 10 s pass -- a loud "did not land", never retried around). Replaces a direct
    // EquipObject under WeighingEquips(). Any thread (own mutex); the declaration that carries it
    // is the next RefreshEquipDeclaration (the OOC service tail, or the in-combat reconcile lap).
    void WantPlacement(RE::FormID a_follower, RE::FormID a_form, std::uint8_t a_slot, const char* a_why);
    bool PlacementPending(RE::FormID a_follower);
    struct Placement { RE::FormID form = 0; std::uint8_t slot = 0; };
    // Worker (RefreshEquipDeclaration): the placements still waiting for a_follower, after
    // retiring the ones that landed / are gone / expired (each logged once).
    std::vector<Placement> PendingPlacements(RE::Actor* a_follower);
    // Worker (RefreshEquipDeclaration): a_form was carried by the declaration just built -- its
    // 10 s "did not land" clock starts at the FIRST such build (a placement held back because the
    // ledger or a cast holds its hand is waiting, not failing; it is dropped after 120 s unplaced).
    void NotePlacementDeclared(RE::FormID a_follower, RE::FormID a_form);
    // Worker: true the FIRST time a placement of a_form is held back for a_follower (the rule 1c skip
    // line's throttle). Cleared by ForgetPlacements (dismissal) and ClearWeighing (revert).
    bool PlacementSkipFirstLog(RE::FormID a_follower, RE::FormID a_form);
    // Worker: dismissal / MFO-off (Logistics::OnFollowerRemoved) -- his placements and escalation watch.
    void ForgetPlacements(RE::FormID a_follower);
    // Worker: the party left combat (Scheduler's out-of-combat edge) -- re-arms the once-per-episode
    // "ch.26: nothing to prefer" line for a_follower.
    void NoteCombatEpisodeEnded(RE::FormID a_follower);

    // MELEE-ONLY (fix/mfo-unreachable-flyer, cast/Fire.cpp): MFO has DECLARED him melee --
    // base class Melee (#65 combatClassOverride 1, the resting stance), or an
    // act.equip_melee force-hold standing in either hand (ForcedHoldFor: the hold the ch.17
    // hand claim is declared from) -- AND nothing in his hands reaches past a swing (no
    // bow / crossbow / staff, no spell whose delivery is not Self or Touch). Read by the
    // reach gates: Evaluator PickFoe (swing rules), Fire's Attack / Power attack, and the
    // Scheduler's ch.23 leash hold. Worker-serial (GetBaseClass reads g_followers, #4).
    bool MeleeOnly(RE::Actor* a_follower);

    // Per-tick reconcile from the combat scan: KEEP the force-hold iff the
    // feature is on AND an equip gambit of the forced weapon's OWN category held
    // this tick (a_wantStance: 0=none/condition-false, 1=melee, 2=ranged);
    // otherwise RELEASE it. This is the gambit true->false lifecycle: a==0
    // (condition went false) or a category flip both release.
    void ReconcileForcedWeapon(RE::Actor* a_follower, int a_wantStance, bool a_condKnownFalse);

    // Revert/load: drop the session-scoped force-hold records. No engine call --
    // the world is being replaced (mirrors CombatStyle::ClearAll).
    void ClearForcedWeapons();

    // T#76 force-hold co-save (kRecForcedWeapon/'FWPN'): persist the force-equip
    // locks so a load can clear stale ones. CoLoad releases (never repopulates) —
    // a session starts with no force-hold; the gambit re-forces if still true.
    void CoSaveForcedWeapons(SKSE::SerializationInterface* a_intfc);
    void CoLoadForcedWeapons(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);

    // ── TASK 2 (feat/cast-gambit-concentration): firing-spell gambit lock ──────
    // While a spell gambit is actively firing (an owned-cast claim mid-decision,
    // or a concentration stream), CastOn/ConcentrationCast hold off a DIFFERENT
    // cast rule from re-pointing it -- see the lock's own doc comment in
    // Actuation.cpp (above ConcentrationCast) for the full rationale and its
    // release conditions. These two are its EXTERNAL release points, for
    // callers outside this TU:

    // Drop a_follower's lock NOW. Idempotent (no lock -> no-op). Call the
    // instant the follower is dismissed (Followers::ReleaseHeldState) or when
    // no cast rule's condition holds this tick / combat ends (Scheduler,
    // alongside ReleaseOffenseCast/ComposedCast::ClearWatch -- the same release
    // points that claim already uses).
    void ClearCastLock(RE::FormID a_follower);
    // The follower's fight has really ended (CombatScan's two-consecutive-party-OOC edge): ends BuffRoad's per-fight bounds (the
    // never-fired hold-off g_neverFired and the fire-released window g_fireReleased). ClearCastLock's per-lap ResetBuffFollower leaves both.
    void EndFightBuffBounds(RE::FormID a_follower);
    // One call per combat lap (CombatScan): judges a fire-and-forget buff released at its fire. Landed (up-read Yes) -> done; the cap
    // passed with no Yes -> the R2-1 WARN + g_neverFired hold-off; else it keeps waiting. Worker only.
    void TickBuffLanded(RE::Actor* a_follower);

    // 11-17b (field Jesper): a foe is hurting this follower NOW (the IAUS gather's Estimate::IncomingOn > 0). While it is true, a heal's hand lock (a concentration or
    // touch heal holding the hand) gives way to a higher-ranked non-heal cast instead of waiting out the channel (cast/Hands.cpp CanPreemptHand). a_follower 0 with
    // false = clear every follower. Worker only.
    void NoteHealerThreat(RE::FormID a_follower, bool a_threatened);

    // Revert/load: drop every follower's lock. No engine call -- the world is
    // being replaced (mirrors ClearForcedWeapons/ClearSelfCasts). Called from
    // ClearSelfCasts(), not wired as a separate Serialization.cpp call site.
    void ClearCastLocks();

    // F3-7 (deploy-gate review 2026-09-07). Drop ONE follower's APMF-refusal log
    // dedup entries in Actuation_Direct.cpp's anon namespace. Declared here ONLY
    // because ClearCastLock (Actuation.cpp) has to reach across the TU boundary to
    // keep that map and its Actuation.cpp twin -- documented as identical -- on the
    // SAME per-follower release point. Not an outside-caller entry point.
    void ClearApmfRefusalLog(RE::FormID a_follower);

    // ── SPELL ARCHETYPE CLASSIFIER + [archetype] PROBE (feat/mfo-spell-archetype-probe) ──
    // PASSIVE. Nothing here changes a road, a gate or an outcome; it only reads the SPEL/MGEF
    // records and writes log lines (cast/Archetype.cpp, which carries the full reasoning, the
    // fork field citations and the doc citations of every mirrored row). Task 7, 86e3dmtr1.
    // Pure FORM DATA: no engine call, safe on the worker, the main thread and the combat thread.
    enum class SpellShape : std::uint8_t {
        Plain, Constant, Summon, Reanimate, Script, BoundWeapon, Cloak, Ward, Light,
        Rune, Wall, TLBurst, AimedAoE, Touch, SelfAoE,
        // LABELS ADDED BY THE SHAPE CENSUS (C0, log-only): no road reads either. ScriptRider = a Script effect on a
        // spell whose costliest effect is NOT Script (Script itself now means the costliest effect is Script).
        ScriptRider, SelfHazard
    };
    // The engine caster type the decoded table predicts (APMF Docs/STATUS.md:135-161). A
    // PREDICTION mirrored from documentation, never read from the engine: NoRow = the table has
    // no row so the AI builds no CombatInventoryItem; Unknown = a condition of the row cannot be
    // read unambiguously from the docs.
    enum class EngineRow : std::uint8_t {
        NoRow, Unknown, Offensive, Restore, Stagger, Disarm, TargetEffect, Paralyze, Script,
        Ward, Summon, Cloak, Light, Invisibility, BoundItem, Armor, Reanimate
    };
    struct SpellArchetype {
        RE::MagicSystem::Delivery    delivery   = RE::MagicSystem::Delivery::kSelf;
        RE::MagicSystem::CastingType casting    = RE::MagicSystem::CastingType::kFireAndForget;
        SpellShape   shape        = SpellShape::Plain;
        EngineRow    row          = EngineRow::NoRow;
        bool         seat0        = false;   // classified with self forced to 1 (APMF seat 0 on a heal claim)
        bool         rowApprox    = false;   // several effects with different rows: costliest effect chosen
        std::string  rowWhy;                 // why NoRow / Unknown / approx (empty when exact)
        std::uint32_t rowMask     = 0;       // bit (1 << EngineRow) of every effect's row, Unknown and NoRow included
        bool         restoration  = false;   // IsRestorationSpell, unchanged
        bool         anyHostile   = false;   // any effect kHostile
        bool         twoHanded    = false;   // SpellItem::IsTwoHanded (equip slot flag 1)
        bool         noDualMods   = false;   // SPIT flag kNoDualCastMods
        float        chargeTime   = 0.0f;    // SPIT chargeTime
        bool         chargeRaw    = false;   // chargeTime is the raw SPIT field (an effect had a null baseEffect: GetChargeTime would crash)
        float        range        = 0.0f;    // SPIT range
        std::uint32_t area        = 0;       // max EFIT area over effects
        bool         hasProjectile = false;  // any effect names a projectile
        bool         hasBarrier   = false;   // ...and it is a barrier type
        bool         hasExplosion = false;
        bool         snapToNavMesh = false;  // any effect kSnapToNavMesh
        bool         impactHazard = false;   // any effect: impactDataSet (+0x90) has an entry whose BGSImpactData::hazard (+0x80) is set (log only since MFO-B865)
        bool         impactHazardDrops = false;   // ...and that hazard (BGSHazardData flags +0x14) has kDropToGround (16); the Wall shape needs it (Prune::IsWallShape)
        float        impactHazardUnits = 0.0f;   // M3: the footprint radius (game units) of the largest ground-dropping impact hazard (BGSHazardData radius is FEET: Prune::HazardFootprintUnits; a
                                                 // kInheritRadius hazard takes the effect's EFIT area, also feet). 0 = none / unreadable
        bool         spawnHazard  = false;   // any effect archetype kSpawnHazard (40)
        bool         hostileImpact = false;  // an impact hazard on an effect whose OWN kHostile flag is set (Prune::HostileAreaEffect)
        bool         hazardHostile = false;  // ...and the spawned hazard's spell has a hostile effect (read off associatedForm)
        std::uint32_t effectCount = 0;
        std::int32_t  keyedEffect = -1;      // index into SpellItem::effects of the effect the predicted row keys by (the row's
                                             // costliest effect when several rows compete); -1 = none (NoRow / Unknown / no effects)
        const char*   kindName    = "?";    // CasterConsent::ClassifySpell: Offense / Buff / Heal (static literal)
    };
    // THE ward test (one reader): a value-modifier-family effect on WardPower. Form data, any thread. Null -> false.
    bool IsWardEffect(const RE::EffectSetting* a_base);
    // Cached per FormID under a leaf mutex (record data is static after load). Null -> default.
    // a_seat0 = model APMF seat 0 (STATUS.md:135, :186-188): the claim's driven form keys self=1, so a
    // heal-OTHER claim lands in the Restore row. Used for the HealClaim road only.
    SpellArchetype ClassifyArchetype(RE::SpellItem* a_spell, bool a_seat0 = false);
    // C0 spell shape census: classifies every castable SPEL once and logs `[shape-census]` bucket counts. LOG-ONLY.
    // Call ONCE at kDataLoaded (SKSE main thread); gated by Config::g_spellShapeCensus. Pure form reads.
    void RunSpellShapeCensus();
    // The board's spell picker (cast/SpellSupport.cpp): true when MFO can cast a_spell only by the
    // UNANIMATED direct fallback decided from the spell RECORD alone (never the fight situation), so the
    // picker hides it. *a_reason (optional) gets a static literal. Pure form data: main-thread safe.
    bool CastRoadUnsupported(RE::SpellItem* a_spell, const char** a_reason = nullptr);
    // True when the spell's nature (for an enemy / an ally / self) cannot be read from its record: a Buff-kind,
    // non-placement, non-Self-delivery spell whose EVERY effect is archetype Script (enemy-control archetypes
    // Calm / Frenzy / Demoralize / Paralysis / TurnUndead are Offense since 2026-11-09, ClassifySpell). AUTO does not cast it (cast/Auto.cpp) and the
    // board marks it. Pure form data.
    bool SpellNatureUndeclared(RE::SpellItem* a_spell);
    // True for a Buff-kind, non-placement, Self-delivery spell (Inferno). CastOn refuses it at a hostile
    // recipient; the board's TARGET picker does not offer "Enemy (gambit target)" for it. Pure form data.
    bool SelfDeliveredBuff(RE::SpellItem* a_spell);
    // The static per-spell cases of ChooseBuffRoad (cast/BuffRoad.cpp), shared so the picker and the road
    // cannot disagree. Each returns the reason literal, or nullptr when the case does not apply.
    bool        ExplicitSelfBuff(RE::SpellItem* a_spell);
    const char* BuffAmbiguousRowWhy(const SpellArchetype& a_arch);
    // ABI v47 (anim-residue plan A2): THE one place that decides a buff claim is FIRE-ONCE (kCastFlag_FireOnce: the claim's own
    // bound, so an ambiguous row Harbinger does not bound can be claimed). True only for a spell BuffAmbiguousRowWhy would have
    // refused, or (2026-12-07, Buff kind only) one exact row outside BuffRowServed such as Restore; fire-and-forget, with Harbinger serving the flag and every candidate row's own seat bit. See cast/BuffRoad.cpp.
    bool BuffFireOnce(const SpellArchetype& a_arch);
    // Why ChooseBuffRoad can NEVER answer Claim for this summon, by its record alone (nullptr = it can). Its own tests. IAUS drops such a summon
    // (iaus/SpellBook.cpp, the animation rule); the gambit picker does not read it. a_arch = ClassifyArchetype(a_spell). Pure form data, any thread.
    const char* SummonClaimUnservedWhy(RE::SpellItem* a_spell, const SpellArchetype& a_arch);
    // M4 F4, its self-blast twin (nullptr also for a spell that is no self blast). Reads the resolved Harbinger's seat coverage (atomics), so no Harbinger = unserved.
    const char* BlastClaimUnservedWhy(RE::SpellItem* a_spell, const SpellArchetype& a_arch);
    const char* BuffAimedLightWhy(RE::SpellItem* a_spell, const SpellArchetype& a_arch);
    const char* BuffSelfRuneWhy(RE::SpellItem* a_spell, bool a_explicitSelf);
    const char* ShapeName(SpellShape a_shape);
    const char* EngineRowName(EngineRow a_row);
    // THE ONE READER of "does Harbinger seat a caster for this spell's predicted engine row" (marth 2026-11-19, Jesper:
    // casts "never get going"). ABI v46 (adopt-seats): Harbinger seats Stagger, Disarm, TargetEffect and Paralyze (0x06 / 0x07 /
    // 0x0A / 0x0D) and reports it per install in APMF_ServeInfo::castSeats; a row is seated when its kCastSeat_* bit AND
    // kCastSeat_TypeEquip are set (SeatRows::RowSeated, APMFBridge::CastSeatCoverage, kept for the session). Below ABI 46 (a 0.20.5
    // Harbinger) the static fallback stands: those four rows are NOT seated and a claim on them is never asked CheckStartCast.
    // Reanimate: seated when CastSeatsSupported (unchanged). The row is the predicted one, exact OR approx (Turn Lesser Undead keys
    // TargetEffect(approx)). TO CHANGE THE OLD-HARBINGER FALLBACK, edit kUnseatedRows in Archetype.cpp; the v46 rows and their
    // bits are the table kRows in cast/SeatRows.h. NoRow / Unknown / Script are NOT unseated: Harbinger serves those as Script
    // (Longstride, Detect Life, Circle of Strength fired in the field). A seated row gets the seated never-started window
    // (cast/CastOn.cpp OffenseNeverStartedFightLong); NOTHING here vetoes a spell, every spell stays a candidate (marth).
    // Pure form data plus the cached coverage read: any thread.
    bool HarbingerSeatsRow(EngineRow a_row);
    // The spell-level question. false = unservable; *a_row (optional) gets the row. a_road (static literal) is named in
    // the once-per-spell `[iaus]` line this logs the first time it answers false (a_log). A null spell answers true.
    bool HarbingerSeatsSpell(RE::SpellItem* a_spell, const char* a_road, bool a_log = true, EngineRow* a_row = nullptr);
    // "<name> (<id>) shape=<s> predicted=<row>[...]" -- the [cfc] enrichment.
    std::string DescribeArchetype(RE::SpellItem* a_spell);

    enum class ArchRoad : std::uint8_t { OwnedClaim, ConcClaim, HealClaim, Direct, Summon, Legacy };
    // One-time [archetype] INFO per (follower, spell, road) per session, plus ONE WARN per (follower,
    // spell) when a claim road meets a predicted NoRow. Call at the road decision. Leaf mutex only.
    void NoteArchetypeRoad(RE::Actor* a_follower, RE::SpellItem* a_spell, ArchRoad a_road);
    // Flushed [cast-call] breadcrumb IMMEDIATELY before a CastSpellImmediate, so a hard freeze's
    // last log line names the call. Form ids only on the target (no engine name read).
    void CastBreadcrumb(const char* a_road, RE::Actor* a_caster, RE::SpellItem* a_spell,
                        RE::FormID a_targetId);
    // Revert/load: clear the once-per-session ledgers. Called from ClearSelfCasts.
    void ResetArchetypeLog();

    // SUMMON LANDING PROBE (cast/SummonProbe.cpp). MAIN THREAD ONLY (call from inside a MainThread::Post
    // closure, as SummonOnMain does): starts a self-reposting main-thread probe that logs where the
    // summon cast just made by a_caster for a_spell appears relative to it ([summon-probe] lines).
    // a_preexisting = SnapshotSummonActors taken BEFORE the cast (else the new creature could be skipped).
    std::vector<RE::FormID> SnapshotSummonActors(RE::Actor* a_caster, RE::FormID a_spell);
    void ProbeSummonLanding(RE::FormID a_caster, RE::FormID a_spell, float a_appearSec,
                            std::vector<RE::FormID> a_preexisting);

#ifdef MFO_DEV_SELFTEST
    // DEV BUILDS ONLY (native/selftest/TestsDrive.cpp): log-equivalent internal counters the self-test judges by.
    // Claims the animated self-buff road (cast/BuffRoad.cpp) FILED for a_spell since the load / revert (ANY thread).
    std::uint32_t DevBuffClaimCount(RE::FormID a_spell);
    // ... and the casts the road saw LAND ("buff is up ... claim released").
    std::uint32_t DevBuffLandedCount(RE::FormID a_spell);
    // What RunSpellShapeCensus counted at kDataLoaded: ran = it ran to its totals line (false = bSpellShapeCensus 0 / no handler).
    struct DevShapeCensusStats { bool ran = false; std::uint32_t total = 0, skipped = 0, buckets = 0, wall = 0, selfHazard = 0, scriptRider = 0; };
    DevShapeCensusStats DevShapeCensus();
#endif

}
