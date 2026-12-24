#pragma once
#include "PCH.h"
#include "State.h"

// Follower detection. DESIGN.md 3.1.
//
// THE RULE THAT SHAPES THIS FILE (INVARIANTS #14, MEO's worst 1.0.6 blocker):
// every question here is a state scan against a NON-PLAYER actor. Each helper
// names whose state it reads. A nullptr subject is an error, never a wildcard,
// and nothing defaults to the player.
//
// IsPlayerTeammate() is NECESSARY but NOT SUFFICIENT.
//
// Precise statement, because an earlier draft got this wrong: Inigo DOES set
// PlayerTeammate while following. What he does not do is CLEAR it on
// dismissal -- he signals that with WaitingForPlayer == -1 instead. So the
// teammate flag alone reports him as an active follower forever after you
// dismiss him. Vilja and Tindra likewise stay teammates and signal dismissal
// through their own factions.
//
// Hence the shape here, copied from Swiftly Order Squad's shipped IsFollower
// / IsDismissedCustomFollower: teammate is the cheap GATE, and the quirk
// table REVOKES eligibility for followers whose dismissal the flag misses.
// The one case that would need an inclusion path instead is a pet framework
// (faction rank grants eligibility without teammate status) -- carried in the
// quirk data but disabled until its real FormID is confirmed on a list that
// ships it.

namespace MFO::Followers {

    // Handles only -- never a raw Actor*. Followers cross cells, get
    // dismissed, and die mid-tick (INVARIANTS #2).
    inline std::vector<RE::ActorHandle> g_active;

    // Parallel id list. g_active holds handles, and a handle that fails to
    // resolve cannot tell us WHO it was -- so a follower whose handle briefly
    // nulls would leave the active set with no miss streak and no log line,
    // bypassing the hysteresis entirely (F6).
    inline std::vector<RE::FormID> g_activeIds;

    // Resolve quirk-table forms at kDataLoaded. Absent plugins are NORMAL and
    // are logged at debug level, never as errors.
    void ResolveQuirks();

    // Save-scoped transient state. RevertCallback must clear it: the streak map
    // is keyed by FormID and the same NPC has the same FormID in every save, so
    // a streak carried from save A applies to save B (F1).
    void ClearTransientState();

    // How many quirk entries resolved against this load order. Reported in the
    // Field Kit -- a diagnostic that always said 0/0 is worse than none.
    int QuirksActive();
    int QuirksInactive();

    // Reads THE SUBJECT ACTOR's state (not the player's).
    bool IsEligibleFollower(RE::Actor* a_actor);

    // Reads THE SUBJECT ACTOR's state. True when a custom follower signals
    // dismissal in its own way despite still looking like a teammate.
    bool IsDismissedCustomFollower(RE::Actor* a_actor);

    // Rebuild g_active from ProcessLists::highActorHandles. Runs on the AddTask
    // JOB WORKER (Diagnostics' sleeper tick), NOT the main thread -- despite the
    // "serial SKSE-task" doctrine, the pump body executes on BSJobs::JobThread
    // (ENGINE_NOTES §0.37). Every reassignment of g_active/g_activeIds here can
    // therefore race an off-worker READER; that is why Refresh republishes the
    // g_mx-guarded FormID mirror + immutable snapshot at its tail, and why
    // off-worker callers MUST use IsTrackedFast / ActiveSnapshot below rather
    // than walking the live lists. Logs additions and removals by name; logs the
    // zero case too, or "found none" and "never ran" are indistinguishable
    // (INVARIANTS #46).
    void Refresh();

    // The living target a roster follower was fighting on the last Refresh, 0 = none. Same thread rule as g_active.
    RE::FormID CombatTargetOf(RE::FormID a_actorID);

    // T#78: release every bit of engine/session state MFO holds on a follower
    // (forced equip, AI-package aliases, cast/retreat/target latches, stance,
    // MFO-equipped gear) so he reverts to a vanilla/engine-default follower.
    // WORKER-thread only, idempotent. Shared by dismissal (Refresh) and the
    // per-follower MFO-OFF toggle (Scheduler tick).
    void ReleaseHeldState(RE::FormID a_actorID);

    // ── ROSTER REMOVAL (ClickUp 86e3eewaf + 86e3940zh) ──────────────────────
    // The Follower-tab "remove from roster": delete EVERYTHING MFO holds for one
    // follower who is NOT currently following, after undoing what MFO did to him.
    // Three hops, each on the domain that owns what it touches:
    //  1. WORKER (this call, from Board ApplyEdits): refuse unless he has a record,
    //     is persistable, is NOT following (not tracked AND not IsEligibleFollower:
    //     a waiting / other-cell teammate is still a follower) and is not already in
    //     flight; then ReleaseHeldState (the dismissal release road: aliases, APMF
    //     claims, equip declaration, force-hold, gear restore) and mark him pending;
    //     then MainThread::Post the undo.
    //  2. MAIN: ProgAllocator::ForgetFollower (perks, native-perk restore, skills,
    //     H/M/S, then the PRGN record erased). An unresolvable actor or a re-join
    //     ABORTS: nothing is erased, every record kept.
    //  3. WORKER (DrainRosterRemovals, top of Refresh): erase the FLWR record, his
    //     MSTK stock set, his PGIV entries and this file's runtime maps; republish
    //     the mirrors. The hand-back is a mutex queue, not a gated AddTask, so a
    //     save's PausePump cannot drop it.
    // No co-save layout or version changes: the next save simply omits him.
    // Returns false (with a named [roster] line) when refused. WORKER only (#4/#74).
    bool RequestRosterRemoval(RE::FormID a_actorID);
    // Applies the main thread's verdicts (step 3 above). Called at the top of Refresh:
    // on the WORKER, and once on the MAIN thread at kPostLoadGame (plugin.cpp's Refresh)
    // with the pump stopped, when the queue is always empty (ResetAllState cleared it
    // and the epoch moved). Idempotent and cheap when nothing is in flight.
    void DrainRosterRemovals();

    // False for runtime (0xFF) FormIDs, which must NEVER be persisted
    // (INVARIANTS #9). IsCommandedActor() does not cover this: a spawned or
    // cloned teammate is not commanded but still carries a 0xFF id, and
    // ResolveFormID passes 0xFF ids through as resolved so the load side
    // cannot catch it either.
    bool IsPersistableID(RE::FormID a_actorID);

    // Ensure a co-save record exists for this actor. Dismissed followers keep
    // their record -- membership here is independent of active status.
    // Returns nullptr and logs for a non-persistable id.
    FollowerState* TryEnsureRecord(RE::FormID a_actorID);
    FollowerState& EnsureRecord(RE::FormID a_actorID);

    // Lay down the base gambit kit (2 combat, 4 logistics). Called on record
    // creation and as a load-time backfill for a pre-defaults save whose board
    // is entirely empty. See the definition for the full contract.
    void ApplyDefaultKit(FollowerState& st);

    // ── item 2b: main-thread board-edit INSERT tripwire ──────────────────────
    // g_followers mutation belongs to the serial worker/main pump (#4). A Board
    // Prog edit (SetClass/Respec) runs on the true MAIN thread via
    // MainThread::Post and calls TryEnsureRecord, which would INSERT (rehash =
    // UB) if the target record did not already exist while the worker iterates
    // the map. It is proven safe because every board-addressable follower is
    // active/retained and therefore already has a record (Refresh TryEnsureRecord'd
    // it, or it is a retained entry). This RAII scope makes that assumption
    // ASSERTABLE: while one is live, any TryEnsureRecord that actually CREATES a
    // record logs a loud hazard line (the invariant was violated). Wrap the
    // MainThread::Post prog-edit body in a BoardEditScope. Nesting-safe (counter).
    struct BoardEditScope {
        BoardEditScope();
        ~BoardEditScope();
        BoardEditScope(const BoardEditScope&)            = delete;
        BoardEditScope& operator=(const BoardEditScope&) = delete;
    };

    // Is this actor currently one of ours? Resolves handles by walking the live
    // g_active vector -- UNLOCKED, so MAIN-THREAD / JOB-WORKER callers ONLY (the
    // serial pump domain). NEVER call this from the combat thread or an event
    // sink: Refresh reassigns/reallocates g_active on the worker and an
    // off-domain walk is a use-after-free (SEV-1, CasterConsent's old bug). For
    // any off-worker caller use IsTrackedFast instead.
    bool IsTracked(RE::FormID a_actorID);

    // Off-worker membership probe: locks g_mx and tests the FormID mirror that
    // Refresh republishes under the same lock. Resolves no handles, touches no
    // live list -- safe to call from ANY thread (combat cast-hook, event sinks,
    // SaveCallback). This is the road CLAUDE.md's "combat-thread hooks read
    // FormIDs/atomic mirrors, never the follower lists" describes; it REPLACES
    // the unlocked IsTracked walk for every off-worker caller. Membership only:
    // it cannot say WHICH handle, only that the id is currently tracked.
    bool IsTrackedFast(RE::FormID a_actorID);
    // Off-worker probe, ANY thread (same g_mx mirror as IsTrackedFast): is this follower in a
    // TRANSIENT roster drop right now (missed a sweep shortly after a world transition, his claim
    // held for kTransientHoldS while the engine brings him along)? The progression poll counts him
    // as in the party for leveling (ClickUp 1dfcuabc4dq). Cleared when he re-joins or the hold ends.
    bool IsTransientDropFast(RE::FormID a_actorID);
    // Seconds since the last world-transition mark Refresh keeps (LoadingMenu, worker gap, interior/worldspace
    // change, player position jump; the claim-through-load marker); -1 = none seen this session. ANY thread
    // (atomic mirror, republished every Refresh sweep).
    float SecondsSinceTransition();

    // An immutable copy of the active FormID list, published atomically from
    // Refresh under g_mx. Off-worker readers (progression's main-thread poll,
    // any sink) hold the returned shared_ptr and iterate it lock-free instead of
    // walking live g_active/g_activeIds while the worker rebuilds them. The
    // pointee never mutates; a later Refresh swaps in a NEW vector, leaving
    // outstanding readers on their stable copy. Safe to call from ANY thread.
    std::shared_ptr<const std::vector<RE::FormID>> ActiveSnapshot();

    // Seconds since this follower was last OBSERVED in combat, or a huge value
    // if never. Rapport needs this because combat state is already gone by the
    // time a death event's queued task runs: killing the last enemy ENDS the
    // fight, so a follower who fought the whole battle reads IsInCombat()==false
    // at the only moment we get to ask (#51).
    float SecondsSinceCombat(RE::FormID a_actorID);
    // Seconds since the follower was last SEEN fighting an unholy foe (his combat target read Logistics::IsUnholy on the sweep), or a
    // huge value if never this session. Same domain as SecondsSinceCombat (the sweep's worker). Session-only, never saved. Read by the
    // IAUS gem choice's undead context (logistics/Gear.cpp GemReconcilePrefsFor, iaus/GemWorth.h UndeadContext).
    float SecondsSinceUndeadFight(RE::FormID a_actorID);

    // ── General follower-mutation API (v1.1 add-on-architecture SEED) ────────
    //
    // These are the first GENERAL, add-on-AGNOSTIC follower primitives (v1.1
    // Phase 1a). They take a plain actor/FormID + generic integer args — NO
    // progression concepts (no ClassDef, no clsId) leak in. Add-ons are DATA;
    // the host (MFO) uses this surface to apply an add-on's declarations. This
    // is the seed the rest of the general follower API grows into.
    //
    // THREADING: every call here reads/writes `g_followers` or an actor's base
    // AVs and is therefore MAIN-THREAD / serial-worker (job-worker pump) domain
    // ONLY, exactly like `IsTracked`/`TryEnsureRecord` (#4). NEVER call from the
    // combat thread or an event sink — use the off-worker mirror instead.

    // Base combat CLASS (stance) of a follower == `FollowerState::combatClass-
    // Override` (State.h:82). Ordinals: 0=Auto/None 1=Melee 2=Ranged 3=Mage/Cast
    // (== `CombatStyle::Stance`, a serialized ABI — never renumber). GetBaseClass
    // returns 0 (Auto) for an untracked/non-persistable actor. SetBaseClass
    // writes through `TryEnsureRecord` (so it INSERTS if absent — respect the
    // BoardEditScope tripwire, item 2b) and is a no-op for a non-persistable id.
    std::uint8_t GetBaseClass(RE::FormID a_actorID);
    std::uint8_t GetBaseClass(RE::Actor* a_actor);
    // True when the follower's COMBAT table holds an ENABLED act.equip_melee or
    // act.equip_ranged rule (MFO-B3: the durable "a weapon owns the right hand"
    // declaration of an Auto (0) hybrid, which GetBaseClass cannot give). Same
    // threading domain as GetBaseClass: reads g_followers, serial-worker only (#4).
    bool HasEnabledEquipWeaponGambit(RE::FormID a_actorID);
    // The T#78 per-follower MFO master switch (FollowerState::mfoEnabled) —
    // UNCHECKED = "unmanage, don't touch" (marth 2026-09-13): progression stops
    // every actor write for that follower too. OFF-WORKER SAFE: reads the
    // g_mx-guarded mirror Refresh republishes (the IsTrackedFast road, #74),
    // never the live map — so the TRUE main-thread progression poll may call
    // it. A toggle flipped on the Board is visible here at once (the Board write site calls
    // RepublishActiveMirror), else by the next Refresh. true when no record / not yet mirrored.
    bool IsMfoEnabled(RE::FormID a_actorID);
    // The follower's RESOLVED class, 1 Melee / 2 Ranged / 3 Mage: the Gambit-tab
    // pick, or for Auto the Logistics::ResolveBaseClass vote (THE resolver,
    // logistics/ClassResolve.cpp). OFF-WORKER SAFE: reads the g_mx-guarded mirror
    // PublishActiveMirror republishes (the IsMfoEnabled road, #74). 0 = not
    // resolved yet (no record, or a benched follower left on Auto). A Board class
    // change shows here at once (Board.cpp's SetClassOverride calls
    // RepublishActiveMirror); a gambit-table or skill change behind an Auto vote
    // shows at the next Refresh.
    std::uint8_t ResolvedClassFast(RE::FormID a_actorID);
    // Republish the g_mx mirrors (incl. the mfoEnabled one) NOW (MFO-B12: the Board's
    // SetMfoEnabled write site calls it, so a toggle is visible at once).
    // WORKER-thread only (same domain that writes g_followers); call under no lock.
    void RepublishActiveMirror();
    void         SetBaseClass(RE::FormID a_actorID, std::uint8_t a_stance);
    void         SetBaseClass(RE::Actor* a_actor,   std::uint8_t a_stance);

    // A follower's BASE H/M/S vital, by pool index. Pool order is the CANONICAL
    // {0=Health, 1=Magicka, 2=Stamina} — it MUST match ProgAllocator's `kHmsAV`
    // and the PRGN v5 co-save column order (NEVER reorder). GetFollowerHMS
    // returns 0 for a null/AV-less actor or an out-of-range pool; SetFollowerHMS
    // no-ops in those cases. Thin wrappers over the actor's ActorValueOwner
    // GetBaseActorValue/SetBaseActorValue — no clamping, no progression logic.
    float GetFollowerHMS(RE::Actor* a_actor, int a_pool);
    void  SetFollowerHMS(RE::Actor* a_actor, int a_pool, float a_value);

    // Observe (do NOT clobber) the engine's fresh per-level VITAL award on an
    // actor: read the three current BASE H/M/S into a_curOut, diff them SIGNED
    // against a previously-asserted per-pool target (a_heldTarget) into
    // a_deltaOut, and return the drift telescoped to a clamped(>=0) summed
    // budget. Pure read — mutates no actor state. Pool order is the canonical
    // {0=Health,1=Magicka,2=Stamina}. The signed-sum-then-floor telescopes to
    // exactly the engine's fresh award even when a class profile starves a pool
    // MFO previously shifted points out of (see ProgAllocator RecomputeHMS). A
    // general redistribution engine measures its budget through this.
    float MeasureEngineVitalAward(RE::Actor*        a_actor,
                                  const float     (&a_heldTarget)[3],
                                  float           (&a_curOut)[3],
                                  float           (&a_deltaOut)[3]);

}
