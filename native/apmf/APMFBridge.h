#pragma once
#include <RE/Skyrim.h>
#include <chrono>   // FacetExpiry()'s std::chrono::milliseconds return type
#include <optional>   // TakeFireOnceSpent
#include <string>   // TauntIdleReading::detail
#include <vector>   // DeclareEquipSet's declared worn set
#include "Cooldowns.h"   // Cooldowns::Kind -- NoteBashCooldown's argument
#include "APMF_API.h"   // APMF_EquipEntry -- DeclareEquipSet's entry type (ABI v8); EquipCategory bits (v9)
#include "MoveClaim.h"   // MoveClaim::Ask / Take -- the ch.24 precedence table (apmf/MoveClaim.cpp)
#include "MoveOrderRules.h"   // OrderClient (who sends an order, rank) and RunKind (how a run is carried) -- pure
#include "Loadout.h"   // Loadout::HandPick -- HandFor's argument type below
#include "Sightline.h"   // Sightline::Verdict -- LosOf's result type (ABI v18, apmf/Los.cpp)

// ─────────────────────────────────────────────────────────────────────────────
// APMF integration — MFO as an APMF client (Phase 3: the OWNED cast gambit). APMF
// (AI Package Management Framework) is a SEPARATE SKSE DLL; MFO talks to it ONLY
// through the byte-shared, append-only header `APMF_API.h` (the same discipline MFO
// applies to `MEO_API.h`) plus APMF's runtime interface query. APMF holds ZERO
// MFO-specific code; this bridge is the ONLY MFO code that knows APMF exists.
//
// THE MODERATOR MODEL (marth 2026-09-02). APMF ARBITRATES facets; it NEVER generates
// behaviour. MFO makes the behaviour with its OWN proven mechanisms and EXECUTES it;
// APMF only makes it WIN (single arbiter of the facet + suppresses competitors). So
// this bridge only ever CLAIMS facets — it never asks APMF to cast, command a target,
// or move a body (APMF would refuse; its channels are arbitration-only).
//
// The OWNED CAST, granularly: for a hostile cast gambit MFO CLAIMS two facets here —
//   * ClaimOffenseCast  (kIntent_Cast)         — "the AI's own seats cast THIS spell at
//                                                THIS target" (PORTED feat/offense-cast-
//                                                seats, 2026-09-05, off the retired ch.8
//                                                kIntent_SelectSpell gate-only claim this
//                                                site used to make — see the offense-cast
//                                                section below for why)
//   * ClaimCombatTarget (kIntent_CombatTarget) — "MFO owns this follower's combat target"
// and then, in Actuation::CastOn, EXECUTES the equip half itself: Loadout::Prepare puts
// the spell in the follower's LEFT hand, commands the target via `Targeting::Command`
// (currentCombatTarget), grants its own `CasterConsent`, and — while the kIntent_Cast
// claim stands — APMF's five engine vfunc seats drive the follower's OWN combat AI to
// select/equip/charge/aim/fire/channel EXACTLY that spell at EXACTLY that target: a real,
// fully-animated, MOBILE cast, and (unlike the retired gate-only claim) the gambit's named
// spell is the one that actually fires, not whatever the AI would have picked on its own.
// Crucially MFO does NOT claim the MOVEMENT facet, so the follower keeps kiting while it
// casts — that granular non-interruption is exactly why the cast routes through APMF. No
// forced cast on this path (see CAST-DELIVERY.md; force lives only in the legacy hybrid).
//
// THE IDLE-HAND FLOOR (F10, marth's design ruling 2026-09-08) — internal to
// APMFBridge.cpp, no entry point of its own, listed here because it is a THIRD claim
// this bridge makes and nothing else in the header would say so. Whenever MFO's driving
// cast claim(s) occupy exactly ONE of a follower's hands, MFO also claims the OTHER hand
// DENY-ONLY (APMF_API::kCastFlag_DenyHandOnly): a claim that drives nothing and admits
// nothing, so no un-gambited spell can arm there. APMF leaving an unclaimed hand
// permissive is correct for a general framework; MFO's design is that ONLY gambited
// spells occur, so "the other hand goes idle" is the specification, not a trade. It is
// ONLY ever a companion to a driving claim — MFO holding no cast claim floors NEITHER
// hand — and it is requested at the SAME kOwnBasis as every other claim here, because
// APMF's comparator makes a deny-only claim lose to a driving one at an equal basis, so
// MFO's own next gambit takes the hand with no release/re-request gap. Derived once per
// pump in Tick(); released with the other claims in ClearTransientState(). Full working
// (including why "neither" and not "both") at ReconcileHandFloorLocked in the .cpp.
// It is a SPELLS-ONLY reservation (fix/mfo-floor-spells-only, 2026-10-06): on Harbinger
// ABI >= 20 it carries kCastFlag_FloorSpellsOnly, so a one-handed weapon, shield or torch
// passes into the floored hand (a two-hander, a bow or unarmed still competes for the
// driving hand and is refused while that claim stands); on ABI 19 (whose hand-claim block may disarm a floored hand)
// MFO mints NO floor; on ABI <= 18 the floor never touched weapons and is minted as before.
//
// Claim lifecycles: casting = PER-CAST (refreshed each winning cast tick; released
// crisply by ReleaseOffenseCast the instant no cast rule holds). combat-target = PER-COMBAT
// (created by a cast directive, re-pointed via APMF Repoint when the foe changes, kept
// alive every in-combat tick by RefreshCombatTarget, released only at combat end via the
// expiry sweep) — so a cast->melee transition keeps the claim, it does not drop it.
//
// DEGRADE-WHEN-ABSENT. APMF is a declared prerequisite, but MFO must never hard-fail
// without it: Acquire() logs once and leaves the interface null; every call here
// no-ops when APMF is absent (or Config::g_apmfCast is off), and CastOn falls back to
// the LEGACY AI-first-wait + force-on-miss hybrid (also selectable via the MCM
// bLegacyCastHybrid toggle), so MFO's casting is byte-identical without APMF.
//
// THREADING (APMF's contract, APMF_API.h). Request/RequestEx/Release are safe from
// ANY thread — they copy POD and enqueue; APMF applies on the game thread. MFO's
// cast dispatch (CastOn) and the per-pump sweep (Tick) run on the AddTask job worker,
// so they may call these directly. This bridge's own claim map is guarded by a mutex
// (worker touches Select/Hold/Refresh/Release/Tick; kDataLoaded/kPreLoadGame touch
// Acquire/ClearTransientState).
//
// NO SAVE/CO-SAVE STATE. Cast ownership is runtime-only; nothing here is serialized.
// On kPreLoadGame ClearTransientState() drops every claim (APMF wipes its own control
// map there too, so a stale handle Release is a harmless no-op).
// ─────────────────────────────────────────────────────────────────────────────
namespace MFO::APMFBridge {

    // Fetch the APMF C-ABI interface. Call ONCE at kDataLoaded (APMF.dll is loaded
    // by then). Null / logs "absent" if APMF is not in the load order or too old.
    void Acquire();

    // Is the APMF interface live (present + ABI >= 2, so RequestEx is available)?
    bool Available();
    // The acquired interface's abiVersion, 0 when Available() is false. Any thread (one atomic load).
    std::uint32_t AbiVersion();

    // ── COMBAT SUBSTRATE IS NOT COMBAT (Harbinger ABI v26 GetSubstrateState; ClickUp 86e3pu939) ──
    // marth 2026-10-13, on whether MFO treats Harbinger's combat substrate as combat: "Certainly not. It only
    // exists to facilitate actions." A substrate holder has a live combat controller and IsInCombat() reads true,
    // but it is not fighting. ANY THREAD (APMF answers lock-free, no game call); the combat-thread hooks may call
    // them. Below ABI v26 (or APMF absent) every answer is "no substrate": today's behaviour.
    // SubstrateOnly: the actor's combat is SUBSTRATE-ONLY (kSubstrateState_Held). Real combat during the window
    //   flips it false at once (kSubstrateState_Real), so a real fight always counts.
    bool SubstrateOnly(RE::FormID a_actor);
    // IsSubstrateAnchor: the actor is Harbinger's substrate anchor (a ghost stand-in): never a foe or a target.
    bool IsSubstrateAnchor(RE::FormID a_actor);
    // THE "is this follower / party member fighting" read: IsInCombat() and not substrate-only. Every MFO site that
    // asks "is he in a fight" (party combat, the HUD, combat style, the combat table, loot / lockpick / LotD
    // interruption, confidence, rapport, progression) uses this. Sites that guard ENGINE MECHANICS (a live
    // controller, drawn hands, StopCombat bookkeeping, the cast road keyed on controller presence) keep the raw
    // IsInCombat() / combatController reads on purpose.
    bool InCombat(const RE::Actor* a_actor);

    // ── MFO AS THE OUT-OF-COMBAT SUBSTRATE CLIENT (ch.27 + ch.8b; ABI v27; substrate round R3 = slice S3) ──
    // apmf/Substrate.cpp. Plan: _evidence/2026-10-18-designs/SUBSTRATE-TO-OOC-PLAN.md "R3 detail". The cast side
    // (which spells, which sites, the pacing and the sneak refusal) is cast/SubstrateRoad.cpp; this is the claim
    // pair and its state machine. One pair per follower: a kIntent_CombatSubstrate claim (Harbinger forces combat
    // against its own anchor as a substrate) filed BESIDE a ch.8b kIntent_Cast claim (the spell, the recipient,
    // the LEFT hand). Harbinger closes the substrate on the claim's first fire. MFO never casts on this road.
    //   OPEN requested -> held (GetSubstrateState Held) -> cast claimed (IsClaimLive) -> fired (the SpellSink saw
    //   the spell or its proxy) / refused / timeout -> closed. Each transition is logged ONCE per pair with
    //   `road=substrate-claim`. Thread: every function below is ANY-THREAD safe (one leaf mutex, g_subMx, never
    //   held with g_mx taken after it; the APMF calls are enqueues or lock-free reads).
    enum class SubstrateAvail : std::uint8_t {
        Absent,        // no Harbinger: today's road, silently (the no-APMF toast covers it)
        TooOld,        // Harbinger older than ABI v27 (no availability query): today's road, one warn per session
        Unavailable,   // v27 says the substrate is not installed here: today's road, one ERROR per session (Q4)
        Available,
    };
    SubstrateAvail SubstrateAvailability();
    // THE PENDING LATCH: a pair stands for this follower (requested, held, or its close grace). While it does,
    // every converted OOC site skips its cast this lap (never the direct road beside a substrate).
    bool SubstrateCastPending(RE::FormID a_follower);
    // File the pair. a_target follows the ch.8b convention (0 = self for a Self-delivery or placement spell, the
    // caster's own FormID for a self cast of a non-Self spell, else the recipient). false = REFUSED at the call
    // (logged loudly as an ERROR; the caller SKIPS the cast, never the direct road: principle 7). Requires
    // SubstrateAvailability() == Available (re-checked).
    // a_fireOnce (ABI v47, anim-residue plan A2): the cast claim carries kCastFlag_FireOnce (the same decision a combat claim
    // makes, cast/BuffRoad.cpp BuffFireOnce): a spell whose effects map to several caster rows is bounded by the claim, whatever
    // caster the engine builds. The caller gates on FireOnceSupported(). Default false: the request is filed as before.
    bool OpenSubstrateCast(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target, const char* a_site,
                           bool a_fireOnce = false);
    // The SpellSink's hand-off (Diagnostics.cpp, on the AddTask worker): a_spell fired on a_follower. Marks the
    // pair FIRED when it is the pair's spell or Harbinger's minted proxy. Never releases anything by itself:
    // Harbinger's own fire close decides when the substrate ends (APMF-B93: the close must not cut the charge).
    void NoteSubstrateCastFired(RE::FormID a_follower, RE::FormID a_spell);
    // Did a pair for (a_follower, a_spell, a_target) -- a_target in the ch.8b convention above -- FIRE at or after
    // a_since? The cast side's long pacing window applies only then (review F4 on 733c20cc). Session-scoped record,
    // cleared with the pairs on load.
    bool SubstrateFiredSince(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target,
                             std::chrono::steady_clock::time_point a_since);
    // Did a pair for (a_follower, a_spell, a_target) CLOSE WITHOUT FIRING within the last a_withinMs (and no fire since), at least
    // a_minRun times in a row (a fire starts the run over)?
    // The cast side's back-off (A7, field 1117: a tree that never ran closes the pair unfired and MFO re-filed within ~1 s).
    // ANY thread (g_subMx).
    bool SubstrateUnfiredWithin(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target, std::uint32_t a_withinMs, std::uint32_t a_minRun = 1);
    // Release the pair now (dismissal / MFO switched off for him). Idempotent.
    void ReleaseSubstrateCast(RE::FormID a_follower, const char* a_why);

    // ROUND-ROBIN-AWARE STALENESS WINDOW (APMFBridge.cpp, 2026-09-05; moved to
    // external linkage feat/cast-gambit-concentration so it has ONE definition
    // shared cross-TU). Every claim in this file that is refreshed from INSIDE
    // the per-follower Scheduler::Tick round-robin service (cast-select,
    // combat-target, weapon-order equipment, heal-cast) is only re-touched every
    // ~0.133s * partySize, not on a flat beat -- this returns the release window
    // sized for that gap (worst-case suppression + round-robin lap, floored at
    // 500ms), NOT the flat package-offer kExpiry. Reused verbatim by
    // Actuation.cpp's firing-spell-gambit lock (Task 2, #9: a floor is safe, a
    // guessed budget is not) as the staleness bound for the un-claimed direct-
    // force concentration case, so both budgets can never drift apart.
    std::chrono::milliseconds FacetExpiry();

    // Worker-safe (called from the pump, Diagnostics.cpp's SleeperLoop, beside
    // Tick()). No-ops instantly when Available() is true -- ZERO cost beyond
    // that one check whenever APMF is present, and the toast can NEVER fire in
    // that case. When APMF is absent AND Config::g_warnNoApmf is on, posts one
    // unobtrusive RE::DebugNotification corner toast (never a modal) reminding
    // the player MFO is running its legacy fallback: once ~30-60s after load,
    // then roughly every 10 minutes for as long as APMF stays absent. Cadence
    // state is plain session-relative timing (Rapport::SessionMinutes(), which
    // itself resets on load) -- no new co-save state, nothing serialized. The
    // actual DebugNotification call is routed through MainThread::Post since
    // this runs on the job worker, not the main thread.
    void MaybeWarnAbsence();

    // Hand-mode constant for the a_hand parameter both ClaimOffenseCast and
    // ClaimHealCast below take (2 = left, per APMF's ival encoding -- see
    // each function's own a_hand doc for the weapon-hand-exclusion rule this
    // implements). Declared HERE (moved up from beside ClaimHealCast) so it
    // is in scope for ClaimOffenseCast's default argument too -- named so a
    // call site reads as policy, not a bare magic 2.
    inline constexpr std::int32_t kApmfHandLeft = 2;

    // Explicit RIGHT-hand hint (feat/per-hand-cast-slots, 2026-09-06) -- MFO's
    // OWN encoding for a_hand, distinct from kApmfHandLeft/kApmfHandDualCast
    // and from the implicit "either/auto" of 0 (HandFor's EitherFree default,
    // for a caller that has not itself resolved a concrete hand). A caller
    // that HAS resolved "this request uses the right hand" (Actuation.cpp's
    // per-hand cast-lock juggle -- see ResolveCastHand) should pass this
    // constant rather than bare 0, so ClaimOffenseCast's slot selection below
    // is explicit rather than "whatever falls out of the default." Translates
    // to the SAME CastFlags encoding 0 already produced (no kCastFlag_LeftHand
    // -> APMF's own "hand hint (default right)"), so this is a bookkeeping
    // distinction on MFO's side, not a new engine-facing bit.
    inline constexpr std::int32_t kApmfHandRight = 1;

    // Worker- AND combat-thread-safe (mutex-guarded read; the SAME g_mx every
    // other accessor here takes). Does `a_follower` currently hold a LIVE
    // offense kIntent_Cast claim on ANY hand (i.e. is APMF's engine-seat drive
    // actively casting this follower's gambit spell right now, left or
    // right)? REPOINTED (feat/offense-cast-seats, 2026-09-05) from the retired
    // ch.8 kIntent_SelectSpell gate-only claim this accessor used to back --
    // same name, same call sites, now backed by ClaimOffenseCast's kIntent_Cast
    // handle(s) instead (Owned::offense[2], APMFBridge.cpp -- feat/per-hand-
    // cast-slots made this PER-HAND internally, but this accessor's own
    // per-actor "is ANY offense claim live" contract is UNCHANGED, since its
    // two consumers below only ever cared about the actor, never the hand).
    // Two independent consumers: (1) CasterConsent's own exclusivity/hard-abort
    // standdowns (folded into `ClientCastClaimed` too, feat/offense-cast-seats)
    // and (2) CombatStyle's equip-gate standdown -- both still correct under
    // kIntent_Cast, since a live claim ALSO answers the 0x0F CheckShouldEquip
    // seat (APMF_API.h), covering exactly what those two standdowns used to
    // rely on ch.8 for. Does NOT affect CasterConsent's own consent-GRANT (the
    // veto-removal that lets the AI consider casting at all) -- that stays
    // MFO's, APMF only ever narrows/drives, never invents unrequested consent.
    bool IsOwnedCastActive(RE::FormID a_follower);

    // Worker- AND combat-thread-safe (SAME g_mx). Does `a_follower` currently
    // hold a LIVE offense kIntent_Cast claim on THIS SPECIFIC hand
    // (a_hand == kApmfHandLeft -> the left slot, anything else -> the right
    // slot -- matches ClaimOffenseCast's own slot-selection rule below; a
    // DualCast claim mirrors into BOTH slots, so it answers true for either
    // hand queried)? NEW (feat/per-hand-cast-slots, 2026-09-06) for
    // Actuation.cpp's per-hand cast-gambit lock (CastLockLive), which needs to
    // know whether ONE hand specifically is occupied, not just "the actor
    // has some offense claim somewhere" (IsOwnedCastActive's job, unchanged
    // above). Heal claims (per hand since feat/mfo-perhand-heal) are
    // NOT reflected here -- a caller that also cares about the heal facet
    // ORs this with IsHealCastActiveOnHand itself (cast/Hands.cpp does, per
    // hand).
    bool IsOwnedCastActiveOnHand(RE::FormID a_follower, std::int32_t a_hand);

    // Worker- AND combat-thread-safe (SAME g_mx). The delivery-flip proxy FormID
    // APMF minted internally for a_follower's LIVE offense kIntent_Cast claim on
    // THIS hand (a_hand selects the slot exactly like IsOwnedCastActiveOnHand
    // above), or 0 if there is no live claim on that hand, its handle minted no
    // proxy, or the resolved APMF interface is ABI < 6 (APMF_API::GetCastProxy is
    // a v6 slot). Cast-claim observability (2026-09-06): lets a caller that just
    // claimed the offense facet (Actuation.cpp) hand this proxy to
    // ComposedCast::WatchClaim so the silent-claim diagnostic recognises a cast
    // of the proxy, not only the original spell, as this claim actually firing.
    RE::FormID GetOffenseCastProxy(RE::FormID a_follower, std::int32_t a_hand);
    // Worker- AND combat-thread-safe. The spell a live cast claim of a_follower (offense or heal, either hand) minted the
    // copy a_copy FOR (a delivery-flip proxy or carrier copy); 0 = a_copy is no live claim's known copy. Reads only what
    // the claim has already learned (GetOffenseCastProxy does the reading).
    RE::FormID CastCopySource(RE::FormID a_follower, RE::FormID a_copy);

    // ── offense-cast facet CLAIM: PER-CAST, TTL-bounded, PER-HAND (ch.8b, APMF v5) ──
    // PORTED (feat/offense-cast-seats, 2026-09-05) off the retired ch.8
    // kIntent_SelectSpell gate-only claim (`ClaimCasting`/`ReleaseCasting`,
    // removed) this call site used to make: that channel only ARBITRATEs +
    // DENIES a competing framework's own spell selection -- the follower's
    // OWN AI still picked whichever spell IT wanted, the long-standing
    // "target right, spell wrong" defect (see the module doc block's cast
    // gambit history). This claim instead rides the SAME kIntent_Cast facet
    // `ClaimHealCast` uses (full engine-seat shape documented on that
    // function below) -- while it stands, APMF's five seats drive the
    // follower's OWN combat AI to select/equip/charge/aim/fire/channel THIS
    // spell at THIS target natively, closing the defect: the gambit's named
    // spell is now the one that actually fires.
    //
    // PER-HAND (feat/per-hand-cast-slots, 2026-09-06). The parallel APMF
    // change makes kIntent_Cast arbitrate PER (actor, hand), so TWO
    // independent offense claims -- one LEFT, one RIGHT -- can now stand on
    // ONE follower at once: `Owned::offense[2]` (APMFBridge.cpp), index 0 =
    // left, 1 = right, selected by a_hand below. No API change on APMF's
    // side -- this is just calling RequestCast twice and holding two handles.
    // A DualCast claim (a_hand == kApmfHandDualCast) is ONE underlying APMF
    // claim (a single RequestCast with kCastFlag_DualCast) that MIRRORS its
    // handle/metadata into BOTH slots, so a hand-availability query on either
    // index sees it occupied; releasing/changing either slot tears the
    // mirrored pair down together (never a stray half-release of a shared
    // handle). Still distinct from `Owned::heal` (Task 3's "heal and offense
    // stay two distinct claims" invariant, preserved) -- heal and offense
    // casts are mutually exclusive per tick by `CasterConsent::SpellKind`
    // (never concurrent on one follower) but never share state, so neither
    // claim's release/refresh cross-talks the other.
    //
    // a_hand: kApmfHandLeft -> the left slot; kApmfHandDualCast -> both slots
    // (mirrored, ONE handle); anything else (kApmfHandRight, or bare 0) ->
    // the right slot. The caller is expected to have ALREADY resolved a
    // concrete hand (Actuation.cpp's per-hand cast-lock juggle, via
    // `Loadout::PlanCastHand` + its own `ResolveCastHand`) -- this function
    // does not itself arbitrate "which hand is free," it only routes to the
    // named slot. The weapon-hand-exclusion hard rule (a weapon owning the
    // right hand -> spells claim LEFT, unconditionally, dual-cast never
    // requested) is enforced UPSTREAM inside `Loadout::PlanCastHand` itself,
    // before a_hand is even chosen -- this function has no weapon-state
    // awareness of its own and trusts the caller's resolved value, same as
    // it always has for the single-hand-LEFT case.
    // a_concentration: pass true only for a held-stream offense cast that
    // reaches this claim -- today's call sites (`Actuation::CastOn`'s
    // owned-cast branch, always LEFT/RIGHT/DualCast per the juggle; and
    // Actuation_Direct.cpp's self/target concentration-offense streams,
    // always LEFT) either always pass false or always pass true per their own
    // delivery model (concentration forks off before ownedCast, so the two
    // never mix at one call site). a_stopPct: a HEAL-ONLY concept (a client
    // restore threshold read by seat 0x07); offense has no such threshold in
    // scope -- always 0.
    //
    // Worker-safe. CREATE-OR-REFRESH: call every tick the gambit still wins --
    // a repeat call with the SAME (spell, target, hand, concentration,
    // stopPct) is a cheap refresh; a CHANGE releases and re-requests (no
    // in-place re-point on RequestCast's rich payload). Returns whether
    // a_follower now holds a LIVE claim on the SLOT this call resolved to
    // (false -> caller falls back to the legacy AI-first-grace + force-on-miss
    // hybrid). No-op (returns false) when APMF is absent, its resolved interface
    // has no RequestCast slot (ABI < 5), or Config::g_apmfCast is off.
    //
    // A `false` IS AMBIGUOUS ON ITS OWN and callers must NOT treat it as one
    // condition (fix/mfo-no-decline-fallback, marth 2026-09-07: "without APMF,
    // it needs to just work, whatever unpolished way works. With APMF theres no
    // fallback for it. APMF shoudl work"). Pair it with
    // `OffenseCastClaimSupported()` below to split the two halves of that rule:
    //   * false + NOT supported  -> APMF (or the facet, or the toggle) is ABSENT.
    //     The legacy AI-first-grace + force-on-miss hybrid is the SUPPORTED
    //     degrade contract -- run it, byte-identical to a world with no APMF.
    //   * false + supported      -> APMF is PRESENT and CAPABLE and said NO.
    //     That is a BUG TO FIX IN APMF, never a condition to degrade through:
    //     FAIL CLOSED, log loudly, do NOT route around it into the legacy path.
    //
    // a_fireOnce (ABI v47, anim-residue plan A2): file the claim with kCastFlag_FireOnce, so it casts AT MOST ONCE on any
    // caster type (the bound belongs to the CLAIM, not the caster the engine builds). The caller decides (cast/BuffRoad.cpp
    // BuffFireOnce, the one place) and gates on FireOnceSupported(); this call REFUSES (false, logged once, fail closed) a
    // fire-once ask on a Harbinger that would ignore the bit, on a concentration claim, and on a Reanimate spell without a
    // corpse target. Part of the claim's identity: a change releases and re-files. Default false: every other claim is
    // filed byte for byte as before. Poll OffenseCastFired() for its one cast, then release (the caller's job).
    bool ClaimOffenseCast(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target,
                          std::int32_t a_hand = kApmfHandLeft, bool a_concentration = false,
                          std::uint32_t a_stopPct = 0, bool a_fireOnce = false);

    // ABI v47 FIRE ONCE (kCastFlag_FireOnce). Does the resolved Harbinger serve it: abiVersion >= 47 AND Config::g_apmfCast AND
    // castSeats carries kCastSeat_FireOnce (read through CastSeatCoverage, kept for the session)? The caller ALSO checks every
    // candidate row's own seat bit (cast/SeatRows.h FireOnceServed). False = the bit would be ignored and the claim would repeat:
    // the caller keeps today's road. Any thread.
    bool FireOnceSupported();

    // ABI v47: has the FIRE-ONCE claim this follower holds on `a_hand` for `a_spell` fired its one cast? GetClaimEndReason(handle)
    // == kClaimEnd_Fired, readable WHILE the claim stands (the caller then releases it). False for no such claim, a claim that
    // is not fire-once, or ABI < 47. Worker-safe (the bridge lock, then one lock-free Harbinger read).
    bool OffenseCastFired(RE::FormID a_follower, std::int32_t a_hand, RE::FormID a_spell);
    // 11-25 deck-strict: the bridge reads GetClaimEndReason BEFORE it releases or supersedes a fire-once claim, so a Fired end is
    // never lost with the claim. TakeFireOnceSpent: true ONCE if that follower's fire-once claim for a_spell was found Fired at its
    // release (the caller then treats it as a fire observed). Cleared when a new fire-once claim is filed and at the load boundary.
    // Review A2: the latch names the claim's TARGET (a_target = the one the caller would file); another target's latch is left alone.
    // Returns WHEN it was latched (the never-landed window starts there), nullopt for none or one older than kHoldLastSeenCapMs.
    std::optional<std::chrono::steady_clock::time_point> TakeFireOnceSpent(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target);

    // Worker-safe. Is the offense-cast CLAIM CHANNEL itself available right now --
    // i.e. would a `false` from ClaimOffenseCast above mean "APMF REFUSED" rather
    // than "there was nothing to ask"? True iff APMF is present AND its resolved
    // interface actually carries the v5 RequestCast slot AND Config::g_apmfCast is
    // on. Deliberately mirrors ClaimOffenseCast's own three non-arbitration early
    // returns (they sit beside each other in APMFBridge.cpp and read the SAME
    // `g_apmf`/`abiVersion`/toggle, so the two cannot drift); it does NOT re-check
    // the caller-controlled argument guards (a_follower/a_spell != 0), which every
    // call site already satisfies by construction.
    bool OffenseCastClaimSupported();

    // ── ABI v35 CLAIM DRY RUN (MFO-B2): "would Harbinger refuse this cast claim right now?" ──
    // Worker-safe (takes g_mx briefly; Harbinger's CanServe is read-only and callable from any thread the
    // real call is). Asks about EXACTLY the APMF_CastRequest ClaimOffenseCast (a_heal false) or ClaimHealCast
    // (a_heal true, a_healDual = its a_dual) would file with these arguments, through the SAME builder, and
    // about the shape it would FINALLY file (the kCastFlag_OwnLineOfSight retry: refused with the bit, the
    // retry's answer is the answer). Files nothing. Used BEFORE commitPreempt (cast/CastOn.cpp) so a claim
    // Harbinger would refuse never displaces the incumbent.
    //   Refused  -- the claim call would return false now (Harbinger refused); *a_why names the refusal.
    //   Accepted -- every call-time check passes (what Drain decides later is NOT covered: APMF_API.h
    //               ServePending; MFO-B2's residual).
    //   Unknown  -- not asked: Harbinger absent or ABI < 35, the claim call's own toggle / argument early
    //               returns (it would not file), an identical claim already stands on that slot (the real
    //               call files nothing new), or CanServe failed (logged once). The caller proceeds as before.
    enum class ServeAnswer : std::uint8_t { Unknown, Accepted, Refused };
    ServeAnswer CanServeCast(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target,
                             std::int32_t a_hand, bool a_concentration, std::uint32_t a_stopPct,
                             bool a_heal, bool a_healDual, std::string* a_why, bool a_fireOnce = false);

    // Does the resolved Harbinger carry the BUFF / SUMMON / ROWLESS cast seats (0x06 / 0x07 / 0x0A / 0x0D on
    // the Ward, Summon, Cloak, Light, Invisibility, BoundItem, Armor and Script casters; ally buff aim,
    // summon / reanimate native placement, Script-row service of a rowless spell)? There is NO capability
    // bit and NO ABI bump for them (the seats landed at ff2f884 with kABIVersion still 18; ABI 19 followed), so the gate is the RELEASE
    // BOUNDARY: abiVersion >= 19 AND Config::g_apmfCast. Harbinger main's order is 7fd5908 (ABI 18), ff2f884
    // (the seats), d8bb76d (ABI 19), so any MAIN build reporting ABI >= 19 has the seats and ABI 18 may not. (The unmerged feat/apmf-combat-moveto
    // branch builds reported ABI 19 without the seats; merged: do not deploy a branch build.) Any thread.
    // Gates the NEW claim kinds only (cast/BuffRoad.cpp): below it they stay on the direct road, because
    // on an older Harbinger such a claim never fires and the never-fired release has no direct fallback.
    bool CastSeatsSupported();

    // ABI v46 CAST SEAT COVERAGE (adopt-seats): APMF_ServeInfo::castSeats, the CastSeatCoverage bits of what this Harbinger's
    // cast seats cover (which engine caster rows a kIntent_Cast claim can drive). Read only when abiVersion >= 46 (an older
    // APMF writes nothing there); below that, or with Harbinger absent, 0. It describes the INSTALL, not an actor or spell, and
    // never changes after kDataLoaded, so it is asked once per session through a CanServe dry run that files nothing; a
    // 0 answer (asked before the seats were written, or every seat off) is asked again after kSeatsRetryMs, a non-zero one is
    // kept for the session (Acquire() clears it). Any thread.
    std::uint32_t CastSeatCoverage();

    // CARD G7 (Harbinger ABI v42, kCastFlag_CorpseTarget). Does the resolved Harbinger aim a Reanimate claim at the
    // corpse the claim names (its Reanimate caster seats, core/ReanimateSeat.cpp)? abiVersion >= 42 AND
    // Config::g_apmfCast. True: ClaimOffenseCast of a Reanimate-effect spell at another actor is filed with
    // kCastFlag_CorpseTarget (the request builder sets it; no caller passes a flag). False: the caller keeps the
    // target-0 claim and the engine picks its own corpse (the documented degrade on an older Harbinger). Harbinger
    // refuses the bit when its seat is not installed (VR, an unverified build, [CastSeats] EnableReanimateSeat=0):
    // that is a refusal like any other, logged, never routed around. Any thread.
    bool CorpseTargetSupported();

    // Worker-safe. Release the offense-cast claim(s) now (the combat-target claim, if
    // any, is left alone) on BOTH hands -- releasing one hand must never disturb the
    // other's independent claim, so a caller that wants only ONE hand released again
    // resolves and re-Claims that hand alone rather than calling this (today's two
    // call sites -- Scheduler's !castSeen and Followers' dismissal teardown -- both
    // mean "nothing is wanted at all anymore", so releasing everything is correct for
    // them). A mirrored DualCast claim is released exactly once (its shared handle is
    // torn down as the single claim it is, not double-released). Call the instant no
    // cast rule holds (Scheduler !castSeen) so the claim releases crisply, not after
    // the round-robin-aware expiry backstop.
    // Worker-safe. REFRESH the cast claim(s) MFO already holds on `a_hand` --
    // without re-requesting anything (F9, 2026-09-08). This is the "my cast is
    // already running, I only need to keep it alive" call, made by Actuation's
    // satisfied-in-flight gate instead of re-entering the whole claim/equip/
    // consent path for a rule that has nothing new to ask for.
    //
    // WHAT IT DOES: replays each live claim's OWN stored (spell, target, hand,
    // concentration, stopPct, deny-only) tuple through the same create-or-refresh
    // helper every claim call uses. Because the tuple is by construction identical
    // to what is stored, the identity compare matches: the TTL is renewed in place
    // (the ABI-6 liveness check, the lazy delivery-flip proxy read, the heartbeat
    // Repoint, and the `refreshed` stamp Tick()'s FacetExpiry sweep reads). It can
    // never change a hand mode, never re-point a target, and never tear down a
    // claim that is still in force.
    //
    // IT CAN STILL MINT A HANDLE, and saying otherwise would be false: a stored
    // handle APMF has already auto-expired takes the aged-out branch and is
    // RE-REQUESTED from here -- correct (the rule still wants it), and not a
    // concurrent second claim (the dead handle is dropped first; one claim exists
    // at every instant, and there is no live charge left to interrupt).
    //
    // a_hand: kApmfHandLeft -> the left offense slot AND the left heal slot (the
    // two can stand together); kApmfHandDualCast -> the mirrored dual claim,
    // re-mirrored so both slots' stamps move together; anything else -> the right
    // offense slot AND the right heal slot (feat/mfo-perhand-heal).
    //
    // RETURNS true when at least one claim on that hand is still live afterwards.
    // A `false` means the claim really is gone (APMF aged it out, or the
    // fail-closed never-published split dropped it) -- the caller must then fall
    // through to its normal claim path, NOT treat the rule as satisfied. It is not
    // an APMF refusal and must never be logged as one.
    //
    // `a_holdSpell` (2026-09-08): NON-ZERO marks this a HOLD refresh -- feeding a
    // claim whose own rule is being HELD OFF (Actuation's cast-hand lock holding a
    // re-aim) rather than one whose (spell,target) still matches -- and names the
    // ONE spell being held for. Three consequences, all the caller's to respect:
    //   * it REFUSES on ABI < 6, for the same reason RefreshHealCastClaim does (no
    //     IsClaimLive to ask, so the refresh would bump MFO's stamp for a claim
    //     APMF may have expired and stop the only sweep that could end the hold);
    //   * only claims NAMING that spell are replayed. On the LEFT hand an offense
    //     claim and a heal claim can stand together, and a held offense re-aim
    //     renewing a coexisting heal claim would slip that heal past its own
    //     never-observed cap -- that cap gates RefreshHealCastClaim's answer and
    //     reads `created`, while the claim's LIFE is `refreshed`, which this bumps;
    //   * the CALLER must bound how long it keeps calling. A claim that can never
    //     fire must not be renewed forever, which is what kHealHoldNeverObservedMs
    //     bounds on the heal side, and the caller's evidence for "still firing"
    //     must be RECENT (ComposedCast::ObservedFiring's window) -- the raw
    //     `observed` latch is never cleared by any offense release path.
    // 0 (the default) = the in-flight caller: every claim on the hand, no refusal.
    bool RefreshOwnedCastOnHand(RE::FormID a_follower, std::int32_t a_hand,
                                RE::FormID a_holdSpell = 0);

    void ReleaseOffenseCast(RE::FormID a_follower);

    // Worker-safe. Release a_follower's concentration offense claim the moment its target is
    // dead (ClickUp 86e3eb078); logs one [cast] line. True = released. No claim / target alive = false.
    bool ReleaseOffenseCastOnDeadTarget(RE::FormID a_follower);

    // Worker-safe. Release ONLY the cast claim(s) standing on ONE hand -- the other
    // hand's independent claim, and every non-cast facet, are untouched. Added for
    // RANK PREEMPTION (marth 2026-09-08: the gambit list order IS the priority
    // order, and a higher-ranked rule reaching the cast path must be able to TAKE a
    // hand from a lower-ranked incumbent rather than wait for its condition to go
    // false). ReleaseOffenseCast above cannot serve that: it is whole-follower by
    // design, and using it would drop the OTHER hand's unrelated claim as
    // collateral.
    //
    // a_hand: kApmfHandLeft -> the left offense slot; anything else -> the right
    // offense slot. **The HEAL slot is deliberately NOT touched, on either hand.**
    // A heal claim is bookkept by ComposedCast (its [cfc] watch slot, its CastBounds
    // arm, its hold record), so releasing the APMF claim from under it would leave
    // all three armed for a claim that no longer exists -- `ComposedCast::End` is
    // the seam that takes them down together, and a caller displacing a heal must
    // go through it. (This function used to drop `heal` unconditionally for the LEFT
    // hand, which also meant an offense claim being displaced took an unrelated
    // coexisting heal with it.) `GetHealCastSpell` below is how a caller tells the
    // two apart.
    //
    // A MIRRORED DUALCAST CLAIM IS RELEASED WHOLE from either hand -- one APMF
    // handle occupying both, arbitrated as one claim, with no half-release to make.
    // Preempting one hand of a dual cast ends that dual cast, deliberately.
    void ReleaseCastClaimOnHand(RE::FormID a_follower, std::int32_t a_hand);

    // ── combat-target facet CLAIM: PER-COMBAT ────────────────────────────────────
    // Worker-safe. CLAIM the combat-target facet for this follower (APMF records the
    // owner; the intended `a_target` rides along). This does NOT command the target —
    // MFO commands it via Targeting::Command itself. RE-POINTS the claim in place when
    // the target changes (same handle, via APMF Repoint — a mid-battle retarget is not a
    // release). `a_create`: true creates the claim if none exists yet — both a CAST
    // directive and an Attack directive pass true, so a pure-melee follower gets the
    // same arbitration a caster does (Actuation.cpp's kActAttack handler); pass false to
    // re-point ONLY an existing claim without ever creating one. No-op when APMF is
    // absent or Config::g_apmfCast is off.
    void ClaimCombatTarget(RE::FormID a_follower, RE::FormID a_target, bool a_create);

    // Worker-safe. Keep the follower's EXISTING combat-target claim alive (refresh its
    // expiry timestamp only — no create, no re-point). Call every in-combat service tick
    // so the claim persists across non-targeting rules (potion/flee/wait) for the WHOLE
    // fight; it is released by the expiry sweep only once this STOPS being called (i.e.
    // combat ended). No-op if the follower holds no combat-target claim.
    void RefreshCombatTarget(RE::FormID a_follower);
    // The FormID of the foe this follower's LIVE ch.6 combat-target claim names (0 when no
    // claim stands, APMF is absent, or the claim handle was released). READ-ONLY, same g_mx
    // contract as GetHealCastTarget; worker- and combat-thread-safe. Added for the passive
    // `[deadtgt]` diagnostic (Scheduler.cpp, ClickUp 86e3eb078): "ch.6 intended target".
    RE::FormID GetCombatTargetClaim(RE::FormID a_follower);

    // ── ch.20 TARGET PIN (ABI v13, kIntent_TargetPin): MFO's foe choice, HELD ──────
    // Harbinger answers the engine's own combat-target selector (vtable slot 6) with the
    // pinned foe, so the engine's pick never reaches the follower. This is the EXECUTING
    // twin of ClaimCombatTarget above (ch.6 stays arbitration-only and unchanged).
    // Only Targeting.cpp calls these: Targeting::Command / Clear / ClearAll / Current
    // route here when Targeting's pin route is on (see Targeting.h), so every foe-target
    // caller is converted at that one choke point. Worker-safe (the tick's AddTask
    // worker, the same thread every other claim in this file is filed from); takes g_mx.
    //
    // THE PIN ENDS ON HARBINGER'S SIDE (target dead / disabled / unloaded / unresolvable, the
    // follower dead, or -- Harbinger fix/apmf-engagement-held -- the target is no longer a combat
    // target (it was one) or a held-engagement end fired): IsClaimLive turns false. (An OUTRANKED claim
    // is NOT ended -- Harbinger's Poll ends only the winner -- so it stays live.)
    // Tick()'s sweep marks it ENDED and Releases the handle (a no-op on a dead claim;
    // FIFO-cancels a still-pending one, so no orphan can survive a false judgement).
    // THE NO-LOOP RULE: when the gambit re-chooses an ended pin's foe, MFO re-pins it only
    // if that pin had gone LIVE -- MFO's foe selector skips dead / disabled / lost /
    // unloaded foes, so being re-chosen means MFO sees it trackable again. A pin that
    // never went live returns Suppressed until the gambit chooses a DIFFERENT foe (a fresh
    // choice) or the pin is released (INTEGRATION.md "How the pin ends").
    enum class PinResult {
        Pinned,       // a NEW pin was filed (first pin, a changed target, or a re-pin)
        Unchanged,    // already pinned (or pending) on this target: not an action
        Suppressed,   // an ended pin that never went live, on this same target: not re-pinned; or (ABI v31)
                      // a target given up after a NOT ENGAGED end (EngageGivenUp below): not pinned
        Invalid,      // no follower / no target / self-target: nothing filed
        SeatAbsent,   // APMF absent, ABI < 13, or a synchronous refusal (= ch.20 seat not
                      // installed -- the only synchronous refusal MFO's valid params can hit)
    };
    // True when APMF is present at ABI >= 13 -- two of ch.20's three availability gates.
    // The third (the seat is installed) is only observable as a synchronous refusal of
    // the first pin (APMF ControlMap::EnqueueRequest), reported as PinResult::SeatAbsent.
    bool TargetPinOffered();
    // a_ownLos (ABI v18): the follower is a bow/staff user, so the pin carries
    // kTargetPin_OwnLineOfSight (it pauses while Harbinger's own ray to the foe is not VISIBLE).
    // Ignored below v18; melee passes false.
    PinResult PinTarget(RE::FormID a_follower, RE::FormID a_target, RE::ActorHandle a_targetHandle,
                        bool a_ownLos = false);
    // Release this follower's pin (live or ended) and forget it. No-op when none.
    void ReleaseTargetPin(RE::FormID a_follower);
    void ReleaseAllTargetPins();
    // The pinned foe while the pin stands (live, or filed and not yet drained); an
    // EMPTY handle when there is none or Harbinger ended it.
    RE::ActorHandle PinnedTarget(RE::FormID a_follower);
    // Pins currently standing (not ended) -- the Diagnostics targeting line.
    std::size_t TargetPinCount();

    // ── ch.21 COMBAT ENTRY (ABI v14, kIntent_CombatEntry): the engage-on-sight gambit ──
    // Harbinger calls the engine's own Actor::StartCombat(target) ONCE, on the game thread,
    // one frame after the claim is applied (Harbinger INTEGRATION.md "Starting a fight").
    // MFO's only client is the hidden "nearest visible enemy" out-of-combat gambit
    // (EngageOnSight.cpp, called from the Scheduler's party-OOC branch; ClickUp 86e3errnu); there is NO MFO direct road:
    // Harbinger absent or older than v14 = the gambit is inert.
    // THE CLAIM ENDS ON HARBINGER'S SIDE: engine refused / entry not attempted / combat
    // ended / owner or target dead, disabled, unloaded, unresolvable. IsClaimLive turns
    // false; Tick()'s sweep marks the entry ENDED and Releases the handle (a no-op on a dead
    // claim; FIFO-cancels a still-pending one). MFO never Repoints it: a new target is a
    // NEW request, and an ended entry is only ever forgotten, never re-filed by this table
    // (EngageOnSight's per-follower given-up set is the no-loop rule).
    // Worker-safe (the tick's AddTask worker); takes g_mx.
    enum class EntryResult {
        Filed,        // a NEW entry claim was filed; *a_outHandle carries it
        Standing,     // this follower already holds an entry (live, pending or ended-unconsumed)
        Invalid,      // no follower / no target / self / the player: nothing filed
        SeatAbsent,   // APMF absent, ABI < 14, or a synchronous refusal (VR, runtime,
                      // [CombatEntry] bCombatEntry=0, self-check) -- session-stable
    };
    enum class EntryState {
        None,         // no entry held for this follower
        Standing,     // filed and not ended (live, or not yet drained by Harbinger)
        Ended,        // Harbinger ended it (the sweep saw IsClaimLive false); not yet forgotten
    };
    // True when APMF is present at ABI >= 14 AND no synchronous refusal has been seen this
    // session (the ch.21 seat is installed as far as MFO can tell).
    bool CombatEntryOffered();
    // a_engageRange = APMF_Param::fval, the engage reaction distance from the follower (units): Harbinger
    // drops a not-actively-hostile target beyond it and ends the follower's combat. 0 = none.
    EntryResult RequestCombatEntry(RE::FormID a_follower, RE::FormID a_target, std::uint32_t* a_outHandle,
                                   float a_engageRange = 0.0f, bool a_inFight = false);
    // (a_inFight: filed by the in-fight road, EngageOnSight::ServiceInFight; the sweep keys its kill switch on
    // bJoinPartyFights for these and on bEngageOnSight for the rest.)
    // The follower's entry state; *a_outTarget (may be null) = the entry's target. *a_outEndReason (may be
    // null) = the APMF_API::ClaimEndReason read when the end was noticed (kClaimEnd_None while standing, and
    // always below ABI 31).
    EntryState CombatEntryStateOf(RE::FormID a_follower, RE::FormID* a_outTarget,
                                  std::uint32_t* a_outEndReason = nullptr);

    // ── ABI v31 CLAIM END REASON + THE NOT-ENGAGED GIVE-UP (apmf/CombatEntry.cpp, marth 2026-10-27) ──
    // Harbinger ends a held engagement (a ch.20 pin or a ch.21 entry) as NOT ENGAGED when the target is past
    // the engage range and not attacking the party (kClaimEnd_NotEngaged) or after 20 s with no path progress
    // (kClaimEnd_NoPathProgress, which counts as not engaged). It also ends the follower's combat. MFO then
    // GIVES THAT TARGET UP for that follower, recorded by the pin / entry sweep at the moment the end is
    // noticed (on any lap, in or out of party combat): PinTarget returns Suppressed for it and
    // engage-on-sight does not enter it. It lifts on STATE only, never on a timer: the target moved more
    // than kGiveUpMoveU (512u, apmf/CombatEntry.cpp) from where it was given up, or it BECOMES hostile to the party / starts fighting a
    // party member (a rising edge against its state when given up), or he closed on it by kGiveUpMoveU or
    // more since, or (a range drop) he is back inside the engage range that dropped it. A dead, disabled or unresolvable target
    // is dropped. Not saved, cleared on a load. Below ABI 31 nothing is recorded (today's rules hold).
    // True when the live APMF reports ABI >= 31 (GetClaimEndReason exists).
    bool ClaimEndReasonOffered();
    // kClaimEnd_NotEngaged or kClaimEnd_NoPathProgress.
    bool IsNotEngagedEnd(std::uint32_t a_reason);
    // Short log text for an APMF_API::ClaimEndReason ("no path progress", "none (no record)" ...).
    const char* ClaimEndReasonName(std::uint32_t a_reason);
    // Is a_target given up for a_follower? Evaluates the lift first (state reads: worker or main thread)
    // and logs a lift. *a_firstAsk (may be null) is true the first time a caller is told "given up" for
    // this record, so a caller can log its refusal once.
    bool EngageGivenUp(RE::FormID a_follower, RE::FormID a_target, bool* a_firstAsk = nullptr);
    // Every target given up for a_follower, after the lift check (engage-on-sight's probe skips them).
    std::vector<RE::FormID> EngageGiveUpsOf(RE::FormID a_follower);
    // Forget a_follower's give-ups (dismissal / MFO off). No-op when none.
    void ForgetEngageGiveUps(RE::FormID a_follower);
    // Release (if still standing) and forget this follower's entry. No-op when none.
    // Release STOPS NOTHING (Harbinger's contract): the fight is the engine's.
    void ForgetCombatEntry(RE::FormID a_follower);

    // ── ch.22 COMBAT RE-ENTRY DENY (ABI v15, kIntent_CombatReentryDeny): the retreat ──────
    // apmf/ReentryDeny.cpp. Harbinger's recipe "retreat = StopCombat once + deny re-entry":
    // the retreat claims the deny, the handle stays PENDING until IsClaimLive reads true, and
    // ONLY THEN is the single StopCombat posted (Packages::RetreatReengage, the retreat's own
    // main-thread road) by Tick()'s sweep. Worker-safe; its own mutex (never g_mx).
    // ClaimRetreatReentryDeny: true = filed (the caller must NOT post its own StopCombat --
    // the sweep does, on live); false = Harbinger absent, ABI < 15, or the seat refused
    // (session-stable) -> the caller keeps the shipped immediate StopCombat.
    enum class DenyState {
        None,      // no deny for this follower (never claimed, or released)
        Pending,   // filed, not yet read live (StopCombat not posted yet)
        Live,      // read live at least once and not ended (StopCombat posted)
        Ended,     // Harbinger ended it (window elapsed / owner dead) after it was live
        Degraded,  // it NEVER went live (a Harbinger apply failure): this retreat is DEGRADED to
                   // the per-re-entry StopCombat (review of 497b6cd SEV-4 #2; marth's policy call pending)
    };
    bool      ClaimRetreatReentryDeny(RE::FormID a_follower);
    DenyState RetreatReentryDenyStateOf(RE::FormID a_follower);
    // Release (if held) and forget. No-op when none, so every retreat end may call it.
    void      ReleaseRetreatReentryDeny(RE::FormID a_follower, const char* a_why);

    // ── ch.23 PURSUIT LEASH (ABI v16, kIntent_PursuitLeash): the in-combat leash ──────────
    // apmf/PursuitLeash.cpp. Anchor = the player, radius = what the Scheduler passes
    // (Confidence::LeashRadius). ServicePursuitLeash files the claim on the first call and
    // Repoints it ONLY when the radius leaves a band around the claimed one (no per-tick
    // churn); an ended / never-live claim is not re-filed until ReleasePursuitLeash (the
    // fight's end). No-op when Harbinger is absent, ABI < 16, or the seat refused.
    // Worker-safe; its own mutex (never g_mx).
    void ServicePursuitLeash(RE::FormID a_follower, float a_radius);
    void ReleasePursuitLeash(RE::FormID a_follower, const char* a_why);
    // fix/mfo-unreachable-flyer: does a ch.23 claim stand for him right now (filed, not
    // ENDED)? The Scheduler's [reach] hold line reads it, so "holding by the player" is
    // never claimed when no leash can hold him (principle 7). Read-only; takes g_leashMx.
    bool PursuitLeashStanding(RE::FormID a_follower);

    // ── ch.29 PROJECTILE AIM (ABI v36, kIntent_ProjectileAim): the class miss budget ──────
    // apmf/AimClaims.cpp (card H5). The pump's sweep files one standing claim per managed
    // follower of a ranged class (Archer / Scout / Witchhunter / Ranger / Jaqspur) with that
    // class's budget (Config::g_aimBudget<Class>), re-files on a class change and releases when
    // the class stops being ranged. ReleaseAimClaim is the dismissal / MFO-off road. No-op when
    // Harbinger is absent, ABI < 36, the class add-on is inactive, or the seat refused.
    // Worker-safe; its own mutex (never g_mx).
    void ReleaseAimClaim(RE::FormID a_follower, const char* a_why);

    // ── ch.32 AVERSION (ABI v41, kIntent_Aversion): the class "less likely to be targeted" passive ──────
    // apmf/AversionClaims.cpp (card H2). The pump's sweep files one standing claim per managed, living follower
    // whose class state carries the Conjurer or Healer passive, with his weight (Config::g_aversionConjurer /
    // g_aversionHealer; a mastered, unequipped class gives none, and so does one held by Dragonborn: Q107), re-files on a weight change and releases
    // at weight zero or death. ReleaseAversionClaim is the dismissal / MFO-off road. No-op when Harbinger is
    // absent, ABI < 41 (logged once), the class add-on is inactive, bClassAversion is off, or the seats refused.
    // Worker-safe; its own mutex (never g_mx).
    void ReleaseAversionClaim(RE::FormID a_follower, const char* a_why);

    // ── ch.18 ATTACK SELECTION (ABI v34, kIntent_AttackSelection): the class attack mix ──────
    // apmf/AttackMix.cpp (card C8). The pump's sweep files one standing claim per managed
    // follower whose package class (Classes::PackageClass: equipped tier 2+, Dragonborn = picked T4)
    // has a power-share ceiling / floor in the class table, declared as SetAttackMix (Normal +
    // Power governed, deny-only through the share rule). Re-declares on a class change, releases when
    // the class is unequipped / classes go off. ReleaseAttackMix is the dismissal / MFO-off road. No-op
    // when Harbinger is absent, ABI < 34, the class add-on is inactive, or the seat refused.
    // Worker-safe; its own mutex (never g_mx).
    void ReleaseAttackMix(RE::FormID a_follower, const char* a_why);

    // ── ch.3 STANCE (ABI 1, kIntent_Stance): act.sneak, class plan card G1 -- apmf/SneakClaims.cpp ──────
    // ServiceSneakRule: the act.sneak rule of table a_table was reached with its condition true this lap. Files the
    // follower's ONE ch.3 claim if none stands (not while he swims or rides) and marks the rule as standing. The hold
    // is counted in TABLE LAPS: each table calls NoteSneakTableLap just before its rule scan really runs, and three
    // counted laps in a row without the rule release the claim. A service that returns before its scan never ages it.
    // NoteSneakRuleStands: the scan reached the rule but passed it over (cannot act, cooling), so the hold stands
    // without a file. The sweep re-files (throttled, ~3 s) while the claim is live and IsSneaking reads false. In
    // combat (InCombat) it files nothing and releases a standing claim unless bSneakInCombat (dev switch, default OFF)
    // is on. Returns nullptr when the claim is held, else the reason it is not (Harbinger absent, refused, the combat
    // switch, swimming or riding). The caller treats both as TRANSPARENT. ReleaseSneak is the dismissal road.
    // Worker-safe, its own mutex (never g_mx).
    enum class SneakTable : std::uint8_t { Combat, Logistics };
    const char* ServiceSneakRule(RE::Actor* a_follower, SneakTable a_table);
    void        NoteSneakRuleStands(RE::FormID a_follower, SneakTable a_table);
    void        NoteSneakTableLap(RE::FormID a_follower, SneakTable a_table, bool a_ownCombat);
    void        ReleaseSneak(RE::FormID a_follower, const char* a_why);
    // True while the follower holds G1's ch.3 stance claim (a handle stands). G2 reads it: with bSneakInCombat off the claim is
    // released in combat, so "his sneak is MFO's" and "bSneakInCombat or this" is the gate for the hold row. Worker-safe.
    bool        SneakClaimHeld(RE::FormID a_follower);
    // Card G3 (Concealment): the hide run and the G2 hold after it OWN the stance. HoldSneakForHide files the claim if none stands
    // and marks it hide-held: the in-combat refusal (bSneakInCombat off) and the table-lap aging do not apply to this owner.
    // nullptr = held; otherwise why not (the caller logs it). ReleaseSneakHide drops the mark and the claim unless a table rule
    // also wants it. Both: AddTask worker. Idempotent.
    const char* HoldSneakForHide(RE::Actor* a_follower);
    void        ReleaseSneakHide(RE::FormID a_follower, const char* a_why);

    // ── G2 Layer 1 HOLD ROW (apmf/HideClaims.cpp): ch.1 kIntent_MovementBlock + ch.7 kIntent_CombatAction (Offense | Cast) ──
    // HideHoldSupported: Harbinger (ABI >= 6) is present; false = the hold row is not generated at all (logged once, never a
    // stand-in). ServiceHideHold: once per IAUS lap, want = true only when the picked step is the hold row; files both claims
    // (re-files one Harbinger ended), want = false releases both. ReleaseHideHold: dismissal / stand-down / combat end.
    // Worker-safe, own leaf mutex (never g_mx). Everything else that ends the hold is the sweep (his combat ended, not
    // sneaking, G1's claim gone, gone / dead / unloaded, the IAUS stopped asking) and ClearHideClaims (a load).
    bool HideHoldSupported();
    void ServiceHideHold(RE::Actor* a_follower, bool a_want);
    void ReleaseHideHold(RE::FormID a_follower, const char* a_why);

    // ── ch.24 HELD-HEAL APPROACH (ABI v19, kIntent_CombatApproach): apmf/CombatApproach.cpp ──
    // X = the held heal's recipient, R = fHealApproachRadius. One claim per follower; a no-op below
    // ABI 19 / seat refused / recipient blocked this fight. Release: a_hand names the hand whose
    // claim to end (kApproachAnyHand = whichever stands); a_fightOver also clears the per-fight
    // never-re-file set. Worker-safe; own mutex (never g_mx).
    inline constexpr std::size_t kApproachAnyHand = ~std::size_t{ 0 };
    void ServiceHealApproach(RE::FormID a_follower, std::size_t a_hand, RE::FormID a_recipient);
    // Can the ch.24 approach NOT bring sight back to a_recipient for a_follower right now? True when no approach
    // is possible (below ABI 19, the seat refused) or Harbinger gave up on / refused / never served that recipient
    // this fight (EngineDropped / TargetLost / Leashed / Refused / never-live). cast/HealRoad.cpp's never-fired
    // bound stops excluding held-through-lost-sight time for such a claim. Worker-safe; own mutex.
    bool HealApproachBlocked(RE::FormID a_follower, RE::FormID a_recipient);
    // marth 2026-10-11 (MFO-B234 / B238 R1): true ONCE after the approach to a_recipient was given up at the
    // approach floor (Holding at the tightest R, sight still lost for 5 s); the entry is consumed. The held heal
    // then releases with the exit token approach-blocked. Worker-safe; own mutex.
    bool HealApproachStuckTake(RE::FormID a_follower, RE::FormID a_recipient);
    void ReleaseHealApproach(RE::FormID a_follower, const char* a_why,
                             std::size_t a_hand = kApproachAnyHand, bool a_fightOver = false);
    // Does a held-heal ch.24 approach claim stand for a_follower? (The offense approach yields to it.) Own mutex.
    bool HealApproachStands(RE::FormID a_follower);

    // ── ch.24 OFFENSE APPROACH (ABI v19), ClickUp 86e3m5ff8: apmf/OffenseApproach.cpp ──
    // Called by Evaluator's foe selector when EVERY candidate foe of a sight-needing rule is occluded: files /
    // refreshes / tightens a ch.24 approach toward a_foe (the pinned foe). Release when a sighted candidate returns,
    // the foe dies, the rule stops asking, retreat / combat end / dismissal. A held-heal approach on the same
    // follower takes precedence. No-op below ABI 19 / seat refused. Worker-safe; own mutex (never g_mx).
    // a_touchSpell: the rule's spell has Touch delivery -> the goal closes to touch range; every other offensive spell
    // holds the mage standoff (R never below kOffenseStandoff = 1024). a_refileGap: block a re-file for a few seconds
    // (used on combat-ended only; a sight release is debounced by the 1.5 s dwell, see NoteOffenseSight).
    void ServiceOffenseApproach(RE::FormID a_follower, RE::FormID a_foe, bool a_touchSpell = false);
    void ReleaseOffenseApproach(RE::FormID a_follower, const char* a_why, bool a_fightOver = false, bool a_refileGap = false);
    // The selector saw a candidate foe MEASURED Visible (not Unknown: that is neutral and not passed here): ends the all-occluded run; releases a standing claim once
    // sight has held the dwell (apmf/OffenseApproach.cpp kSightDwellMs).
    void NoteOffenseSight(RE::FormID a_follower);
    // READ-ONLY (fix/sight-wins-buff-release; no behaviour): OffenseApproachStands = a ch.24 offense approach is filed for the follower.
    // OffenseApproachCannotFile = ServiceOffenseApproach could not file one at a_foe: the offense seat is refused / below ABI 19, or a_foe is
    // in the follower's blocked set this fight. Worker-safe; own mutex (g_offMx).
    bool OffenseApproachStands(RE::FormID a_follower);
    bool OffenseApproachCannotFile(RE::FormID a_follower, RE::FormID a_foe);

    // ── LOCKPICK HOLD (LP-M1, ClickUp 86e3edgha): ch.1 + ch.12 Idle v2 (ABI v17) ──
    // The pick window's two claims, filed together when a follower standing at a locked
    // chest starts to pick it (logistics/Lockpick.cpp): kIntent_MovementBlock (ch.1, the
    // follow package must not walk him off the lock mid-animation) and kIntent_Idle v2
    // with param.form = the IDLE (IdleLockPick) and param.target = the lock ref (Harbinger
    // INTEGRATION.md "Playing an idle at a target"). Harbinger makes ONE
    // AIProcess::PlayIdle per declaration; a Repoint with the same idle is a new
    // declaration (the caller replays once per clip length). Release resets only a HELD idle.
    // There is NO MFO direct road: Harbinger absent, older than v17, or a synchronous
    // refusal of the v2 idle = lockpicking is inert (an APMF below v17 would not refuse a
    // form, it would silently play IdleForceDefaultState instead -- hence the version gate).
    // Worker-safe (the tick's AddTask worker); takes g_mx.
    enum class PickHoldResult {
        Filed,        // both claims filed (the idle claim is PENDING until Harbinger's next drain)
        Standing,     // this follower already holds a lockpick hold
        Invalid,      // no follower / no idle / no lock / the lock is the follower: nothing filed
        SeatAbsent,   // APMF absent, ABI < 17, or the v2 idle refused at the call (VR, runtime,
                      // [Idle] bIdleV2=0, self-check) -- session-stable
    };
    enum class PickHoldState {
        None,         // no hold for this follower
        Pending,      // filed; Harbinger has not published the idle claim yet
        Live,         // IsClaimLive(idle) read true
        Ended,        // Harbinger ended the idle claim (not played / refused / owner died), or it
                      // was never seen live within the pending floor; already Released here
    };
    // True when APMF is present at ABI >= 17 AND no synchronous v2-idle refusal was seen.
    bool LockpickIdleOffered();
    PickHoldResult ClaimLockpickHold(RE::FormID a_follower, RE::FormID a_idle, RE::FormID a_lockRef);
    // Repoint the idle claim with the same idle + target (a NEW declaration: one more
    // PlayIdle). False when no live hold. The caller replays on the clip-length cadence, never mid-clip.
    bool ReplayLockpickIdle(RE::FormID a_follower);
    // a_unpausedSinceFiled = UNPAUSED seconds since ClaimLockpickHold (the caller's unpaused
    // service clock): a never-seen-live idle claim stays Pending below 2 s of running game.
    PickHoldState LockpickHoldStateOf(RE::FormID a_follower, double a_unpausedSinceFiled);
    // Release both claims (idle first, then the stand-still) and forget the hold. No-op when none.
    void ReleaseLockpickHold(RE::FormID a_follower);
    // Revert / load teardown: release and forget every hold.
    void ReleaseAllLockpickHolds();

    // Worker-safe. Once-per-pump sweep: release each claim not refreshed within its
    // expiry window (offense-cast backstop; combat-target = combat-end detector).
    // offense-cast/combat-target/weapon-order-equipment/heal-cast all use the
    // round-robin-aware FacetExpiry() (APMFBridge.cpp, anon ns) -- proven
    // round-robin-bound, not flat-cadence (2026-09-05: first the heal claim, then
    // the equipment claim, deck-captured); package-offer alone stays on the flat
    // kExpiry (proven genuinely flat-refreshed, Packages::Pump()); combat-action-
    // deny is unwired and inherits the flat backstop pending real evidence. Call
    // from the pump body.
    void Tick();

    // ── weapon-order EQUIPMENT facet CLAIM: PER-ORDER (ch.15) ───────────────────
    // Retires MFO's native weapon-order equip gate (CombatStyle.cpp's EquipGateThunk)
    // onto APMF's T2a CheckShouldEquip hook, mirroring the cast-select/CasterConsent
    // retirement above -- MFO still EXECUTES the force-equip itself (ActorEquipManager
    // forceEquip, Actuation.cpp's EquipWeapon/g_forcedWeapon); this claim only makes
    // APMF's OWN gate enforce "no spell/staff re-arm while the order holds the hands"
    // instead of MFO's own gate doing it natively. GATE-ONLY: APMF makes no engine
    // write for a param'd Equipment claim (APMF_API.h's kIntent_Equipment comment).
    //
    // Worker-safe. CLAIM (or refresh-in-place) the equipment facet for a_follower,
    // naming a_weaponForm (kIntent_Equipment, param.form = the forced weapon's
    // FormID). Call every tick the force-hold survives (Actuation::ReconcileForcedWeapon
    // when it decides to KEEP the hold) -- same "the claim call also refreshes" idiom
    // ClaimOffenseCast uses, so one call both engages a new hold and keeps an existing one
    // alive under the round-robin-aware FacetExpiry() backstop (2026-09-05: this
    // facet used to share the flat kExpiry and a deck capture on Cicero proved that
    // dropped a still-wanted claim ~919ms in -- ReconcileForcedWeapon runs from the
    // SAME per-follower Scheduler::Tick round-robin lap as cast-select, not a tight
    // beat, so it needed the same fix). RE-POINTS in place (same handle) if the held
    // weapon FormID changes (a melee<->ranged flip re-forces a different weapon).
    // No-op when APMF is absent or Config::g_weaponStyleControl is off.
    void ClaimEquipment(RE::FormID a_follower, RE::FormID a_weaponForm);

    // Worker-safe. Release the equipment claim. Call the instant the force-hold
    // actually releases (Actuation::ReleaseForcedWeapon, its single choke point --
    // reached from ReconcileForcedWeapon's release branch AND every teardown site
    // that force-unequips directly) so MFO's native gate re-enforces immediately if
    // APMF is absent, with no gap between "hands freed" and "gate re-armed".
    void ReleaseEquipment(RE::FormID a_follower);

    // Worker- AND combat-thread-safe (mutex-guarded read; the SAME g_mx every other
    // accessor here takes, matching IsOwnedCastActive's shape exactly). Does
    // `a_follower` currently hold a LIVE equipment facet claim? CombatStyle.cpp's
    // EquipGateThunk consults this to stand its OWN weapon-order deny down (APMF's
    // T2a now owns that enforcement) -- independent of, and checked alongside,
    // IsOwnedCastActive's existing cast stand-down; either, both, or neither may be
    // true for a given follower on a given tick. Returns false (native gate keeps
    // enforcing, byte-identical to pre-APMF) whenever APMF is absent, the claim was
    // never made, or it already expired.
    bool IsEquipmentClaimActive(RE::FormID a_follower);

    // Worker-safe (no lock of its own beyond IsEquipmentClaimActive's;
    // Loadout::Read is a plain form/equipped-object read, the same
    // discipline every other Loadout call already runs under on this tick).
    // Does a WEAPON currently own a_follower's RIGHT hand -- either because
    // Loadout::Read sees one equipped there RIGHT NOW (Grip::OneHanded/
    // TwoHanded), or because IsEquipmentClaimActive says an equip gambit holds a live
    // force-equip claim on one and will reassert it shortly even if the hand
    // reads momentarily empty (the exact race ClaimHealCast's hand rule, and
    // Loadout::PlanCastHand's a_weaponHandActive parameter, exist to close --
    // see both docs). The canonical "does a weapon own this hand" signal for
    // ANY cast hand-selection on the APMF-owned path; a_follower == nullptr
    // returns false.
    bool WeaponHandActive(RE::Actor* a_follower);

    // ── package-offer facet CLAIM: PER-EXCURSION (ch.9, T3 0x49) ────────────────
    // Worker-safe. CLAIM the package-offer facet for a_follower, naming a_packageForm
    // (kIntent_OfferPackage, param.form). While this claim is held, APMF's 0x49 hook
    // (Actor::CheckForCurrentAliasPackage) hands a_follower this package DIRECTLY,
    // unconditionally -- no alias fill, no quest-priority race, so a follower who is
    // package-locked by an outranking custom AI framework (the Cicero case) still
    // gets it. The CALLER owns the package's own runtime target (Packages.cpp writes
    // a targType-0 runtime handle into it BEFORE calling this) -- this bridge only
    // ever names the FormID. RE-POINTS in place (same handle) on a repeat call with a
    // DIFFERENT form; a repeat call with the SAME form is a cheap refresh (matches
    // EnsureClaimLocked's existing unchanged-claim fast path). No-op when APMF is
    // absent or Config::g_apmfLootTravel is off.
    //
    // Returns whether a_follower now holds a LIVE package-offer claim (false on a
    // no-op no-APMF call, OR on a live APMF that REFUSED the claim -- e.g. it lost
    // arbitration to a higher-basis client, or no channel serves the intent on an
    // older ABI). MFO IS AN APMF SHOWPIECE (Docs/STATUS.md): the caller uses this
    // to LOG a refusal loudly, never to silently fall back to a pre-APMF route --
    // with APMF present, the APMF path is committed, not a first-try-then-decline.
    bool OfferPackage(RE::FormID a_follower, RE::FormID a_packageForm);

    // Worker-safe. Release ONLY the package-offer claim (any combat-action-deny claim
    // held for the same follower, if any, is left alone -- release it separately).
    // Call the instant the excursion ends (arrival / loot done / abandoned) so the
    // follower's framework package resumes immediately, not after the expiry backstop.
    void ReleaseOfferPackage(RE::FormID a_follower);

    // ── ch.19 TRAVEL facet: LOOT-TRAVEL ROAD 2 (APMF ABI v10, A/B ONLY) ─────────
    // test/mfo-loot-travel-via-ch19 (2026-09-22), gated by
    // Config::g_lootTravelViaApmfTravel (bLootTravelViaApmfTravel, DEFAULT OFF).
    //
    // WHAT THIS IS. The ch.9 road above needs MFO to ship its OWN travel package
    // records (MFO_APMFLootTravelPackage0..3) and to write their Near-Reference
    // location itself. APMF v0.9.5's ch.19 kIntent_Travel does that whole job with
    // APMF's own records (Data/APMF.esl, EIGHT slots): the client names the
    // DESTINATION and APMF points its package, writes the location, files an
    // internal ch.9 offer at the client's basis, and ENDS the leg on arrival, on the
    // actor entering combat, or on the destination dying/being disabled/deleted.
    // So this is not a second claim beside the ch.9 one -- it REPLACES it for the
    // excursion that took this road. THE TWO ROADS ARE NEVER BOTH LIVE FOR ONE
    // FOLLOWER: on this road Logistics_Loot.cpp does not call
    // Packages::LootTravelFill/Retarget at all, so OfferPackage above is never
    // called for that excursion and MFO holds no ch.9 claim of its own.
    //
    // WHY IT IS KEYED BY LOOT SLOT, NOT BY FOLLOWER. The release edges all funnel
    // through Packages::LootTravelClear, and Logistics.cpp's sweeps call it with
    // a_follower == nullptr and only the slot index. The slot is therefore the only
    // key every release edge actually has.
    //
    // ABI. kIntent_Travel is ABI v10; MFO's byte-shared APMF_API.h mirror is at v10
    // (byte-identical to APMF's). The wrapper still gates on the LIVE
    // api->abiVersion >= 10 as defence.

    // Worker-safe. CLAIM (or RE-POINT, same handle) the ch.19 travel facet for
    // a_follower with a_destRef as the destination and a_radius as the arrival
    // radius in game units (APMF clamps to [50, 512] and logs any clamp; the value
    // in force is also written into the package's own stop radius, so the engine's
    // idea of "arrived" and APMF's cannot drift). a_slot is MFO's loot slot, which
    // owns the leg record. A repeat call on the same slot with a DIFFERENT
    // destination RE-POINTS in place (no release/re-claim churn) -- that is the
    // retarget road; a repeat call with the SAME destination is a cheap no-op.
    //
    // Returns whether the slot now holds a LIVE ch.19 claim. FALSE means APMF
    // REFUSED (absent, below ABI v10, Data/APMF.esl missing or disabled,
    // [Travel] bTravel=0, VR, a zero destination, or all eight APMF travel slots
    // busy) -- the ONE case where the caller falls back to the ch.9 control road,
    // because a refusal means APMF will do nothing whatsoever and "no looting" is
    // not an acceptable answer to it. Logged once per refusal reason class.
    bool ClaimLootTravel(RE::FormID a_follower, RE::FormID a_destRef, int a_slot, float a_radius);
    // LP-M2 (F-L3): RE-POINT this slot's EXISTING ch.19 leg to a WORLD POINT (ABI >= 11,
    // kTravel_ToPosition; Harbinger places and deletes its own XMarker there). Used for the
    // lockpick door leg so the path ends IN FRONT of a locked door and never enters its portal
    // (the engine's NPC door Activate unlocks without a skill check). False when the slot has
    // no ch.19 leg or APMF is below v11: the door leg is then not dispatched. The leg's
    // destination is Harbinger's marker, so ReadLootTravelLeg reads it as NOT ours (dest 0):
    // MFO's own M1 block timer and distance arrival govern the door leg. Takes g_mx.
    bool ClaimLootTravelToPoint(RE::FormID a_follower, const RE::NiPoint3& a_point, int a_slot, float a_radius);

    // Worker-safe. TRUE while a_slot holds a live ch.19 loot-travel claim. This is
    // what makes the A/B switch safe to flip mid-session: the road is chosen only at
    // a fresh DISPATCH, and a leg already in flight is retargeted (and released) on
    // whichever road started it, whatever the switch now says.
    bool HasLootTravelLeg(int a_slot);

    // Worker-safe. Release a_slot's ch.19 claim if it holds one; returns whether it
    // did. A no-op (false) on the ch.9 control road, which is what lets
    // Packages::LootTravelClear call it unconditionally at every release edge.
    // APMF never revokes a claim the client still holds -- it only ends the work it
    // started (Travel.cpp EndLeg) -- so this call is MANDATORY on every end of an
    // excursion that took this road, including the ends APMF reached first
    // (arrival, combat, destination gone, its own 120 s abandon).
    bool ReleaseLootTravelSlot(int a_slot);

    // Worker-safe. Release every ch.19 loot-travel claim held for a_follower,
    // whatever slot it sits in (the dismissal / retreat-preempt edge, which knows
    // the actor and not the slot). Returns how many it released.
    int ReleaseLootTravelFor(RE::FormID a_follower);

    // ── ch.19 LEG STATE (loot M2, APMF ABI v12 GetTravelLegState) ───────────────
    // Worker-safe (APMF's read is a mutex snapshot, "safe from any thread"; the
    // slot's handle/dest/follower are copied under g_mx and the call is made
    // OUTSIDE it). Returns FALSE when there is nothing to read: no APMF, an APMF
    // below ABI v12 (MFO requests 10; APMF hands back its newest struct and
    // abiVersion says how far it goes), or a_slot holds no ch.19 leg. The caller
    // then keeps its own observation (the Movement Blocked timer): that is the
    // documented degrade, not a mask.
    //   `ours`  = the state is about THIS slot's claim and destination
    //             (ownerHandle == our handle, or 0 while APMF has not composed it
    //             yet; destForm == our destination) AND it is not the state that
    //             stood before our own latest RequestEx/Repoint (its seq differs
    //             from the one read just before that call), so an ended leg's end
    //             is never re-read as the end of the leg that replaced it.
    //   `state` = an APMF_API::TravelLegState. Only meaningful when `ours`.
    struct LootLegState {
        bool          ours        = false;
        std::uint32_t state       = 0;
        std::uint32_t seq         = 0;
        std::uint32_t msInState   = 0;
        std::uint32_t blockedMs   = 0;
        std::uint32_t speed       = 0xFFFFFFFFu;
        std::uint32_t blockerKind = 0;
        RE::FormID    blocker     = 0;
        RE::FormID    dest        = 0;
        RE::NiPoint3  stall{};
    };
    bool ReadLootTravelLeg(int a_slot, LootLegState& a_out);

    // ── combat-action DENY facet CLAIM: PER-EXCURSION (ch.7, T1) ────────────────
    // Worker-safe. CLAIM the combat-action-deny facet for a_follower, naming
    // a_categoryMask (kIntent_CombatAction, param.ival -- an OR of
    // APMF_API::CombatActionCategory bits). While held, APMF denies the combat
    // behavior-tree leaves classified under the claimed categories (e.g.
    // kCombatActionCat_Offense denies Attack/Bash/RangedAttack/Cast*/etc). NOT
    // wired into the loot-travel dispatch by default (Logistics_Loot.cpp) --
    // MFO's own PACKAGE-THEFT guard already concedes loot-travel to a live combat
    // package on purpose (a follower who is actually fighting should keep
    // fighting); this helper exists for a caller that has a narrower, considered
    // need. No-op when APMF is absent or Config::g_apmfLootTravel is off. Returns
    // whether a_follower now holds a LIVE claim -- same showpiece-logging contract
    // as OfferPackage's return, for whichever caller eventually wires this in.
    bool ClaimCombatActionDeny(RE::FormID a_follower, std::uint32_t a_categoryMask);

    // Worker-safe. Release the combat-action-deny claim.
    void ReleaseCombatActionDeny(RE::FormID a_follower);

    // ── EQUIP AUTHORITY: a STANDING claim + the DECLARED WORN SET (ch.17, APMF v7, SCOPED v9) ──
    // feat/mfo-equip-authority (2026-09-15): port #1 of an MFO engine mechanism
    // into APMF. MFO used to hold a follower's gear in place by force-equipping it
    // (the T#76 prevent-removal lock, Actuation.cpp) and still lost the LEFT hand to
    // the follower's own combat AI within a second (Fable 2026-09-15: the AI
    // re-equips the shield over the dual-wield off-hand and the engine's forced
    // displacement strips the hold). Under the authority MFO DECLARES the worn set
    // instead -- APMF equips every declared item the actor is not wearing and
    // REFUSES every other engine equip on that actor at its #17a call-site seat
    // (outfit re-apply, the AI's own weapon/armor choice, combat re-arm, RemoveItem
    // re-equip, another plugin's equip). The declaration is built by
    // Logistics_Economy.cpp's RefreshEquipDeclaration (worker) and only SENT when
    // it changes ("declare, do not tick" -- APMF_API.h's SetEquipSet doc).
    //
    // LIFECYCLE. The claim is STANDING: no TTL, no refresh, NEVER swept by Tick()
    // -- it ends only with ReleaseEquipAuthority (unmanage / dismiss / the T#78
    // MFO-OFF edge, all via Logistics::OnFollowerRemoved), ClearTransientState
    // (kPreLoadGame AND kNewGame -- SKSE sends no kPreLoadGame for a New Game
    // started from a running session, and the new session reuses the same base
    // FormIDs), or the kill switch (Tick() releases a standing claim the
    // instant bApmfEquipAuthority reads OFF, so a flipped toggle cannot leave a
    // set enforced behind it). Re-made on the first service after a load. A KEPT
    // handle is re-validated against APMF (IsClaimLive, once ≥ 2 s old) on every
    // claim call and re-minted if APMF has forgotten it (F2) -- so APMF's own
    // release-all / unload sweep cannot leave MFO declaring into the void.
    //
    // THREAD ROAD: the worker (Scheduler tick -> Logistics::ServiceFollower and
    // Actuation::EquipWeapon), exactly ClaimEquipment's road -- APMF's
    // RequestEx/Release/SetEquipSet are thread-safe (copy + enqueue, applied on
    // the game thread at APMF's next Drain), and this bridge's own map is under
    // g_mx. No g_followers access here (#4/#74); callers pass FormIDs.
    //
    // NOT MIXED with ch.15: ClaimEquipment's kIntent_Equipment claim is the PARAM
    // form (gate only, no engine write), which APMF's INTEGRATION.md states is
    // unaffected by a ch.17 claim on the same actor. Both stand together.
    //
    // SCOPED (ABI v9, feat/mfo-equip-authority-v9, 2026-09-16). v7/v8 took the
    // facet WHOLE: every off-set engine equip of a governed type was refused, so
    // a declaration built from "the weapon currently in the hand" froze a
    // follower with no equip gambit out of his own melee<->ranged switch (STATUS
    // F6: 117 CombatNode would-denies in one deck run, none against a hold). v9
    // SCOPES the claim: MFO DECLARES what it OWNS and ACTS DIRECTLY in what it
    // does not. The scope (DeclareEquipScope, sent before the set) is
    //   owned  = Armor | Right (a right hold) | Left (a left hold)
    //          | Right+Left+Ammo (a bow/crossbow hold) | Right+Left (a 2H hold)
    //   denied = Shield when the perks vote dual wield (offHand==2) under
    //            bWeaponStyleControl, else 0
    // Light is never owned, Shield never owned (offHand==1 keeps the direct
    // EquipShieldOnMain), a hand is owned only while a ForcedHold stands in it
    // -- so with no hold the AI re-arms freely (`owned=0 verdict=allow` at the
    // seat) and a hold WINS over range (a dual-wield hold under an enemy at
    // range stays: the only exits are the gambit's own condition, combat end,
    // or a spell taking the left). Computed by RefreshEquipDeclaration.

    // Worker-safe. Is the equip-authority channel available right now -- APMF
    // present AND its resolved interface carries the v9 SetEquipScope slot (the
    // SCOPE: v8's whole-facet default would own the hands MFO's v9 declaration
    // deliberately omits and freeze them, so v9 is the floor -- a too-old APMF
    // degrades to NO authority, never to a blanket lock, logged once) AND
    // Config::g_apmfEquipAuthority is on? The exact three non-arbitration early
    // returns ClaimEquipAuthority/DeclareEquipScope/DeclareEquipSet take. UNLIKE the cast facets'
    // OffenseCastClaimSupported split, a refused CLAIM here does NOT fail closed
    // (F1/F5, Fable round 2): APMF refuses a ch.17 claim exactly when its #17a
    // equip seat is not installed, and then nothing on APMF's side can perform or
    // deny an equip -- but since 2026-09-28 (marth: "MFO's fallback is deprecated") MFO
    // does NOT fall back to its own equips on refusal: it STAYS OUT of equipment
    // (supported && !IsEquipAuthorityClaimed -> no direct equip; MFO requires
    // Harbinger, a seat-not-installed state is unsupported). Only the whole-APMF-absent
    // degrade (this returns false) keeps the legacy direct paths. What DOES fail closed is a
    // DECLARATION on a standing claim (DeclareEquipSet false with a claim live):
    // the caller logs and does not equip around it.
    bool EquipAuthoritySupported();

    // Any thread. APMF's v8 IsEquipAuthorityEnforced: true only when its #17a
    // seat is INSTALLED and APMF.ini's [EquipAuthority] bEquipObserveOnly is 0 --
    // an off-set engine equip on a claimed actor is actually REFUSED. False in
    // observe mode (APMF still equips the declared set, the engine may take it
    // back off), before kDataLoaded, or when the channel is unsupported. Logged
    // as `mode=` in the `[equip-auth] <id>: claim` line so a Deck log states
    // which of the two a session ran under.
    bool IsEquipAuthorityEnforced();

    // Any thread. True when the connected APMF is ABI >= 25 (a ch.17 entry may name ONE item
    // instance by its ExtraUniqueID: APMF_API::SetEquipEntryUid). An older APMF ignores the
    // entry's reserved bytes, so MFO sets a uid only when this is true. MFO's requested ABI and
    // its minimum APMF are unchanged.
    bool EquipInstanceSupported();

    // Any thread. CAN MFO EQUIP THIS CATEGORY (ABI v29, ClickUp 1dfcuabbh1e)? FALSE only when Harbinger is
    // connected, is ABI >= 29, and MFO's own priority on that facet (GetClientFacetPriority: the Harbinger
    // page's slider / APMF_Sources.ini, `[EquipWeapon]` or `[EquipArmor]` `MFO.dll=0`) is 0 = OFF, so none of
    // MFO's equip claims win there. TRUE otherwise: Harbinger absent (MFO's own legacy equips), a Harbinger
    // older than v29 (no query: behave as before, logged once), or a priority above 0. marth 2026-10-25: "Weapon,
    // or outfit equipping being disabled(0) in harbinger, also informs MFO so that better equipment that is
    // looted is still green for selling" -- the sell scan (logistics/Economy.cpp) stops KEEPING an unworn upgrade
    // of a category MFO cannot equip. EquipWeapon = weapons, shields, torches, ammo; EquipArmor = armor.
    // Logs `[equip-auth] Harbinger EquipWeapon priority for MFO is now OFF/on` once per change.
    bool EquipWeaponEnabled();
    bool EquipArmorEnabled();

    // Worker-safe. Ensure a_follower holds the STANDING kIntent_EquipAuthority
    // claim (param.ival = kEquipAuth_None: scripts/console pass, unequips pass,
    // observe-only is APMF's own INI decision this cycle). Idempotent: a live claim
    // is kept, not re-requested -- but a KEPT handle is re-validated with APMF's
    // v6 IsClaimLive once it is ≥ 2 s old (young claims are not yet in APMF's
    // published snapshot) and re-minted when APMF no longer knows it (F2: APMF's
    // hotkey release-all / unload sweep, a New Game from a running session, the
    // toggle's OFF->ON). Returns true iff a claim handle stands after the call;
    // `a_outFresh` (optional) is set true when the handle standing now was minted
    // since the last DeclareEquipSet on it -- RefreshEquipDeclaration drops its
    // change detector on that, so the new handle gets a declaration at once
    // instead of "unchanged, nothing sent" against a handle APMF has forgotten.
    // false + EquipAuthoritySupported() -> APMF REFUSED the claim (APMF refuses
    // exactly when its equip seat is not installed, so nothing on its side could
    // perform or deny an equip): since 2026-09-28 the caller STAYS OUT of that
    // follower's equipment (no direct-equip fallback, MFO-B134). Logged once per streak.
    // Logs `[equip-auth] <id>: claim` when a handle is minted.
    bool ClaimEquipAuthority(RE::FormID a_follower, bool* a_outFresh = nullptr);

    // Worker-safe. Release the standing claim (APMF: the engine owns the worn set
    // again; nothing is unequipped). No-op without one. Logs
    // `[equip-auth] <id>: release` when a live handle was released.
    void ReleaseEquipAuthority(RE::FormID a_follower);

    // Worker-safe (mutex-guarded read). Does a_follower hold a live equip-
    // authority claim handle? THE per-follower switch the direct equip sites
    // consult (AcquireEquip's armor hop, Actuation's weapon/shield equips):
    // supported AND claimed -> the declaration is the equip path. Says nothing
    // about whether the claim currently OWNS the channel (a claim that lost
    // arbitration keeps its handle and its stored set, which takes effect on the
    // win) -- that is APMF's business, and MFO must not equip around it either way.
    bool IsEquipAuthorityClaimed(RE::FormID a_follower);

    // Worker-safe. SCOPE the standing claim (ABI v9 SetEquipScope): `a_owned` /
    // `a_denied` are APMF_API::EquipCategory masks (see the block doc above for
    // what MFO computes). COPIED inside APMF's call (a stack temporary), applied
    // at its next Drain; the ONE caller (RefreshEquipDeclaration) sends it
    // immediately BEFORE DeclareEquipSet so both normally land in the same Drain
    // (a Drain between the two enqueues pairs the new scope with the old set for
    // one self-healing frame, MFO-B45 -- never a stale scope over a new set).
    // Bits outside kEquipCat_All are
    // MFO's error (logged; APMF masks them). Returns false when the channel is
    // unsupported OR no claim handle stands -- the same discipline as
    // DeclareEquipSet, and the caller treats it the same (fail closed, retry on
    // the next refresh). Does NOT clear the claim's `fresh` flag: the scope alone
    // is not a declaration; DeclareEquipSet, which always follows, does.
    bool DeclareEquipScope(RE::FormID a_follower, std::uint32_t a_owned, std::uint32_t a_denied);

    // Worker-safe (mutex-guarded read). Does the scope last SENT on a_follower's
    // standing claim own ANY of `a_categories` (an EquipCategory mask)? False
    // without a claim, and false on a claim no declaration has gone out on yet
    // (APMF answers "no declaration -> allow" there, so nothing is owned in
    // effect). THE gate a direct equip path reads before writing into a hand the
    // authority holds: Logistics::EquipTorch skips while Left is owned (a torch
    // competes for Light+Left; equipping it under a left or bow hold would only
    // draw an `External(MFO.dll) ... verdict=deny` at APMF's seat).
    bool EquipAuthorityOwns(RE::FormID a_follower, std::uint32_t a_categories);

    // Worker-safe (mutex-guarded read), the exact MIRROR of EquipAuthorityOwns above
    // and with the same two guards: false without a standing claim, and false on a
    // claim no declaration has gone out on yet (nothing is denied in effect until a
    // scope is SENT). Reads the `denied` half of the scope last sent, so it answers
    // "MFO's OWN declaration currently refuses this category for this follower".
    //
    // WHY IT EXISTS (fix/mfo-spell-authority-0922): the economy's sell scan tests
    // `worn` BEFORE anything else and reads a worn item as "keep". For a category
    // MFO's own declaration DENIES -- today only Shield, denied when the perks vote
    // dual-wield under bWeaponStyleControl -- that read is wrong in one direction
    // only: nothing can ever re-equip the item (APMF refuses the category) and
    // nothing ever UNEQUIPS an already-worn one (APMF ch.17 never unequips), so it
    // is worn forever and never sold. Cicero's shield, field 2026-09-22. The sell
    // path routes such an item through its existing FORCE-SELL branch, whose
    // RemoveItem unequips on sale.
    bool EquipAuthorityDenies(RE::FormID a_follower, std::uint32_t a_categories);

    // Worker-safe. DECLARE the worn set for a_follower through the v8 SetEquipSetEx
    // slot on the standing claim. `a_forms` are APMF_EquipEntry {BASE FormID, hand}:
    // kEquipSlot_Right / kEquipSlot_Left for the hand-held items MFO holds (the
    // ForcedHold ledger -- under v9 NOTHING else names a hand: a hand without a
    // hold is not owned and carries no entry), kEquipSlot_Default (the engine
    // picks, v7 verbatim) for armor, ammo, a held bow, a held two-hander; the
    // same form may appear once per hand. Shields and torches are never declared
    // (their categories are never owned). The array is COPIED inside APMF's
    // call. An empty set CLEARS the declaration (pass-through) without
    // releasing the claim.
    // More than APMF_API::kMaxEquipSet (32) entries is MFO's error: logged as an
    // error and truncated (APMF treats the excess as off-set). Returns false when
    // the channel is unsupported OR no claim handle stands (a declaration needs the
    // claim: call ClaimEquipAuthority first) -- false + EquipAuthoritySupported()
    // is FAIL CLOSED for the caller (log, do not equip directly). SetEquipSet
    // itself returns nothing and no-ops silently on a stale handle, so a `true`
    // means "handed to APMF", not "worn" -- the [apmf][equip-auth] pass line and
    // the [apmf][equip-obs] verdicts are the readback.
    bool DeclareEquipSet(RE::FormID a_follower, const std::vector<APMF_API::APMF_EquipEntry>& a_forms);

    // ── ABI v33 PER-ITEM EQUIP DENY (MFO-B308, Harbinger ClickUp 86e3t8w23) ──────────
    // marth 2026-10-19: a catalog-excluded, non-quest playable weapon (an artifact) is "Keep but never
    // wield". EquipItemDenySupported: the equip authority is supported AND Harbinger is ABI >= 33 (its
    // APMF_API_v33::SetEquipDenyItems slot exists). Any thread.
    bool EquipItemDenySupported();
    // Worker-safe. Send the per-item DENY list (base FormIDs, sorted by the caller) on the standing
    // ch.17 claim: Harbinger refuses every engine equip of them on the follower and unequips a worn
    // one. Same guards and logging as DeclareEquipScope (no standing claim -> error, NOT sent). A
    // list over kMaxEquipDeny is truncated (logged as MFO's composition bug). False = not sent.
    bool DeclareEquipDenyItems(RE::FormID a_follower, const std::vector<RE::FormID>& a_items);
    // Worker-safe (g_mx). True when the last list SENT on the follower's standing claim names a_item
    // and Harbinger ENFORCES (IsEquipAuthorityEnforced: observe-only refuses nothing). False on an
    // older Harbinger, without a claim, or before the first declaration on a fresh handle.
    bool EquipItemDenied(RE::FormID a_follower, RE::FormID a_item);

    // ── heal-cast facet CLAIM: PER-CAST, TTL-bounded (ch.8b, APMF v5) ───────────
    // MFO's Composed Forced Cast (Docs/SPEC-FORCED-CAST.md) makes a follower cast
    // a spell his AI would not choose -- the canonical case a heal at an ally.
    // PORTED (feat/mfo-cast-port, 2026-09-05) from the kIntent_SelectSpell +ACT
    // drive back to kIntent_Cast/RequestCast: APMF's feat/ai-cast-seats-impl
    // RETIRED the +ACT drive entirely (`ival`/`target`/`pos` on kIntent_SelectSpell
    // are now accepted-and-ignored -- see APMF_API.h) and replaced it with FIVE
    // engine vfunc seats answered on the Restore caster vtable: while a kIntent_Cast
    // claim stands, the NPC's OWN combat AI selects/equips/charges/aims/fires/
    // channels `spell` at `target` -- a real native animated cast. APMF fires
    // NOTHING itself (no EquipSpell/CastSpell/CastSpellImmediate/anim-graph write);
    // every engine call is the AI's own, from its own behavior tree. `target` is
    // now LOAD-BEARING (seat 0x0A hands it to the engine as the magic target, seat
    // 0x0D as the aim override) -- it was RECORD ONLY under the retired +ACT drive.
    //
    //     RequestCast(actor, basis, {spell, proxy, target, flags, ttlMs})
    //     (repeat call, same values)   -- cheap refresh, no release/re-engage churn
    //     (repeat call, changed values) -- a NEW bounded claim (release + re-
    //                                      request; the rich payload has no
    //                                      in-place re-point, unlike SelectSpell's
    //                                      Repoint)
    //     Release(handle)              -- ends the claim, restores the AI's own
    //                                      cast deliberation
    //
    // A kSelf-delivery spell aimed at a non-self target needs `proxy` (or APMF
    // mints one itself -- core/CastProxy.h), because the engine's Self branch
    // always lands on the caster; MFO forwards `proxy = 0` and lets APMF mint it
    // (Try() does not inspect delivery, does not proxy, and does not substitute --
    // ComposedCast.cpp's own comment on this still applies verbatim).
    //
    // Rides its OWN kIntent_Cast channel (ch.8b) -- a DISTINCT claim slot from
    // offense's ClaimOffenseCast (also kIntent_Cast, ch.8b, above, PORTED
    // feat/offense-cast-seats off the retired ch.8 kIntent_SelectSpell claim);
    // heal and hostile casts are mutually exclusive per tick by
    // CasterConsent::SpellKind, never concurrent on one follower, but keeping
    // distinct facets avoids any accidental cross-talk.
    //
    // a_hand: LEFT, ALWAYS (THE RULE, marth 2026-09-05, deck-proven): whenever an
    // equip gambit is actively force-holding a weapon (APMFBridge::
    // IsEquipmentClaimActive), that weapon owns the RIGHT hand, so a spell must
    // claim LEFT (kApmfHandLeft above) rather than auto -- auto prefers the right
    // hand when it reads free, and a follower briefly unarmed (e.g. the
    // facet-expiry bug this same file fixed 2026-09-05) let auto grab the right
    // hand, only for the equip gambit's own re-equip to shove the spell right back
    // out ~500ms later (deck: "driving right hand" -> re-equipped 'Elven Dagger'
    // -> "never left rest -- degrading"). LEFT is also the correct fallback with
    // no weapon held: heals are left-hand almost always regardless, UNCONDITIONALLY
    // -- a heal never routes through the dual-cast/juggle policy below. A SECOND
    // recipient takes the RIGHT only when no weapon owns it (feat/mfo-perhand-heal).
    //
    // THE GENERAL HAND POLICY (2026-09-06, WIRED feat/per-hand-cast-slots), for
    // OFFENSE only (heal's own rule above always overrides it -- a heal never
    // routes through this). `Loadout::PlanCastHand` (native/Loadout.h/.cpp)
    // decides, from the follower's REAL live loadout + perks + magicka:
    // weapon-hand-active (see WeaponHandActive below) -> Left; both hands free
    // + one spell wanted + the follower's own dual-casting perk
    // (`Loadout::CanDualCast`, HasPerk + CalculateMagickaCost x the vanilla
    // fMagicDualCastingCostMult, 2.8) can afford it -> DualCast; otherwise ->
    // EitherFree. Actuation.cpp's `ResolveCastHand` (the per-hand cast-gambit
    // lock, `CastLockLive`'s neighbour) is the live caller that turns
    // EitherFree into a CONCRETE Left or Right by checking which hand is
    // actually free against the lock's own per-hand state -- "the juggle":
    // when a second, DIFFERENT spell is also wanted (by a later rule in the
    // SAME scan, or a later tick), it lands on whichever hand the first
    // spell did NOT take. `ClaimOffenseCast`'s `a_hand` parameter above
    // receives that already-resolved value directly (never bare `HandFor`
    // output for the EitherFree case -- see ResolveCastHand's own doc).
    //
    // DualCast IS EXPRESSIBLE through this claim shape (2026-09-06, APMF_API::
    // kCastFlag_DualCast, bit 3, append-only mirror of APMF's own header):
    // `EnsureCastClaimLocked`'s flags build translates a_hand ==
    // kApmfHandDualCast into kCastFlag_DualCast INSTEAD OF kCastFlag_LeftHand
    // (never both -- see APMF_API.h's own "do NOT set kCastFlag_LeftHand
    // alongside it" rule) -- see `HandFor` below, which does the
    // `Loadout::HandPick` -> a_hand translation for the Left/DualCast cases
    // (EitherFree needs ResolveCastHand's own lock-aware juggle, not a static
    // mapping -- see its doc). It is still just a HINT: the engine seats
    // decide whether both hands actually arm, and a follower who can't (or
    // the engine otherwise won't) simply casts single-hand -- no retry, no
    // re-claim, no fallback that would make that degrade look like a real
    // dual-cast (CLAUDE.md principle 7). ResolveCastHand itself additionally
    // refuses to even ATTEMPT a DualCast claim unless BOTH hands are free (or
    // already refreshing the SAME spell) at the lock layer -- a half-landed
    // dual-cast is worse than a held-off one, never a silent downgrade.
    // a_target: 0 = self; an ally/player FormID for heal-other.
    //
    // a_concentration: pass true when a_spell->GetCastingType() ==
    // kConcentration -- sets APMF_API::kCastFlag_Concentration so the claim's TTL
    // floor applies (a held stream is never cut mid-channel by an early TTL).
    //
    // a_stopPct: 0 = no client threshold (the seat stops the channel at FULL
    // restoration, same as before this claim carried the bit); 1..100 = a whole
    // percent of the TARGET's PERMANENT actor value at which seat 0x07
    // CheckStopCast ends the channel -- lets a "Health < N% -> Heal" gambit's own
    // configured threshold stop the native channel exactly where the gambit says,
    // not always at 100%. Built into the claim via APMF_API::MakeStopPct(pct);
    // see that header for the exact semantics. Ignored (harmless) on an instant
    // (non-concentration) heal -- there is no channel to stop early.
    //
    // Worker-safe. CREATE-OR-REFRESH: call every tick the gambit still wants the
    // heal -- a repeat call with the SAME (spell, target, hand, concentration,
    // stopPct) is a cheap refresh; a CHANGE in any of them releases and
    // re-requests (a new bounded claim -- RequestCast has no in-place re-point).
    // Returns whether a_follower now holds a LIVE claim (false -> caller degrades
    // to kInstant, a heal must never vanish). No-op (returns false) when APMF is
    // absent, its resolved interface has no RequestCast slot (ABI < 5 -- an older
    // APMF.dll degrades cleanly rather than crashing), or Config::g_healAnimPackage
    // is off.

    // a_hand value meaning "claim BOTH hands for one spell, empowered" --
    // EnsureHealClaimLocked (APMFBridge.cpp) maps this to APMF_API::
    // kCastFlag_DualCast rather than kCastFlag_LeftHand. This is MFO's OWN
    // encoding for a_hand (a plain std::int32_t, distinct from kApmfHandLeft
    // and the implicit "right/auto" of 0) -- it has no meaning to APMF
    // itself, which only ever sees the resulting CastFlags bit. Produce this
    // value via `HandFor` below (from a real `Loadout::PlanCastHand` result),
    // never by hand -- PlanCastHand alone holds the weapon-hand-exclusion
    // guard (Loadout.cpp: `a_weaponHandActive -> HandPick::Left`, unconditional,
    // checked before anything else) that keeps this from ever firing over a
    // held weapon.
    inline constexpr std::int32_t kApmfHandDualCast = 3;
    // The heal accessors' "either hand" (feat/mfo-perhand-heal): the left heal slot when
    // it is live, else the right. MFO-side only, never sent to APMF.
    inline constexpr std::int32_t kApmfHandEither = -1;

    // Translate a `Loadout::PlanCastHand` decision into this bridge's a_hand
    // encoding (kApmfHandLeft / kApmfHandDualCast / 0 for "either hand" --
    // EnsureHealClaimLocked treats 0 as no hand hint, engine auto-prefers
    // right). Pure -- no engine writes, no re-checking of PlanCastHand's own
    // weapon-hand-exclusion guard (it already ran inside PlanCastHand; this
    // function only carries its answer forward). A caller still owns getting
    // `a_weaponHandActive` right when it calls PlanCastHand in the first
    // place (see WeaponHandActive below) -- this function cannot fix a wrong
    // input, it only forwards a correct one faithfully.
    inline std::int32_t HandFor(Loadout::HandPick a_pick) {
        switch (a_pick) {
        case Loadout::HandPick::Left:      return kApmfHandLeft;
        case Loadout::HandPick::Right:     return kApmfHandRight;
        case Loadout::HandPick::DualCast:  return kApmfHandDualCast;
        case Loadout::HandPick::EitherFree:
        default:                           return 0;
        }
    }

    // The heal-cast claim's TTL, ms (APMF_CastRequest::ttlMs). A SINGLE named
    // constant so ComposedCast.cpp's CastBounds::Arm window (the MFO-side consent
    // standdown, native/CastBounds.h) and APMF's own claim TTL (the auto-release
    // backstop if MFO ever forgets to release) never drift apart -- both windows
    // exist to bound the SAME thing (a heal claim MFO already vetted), so one
    // value serves both call sites. 6s: long enough to outlast one HoT tick + the
    // round-robin refresh gap (FacetExpiry() below sizes the SAME margin for the
    // local backstop), short enough a crashed/forgetful caller's claim
    // self-releases quickly (SPEC-FORCED-CAST.md §1.4's Heal case).
    inline constexpr std::uint32_t kHealCastTtlMs = 6000;

    // THE NEVER-OBSERVED HOLD CAP, ms -- the ceiling on how long ComposedCast::
    // Try's F1 incumbent hold may keep a competing heal rule OFF the follower's
    // single heal slot while the engine has NEVER been observed firing the
    // incumbent's claim. Read RefreshHealCastClaim's doc below for the mechanism;
    // this is only the sizing.
    //
    // DELIBERATELY NOT kHealCastTtlMs (Fable diff review, 2026-09-06 -- it WAS
    // that constant, whose 6000ms is the wrong quantity for this job). The two
    // numbers bound different things and must not be aliased: kHealCastTtlMs is
    // the lifetime of a claim MFO has already vetted, while THIS one must outlast
    // the engine's own claim -> OBSERVED-CAST latency, since `observed` (set from
    // Diagnostics.cpp's SpellSink) is the signal that takes the incumbent off
    // this cap entirely. #9: size it from the real cadence.
    //
    // SIZED FROM THE HEAL DATUM, NOT THE OFFENSE ONE (round-3 review, 2026-09-07
    // -- the 3000ms this held first was sized from an offense fire and was too
    // tight). Deck log 2026-09-06 (Docs/DIAG-2026-09-06-deny-heal-failures.md,
    // on `main`; this branch predates that file):
    //   * The ONE heal that landed all session: claim minted 19:59:11.158 ->
    //     castobs Casting 19:59:13.643 -> MFO `[cast]` 19:59:14.110. That is
    //     **2.95s claim-to-OBSERVED**, and `observed` is what this cap races.
    //   * The 2.3-2.5s figure quoted elsewhere in that DIAG is an **OFFENSE**
    //     Firebolt (claim 19:56:56.873 -> fire 19:56:59.155). It is NOT a heal
    //     latency and must not be used to size a heal budget.
    //   * The offense evidence also shows fires trailing their 2.0-2.4s [cfc]
    //     warns by up to 1.5s -- ~3.9s claim-to-fire at the tail.
    //   * The DIAG's own F6 recommends >= 4000ms for the mere WARNING; a LIFT is
    //     a far more destructive action than a log line, so it cannot be tighter.
    // 4000ms clears the measured 2.95s heal observation by ~1.05s and sits at or
    // above the worst measured latency of ANY claimed cast in that session, while
    // staying well inside kHealCastTtlMs (6000ms) so the cap still bites before
    // the claim it guards dies on its own.
    //
    // AND THE CHECK IS LAP-GRANULAR: it runs on the OOC service lap (~1.1-1.3s,
    // DIAG RC2), so the actual lift lands anywhere in [cap, cap + ~1.3s]. That
    // slack is on the SAFE side and is deliberately not compensated for.
    //
    // NO "PROVABLY NOT GOING TO FIRE" CLAIM. The note that stood here said an
    // unobserved incumbent past the cap was provably dead. On this DIAG's own
    // evidence that is FALSE -- a real heal was still 2.95s from `observed`, and
    // offense fires arrived 3.9s after their claim. The honest framing is a
    // TRADE-OFF, not a proof:
    //   * Cost of a LARGER cap: a competing rule (usually higher-ranked -- see
    //     ComposedCast.cpp's REACHABILITY note) waits cap + one lap before it can
    //     claim. Bounded, visible in the log, and it waits either way.
    //   * Cost of a SMALLER cap: the lift makes the newcomer's ClaimHealCast
    //     RELEASE the incumbent's handle mid-charge -- cutting the only heal path
    //     ever observed to land, at the instant it fires. That is RC1, the exact
    //     field failure F1 exists to fix.
    // The asymmetry is why this is sized long rather than short.
    //
    // Sits ABOVE ComposedCast.cpp's kSilentWarnAfter (2000ms) -- static_asserted
    // at that constant's definition -- so the "[cfc] NO observed cast" warning
    // always PRECEDES the lift in the log instead of trailing it. The claim TTL
    // is untouched: this caps only the HEARTBEAT, and only on the unobserved
    // path, so an OBSERVED heal still runs its full kHealCastTtlMs window.
    inline constexpr std::uint32_t kHealHoldNeverObservedMs = 4000;

    // MFO-B8: THE THREE QUESTIONS kHealHoldNeverObservedMs ANSWERS, NAMED SO EACH
    // CAN BE RE-SIZED FROM ITS OWN EVIDENCE. All three are the same value today (no
    // behaviour change); a change made for one intent must not move the others.
    //  (a) cap on a claim's age since CREATION: must exceed claim-to-OBSERVED
    //      latency (MFO-B7). RefreshHealCastClaim, CastOn's charged-never-fired check, and
    //      Bridge.cpp's expiry-sweep build-window hold (age since `created` with no
    //      ObservedFiring since the claim: claim-to-observed).
    inline constexpr std::uint32_t kHealClaimNeverObservedCapMs = kHealHoldNeverObservedMs;
    //  (b) hold age cap on `lastSeen`: need only exceed claim-to-first-CHARGE (inFlight
    //      takes over from the first charge; measured 2.5-3.6 s). DE-ALIASED AND RE-SIZED
    //      4000 -> 6500 ms (fix/mfo-heal-archer-dualcast, field 2026-10-12, Auri
    //      483139C8, MFO.log vs APMF.log 12:02-12:15). The consumer that matters,
    //      NeverFiredRelease, judges a heal claim by MFO's OWN fire evidence, and that
    //      evidence trails the engine's release:
    //        claim -> APMF ctcensus FIRED (NotifyStartCast): +632, +988, +1170, +1301,
    //          +2851 ms (n=5);
    //        FIRED -> MFO's TESSpellCastEvent ([cast] line): 0.54, 2.02, 0.33, 0.34 s
    //          (n=4; the 2.02 s one: FIRED 12:13:16.655, [cast] 12:13:18.676);
    //        claim -> MFO observed: 1.47, 1.68, 1.76, 2.77, 3.03 s (n=5; 2.95 s in the
    //          2026-09-06 heal).
    //      Worst chain measured = 2.85 s first fire + 2.02 s event lag = 4.87 s, and the
    //      check runs on a worker lap (~1.2 s per follower), so a claim can sit 6.1 s
    //      before its first fire is VISIBLE. 4000 ms released claims inside that window
    //      (12:13:15.114 NEVER FIRED at 4128 ms, 12:14:29.943 at 4396 ms). 6500 ms
    //      clears 6.1 s; a floor is safe, an expiry is not (principle 9). The cost is
    //      the documented trade-off below (kHealHoldNeverObservedMs): a claim the engine
    //      never fires holds its hand 2.5 s longer before NeverFiredRelease frees it.
    //      Still ABOVE ComposedCast's kSilentWarnAfter (3500, static_asserted).
    inline constexpr std::uint32_t kHoldLastSeenCapMs = 6500;
    //  (c) ObservedFiring recency window: must exceed the inter-fire idle gap of a
    //      repeating claimed cast (caster kNone between fire N and charge N+1). DE-ALIASED
    //      AND SIZED 4000 -> 5000 ms from the same log (the first one the note said was
    //      missing): consecutive MFO-observed fires of ONE standing claim were 1.35 s
    //      apart (12:14:18.438 -> 12:14:19.789) and 3.78 s apart (12:02:03.559 ->
    //      12:02:07.343); 5000 ms clears the 3.78 s gap by 1.2 s (one worker lap). A gap
    //      longer than that is an idle claim and is released as "IDLE since its last fire".
    inline constexpr std::uint32_t kObservedFiringRecencyMs = 5000;

    // THE IDLE-HAND FLOOR'S UNOBSERVED GATE (fix/mfo-combat-restoration-direct,
    // 2026-09-21). How long a DRIVING cast claim may stand with NO observed cast
    // before the floor it earns on the other hand is RELEASED. Deck 2026-09-21
    // (Jesper 750012C6): a left-hand claim the engine never fired kept the
    // right-hand floor up ("nothing un-gambited may arm on this one"), so the
    // dagger could not be armed either -- a claim that does not fire must not
    // close the other hand. Past this age with no observed cast within the
    // claim's lifetime (ComposedCast::ObservedFiring over `created`), the floor
    // is dropped; the driving claim itself is untouched (its own TTL / sweep /
    // hold caps bound it), and the floor returns the moment the claim is
    // observed firing.
    //
    // SIZED FROM THE SAME DATUM AS kHealHoldNeverObservedMs, DELIBERATELY THE
    // SAME NUMBER, AND THAT DATUM IS CONTESTED -- read Docs/REVIEW-BACKLOG.md
    // MFO-B7 and MFO-B8 before touching this. Both constants bound one physical
    // quantity, the engine's claim -> OBSERVED-CAST latency. The 0906 heal
    // measured 2.95 s claim-to-observed (Docs/DIAG-2026-09-06-deny-heal-
    // failures.md; the same session's offense Firebolt 2.3-2.5 s claim-to-fire,
    // ~3.9 s at the tail). The 0908 heal EXCEEDED it: 4.5-6.1 s claim-to-fire
    // (Docs/DIAG-2026-09-08-field.md:267, "2.95 s plus one extra equip cycle" --
    // the hand was mid-unequip from a Firebolt churn), so 4000 ms does NOT clear
    // every measured heal latency, and B7's ruling stands: MEASURE, do not
    // resize from n=2. What this gate actually consumes is the OFFENSE claim's
    // latency WITH an equip cycle in front of it (heals no longer claim -- they
    // take the direct road), and that quantity is UNMEASURED; the next Deck log
    // sizes it (the [cfc] fire timestamps against the "FLOOR released" lines).
    // Until then the cost of the gate firing early is the pre-F10 state -- the
    // other hand opens to the AI while a genuine cast is still charging --
    // never a freeze. This is consumer (d) of the constant under B8's scheme.
    // Aliased rather than copied so a re-measurement moves both. Lap-granular:
    // the check runs on the pump (~133 ms), so the lift lands within
    // [gate, gate + 133 ms].
    // ── RE-SIZED AND DE-ALIASED FROM THE 2026-09-22 DECK LOG ──────────────────
    // This constant's own note (above) said "that quantity is UNMEASURED; the next
    // Deck log sizes it (the [cfc] fire timestamps against the 'FLOOR released'
    // lines)". THIS IS THAT LOG, and it came back against the 4000 ms alias:
    //   * An OFFENSE claim reaches an observed SpellFire in 5.8 s with an equip
    //     cycle in front of it (Jesper 750012C6, claim 08:26:59.202 -> SpellFire
    //     08:27:04.997) -- so a 4000 ms cap fired EARLY on every offense claim,
    //     which is every claim now that heals take the direct road.
    //   * The floor lifted 60 ms AFTER the engine began CHARGING the claimed
    //     Firebolt, and the AI charged its OWN spell in the freed hand 0.78 s
    //     later. The gate did not catch a dead claim; it opened a hand out from
    //     under a live one.
    // So the alias is BROKEN (the two constants no longer bound the same physical
    // quantity: kHealHoldNeverObservedMs governs a HEAL claim's heartbeat, and
    // heals no longer claim at all), and this one is sized from the offense
    // measurement it actually consumes: 8000 ms clears the measured 5.8 s by
    // 2.2 s and the worst heal claim-to-fire ever measured (6.1 s,
    // Docs/DIAG-2026-09-08-field.md:267) by 1.9 s. Lap-granular on the pump, so
    // the lift lands in [8000, 8000 + 133] ms.
    //
    // AND THE AGE IS NO LONGER THE WHOLE TEST. A timer alone cannot tell a dead
    // claim from a slow one -- that is what this log proved. `silentPastGate`
    // (APMFBridge.cpp) now also refuses to call a claim silent while the ENGINE
    // IS ACTUALLY CHARGING IT, read through Actuation::CastInFlightOnHand, THE one
    // definition of in-flight in this codebase (the follower's own MagicCaster for
    // that hand is in a live cast state with the claim's spell-or-proxy selected).
    // That is the "arm on first Charging" half of the fix: the age bounds a claim
    // the engine never picked up, and the in-flight read protects one it did.
    // MFO-B47 predicted exactly this failure -- see Docs/REVIEW-BACKLOG.md.
    inline constexpr std::uint32_t kIdleFloorUnobservedMs = 8000;

    // Returns whether a_follower now holds a LIVE heal-cast claim. As with
    // ClaimOffenseCast above, a `false` IS AMBIGUOUS on its own -- pair it with
    // `HealCastClaimSupported()` to tell "APMF refused" (FAIL CLOSED, never
    // degrade to kInstant) from "APMF/the facet/the toggle is absent" (kInstant
    // is the supported contract). ComposedCast::Try is the only caller and does
    // exactly that, surfacing the split to ITS callers as
    // ComposedCast::TryResult::ApmfRefused vs ::NotApplicable.
    bool ClaimHealCast(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_target,
                       std::int32_t a_hand = kApmfHandLeft, bool a_concentration = false,
                       std::uint32_t a_stopPct = 0, bool a_dual = false);
    // a_dual (fix/mfo-heal-archer-dualcast, marth 2026-10-12): claim the heal for BOTH hands (kCastFlag_DualCast,
    // the existing ABI bit -- no APMF change). The claim lives in the LEFT heal slot only (a_hand must be left),
    // never mirrored into the right slot; IsHealCastDual reports it. The mode is part of the claim's identity.

    // Worker-safe. The heal twin of OffenseCastClaimSupported() above: true iff
    // APMF is present AND its interface carries the v5 RequestCast slot AND
    // Config::g_healAnimPackage (the heal-cast executor toggle) is on -- exactly
    // ClaimHealCast's own three non-arbitration early returns.
    bool HealCastClaimSupported();

    // Worker-safe. Release ONLY the heal-cast claims now, BOTH hands (every other facet
    // left alone); ReleaseHealCastOnHand releases one hand's (a_hand as ClaimHealCast).
    // Call the instant the gambit stops wanting the heal (target lost /
    // spell/rule no longer wins) so APMF restores the AI's own cast deliberation
    // immediately -- the round-robin-aware FacetExpiry() backstop (Tick()) AND the
    // claim's own TTL (on APMF's side) cover a caller that forgets.
    void ReleaseHealCast(RE::FormID a_follower);
    void ReleaseHealCastOnHand(RE::FormID a_follower, std::int32_t a_hand);

    // Worker- AND combat-thread-safe (mutex-guarded read; the SAME g_mx every
    // other accessor here takes). Does a_follower currently hold a LIVE heal-cast
    // claim? NOTE: MFO's OWN CasterConsent hook is installed globally, so it also
    // intercepts APMF's seat-answered CheckStartCast/CheckCast on the SAME
    // Restore caster vtable -- that hook stands down via CastBounds
    // (native/CastBounds.h) OR'd with this very accessor (CasterConsent.cpp's
    // ClientCastClaimed), NOT this accessor alone. This also exists for parity/
    // observability with the other IsXActive queries above. ANY hand; the OnHand twin
    // reads one hand's heal slot (feat/mfo-perhand-heal).
    bool IsHealCastActive(RE::FormID a_follower);
    bool IsHealCastActiveOnHand(RE::FormID a_follower, std::int32_t a_hand);
    // Does a_follower's LEFT heal slot hold a LIVE DUAL-CAST claim (kCastFlag_DualCast, both hands) for a_spell
    // (0 = any spell)? The dual heal is one claim in the left slot only (see ClaimHealCast); this is how a caller
    // learns the RIGHT hand is occupied by it. Same g_mx / worker-safe contract as the accessors above.
    bool IsHealCastDual(RE::FormID a_follower, RE::FormID a_spell = 0);
    // LAUNCHER-USER FULL RIGHT FLOOR (fix/mfo-heal-archer-dualcast, marth 2026-10-12): the heal road calls this every
    // lap it runs a bow / crossbow user's single-hand LEFT heal (or holds its re-stream gap). For FacetExpiry() after
    // the last call the bridge's idle-hand floor on the right is FULL (no kCastFlag_FloorSpellsOnly, so Harbinger's
    // hand block refuses weapons, shields and torches too) and stays up even with no driving claim standing. A
    // bridge-internal floor mode: no ABI change. Worker-safe (g_mx).
    void NoteArcherRightFloor(RE::FormID a_follower);

    // Worker- AND combat-thread-safe (SAME g_mx). The delivery-flip proxy FormID
    // APMF minted internally for a_follower's LIVE heal-cast claim (see
    // GetOffenseCastProxy's doc above -- same ABI v6/no-live-claim/no-proxy 0
    // contract, a_hand's heal slot). Cast-claim observability
    // (2026-09-06): ComposedCast::Try hands this to WatchArmed so the silent-
    // claim diagnostic recognises a cast of the proxy, not only the original
    // spell, as the claimed heal actually firing.
    // Worker-safe. The spell the heal slot's LIVE claim names, or 0 when no heal
    // claim stands. Exists for the preempt path, which must distinguish "the lock I
    // am displacing IS the heal claim" (route the release through
    // ComposedCast::End) from "an offense claim on the LEFT hand with a heal claim
    // coexisting" (leave the heal alone). Same contract as GetHealCastProxy.
    // PER HAND (feat/mfo-perhand-heal, these three): a_hand = kApmfHandLeft / kApmfHandRight
    // reads that hand's slot; kApmfHandEither (the default) the left slot if live, else the right.
    RE::FormID GetHealCastSpell(RE::FormID a_follower, std::int32_t a_hand = kApmfHandEither);

    // Worker-safe (SAME g_mx). The RECIPIENT the heal slot's LIVE claim names: 0 when
    // no heal claim stands AND for a self claim (MFO sends target 0 for self, which
    // Harbinger resolves to the claimant for a Self-delivery spell). So a caller must
    // pair it with GetHealCastSpell to tell "no claim" from "a self claim". Exists for
    // the animated-heal series (animheal phase 2): CastAuto keeps a cast that is in
    // flight on its current recipient and re-picks between casts, so it has to know
    // who the standing claim is aimed at.
    RE::FormID GetHealCastTarget(RE::FormID a_follower, std::int32_t a_hand = kApmfHandEither);

    RE::FormID GetHealCastProxy(RE::FormID a_follower, std::int32_t a_hand = kApmfHandEither);

    // Worker-safe (the SAME g_mx as every accessor above). HEARTBEAT for a
    // heal-cast claim a client is deliberately HOLDING instead of re-requesting
    // (ComposedCast::Try's incumbent lock, Fable amendment (a) 2026-09-06).
    // Returns whether a_follower's heal claim is still genuinely live, and when
    // it is, bumps the SAME `refreshed` stamp ClaimHealCast bumps.
    //
    // WHY THE STAMP. The hold path never reaches ClaimHealCast by design (it
    // must not release/re-request the incumbent), so without a heartbeat the
    // round-robin FacetExpiry() sweep in Tick() released the very claim the lock
    // was protecting -- after ~2.45s at the default fSuppressWindow, and after
    // ~0.77s at a legal fSuppressWindow=0, i.e. the lock did nothing at all at a
    // small suppression window. This is a refresh of an EXISTING claim, exactly
    // what one more ClaimHealCast lap would have done, never a new lifetime.
    //
    // WHY IT IS STILL BOUNDED -- TWO BOUNDS, and the second one is the real one
    // (Fable SEV-1 2026-09-06, sizing + rationale CORRECTED by the Fable diff
    // review the same day).
    //  1. LIVENESS, asked of APMF itself on ABI >= 6 (IsClaimLive -- APMF
    //     auto-expires a claim at its own TTL with no notice, so a stored handle
    //     is not proof). A claim that is NOT live is never heartbeaten, so it
    //     goes stale and Tick() collects it: the hold lifts. This bound is real
    //     but it is not the interesting one, because the INCUMBENT'S OWN RULE
    //     keeps re-arming: while its condition holds it calls ClaimHealCast every
    //     lap, which re-requests a fresh handle the moment APMF expires the old
    //     one. (BOTH HALVES OF THIS PARENTHESIS USED TO BE WRONG, and are
    //     rewritten here rather than deleted -- a comment teaching a false
    //     mechanism is worse than no comment. It read "MFO never Repoints a
    //     kIntent_Cast claim, and APMF main's ApplyRepoint does not touch
    //     expiresMs; the APMF-side renewal lives on an unmerged branch." APMF's
    //     renewal MERGED (core/ControlMap.cpp's TTL RENEWAL: a Repoint on a live
    //     cast claim moves its deadline to now + the claim's own granted ttlMs),
    //     and as of F5-1 MFO DOES Repoint a live cast claim -- see the CAST-CLAIM
    //     HEARTBEAT in EnsureCastClaimLocked. THE BOUND SURVIVES ANYWAY, and is
    //     in fact tighter now. That heartbeat fires ONLY from ClaimHealCast /
    //     ClaimOffenseCast, i.e. only from a rule still winning its lap -- never
    //     from THIS function, deliberately, because a hold that renewed APMF's
    //     TTL would be exactly the deadlock the old note imagined. So bound 1 is
    //     unchanged for a claim whose rule has gone quiet, and for a claim whose
    //     rule keeps re-arming the heartbeat merely replaces the expire-and-
    //     re-request cycle that was already keeping it alive -- with one real
    //     difference in this function's favour: `created` no longer moves on
    //     every 6s auto-expiry, so bound 2 below now measures the claim's TRUE
    //     age instead of being reset by a re-request.)
    //  2. CLAIM AGE. Past kHealHoldNeverObservedMs (4000ms -- sized from the
    //     MEASURED claim-to-OBSERVED latency of the one heal that landed on the
    //     deck, 2.95s, plus the tail; see that constant above for the full
    //     working and for why it is NOT the 6000ms claim TTL and NOT the offense
    //     2.3-2.5s figure) measured from when the handle was REQUESTED
    //     (CastClaim::created, stamped once inside EnsureCastClaimLocked), this
    //     refuses to heartbeat regardless of liveness. That caps how long a claim
    //     the engine has NEVER been observed firing may hold ComposedCast's
    //     single heal slot against a competing rule -- USUALLY one that OUTRANKS
    //     it, but not always: a LOWER-ranked rule is also held whenever the
    //     incumbent's own condition has gone false since it claimed, because the
    //     hold's heartbeat keeps that abandoned claim alive until this cap
    //     (ComposedCast.cpp's REACHABILITY note has both cases).
    //     `created` DOES move when the incumbent's own rule re-requests after an
    //     APMF auto-expiry (a genuinely new handle earns a fresh window, by
    //     design); that cannot happen underneath a live hold, because the
    //     incumbent's re-request returns Claimed and stops the rule scan before
    //     any held rule's Try() is reached. The cap never applies to an OBSERVED
    //     claim either, because the only caller (ComposedCast::Try's incumbent
    //     hold) calls this only while the incumbent is unobserved -- a live
    //     channelled heal never routes through here at all.
    //
    // ABI < 6 RETURNS FALSE. There is no IsClaimLive to ask AND no other bound in
    // play (EnsureCastClaimLocked's unchanged fast path trusts a stored handle
    // forever on ABI < 6, and the incumbent's own rule keeps `refreshed` moving,
    // so Tick()'s sweep never fires either). Reporting the stored handle would
    // hold a newcomer off behind a handle APMF may have silently expired, with
    // nothing able to end it -- a mask (#7). Refusing degrades honestly to the
    // pre-F1 behaviour (the two rules visibly thrash the slot) instead. Inert in
    // practice: kABIVersion is 6 and the DLL pair ships together.
    bool RefreshHealCastClaim(RE::FormID a_follower, std::int32_t a_hand);   // a_hand's slot

    // ── CAST-SELECT CANDIDATE REFUSAL: a GATE-ONLY ch.8 claim + the ALLOW-LIST ──
    //    (kIntent_SelectSpell + APMF_API_v4 SetSpellAllowList; fix/mfo-spell-
    //    authority-0922)
    //
    // THE HOLE THIS CLOSES. MFO governs CASTING (CasterConsent's CheckStartCast /
    // CheckCast denies) but governed EQUIP/SCORE only on a hand carrying a LIVE
    // cast claim: the score steer only ever ADDS +1000 to the claimed spell, it
    // never lowers anything, and a zero would not work either (a zero-scored item
    // stays selectable -- only CheckShouldEquip's 0x0F answer REMOVES a candidate).
    // So on 2026-09-22 the AI equipped an UNGAMBITED spell (Vampiric Bolt
    // 841B8A15) in BOTH hands and stood there charging it while MFO's consent
    // denied every cast: ~133 s of 221 s of party combat visibly inactive.
    // Deny-complete, nothing activated -- CLAUDE.md principle 2's exact failure.
    // marth's rule, in his own words (2026-09-07): "MFO by design ONLY is to
    // allow the gambited spells to occur."
    //
    // WHAT IT IS. While a follower is under CONTINUOUS CAST CONTROL, MFO holds an
    // ACTOR-WIDE, GATE-ONLY kIntent_SelectSpell claim (`param.form == 0`: it
    // names no spell and drives nothing) and attaches the follower's allowed
    // forms with SetSpellAllowList. APMF's allowance then reads
    // (core/Allowance.cpp:60-79, verified against the APMF tree):
    //     no claim                       -> ALLOW (uncontrolled)
    //     claim.form==0 && allowCount==0  -> ALLOW (channel default)
    //     subjectForm == claim.form       -> ALLOW
    //     subjectForm in the allow-set    -> ALLOW
    //     otherwise                       -> DENY
    // and consults it at BOTH seats, ACTOR-WIDE and independent of per-hand cast
    // claims and of the idle-hand floor:
    //   * t2a CheckShouldEquip (APMF core/EquipGate.cpp:609) -- engine-answer-
    //     first, so it only ever flips the engine's YES to NO. THIS is the
    //     candidate refusal; it is the only surface that can stop an ungambited
    //     spell reaching a hand at all.
    //   * t2c CheckCast (APMF core/CastGate.cpp:160) -- a second, redundant-by-
    //     design deny of the charge itself.
    // APMF has shipped this since ABI v4 and MFO had NEVER called it
    // (`git log -S"SetSpellAllowList("` was empty; shelved 2026-09-04).
    //
    // ONE SOURCE OF TRUTH, BY CONSTRUCTION. The list is published from inside
    // CasterConsent::NoteGambits -- the SINGLE writer of the `g_ctrl` set the
    // continuous deny reads -- so the deny and the allow-list cannot disagree
    // about "what this follower is allowed to use". That disagreement IS the
    // principle-2 violation this exists to fix, so it is closed structurally
    // rather than by two call sites agreeing to stay in step.
    //
    // WHAT MUST BE ON THE LIST OR OUR OWN DENY BITES US (it has, twice):
    //   * every configured cast-gambit spell (bound-weapon and summon gambits are
    //     just act.cast_self with a Bound/Conjure spell as the param -- there is
    //     no separate opcode, so the g_ctrl enumeration already covers them);
    //   * the delivery-flip PROXY forms APMF mints for MFO's live cast claims
    //     (both seats already exempt a ch.8b claim's own spell-or-proxy BEFORE
    //     they consult this channel, so this is belt-and-braces against a proxy
    //     on a hand the seat cannot resolve);
    //   * EVERYTHING CasterConsent's own deny DELIBERATELY EXEMPTS. That deny is
    //     NORMAL SPELLS ONLY (CasterConsent.cpp CtrlUnlatchedDeny: `Is(FormType::
    //     Spell)` + `GetSpellType() == kSpell`), so scrolls, STAVES, shouts,
    //     powers and abilities are never MFO's to veto. APMF's allowance is a
    //     pure FormID-set test and cannot be told "spells only", so the exempt
    //     items must be ENUMERATED onto the list. t2a is installed on 15
    //     CombatInventoryItemMagic AND 15 CombatInventoryItemStaff templates
    //     (APMF core/EquipGate.cpp), so a spells-only list would refuse every
    //     staff the follower carries -- a deny MFO does not make today.
    //
    // OVERFLOW FAILS OPEN AND LOUD, NEVER MUTES. kMaxSpellAllowList is 32 and
    // APMF's documented degrade for a longer list is "the excess are treated as
    // non-exempt", i.e. DENIED -- which on this channel would silently disarm a
    // follower. So a list that does not FIT is not truncated: no claim is held at
    // all for that follower, and an error names the counts. Nothing refuses his
    // non-gambit spells then: with Harbinger present MFO's own cast-time deny is
    // not installed (fix/mfo-gates-client-only), so the error says so (#7: an
    // unmasked failure diagnoses in one field cycle).
    //
    // LIFETIME = the deny's lifetime, IN COMBAT ONLY. `g_ctrl` is populated only
    // from the Scheduler's PARTY-COMBAT service and erased by
    // CasterConsent::Clear (the 2-tick party-out-of-combat teardown, dismissal)
    // and ClearAll (revert/load) -- so the claim is released on exactly those
    // edges. AT FIGHT END THE GATE LIFTS COMPLETELY (the decision, recorded):
    // out of combat MFO deliberately leaves a follower's own casting alone
    // (Candlelight, a self-heal, a mage's utility), the cast-time deny is gone
    // there too, and a gate that outlived the fight would be a mute nothing in
    // combat asked for. Backstopped by Tick()'s FacetExpiry() sweep on the same
    // round-robin-aware window every other per-combat facet in this file uses, so
    // a follower who simply stops being serviced (cell change, pump stall) loses
    // the gate rather than keeping it forever -- expiry is the SAFE direction
    // here, since no claim means ALLOW.
    //
    // ABI FLOOR 4 (SetSpellAllowList). Below it there is no allow-set to attach,
    // and a bare gate-only claim would then be `form==0 && allowCount==0` ->
    // APMF's "channel default -> ALLOW", i.e. a claim that denies nothing: no
    // claim is made at all. Kill switch: `bApmfSpellAllowList` (default ON), and
    // it is additionally inert whenever the cast facet is off (`bApmfCast`) or
    // cast control is off (which empties `g_ctrl`).
    //
    // `a_spells` is MFO's gambit set; the proxies and the exempt items are added
    // here. Returns true when a claim stands and the list it carries is current.
    // An empty `a_spells` RELEASES (idempotent). Worker road; takes g_mx and must
    // NOT be called while CasterConsent's own lock is held (the combat thread
    // reads that lock in both deny hooks).
    bool PublishSpellAllowList(RE::FormID a_follower, const std::vector<RE::FormID>& a_spells);

    // Drop the gate-only ch.8 claim for one follower. Idempotent; logs only when a
    // claim actually stood. Called from CasterConsent::Clear (combat end,
    // dismissal) and by Tick()'s expiry sweep.
    void ReleaseSpellAllowList(RE::FormID a_follower);

    // Does a gate-only ch.8 claim stand for this follower right now? Diagnostic /
    // caller-side gating only; nothing in the deny path reads it.
    bool IsSpellAllowListClaimed(RE::FormID a_follower);

    // Release every claim and clear the map. kPreLoadGame / revert, AFTER the pump is
    // drained (so no worker tick races the map).
    void ClearTransientState();

    // ── ch.25 CAST GUARD (ABI v21, kIntent_CastGuard) -- apmf/CastGuard.cpp ──────────
    // marth 2026-10-12 ("Add to Harbinger's API"): MFO's friendly-fire hold and its Exact
    // concentration bound, which MFO's own CheckCast / CheckStartCast hooks enforced,
    // are ONE Harbinger claim per follower in client mode (Harbinger enforces them at
    // the 0x0A / 0x06 seats it owns). Recipe: APMF Docs/INTEGRATION.md "Cast guards".
    //
    // Is the channel served -- Harbinger present at ABI >= 21? Any thread.
    bool CastGuardSupported();
    // Worker (the Scheduler's party-combat service, every lap). a_lineOfFire =
    // kCastGuard_LineOfFire (bFriendlyFireHold), held steady: MFO's old every-4th-cast
    // decay is GONE (Harbinger holds while a friendly is in the line and re-checks at the
    // release; a held-count decay would be a ch.25 item). With Harbinger at ABI >= 32 the
    // same switch also asks kCastGuard_Bystanders (weapon attacks and Self area spells are
    // held while they would hit a bystander, never the player or the party, marth
    // 2026-11-02). Below ABI 32 that bit is never sent (an older APMF refuses it). a_channelBound =
    // kCastGuard_ChannelRight|Left (iCastControl >= 1 with a gambit concentration spell --
    // the old never-force-YES deny -- or Exact with no cast gambit).
    // Claims (RequestEx, fval 6 s), heartbeats (Repoint renews the window and carries the
    // bits), re-requests a handle Harbinger no longer knows, and RELEASES when no guard
    // applies. A refusal is logged as an error once and that guard is not asked again
    // this session: no MFO hook stands in. No-op below ABI 21.
    // a_selfBlast (MFO-B872 11): an IAUS self-blast claim of his stands (Actuation::SelfBlastGuardStands), so the same claim also
    // asks kCastGuard_SelfBlastParty (+ Summons with bAreaSummonsBlock): Harbinger holds the blast while the party is in it, at the
    // start and at the landing. With bFriendlyFireHold only, and only after a CanServe dry run accepted the bits (once per session,
    // ABI >= 35; else today's behaviour, logged). A refusal strikes those bits alone.
    void ServiceCastGuard(RE::FormID a_follower, bool a_lineOfFire, bool a_channelBound, bool a_selfBlast);
    // Worker. The same bits the moment an IAUS blast claim is filed / ended (the lap service carries every other end).
    void SetSelfBlastGuard(RE::FormID a_follower, bool a_on);
    // Worker. Drop the follower's guard (CasterConsent::Clear: combat end, dismissal).
    void ReleaseCastGuard(RE::FormID a_follower);

    // ── LOTD MUSEUM DEPOSIT (feat/mfo-lotd, ClickUp 86e3edghj L3) -- apmf/Deposit.cpp ──
    // The three facet claims ONE deposit trip rides, keyed by follower: ch.19 travel to
    // the crate, ch.1 hold while the idle plays, ch.12 Idle v2 (IdleGive AT the crate).
    // logistics/Lotd.cpp owns the trips, one per follower, several at once. Worker road; own
    // mutex (never g_mx). Nothing is saved.
    //
    // DepositSupported: APMF present AND abiVersion >= 17. An APMF older than v17 does
    // NOT refuse an idle form (it plays the v1 IdleForceDefaultState instead), so the
    // whole deposit is inert below it. v17 implies the v12 leg state + v6 IsClaimLive.
    bool DepositSupported();
    std::uint32_t DepositApiVersion();   // 0 when APMF is absent (for the once-log)
    // ch.19 walk to a_crate (a loaded reference). False = refused (logged).
    bool ClaimDepositTravel(RE::FormID a_follower, RE::FormID a_crate, float a_radius);
    // The deposit leg's v12 state, same contract as ReadLootTravelLeg (`ours` = this
    // trip's claim and crate, not the leg that stood before our RequestEx).
    bool ReadDepositLeg(RE::FormID a_follower, LootLegState& a_out);
    // ch.1 hold + ch.12 v2 idle a_idle at a_target. False = the idle was refused (logged).
    bool ClaimDepositIdle(RE::FormID a_follower, RE::FormID a_idle, RE::FormID a_target);
    // 0 = no idle claim / not yet published, 1 = live, 2 = Harbinger ENDED it.
    int  DepositIdleStatus(RE::FormID a_follower);
    // Release this trip's idle, hold and walk (in that order). Idempotent.
    void ReleaseDeposit(RE::FormID a_follower);
    // Revert / load (pump drained): release every deposit claim and forget them.
    void ClearDepositClaims();
    // ── TOWN ERRAND (ClickUp 86e3t1mx7, R1a) -- apmf/ErrandClaims.cpp ──────────────────────────────
    // The facet claims ONE town errand rides, keyed by follower: ch.19 travel to the VENDOR actor, ch.1 hold
    // while the idle beats play, ch.12 Idle v2 (ONE claim: the talk / give / take beats are RE-POINTS of it).
    // logistics/Errand.cpp owns the errands (one per follower, several at once). Worker road; own mutex, never
    // g_mx. Nothing is saved. Needs ABI >= 24: ErrandSupported is false below it (an older APMF would play the v1
    // idle for a form), and the legacy proximity trade is the road then -- never a fallback from a decline.
    bool ErrandSupported();
    std::uint32_t ErrandApiVersion();   // 0 when APMF is absent (for the once-log)
    // ch.19 walk to a_dest (a loaded reference), arrival radius a_radius (APMF clamps to [50,512]).
    bool ClaimErrandTravel(RE::FormID a_follower, RE::FormID a_dest, float a_radius);
    // Move the live errand walk to a new destination in place (R1b: from the shop's place to the vendor actor).
    bool RepointErrandTravel(RE::FormID a_follower, RE::FormID a_dest, float a_radius);
    // The errand leg's v12 state, same contract as ReadLootTravelLeg (`ours` = this errand's claim and vendor).
    bool ReadErrandLeg(RE::FormID a_follower, LootLegState& a_out);
    // The verdict of the CURRENT idle beat. Waiting = Pending / Accepted (Harbinger judges the window) or the
    // record not visible yet; Played = Confirmed or ConfirmedWeak; Failed = anything else (detail names it).
    enum class ErrandIdleVerdict { None, Waiting, Played, Failed };
    struct ErrandIdleReading {
        ErrandIdleVerdict verdict = ErrandIdleVerdict::None;   // None = no idle claim
        bool              weak    = false;
        std::string       detail;   // "state=Refused endCause=Harbinger ..." for the log
        std::uint32_t     unconfirmableWhy = 0;   // APMF_IdleStateInfo::unconfirmableWhy when the state read Unconfirmable (else 0)
    };
    // Play a_idle AT a_target as the next beat: the first call files the ch.1 hold and the ch.12 claim, a later
    // call Repoints the same claim to the new idle. False = refused at the call (logged).
    bool PlayErrandIdle(RE::FormID a_follower, RE::FormID a_idle, RE::FormID a_target);
    ErrandIdleReading ReadErrandIdle(RE::FormID a_follower);
    // End the beats only (idle, then hold); the walk claim stays. Idempotent.
    void ReleaseErrandIdle(RE::FormID a_follower);
    // Release ONLY the ch.19 walk claim (a held cell leg keeps its package offer until released: Harbinger FACETS ch.19 Key Concept 11a).
    // Called by OfferErrandWork right AFTER the work offer is filed, so the work claim is what holds him (the held travel offer ties it at
    // basis 200 and the earlier claim wins the tie). Idle / hold and the record stay. Idempotent.
    void ReleaseErrandTravel(RE::FormID a_follower);
    // Release this errand's idle, hold and walk (in that order). Idempotent.
    void ReleaseErrand(RE::FormID a_follower);
    // Revert / load (pump drained): release every errand claim and forget them.
    void ClearErrandClaims();
    // mfo-272 (marth 2026-10-25 "claims hold for the duration of the mfo event"): file the errand's ch.1 hold (kIntent_MovementBlock) NOW,
    // without an idle, so he stands at the stop while it waits (the unattended-shop re-checks). The beats reuse the same hold; ReleaseErrandIdle
    // (every re-point / next stop / Finish) ends it. True = a hold stands. Worker road, idempotent.
    bool HoldErrand(RE::FormID a_follower);
    // mfo-272: does the installed Harbinger carry ch.19's kTravel_CrossCells (the paired Harbinger follow-up)? False until it ships
    // (ErrandClaims.cpp kCrossCellsAbi). True = every errand walk is declared with the flag and a ref leg may target a vendor in another cell.
    bool ErrandCrossCellsSupported();
    // ── PLACE (Harbinger ABI v28 kIntent_Place; TOWN PHASE 2 R4b) -- apmf/Place.cpp ──
    // ONE engine move of an UNLOADED actor beside a reference, done by Harbinger on the game thread; MFO declares the spot only.
    // A one-shot, never a claim (no Release / heartbeat). ANY thread (RequestEx enqueues; GetPlaceState is a leaf-locked copy).
    // PlaceSupported: APMF present AND abiVersion >= 28. RequestPlace: a_dest = the destination REFERENCE (the actor lands at its
    // position + a_offset, WORLD axes), a_flags = APMF_API::PlaceFlags, a_yaw read only with kPlace_SetYaw; returns the handle, or 0
    // (APMF absent = silent no-op; ABI < 28 = one warn; a refusal at the call is logged by Harbinger). ReadPlace: state is a
    // APMF_API::PlaceState (0 Unknown, 1 Queued, 2 Placed, 3 Refused, 4 Failed), why a APMF_API::PlaceWhy; Unknown also for 0 / ABI < 28.
    struct PlaceRead {
        std::uint32_t state = 0, why = 0, blocker = 0;
        RE::FormID    cell = 0;
        RE::NiPoint3  pos{};
    };
    bool          PlaceSupported();
    std::uint32_t RequestPlace(RE::FormID a_actor, RE::FormID a_dest, const RE::NiPoint3& a_offset, float a_yaw, std::uint32_t a_flags);
    PlaceRead     ReadPlace(std::uint32_t a_handle);
    // ── COMBAT MOVE (Harbinger ch.31, ABI v38, kIntent_CombatMove) -- apmf/CombatMove.cpp ─────────────────────────────
    // ONE bash or power bash, started once by Harbinger on the game thread through the engine's own start-of-attack action
    // (never a bare animation event: only the action road sets his attack data and attack state). A one-shot, never a claim.
    // ANY thread. CombatMoveSupported: APMF present AND abiVersion >= 38. RequestBash: a_foe = the foe it is meant for (checked
    // and measured by Harbinger, never aimed at: reach and facing are MFO's to judge BEFORE asking); returns the handle, or 0
    // (no road, or refused at the call). The outcome is asynchronous: PollCombatMove(follower) writes it to the log ONCE
    // (STARTED / REFUSED / FAILED, then HIT or "no bash hit inside the window"); RequestBash polls the previous move first.
    // CombatMoveProbeTick: the dev probe ([Debug] bCombatMoveProbe, default OFF): a follower whose combat target is inside
    // melee reach asks for a bash every 6 s. Worker road; own leaf mutex, never g_mx; nothing is saved.
    bool          CombatMoveSupported();
    std::uint32_t RequestBash(RE::FormID a_follower, RE::FormID a_foe, bool a_power);
    // The cooldown a bash request was counted under (a gambit row's, or the IAUS candidate's), said right after the fire. A refusal
    // because he was BUSY (an attack already running, or the graph not attack-ready) gives it back: nothing happened. Worker.
    void          NoteBashCooldown(RE::FormID a_follower, Cooldowns::Kind a_kind, std::uint64_t a_id);
    // True for a short while after such a refusal: no new bash is asked (the rows below run). Worker road.
    bool          BashBackedOff(RE::FormID a_follower);
    // POWER ATTACK (ABI v44, kCombatMove_PowerAttack; T2 batch M item 2, marth Q82): the engine's real right-hand power
    // attack by the same action road (power damage and stamina are the engine's). PowerAttackRoadSupported: APMF present
    // AND abiVersion >= 44. RequestPowerAttack: the same contract as RequestBash; the outcome lines read "power attack".
    // CombatMoveUnservedReason (review F3 of 88777f7): nullptr when Harbinger SERVES a_move (kCombatMove_Block or
    // kCombatMove_PowerAttack) on this game, else why not (a string literal): absent / too old, or not installed for this
    // runtime or by its INI. The second is asked once per load through the ABI v35 dry run with a_follower, latched and
    // logged once; ResetCombatMoveServed clears the latch at the load boundary. Worker road.
    const char*   CombatMoveUnservedReason(RE::FormID a_follower, std::uint32_t a_move);
    void          ResetCombatMoveServed();
    bool          PowerAttackRoadSupported();
    std::uint32_t RequestPowerAttack(RE::FormID a_follower, RE::FormID a_foe);
    // 11-25 deck-strict: PowerAttackBackedOff: a power attack was refused / failed less than 5 s ago (logs once per 5 s). Worker
    // road. The "a strict order walks him" read moved to MoveOrderRefusesAttacks (M-1, the block below).
    bool          PowerAttackBackedOff(RE::FormID a_follower);
    void          PollCombatMove(RE::FormID a_follower);
    void          CombatMoveProbeTick(RE::Actor* a_follower);
    // ── STRICT MOVE ORDERS (Harbinger ch.24 kApproach_Strict, ABI v48) -- apmf/MoveOrder.cpp, M-1 slice S1 ─────────────────────
    // THE ONE SENDER. Every strict claim MFO files goes through this file; a client (the dev rows, M-2's pass, a gambit, a run) is a
    // CALLER, never a second filer. Plan: Docs/research/2026-12/m1-move-order-adoption-plan.md section 2. Nothing is saved.
    // OrderMode values = APMF_API::MoveMode = Iaus::Move::MoveMode (static_assert'ed in MoveOrder.cpp). Free here is Harbinger's
    // LEASHED Free (the claim stays, he fights around the last order's point inside claimR); the PLAIN Free of the lab (no leash)
    // is MoveOrderClearBy (marth 2026-12-13 Q1). OrderClient rows (name, rank, givesBack) are kOrderClients in MoveOrderRules.h.
    // OrderSpec: Stand / GoTo / Kite carry explicit radii (arriveR >= 8, leashR >= arriveR, never 0); Free carries 0 and 0 and its
    // point is not read. claimR (>= 24) is the claim's R: the Free leash and the ch.23 test radius, fixed for the claim's life.
    // THREADS: Send / Service / Clear on the pump worker; Read / Stands / RefusesAttacks / UnservedWhy any thread; ClearAll in
    // ClearTransientState (the drained-pump load window). SetMoveOrder runs on the MAIN thread through one MainThread::RunOrPost
    // closure per follower at a time (INVARIANTS #83). Own LEAF mutex g_orderMx: no Harbinger call and no other lock under it.
    enum class OrderMode : std::uint8_t { Free = 0, Stand = 1, GoTo = 2, Kite = 3 };
    using MoveOrderRules::OrderClient;   // Dev, Run, Pass, Gambit
    using MoveOrderRules::RunKind;       // Hide, Step, Flee, BackOff
    struct OrderSpec {
        OrderMode    mode = OrderMode::Stand;
        RE::NiPoint3 point{};
        float        leashR = 0.0f;
        float        arriveR = 0.0f;
        OrderClient  client = OrderClient::Dev;
        float        claimR = 0.0f;
    };
    // One read for every consumer. ours = a claim of this file stands AND Harbinger's ch.24 record names its handle. live = a slot
    // stands in this file. mode..passed = GetMoveOrderState (APMF_MoveOrderInfo; counters belong to `gen`, read them against
    // ackGen, trap T5). approachState = GetCombatApproachState while ours, else 0. sentSeq / ackSeq / lastResult = the
    // SetMoveOrder road (lastResult -1 = nothing answered yet). ackGen = the gen of the last ACCEPTED order, latched by Service
    // the first lap Harbinger publishes it (its next ch.24 sweep, never inside SetMoveOrder); while ackGenPending it is NOT known
    // yet (0, or the previous accepted order's gen is gone): judge no counter against it then. ended = why the last claim ended
    // (a string literal), kept until the next Send; nullptr = none. endState = the ch.24 state it ended in (0 = MFO ended it).
    // handle = the slot's claim (0 = none). wantInForce / wantRefused = the newest spec is the accepted one / the one Harbinger refused.
    struct OrderView {
        bool          ours = false, live = false;
        std::uint32_t mode = 0, phase = 0, gen = 0, arrivedCount = 0, blockedCount = 0, lastBlockWhy = 0, displacedCount = 0,
                      sinceMs = 0, passed = 0;
        float         dist = -1.0f, stopError = 0.0f;
        std::uint32_t approachState = 0;
        std::uint32_t sentSeq = 0, ackSeq = 0;
        std::int32_t  lastResult = -1;
        std::uint32_t ackGen = 0;
        bool          ackGenPending = false;
        OrderClient   client = OrderClient::Dev;
        const char*   ended = nullptr;
        std::uint32_t endState = 0, handle = 0;
        bool          wantInForce = false, wantRefused = false;
        std::uint32_t notCarriedWhy = 0;    // APMF_MoveOrderInfo's (ABI v51 MoveNotCarriedWhy; 0 = carried, or an older Harbinger)
        std::uint32_t cannotStartWhy = 0;   // M1: the MoveNotCarriedWhy this claim CANNOT START on (MoveOrderRules.h CannotStartWhy); 0 = none
    };
    const char* MoveOrderUnservedWhy();                                  // any thread. nullptr = served
    const char* MoveOrderSend(RE::Actor* a_follower, const OrderSpec& a_spec);   // WORKER. nullptr = taken, else why not
    void        MoveOrderService(RE::FormID a_follower);                // WORKER, every combat lap of a fighting follower
    OrderView   MoveOrderRead(RE::FormID a_follower);                   // any thread
    // WORKER, the LIFECYCLE sites only (combat end, retreat, dismissal, source toggle, held heal): releases the claim whoever's order it is.
    void        MoveOrderClear(RE::FormID a_follower, const char* a_why);   // a_why: a string literal
    // WORKER. A client ends an order: refused (false, logged) while a higher-ranked client's stands. true = no order stands any more.
    bool        MoveOrderClearBy(OrderClient a_client, RE::FormID a_follower, const char* a_why);
    // WORKER. The run's order (client Run) is over: the order it took over comes back with its own client, or the claim is released. A no-op
    // when no run's order stands. Only apmf/Disengage.cpp calls it.
    void        MoveOrderRunEnd(RE::FormID a_follower, const char* a_why);
    bool        MoveOrderStands(RE::FormID a_follower);                 // any thread
    // An order stands and it holds his body, so no ch.1 stand-still may be filed over it (trap T7): any mode but a leashed Free. Any thread.
    bool        MoveOrderHoldsBody(RE::FormID a_follower);
    // Replaces StrictOrderMoving: ours && mode != Free && phase Travelling / Returning (trap T8: Returning under Free is the engine's
    // own walk and Harbinger refuses no attack then). false when no order of ours stands, without a Harbinger call. Any thread.
    bool        MoveOrderRefusesAttacks(RE::FormID a_follower);
    void        MoveOrderClearAll();                                    // ClearTransientState (g_mx then g_orderMx)
    // ── BLOCK (Harbinger ch.31, ABI v43, kCombatMove_Block / kCombatMove_BlockEnd) -- apmf/BlockClaims.cpp ────────────
    // The gambit action "Block" (act.block): a HELD guard for [Evaluator] fBlockHoldSeconds. Harbinger raises it by the
    // engine's own Left Attack action, keeps it up for the window (his own offense and the engine's shorter block do not
    // run meanwhile) and lowers it by Left Release. A one-shot request with a duration, never a claim; nothing is saved.
    // BlockSupported: APMF present AND abiVersion >= 43. BlockHandsReason: MFO's own pre-gate, nullptr when his weapon is
    // drawn and his hands would block (a shield or torch in the left hand, or a one-handed / two-handed melee weapon with
    // nothing else in the left), else why not. ServiceBlock: ask (or renew past 60% of the window); a_handleOut = the
    // handle that stands. PollBlock: writes each outcome to the log ONCE ("[block]" lines) and starts a 2 s back-off
    // after a refusal or failure. ReleaseBlock: the dismissal / MFO-off road (kCombatMove_BlockEnd when a request is
    // out). Worker road; own LEAF mutex, never g_mx.
    enum class BlockAsk : std::uint8_t {
        NoRoad,      // Harbinger absent or older than ABI 43
        Requested,   // a new request (or a renewal) was sent
        Held,        // a request is out or the hold has more than 40% of its window left: nothing sent
        Backoff,     // inside the 2 s back-off after a refusal or failure: nothing sent
        Refused,     // Harbinger refused at the call
        Resting,     // a guard ended less than 1.5 s ago: nothing sent (review F2: a guard always ends and rests)
    };
    // True while a block request of this follower is out (queued, or the guard is up). ANY thread; one atomic load while no
    // follower blocks. cast/Fire.cpp skips his own offense, cast and weapon rows TRANSPARENTLY while it is true (marth
    // Q-melee-3: a held guard denies all of his own offense, heals included).
    bool        BlockHoldLive(RE::FormID a_follower);
    bool        BlockSupported();
    const char* BlockHandsReason(RE::Actor* a_follower);
    BlockAsk    ServiceBlock(RE::FormID a_follower, std::uint32_t* a_handleOut = nullptr);
    void        PollBlock(RE::FormID a_follower);
    void        ReleaseBlock(RE::FormID a_follower, const char* a_why);
    // ── COMBAT STYLE (Harbinger ch.33, ABI v45, kIntent_CombatStyle) -- apmf/StyleClaims.cpp ───────────────────────────
    // T2 batch M item 5: MFO's combat-style desire (CombatStyle.cpp: the stance style, the class package's CSTY, the
    // substrate cast pair's style) as ONE standing claim per follower, filed by the pump's sweep. The class's own style is
    // claimed ACTOR-WIDE (strict class style); an MFO_*Style is claimed kCombatStyle_EquipChoiceOnly (the reach the old
    // direct write had). StyleRoadSupported: APMF present AND abiVersion >= 45; ANY thread, one atomic load (the combat
    // thread's ApplyTick asks it and then writes nothing). ReleaseStyleClaim: the dismissal / MFO-off road. Own mutex.
    bool StyleRoadSupported();
    void ReleaseStyleClaim(RE::FormID a_follower, const char* a_why);
    // fix/style-before-entry: file the follower's CLASS style claim (CombatStyle::ClassRestingStyle) BEFORE his ch.21 entry is requested,
    // so the controller the entry builds reads it (CombatScan's Want only runs once he is in combat, ~5 s later: a late claim missed the
    // whole fight). WORKER, EngageOnSight's lap. True = the entry may go ahead (filed, nothing to file, Harbinger absent / older than v45,
    // or refused: said); false = wait one lap (a heavy-armor read is outstanding, so a heavy follower never starts out dodging). Held past
    // the sweep's "nobody wants it" while his entry stands, until the fight's own desire takes over (own table g_entryHolds, g_styleMx).
    bool FileStyleBeforeEntry(RE::FormID a_follower);
    // ── GIVE GROUND (Harbinger ch.24 on a POINT, ABI v39, kApproach_Point) -- apmf/GroundApproach.cpp ─────────────────
    // A short ch.24 claim whose centre is a point 400 units straight away from a_foe: the engine's own return-to-area
    // movement walks the follower there while he keeps fighting. GroundStepSupported: APMF present AND abiVersion >= 39.
    // RequestGroundStep: false when no road, a held-heal approach stands (it outranks a step), a step already stands, he
    // is on top of the foe, or Harbinger refused at the call. ServiceGroundStep (once per combat service): releases the
    // step when Harbinger ended it (arrived, dropped, ...), when another ch.24 claim owns him, or after 2.5 s, and writes
    // ONE outcome line. ReleaseGroundStep: combat end / retreat / dismissal / the source toggle. Worker road; own leaf
    // mutex, never g_mx; nothing is saved.
    bool GroundStepSupported();
    bool GroundStepStands(RE::FormID a_follower);   // a step back of his stands (its claim is held); takes the ground mutex, worker only
    bool RequestGroundStep(RE::Actor* a_follower, RE::Actor* a_foe);
    void ServiceGroundStep(RE::FormID a_follower);
    void ReleaseGroundStep(RE::FormID a_follower, const char* a_why);
    // ── SPELL RANGE (H4, batch I item 1; Harbinger ch.24 kApproach_Hold on a FOE, ABI v19) -- apmf/RangeApproach.cpp ──────────────────
    // The closing half of "the distance follows the equipped spell": a ch.24 combat approach X = the foe, R = the radius MFO derived from
    // the spell in his hand (iaus/Reposition.h). The engine's own Return To Combat Area walks him inside R and he casts the whole way.
    // RangeCloseSupported: APMF present AND abiVersion >= 19. ServiceRangeClose: the IAUS lap's ask, once per lap in the spell phase: refreshes
    // or repoints a standing claim, and files a new one only when a_file (the foe stands beyond the range); never while a held heal's
    // approach or a disengage drive stands. TickRangeClose (once per combat service, beside ServiceGroundStep): ends a claim that is over or
    // that nobody refreshed for 3.5 s. ReleaseRangeClose: combat end / retreat / dismissal / the source toggle / a disengage drive / a held-heal approach being filed / a step back. Worker road;
    // own leaf mutex, never g_mx. ClearRangeCloses: revert / load. Nothing is saved.
    bool RangeCloseSupported();
    bool RangeCloseStands(RE::FormID a_follower);
    void ServiceRangeClose(RE::FormID a_follower, RE::FormID a_foe, float a_radius, bool a_file);
    void TickRangeClose(RE::FormID a_follower);
    void ReleaseRangeClose(RE::FormID a_follower, const char* a_why);
    void ClearRangeCloses();
    // ── THE DISENGAGE DRIVE (class plan card H3; Harbinger ch.24 on a POINT with the hold bit + ch.7 Offense deny) --
    // apmf/Disengage.cpp. He RUNS to a declared point mid-fight (the engine's own Return To Combat Area, at its run speed)
    // and stays inside R of it until released. DisengageSupported: APMF present AND abiVersion >= 39. RequestDisengage:
    // nullptr = the point approach is filed (the ch.7 deny follows a_deny, below; its refusal is only a warning); otherwise why nothing
    // was filed (no road, a held-heal approach stands, a drive already stands, Harbinger refused the point). It releases
    // the offense approach and the give-ground step first (one ch.24 claim per follower). ServiceDisengage (once per combat
    // service): None = no drive; Running; Arrived = the engine reports him inside the bound (the claims stay until
    // ReleaseDisengage); Failed = Harbinger ended it or it never owned the channel (a_why says which; the caller releases).
    // Two roads for the ch.24 half ([Debug] bIausRunOrderRoad, M2): the plain claim, or a strict order as OrderClient::Run through
    // apmf/MoveOrder.cpp (then a_kind's row in MoveOrderRules.h kRunRows says the mode, how near is there and at how many counted blocks it is
    // Failed, and ReleaseDisengage gives back the order the run took over). a_kind = what the caller's run is; the plain road does not read it.
    // Facing is NOT claimed and not known (Harbinger's "[ch.24] GAIT PROBE" lines answer it in the field); the drive does
    // not depend on it. Worker road; own leaf mutex, never g_mx; nothing is saved.
    // THE ch.7 DENY OF THE LEG (a_deny). marth 2026-11-11: Offense means HOSTILE actions (Harbinger ABI v40: a declared
    // non-hostile cast passes an Offense deny; a Cast deny still denies every cast).
    //   None            nothing is denied.
    //   HostileOffense  the FLEE: ival = Offense alone. Attacks and hostile casts are denied, his own heals / buffs / wards
    //                   land. Needs Harbinger ABI >= 40. On an older Harbinger the same mask would deny every cast, his heals
    //                   included, so NO ch.7 claim is filed at all there and that is logged once (never a different deny than
    //                   the one declared).
    //   OffenseAndCast  the HIDE RUN: ival = Offense | Cast. Attacks and EVERY cast are denied (he does not stop to cast on
    //                   the way and makes no cast sound at the point). The same deny on every Harbinger version.
    enum class DisengageDeny : std::uint8_t { None, HostileOffense, OffenseAndCast };
    enum class DisengageState : std::uint8_t { None, Running, Arrived, Failed };
    bool           DisengageSupported();
    bool           DisengageStands(RE::FormID a_follower);
    // M1. WORKER. Would RequestDisengage send this run as a strict move order (the order road open and RunAsOrder)? False = the plain claim.
    bool           DisengageWouldOrder(RE::Actor* a_follower, RunKind a_kind);
    const char*    RequestDisengage(RE::Actor* a_follower, const RE::NiPoint3& a_point, float a_radius, DisengageDeny a_deny, RunKind a_kind);
    DisengageState ServiceDisengage(RE::FormID a_follower, std::string& a_why);
    void           ReleaseDisengage(RE::FormID a_follower, const char* a_why);
    void           ClearDisengage();   // revert / load (pump drained)
    // Harbinger's FindEmptySpace space query (ABI v11), MAIN THREAD ONLY (it casts rays): a standable, empty point
    // a_distance units from the reference a_origin along a_heading (radians, 0 = +Y, clockwise), a wall on the way
    // shortening the walk. True = a_out is that ground point. False = no point (a_status is the APMF_API::QueryStatus;
    // kQuery_Unsupported also when Harbinger is absent or older than ABI 11).
    bool FindStandPoint(RE::FormID a_origin, float a_heading, float a_distance, float a_clearance, RE::NiPoint3& a_out,
                        std::uint32_t& a_status);
    // ── TOWN ERRAND WORK (TOWN PHASE 2 R7: inn + temple) -- apmf/ErrandWork.cpp ───────────────────────────────────────
    // The ch.9 package-offer claim of an errand's WORK (Forms.h MFO_ErrandActivate / Sandbox / Eat / Sleep, one record per kind
    // per follower slot): the shrine Activate, the inn's Sandbox (sit / stay), the Eat meal, the Sleep bed. MFO declares the work and its
    // target; Harbinger's 0x49 hook hands the package to the follower. Worker road; own mutex, never g_mx; nothing is saved.
    enum class ErrandWorkKind { Activate, Sandbox, Eat, Sleep };
    const char* ErrandWorkName(ErrandWorkKind a_kind);
    // Write the slot record's run-time input (the Activate's Target / the Location of the others) at a_ref, THEN file (or Repoint) the
    // claim. False = nothing was filed (a_why says why: layout guard declined, all four slots held, Harbinger refused ...).
    bool OfferErrandWork(RE::FormID a_follower, ErrandWorkKind a_kind, RE::TESObjectREFR* a_ref, float a_radius, std::string& a_why);
    bool ErrandWorkHeld(RE::FormID a_follower);       // a live (or just-filed) claim
    void ReleaseErrandWork(RE::FormID a_follower);    // the claim, then the slot. Idempotent.
    void ClearErrandWork();                           // revert / load (pump drained)
    // ── TAUNT (taunt slice S2, ClickUp 86e3g6duw, Docs/TAUNT-DESIGN.md) -- apmf/TauntClaims.cpp ──
    // The claims only; the decisions are native/Taunt.cpp's. Worker or main thread (own mutex, never g_mx). Nothing
    // is saved. TauntSupported: APMF present AND abiVersion >= 24 (GetIdleState; implies ch.12 idle v2, the pin, the entry,
    // IsClaimLive and Repoint) AND no synchronous refusal of the idle / pin seat seen this session.
    bool TauntSupported();
    // The TAUNTER's idle (keyed by the taunter): ch.12 v2 idle a_idle played at a_target (the foe); the ch.1 hold is filed by ReadTauntIdle once the play is accepted. False =
    // refused (logged; a refusal of a valid claim marks the seat refused for the session).
    bool ClaimTauntIdle(RE::FormID a_taunter, RE::FormID a_idle, RE::FormID a_target);
    // The idle's verdict, from Harbinger's own GetIdleState (ABI 24, kIntent_Idle, FACETS ch.12 "Reading what happened").
    // MFO times nothing itself. Also files the ch.1 hold the first time the play is ACCEPTED (state Accepted or a
    // confirmed one), so a refused idle never holds the follower.
    enum class TauntIdleVerdict {
        None,      // no idle claim for this taunter
        Waiting,   // Pending or Accepted (or the record has not appeared yet, inside a short grace): wait
        Played,    // Confirmed or ConfirmedWeak (marth: weak counts): roll and pin
        Failed,    // anything else: NotConfirmed, NoTransition, Refused, NotPlayed, Unconfirmable, Carried, Unknown, Superseded, or a
                   // terminal endCause with no confirmation. No roll, no pin. `detail` carries the state and the reason
    };
    struct TauntIdleReading {
        TauntIdleVerdict verdict = TauntIdleVerdict::None;
        std::string      detail;   // "state=Refused endCause=Harbinger why=..." (for the log)
        bool             weak = false;
        bool             pending = false;   // the raw state is still Pending (PlayIdle not called yet)
        std::uint32_t    msToEntry = 0xFFFFFFFFu;
    };
    TauntIdleReading ReadTauntIdle(RE::FormID a_taunter);
    // Release the idle, then the hold, and forget them. Idempotent.
    void ReleaseTauntIdle(RE::FormID a_taunter);
    // The FOE's claims (keyed by the FOE), FACETS Example 20a: a ch.20 pin on the foe naming the taunter, plus a ch.21
    // entry only when a_taunterInFoeGroup is false. A second call for the same foe REPOINTS (a second taunter); an
    // ended handle is released and re-requested.
    enum class TauntPinResult { New, Repointed, Refused };
    TauntPinResult PinFoeToTaunter(RE::FormID a_foe, RE::FormID a_taunter, bool a_taunterInFoeGroup);
    enum class TauntPinState { None, Standing, Ended };   // Ended = Harbinger ended it (IsClaimLive was true, now false)
    TauntPinState TauntPinStateOf(RE::FormID a_foe);
    bool TauntPinEverLive(RE::FormID a_foe);   // has the pin ever read live (for the release line)
    // Release the foe's pin and entry and forget them. Idempotent; the foe's own selector answers again.
    void ReleaseTauntPin(RE::FormID a_foe);
    // Revert / load: release and forget every taunt claim (idle and pin tables).
    void ClearTauntClaims();

    // ── HARBINGER LINE OF SIGHT + AWARENESS (ABI v18, feat/mfo-harbinger-los-adopt) -- apmf/Los.cpp ──
    // Contract: APMF_API.h "ABI v18: LINE OF SIGHT AND AWARENESS". Below v18 (or with
    // Config::g_apmfCast off) every call here reports "not usable" and the caller keeps
    // MFO's own Sightline: the documented degrade, never a decline-fallback.
    //
    // LosSupported: APMF present AND abiVersion >= 18 AND Config::g_apmfCast. Any thread.
    bool LosSupported();
    // The claim builders (Bridge.cpp, Excursion.cpp) gate the own-LoS cast/pin flags on this too.
    struct LosReading {
        Sightline::Verdict verdict     = Sightline::Verdict::Unknown;  // only Visible counts as visible
        std::uint32_t      ageMs       = 0xFFFFFFFFu;                  // 0xFFFFFFFF = never measured
        std::uint32_t      occludedRun = 0;                            // consecutive OCCLUDED measurements
    };
    // ANY THREAD (GetLineOfSight is a lock-free read that also marks the pair asked-for).
    // True = a verdict reading was produced (it may be Unknown: first ask, or older than
    // kLosFreshMs; Unavailable also maps to Unknown, never Visible). False = Harbinger's
    // service cannot answer (ABI < 18, APMF absent, or kLos_Unsupported): keep Sightline.
    bool LosOf(RE::FormID a_viewer, RE::FormID a_target, LosReading& a_out);

    // SenseActor result (MAIN THREAD ONLY). Fields mirror APMF_AwarenessResult.
    struct SenseReading {
        std::uint32_t senses       = 0;   // APMF_API::AwareSense bits
        std::uint32_t detail       = 0;   // APMF_API::AwareDetail bits
        float         distance     = -1.0f;
        std::uint32_t sightVerdict = 0;   // APMF_API::LosVerdict of the ray (Unknown when none cast)
        RE::FormID    engagedWith  = 0;
    };
    // True = kQuery_Ok and a_out filled. False = not usable (ABI < 18, not on the main
    // thread, unsupported service, bad/unloaded pair): the caller keeps its own test.
    // a_sightRange 0 => Harbinger's default; hearing/proximity ranges are left at 0
    // (Harbinger's defaults). a_anchor is the second listener (the player), 0 = none.
    // a_hearRadius 0 => Harbinger's default hearing radius (APMF_AwarenessQuery::hearRadius, no ABI change).
    bool SenseOf(RE::FormID a_viewer, RE::FormID a_target, RE::FormID a_anchor, float a_sightRange,
                 SenseReading& a_out, float a_hearRadius = 0.0f);

    // ── ch.26 EQUIP PREFERENCE (ABI v22, kIntent_EquipPreference) -- apmf/EquipPreference.cpp ──
    // Weighting phase 1, W1 (marth 2026-10-12: "Direct equip is going. Harbinger has all the
    // responsibility now."). MFO DECLARES the weapons / shield it wants in each hand IN COMBAT;
    // Harbinger lifts their score one step above the best competitor in the engine's own
    // CalculateScore (D1) and the AI equips them by its own rules. Harbinger EQUIPS NOTHING
    // for a preference: placement rides the ch.17 declaration (Harbinger's equip pass).
    //
    // THE MODE. True when Harbinger is at ABI >= 22 AND the ch.17 equip authority is supported
    // (EquipAuthoritySupported: the placement road). Then MFO makes NO direct weapon / shield /
    // torch equip: every one is a ch.17 declaration (placement) plus, in combat, this ch.26
    // preference. False (APMF absent, ABI < 22, bApmfEquipAuthority off): today's roads, the
    // documented degrade. A REFUSED ch.26 claim does NOT turn this off (no decline-fallback):
    // MFO keeps declaring placement through ch.17 and the refusal is an error line. Any thread.
    bool EquipPreferenceSupported();
    // Worker. Declare a_entries as a_follower's preference (send on change only; "declare, do
    // not tick"). Claims ch.26 on the first non-empty declaration (basis kOwnBasis, ival 0),
    // re-mints a handle Harbinger no longer knows (the declaration goes with a dead claim),
    // and RELEASES the claim on an empty list (the force bit goes with it). A refusal is
    // logged once per follower per streak and re-asked no sooner than 30 s later. Returns
    // true when a live handle carries a non-empty declaration after the call.
    bool DeclareEquipPreference(RE::FormID a_follower, const std::vector<APMF_API::APMF_EquipPrefEntry>& a_entries,
                                const char* a_why);
    // Worker. Drop the follower's ch.26 claim (dismissal, MFO-OFF).
    void ReleaseEquipPreference(RE::FormID a_follower, const char* a_why);
    // Any thread. GetEquipPreferenceState for a_follower; kEquipPrefState_None (out zeroed)
    // below ABI 22. a_out->size is set here.
    std::uint32_t EquipPreferenceState(RE::FormID a_follower, APMF_API::APMF_EquipPrefInfo* a_out);
    // ABI v33 (MFO-B262): Harbinger's ch.26 state for ONE declared entry (form + its declared slot),
    // from that item's own scorings. EquipPreferenceItemStateSupported: ABI >= 33. Below it the read
    // returns kEquipPrefState_None with a_out zeroed (the caller keeps the per-actor read). Any thread.
    bool          EquipPreferenceItemStateSupported();
    std::uint32_t EquipPreferenceItemState(RE::FormID a_follower, RE::FormID a_form, std::uint8_t a_slot,
                                           APMF_API::APMF_EquipPrefInfo* a_out);
    // Worker. D4 escalation: Repoint the claim with (a_force ? kEquipPref_Force : 0). No-op
    // without a live claim or when the bit already matches. Returns true when sent.
    bool SetEquipPreferenceForce(RE::FormID a_follower, bool a_force);
    // Any thread. Does a_follower's ch.26 claim carry kEquipPref_Force right now?
    bool EquipPreferenceForced(RE::FormID a_follower);
    // kPreLoadGame / revert teardown (ClearTransientState): release every ch.26 handle.
    void ClearEquipPreferences();

#ifdef MFO_DEV_SELFTEST
    // DEV BUILDS ONLY (native/selftest/TestsDrive.cpp aim.h5_miss_budget): one APMF GetProjectileAimState read for a follower (the
    // counters the [aim] probe logs). api = Harbinger ABI >= 36 present; any thread (the call is APMF's own RCU read).
    struct DevAimInfo {
        bool          api = false;
        std::uint32_t state = 0, budget = 0, shots = 0, corrected = 0, hits = 0, hitsOther = 0, misses = 0, pending = 0;
        std::uint32_t windowFill = 0, windowMisses = 0, uncorrectable = 0, wouldCorrect = 0, rankStood = 0;
    };
    DevAimInfo DevReadAim(RE::FormID a_follower);

    // DEV BUILDS ONLY (native/selftest/TestsT2.cpp): the T2 self-tests' read-only windows onto the Harbinger roads. Any thread; no state is changed.
    //   DevAbi: the resolved Harbinger's abiVersion (0 = absent).
    //   DevReadAversion (apmf/AversionClaims.cpp): the follower's standing ch.32 claim (weight 0 = none filed, live = Harbinger says it stands) and
    //     whether the seats were refused this session.
    //   DevCanServeIntent: one ABI v35 CanServe dry run of RequestEx(a_actor, a_intent, param.fval = a_fval, param.form = a_form: ch.33 REQUIRES the style form): files nothing. api = ABI >= 35.
    struct DevAversionInfo { bool api = false; float weight = 0.0f; bool live = false; bool seatRefused = false; };
    struct DevServeInfo { bool api = false; std::uint32_t verdict = 0, refusal = 0; std::string why; };
    std::uint32_t    DevAbi();
    DevAversionInfo  DevReadAversion(RE::FormID a_follower);
    DevServeInfo     DevCanServeIntent(RE::FormID a_actor, std::uint32_t a_intent, float a_fval, RE::FormID a_form = 0);

    // DEV BUILDS ONLY, M-C0 (the carrier driver, apmf/DevCarrier.cpp; tests native/selftest/TestsCarrier.cpp): a self-test asks that
    // every RequestCast of a_spell by a_follower carry kCastFlag_CarrierRow (Harbinger ABI v50). The ONE request builder
    // (Bridge.cpp BuildCastRequestLocked) writes the bit only while the wish stands AND DevCarrierUnservedWhy() is null AND the claim
    // is a driving single-hand claim with no stop percent (Harbinger refuses the bit otherwise). The bit is part of the claim's
    // identity, so turning the wish on or off re-files the claim on its next ask. Nothing in a release build reads or sets it.
    // DevSetCarrier also WATCHES the pair (either value): DevReadCarrier counts its filings from then on, with or without the bit.
    // Any thread (a leaf lock). DevClearCarriers(0) clears every follower (wishes and counts).
    const char* DevCarrierUnservedWhy();   // nullptr = served (abi >= 50, castSeats has kCastSeat_CarrierRow and kCastSeat_Script)
    void        DevSetCarrier(RE::FormID a_follower, RE::FormID a_spell, bool a_on);
    void        DevClearCarriers(RE::FormID a_follower);
    struct DevCarrierStats {
        std::uint32_t    filed = 0;     // RequestCast calls that carried the bit and got a handle
        std::uint32_t    refused = 0;   // RequestCast calls that carried the bit and got kInvalidHandle
        std::uint32_t    plain = 0;     // RequestCast calls of this (follower, spell) WITHOUT the bit (wish off, or not served)
        APMF_API::Handle lastHandle = APMF_API::kInvalidHandle;   // the newest carrier handle (kInvalidHandle after a refusal)
    };
    DevCarrierStats DevReadCarrier(RE::FormID a_follower, RE::FormID a_spell);

    // DEV BUILDS ONLY, M-1 S2 (apmf/DevHold.cpp; tests native/selftest/TestsStrict.cpp): the strict dev rows' claim road. A THIN CALLER of
    // MoveOrderSend (apmf/MoveOrder.cpp is the only strict filer) with OrderClient::Dev. Worker, except DevHoldRead (any thread).
    //   DevHoldFile: the implicit Stand at a_point with R = a_radius (leash = claim R = a_radius, arrive R = the default 24), exactly what
    //     the old strict rows filed, so no SetMoveOrder follows the filing. nullptr = taken (the claim is filed; Service sends once it is visible), else why not.
    //   DevOrder: any spec, client forced to Dev. DevHoldRelease: MoveOrderClearBy(Dev) (a no-op without a claim).
    //   DevHoldRead: MoveOrderRead decoded for the rows (state names, ended / dropped / waiting / leashed). DevPhaseName: an APMF MovePhase ordinal.
    struct DevHoldInfo {
        OrderView     v;                 // the whole MoveOrderRead
        bool          stands = false;    // a slot stands (live)
        bool          ours = false;      // v.ours
        bool          waiting = false;   // ch.24 Waiting (the claim stands, he is not in combat yet)
        bool          leashed = false;   // ch.24 Leashed (a ch.23 pursuit leash excludes the point)
        bool          ended = false;     // Harbinger ended the claim (or Service read the end)
        bool          dropped = false;   // ... EngineDropped
        bool          combatEnded = false;   // ... CombatEnded
        bool          otherOwns = false; // Service read "another ch.24 claim owns him"
        const char*   state = "none";    // the ch.24 state name while ours, else the end reason or "(not ours)"
    };
    const char* DevHoldFile(RE::Actor* a_follower, const RE::NiPoint3& a_point, float a_radius);
    const char* DevOrder(RE::Actor* a_follower, OrderSpec a_spec);
    DevHoldInfo DevHoldRead(RE::FormID a_follower);
    void        DevHoldRelease(RE::FormID a_follower);
    const char* DevPhaseName(std::uint32_t a_phase);
    bool        DevClaimLive(std::uint32_t a_handle);   // run.* tests: Harbinger's IsClaimLive for a claim handle another road filed
#endif
}
