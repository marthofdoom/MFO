#pragma once
// cast/Actuation_internal.h -- the cast family's SHARED substrate. NOT a
// public API: only the native/cast/*.cpp TUs may include this (the public API
// is cast/Actuation.h). History: one TU (Actuation.cpp) used to hold all of
// this; two mechanical module splits (Actuation.cpp / Actuation_Direct.cpp,
// then Actuation_Hands.cpp on 2026-09-08) moved what crosses a TU boundary here
// as `inline` (ONE shared instance across the TUs -- never per-TU copies): the
// cross-module concentration numbers (sustain windows, the cadence contract,
// the randomized stream time-cap draw), and the per-hand cast lock's shared
// state + cross-TU entry points. The wave-1 subsystem-folder split (2026-09-24)
// cut the three TUs into cast/*.cpp by concern and added the section at the
// END of this file: what that cut made cross-TU. Everything else stays
// file-local in its module.

#include "PCH.h"
#include "iaus/Core.h"             // Iaus::DefaultTuning: the shared-radius margin, the occluded-claim release
#include "iaus/EffectMirror.h"       // INVARIANTS #84: active-effect reads through the main-built mirror
#include "cast/SummonRule.h"         // 86e3e89w7: the summon facts + the pure count judge
#include "logistics/InvSnapshot.h"   // INVARIANTS #84: inventory reads through the main-built snapshot
#include <map>
#include <tuple>
#include <unordered_set>
#include "Actuation.h"
#include "Vocabulary.h"
#include "Config.h"
#include "Loadout.h"
#include "Papyrus.h"
#include "CasterConsent.h"
#include "Targeting.h"
#include "logistics/Logistics.h"
#include "Followers.h"   // #68: g_active -- NearestAlly walks the maintained teammate list
#include "Serialization.h" // T#76: FWPN record ids for the force-hold co-save
#include "MainThread.h"   // T#76: defer the load-time force-lock release to the main thread
#include <limits>        // #68: std::numeric_limits for NearestAlly's distance seed
#include "Packages.h"    // #35: act.flee reuses the retreat package; hybrid forced cast
#include "Sightline.h"   // LoS gate on the forced cast -- no firebolts into walls
#include "Temperament.h" // flair #1: per-follower timing seed (grace offset)
#include "Confidence.h"  // AUTO cast: ChaseRadius bounds the "nearby enemies" fan-out

#include <optional>      // ForceCast's tri-state return -- not in the PCH
#include <random>        // fix #3/#6: jittered beneficial-recast window (worker-serial RNG)
#ifdef MFO_DEV_SELFTEST
#include "selftest/SelfTest.h"   // g_devHoldFull
#endif

namespace MFO::Actuation {

        // These three are the per-beat SUSTAIN WINDOW (the duration
        // SustainConcentrationEffect pins on the live AE each ~1 s beat so it never
        // lapses between beats) -- NOT the stream's time cap. The STREAM CAP is a
        // randomized per-stream band (DrawConcCap below); keep each window > the
        // ~1-1.5 s beat gap so the AE bridges beats.
        inline constexpr float kConcHealCap     = 6.0f;   // heal sustain window (per beat)
        inline constexpr float kConcUtilityHold = 4.0f;   // non-self utility/ward sustain window
        inline constexpr float kConcSelfUtilityCap = 15.0f;   // self utility/ward sustain window
        // HEAL stop-at-full: a heal stream ends the moment the recipient is at/near
        // full Health (marth: "heal always to 100%"), with the random cap as backstop.
        // Uses the SAME mark as the re-dispatch condition (Vocab::kHealFull, 99.95%)
        // so the stream stop and the heal re-dispatch agree -- a topped-off target
        // both stops re-triggering AND has its live stream cut.
        inline constexpr float kHealFullPct = Vocab::kHealFull;
        // THE ONE TEST of "this heal stream has nobody left to heal", read by the two stream STARTS and the two releases so
        // they cannot differ: a stream started on a full recipient is released in the same tick, before the engine's channel
        // runs a frame, and MFO has already taken its first second. a_casterID only serves magicka.direct (dev builds).
        inline bool HealStreamDone([[maybe_unused]] RE::FormID a_casterID, RE::SpellItem* a_spell, RE::Actor* a_recipient) {
#ifdef MFO_DEV_SELFTEST
            if (a_casterID == SelfTest::g_devHoldFull.load()) return false;
#endif
            return a_spell && a_recipient && CasterConsent::ClassifySpell(a_spell) == CasterConsent::SpellKind::Heal &&
                   Vocab::HealthPct(a_recipient) >= kHealFullPct;
        }

        // THE CADENCE CONTRACT (critical -- "heals feel broken" regression).
        // A concentration spell's cost is authored PER SECOND, and the ENGINE
        // channels its magnitude continuously through the sustained real effect
        // (SustainConcentrationEffect). The ~1 s beat is the stream's
        // heartbeat: each beat DEDUCTS one second's cost (CalculateMagickaCost
        // on a concentration spell returns the per-second cost, so the 1 s
        // beat is the authored drain) and RE-ARMS the sustained effect's
        // rolling window. Pacing the beat by fCastCooldown (default 4 s) would
        // under-charge the channel 4x and let the effect lapse between re-arms
        // (the original "heals feel broken" shape). Fire-and-forget spells
        // keep the fCastCooldown beat: their magnitude is per CAST, and a 1 s
        // beat would multiply it. Sticky concentration wards beat at 1 s too,
        // but the already-active guard in Apply{Self,Target}Effect keeps a
        // still-up ward from re-stacking.
        inline constexpr float kConcApplyPeriod = 1.0f;

        // HOW LONG A MEASURED Occluded IS TRUSTED FOR A HEAL RECIPIENT (animheal phase
        // 2): the SAME 3 s as Evaluator.cpp's kHealLosTrustS (PickAlly's heal pick),
        // shared by the claim road's recipient check (CastOn), the incumbent test
        // (IncumbentTargetLost) and CastAuto's series so the picker, the lock and
        // the per-lap check agree about who is out of sight. Sized from the cadence:
        // above the per-follower service period (133 ms x party) plus the frame the
        // re-measure waits for. Keep equal to kHealLosTrustS.
        inline constexpr float kHealLosTrustSec = 3.0f;

        // HOW MANY Occluded MEASUREMENTS IN A ROW make a heal recipient "out of sight"
        // for the INCUMBENT tests (field 2026-09-30: Jesper's verdict to Herd flickered
        // OCCLUDED / VISIBLE about once a second, and every single Occluded re-picked
        // the claim to another ally, so Harbinger never had the ~1-2 s it needs to
        // build a Restore caster). Two agreeing readings, not one. The picker still
        // skips a single Occluded ally for a NEW pick; only dropping the ally the
        // claim already stands on asks for this.
        inline constexpr int kHealLosAgreeingReadings = 2;

        // HOW LONG A HELD HEAL WAITS ON AN OCCLUDED RECIPIENT WITH NO APPROACH BRINGING SIGHT BACK, counted from THIS
        // claim's lock stamp (field 11-13, Jesper: Harbinger's seat 0x06 CheckStartCast answered NO "own line of sight ...
        // OCCLUDED" every AI tick for 3.5-9 s and the claim sat until the 6.5 s never-fired bound). Sized from the real
        // cadence: Harbinger re-measures a pair at most every kLosRefreshMs = 250 ms while MFO keeps asking (NoteLosHold
        // asks every lap), so 8 readings x 250 ms = 2000 ms, past the 1-2 s a caster needs to build
        // (kHealLosAgreeingReadings' note) and well under the 6.5 s bound. Time, not Harbinger's per-pair OccludedRun,
        // because that run does not reset on a new claim. NeverFiredRelease only.
        inline constexpr long long kHealLosReleaseMs = 8 * 250;

        // THE SHARED-RADIUS REACH TEST of a STANDING heal claim's recipient (the heal-claim picker and MaintainCompanion; the buff series, Hands.cpp's IncumbentTargetLost and PickAlly still read plain fSharedRadius) (field 11-17f, Jesper: five heal claims, no fire, in 3 s on an ally at the radius
        // edge: the picker named him inside fSharedRadius and MaintainCompanion released him at the same line, one lap apart). Both read it: a NEW recipient
        // is named only inside fSharedRadius (a_standing = false); the recipient of a STANDING claim is kept out to fSharedRadius +
        // Tuning::sharedRadiusMarginUnits (`t.sharedRadiusMargin`, placeholder). Origin = the caster's position, metric = the 3-D distance, for both.
        inline bool WithinSharedRadius(const RE::Actor* a_from, const RE::Actor* a_to, bool a_standing) {
            if (!a_from || !a_to) return false;
            const float reach = Config::g_sharedRadius.load() +
                                (a_standing ? (std::max)(0.0f, Iaus::DefaultTuning().sharedRadiusMarginUnits) : 0.0f);
            return a_from->GetPosition().GetDistance(a_to->GetPosition()) <= reach;
        }

        // ONE source of truth for the concentration STREAM TIME-CAP (marth: loose,
        // human timing -- each stream lasts a slightly different, RANDOMIZED duration
        // so channels never feel like a fixed constant). Drawn ONCE when a stream
        // starts (stored in the stream state, never serialized -> no save/determinism
        // concern), from a uniform band by nature:
        //   healing / utility / buff -> [8, 15] s
        //   offense / hostile        -> [2, 6] s
        // The cap GUARANTEES every concentration stream ENDS even if the exact gambit
        // condition check is unreliable ("won't stop when the condition is met"); the
        // gambit re-evaluates between bursts, so a full/satisfied target is not
        // re-served. Healing ALSO ends early at ~full recipient HP (kHealFullPct, in
        // the reconciles), with this cap as the backstop. Consumed by BOTH
        // TargetCastReconcile (non-self streams) and SelfCastReconcile (self streams),
        // so the two paths can never drift on the numbers.
        inline float DrawConcCap(CasterConsent::SpellKind a_kind) {
            static std::mt19937 rng{ std::random_device{}() };   // worker-serial, no lock (#4)
            const float lo = (a_kind == CasterConsent::SpellKind::Offense) ? 2.0f : 8.0f;
            const float hi = (a_kind == CasterConsent::SpellKind::Offense) ? 6.0f : 15.0f;
            return std::uniform_real_distribution<float>(lo, hi)(rng);
        }

        // ══ THE PER-HAND CAST LOCK: SHARED SUBSTRATE ════════════════════════════
        // Moved here VERBATIM from Actuation.cpp by the 2026-09-08 mechanical split
        // (Actuation.cpp stood at 3282 lines, over the project's 2500-line hard cap).
        // These are the entities the lock's IMPLEMENTATION (Actuation_Hands.cpp) and
        // its CALLERS (Actuation.cpp: Fire, CastOn, ConcentrationCast, ClearCastLock /
        // ClearCastLocks) both need, so they can no longer be file-local. `inline` ==
        // ONE instance across the three Actuation TUs, never a per-TU copy. Everything
        // used on only ONE side of the cut stayed file-local in its own module, in its
        // original position. No logic changed and nothing was reordered.

        // ── TASK 2 (feat/cast-gambit-concentration) / PER-HAND (feat/per-hand-
        // cast-slots, 2026-09-06): THE FIRING-SPELL GAMBIT LOCK ────────────────
        // marth: "while a spell gambit is actively firing, another spell gambit
        // must not preempt or re-point it, even if it would otherwise win the
        // rule evaluation" -- UNLESS the two spells would use DIFFERENT hands,
        // in which case both fire concurrently. Field-proven 2026-09-06: a
        // per-FOLLOWER lock (Task 2's original shape) serialised a heal and an
        // offense spell onto ONE hand while the follower's OTHER hand sat idle
        // -- deck log alternated HELD OFF between the two spells tick to tick
        // (whichever grabbed the lock first that tick kept it; the other lost
        // its own scan-fallthrough attempt) and suppressed ~14 of 36 wanted
        // casts in one capture. The parallel APMF change makes kIntent_Cast
        // arbitrate PER (actor, hand), so two concurrent claims -- LEFT and
        // RIGHT -- can now genuinely coexist on one follower; this lock is
        // rekeyed to match, one slot PER HAND, so a spell firing in one hand
        // never holds off a different spell that would use the other.
        //
        // Both the OWNED-CAST claim (APMF's engine seats mid-charge/mid-
        // decision on the offense or heal facet) and a CONCENTRATION stream
        // (claimed via Task 1, or the plain direct-force fallback) are
        // genuinely multi-tick: the round-robin combat scan can swing to a
        // DIFFERENT winning cast rule between services before either finishes,
        // and every one of those paths re-Claims/re-registers on ITS OWN
        // (spell,target) the instant it is asked to -- so a flip mid-cast on
        // the SAME hand silently tears down the in-flight charge/channel and
        // starts a new one, wasting it (the bug this closes).
        //
        // WHICH HAND does a given (spell,target) request occupy? Mirrors each
        // branch's own hand policy below exactly, so the lock's key always
        // matches what actually gets claimed/executed (see ResolveCastHand):
        //   * self-target, or ANY concentration spell (self or on-target --
        //     ConcentrationCast/CastSelfDirect/CastTargetDirect all claim LEFT
        //     unconditionally, heal or offense) -- forced LEFT.
        //   * a Heal/Buff spell reaching the composed-cast branch (or falling
        //     through to the legacy hybrid) -- forced LEFT, the heal-claim
        //     hard rule (APMFBridge::ClaimHealCast's own doc).
        //   * an Offense spell at a real (non-self) target -- the ONLY case
        //     with a real hand DECISION: Loadout::PlanCastHand's Left /
        //     DualCast / EitherFree, resolved against the CURRENT per-hand
        //     lock state -- "the juggle": EitherFree tries LEFT then RIGHT;
        //     DualCast needs BOTH hands free-or-refreshing at once, never a
        //     partial claim (a dual-cast that only half-lands is not a
        //     dual-cast, it is a corrupted single one -- CLAUDE.md principle 7,
        //     no fallback that makes a degrade look like the real thing). The
        //     hard, non-negotiable weapon-hand-exclusion rule is enforced
        //     UPSTREAM, inside PlanCastHand itself (a_weaponHandActive -> Left,
        //     unconditional, checked before Dual/EitherFree are even
        //     considered) -- this resolver only ever sees Right/Dual as
        //     candidates once PlanCastHand has ALREADY established the
        //     follower's right hand is genuinely free, so it cannot open a
        //     path to claiming a weapon hand.
        //
        // SCOPE (deliberate, not an oversight, unchanged from Task 2): CastAuto
        // is out of scope -- its own sequential-most-hurt hysteresis is a
        // DELIBERATE target-cycling design ([[cast-fanning-known-good-
        // behavior]]), not the re-pointing bug this lock exists for. The
        // out-of-combat Logistics dispatch never calls CastOn/ConcentrationCast
        // at all (it calls CastSelfDirect/CastTargetDirect/CastAuto directly,
        // single-pass, no suppression-window rule scan to re-point FROM), so it
        // needs no gate. The legacy AI-first-grace + force-on-miss hybrid does
        // not ITSELF hold this lock (it already self-protects via its own grace
        // window + the aiCastOther miss detector) but IS still gated by it, on
        // the same resolved hand as every other branch -- a live claim on one
        // hand still holds a legacy attempt at a DIFFERENT spell off that SAME
        // hand, while the other hand stays free.
        //
        // STATE: TWO slots per follower now (index 0 = left, 1 = right),
        // worker-serial (#4 discipline, same as g_forcedWeapon above) -- the
        // (spell,target) currently occupying EACH hand, and the last tick it
        // was reaffirmed. target == 0 means self.
        // kHandLeft / kHandRight / kHandCount MOVED to Actuation.h (2026-09-09),
        // value and name unchanged -- ComposedCast.cpp has to name a hand now and
        // may not include this internal header. Still in scope here: this file
        // includes Actuation.h.

        // ── RANK: THE RULE INDEX, CARRIED, NEVER INFERRED ───────────────────────
        // `kNoRule` sorts BELOW every real rule (lower index == higher priority),
        // so an unknown asker can never outrank an incumbent and an unowned hand is
        // never protected by rank alone.
        inline constexpr int kNoRule = std::numeric_limits<int>::max();

        // The rule index Fire() is currently acting for -- set at the top of Fire()
        // (Actuation.cpp, the ONE entry point into every actuation in this family)
        // and read by HoldCastLock and the preempt test, over in
        // Actuation_Hands.cpp. Worker-serial, no lock: the same #4 discipline as
        // g_castLock and the cast lock's other maps beside it in this header, and
        // for the same reason -- the per-follower Scheduler service is serialized
        // on the AddTask job worker, so there is never a second Fire() in flight.
        // NOT an anon-namespace variable any more (it was one until the 2026-09-08
        // split): it is `inline` at MFO::Actuation scope, so there is exactly ONE
        // instance shared by all three Actuation TUs, never a per-TU copy. Read
        // "no lock" as "one writer thread", never as "not shared".
        // Deliberately NOT threaded through six signatures: every reader is reached
        // only from Fire(), so a parameter would be the same value re-typed at each
        // hop with more places to get it wrong. ONE deliberate exception, the
        // table test: CastAuto's claim branch (MFO-B175) and the direct entries'
        // heal gate (CastSelfDirect / CastTargetDirect / OocHealWaitsForClaim,
        // MFO-B173) are also reached from the out-of-combat Logistics caller and
        // read it ONLY as "kNoRule = not the combat table", never as a rank.
        inline int g_firingRule = kNoRule;

        // THE FIRING RULE'S ALLY-HP THRESHOLD, or < 0 when its condition is not an
        // ally selector. Carried the same way and for the same reason as
        // g_firingRule: the incumbent-target validity test below has to ask the
        // question the EVALUATOR asked -- "is this ally still under the threshold
        // that made it a target?" -- and `Eval::Choice::conditionParam` is the only
        // place that number exists. Stored as a float rather than the opcode string
        // so Fire() copies no string per dispatch; the opcode is resolved to
        // "ally selector or not" once, at the single write site.
        inline float g_firingAllyThreshold = -1.0f;

        // THE FIRING CHOICE IS AN IAUS PICK (placed-spells M4). Carried the way g_firingRule is, for the same reason (every reader is reached only from Fire()): only an IAUS
        // pick of a Self, fire-and-forget OFFENSE spell (a self blast: Frost Nova, Fire Storm, Harmony) takes the animated claim road of cast/BuffRoad.cpp, and an IAUS pick
        // that has no claim road this lap is held, never cast unanimated. A GAMBIT rule casting the same spell keeps its roads (CastSelfDirect's stream). Reset by Fire()'s scope.
        inline bool g_firingIaus = false;

        // THE FIRING ROW'S SUMMON COUNT (86e3e89w7 S1, plan 3.3): how many creatures of its summon spell the firing gambit row
        // wants up at once (1..7, or SummonRule::kSummonCountMax). Carried the way g_firingRule is, for the same reason (every
        // reader is reached only from Fire()), WORKER-SERIAL, no lock (#4), reset to 1 by Fire()'s FiringScope. Callers OUTSIDE
        // Fire() pass the count as a parameter instead (CastSummonOnce's a_want from the logistics service). 1 = one per spell,
        // today's behaviour; an IAUS choice is always 1 (marth 2026-12-08, Q4). Reader today: CastAuto's summon hand-off.
        inline std::uint8_t g_firingSummonWant = 1;

        struct CastLock {
            RE::FormID spell  = 0;
            RE::FormID target = 0;
            std::chrono::steady_clock::time_point lastSeen{};
            // WHEN THE CLAIM BEHIND THIS HOLD WAS FIRST SEEN ABSENT (F8 review
            // fix, 2026-09-08). The in-flight protection's cap CANNOT be measured
            // from `lastSeen`: F9's in-flight path deliberately does NOT re-stamp
            // the lock (the live claim is its own proof of liveness), so
            // `lastSeen` freezes at the lap the rule FIRST claimed. Anchoring the
            // cap there made the protection DEAD for any claim older than the cap
            // -- a claim refreshed in flight for 20 s that then lapsed would fail
            // both the staleness test and the cap on the very next lap and hand
            // the charging spell straight to another rule, which is the exact
            // failure F8 exists to remove. Stamped instead at the moment the third
            // answer below is first reached, cleared whenever the claim is seen
            // live again, and cleared by HoldCastLock (a fresh hold is a fresh
            // cast, and its charge deserves a fresh window). Epoch == "not set".
            std::chrono::steady_clock::time_point claimGoneAt{};
            // WHICH GAMBIT OWNS THIS HAND -- the rule's INDEX in the follower's
            // combat table, stamped by HoldCastLock from g_firingRule (rank
            // preemption, marth 2026-09-08; corrected from a lap-arrival
            // INFERENCE after the Fable review of ed9cbbc).
            //
            // THE GAMBIT LIST ORDER IS THE PRIORITY ORDER (marth: "Thats
            // intentional ... gambits are already configured correctly with heals
            // near the top that should overwrite the offense claim"), so rank is a
            // number the evaluator already knows and this simply CARRIES it. The
            // first version tried to READ rank off the scan instead -- "did this
            // hand's incumbent assert itself earlier in this same lap?" -- and that
            // was wrong in two ways the review found. (a) An incumbent whose rule
            // exits transparently BEFORE the hand gate never asserts at all: the
            // #68 out-of-range exit, the magicka cost / reserve exits and the
            // HasSpell gate all sit above it, so two rules whose conditions are
            // both true could take the hand from each other on alternate laps and
            // neither would ever reach a charge. (b) A rule RETARGETING its own
            // cast fails the incumbent match on `target` while its own stamp is
            // last lap's, so it read as outranking ITSELF. A real index comparison
            // cannot be fooled by either, and it needs no tenure window -- which
            // matters, because a tenure window would put a delay back in front of
            // exactly the heal marth's ruling says must take the hand at once.
            //
            // LOWER INDEX == HIGHER PRIORITY. kNoRule when nothing owns the hand.
            //
            // BOARD EDITS: an index is positional, so reordering the gambit list
            // mid-combat can leave this naming a different rule until the claim
            // ends (the suppression window has the same exposure and re-resolves a
            // uid for it). Bounded by the claim's own TTL and one hand, and
            // self-correcting on the next claim; not worth a second identity here.
            int owningRule = kNoRule;
            // A STRICTLY HIGHER-RANKED RULE WAITING FOR THIS HAND (field 2026-09-29).
            // Stamped by CanPreemptHand when it refuses a higher-ranked asker only
            // because the incumbent is mid-charge. The mid-charge protection covers
            // the charge that was ALREADY RUNNING when the wait began, nothing after
            // it: once the incumbent has fired since `waitSince` (ComposedCast::
            // ObservedFiring), whatever it is charging now started while this rule
            // was waiting, and the hand goes to the waiter. Without this a lower
            // offense that re-charges back to back never shows the caster idle and
            // starves a heal above it (Jesper, 14:30:00-14:30:09.9: rule 1 Fast
            // Healing held off by rule 7 Incinerate for ~10 s). `waitLast` ends a
            // wait the asker stopped renewing (FacetExpiry, the same staleness
            // window the lock itself uses), so a stale stamp never licenses a
            // preemption. Reset with the lock (PreemptHand / ClearCastLockHand) and
            // whenever a DIFFERENT rule takes the hand (HoldCastLock). Worker-serial
            // like every other field here (#4).
            int waiterRule = kNoRule;
            std::chrono::steady_clock::time_point waitSince{};
            std::chrono::steady_clock::time_point waitLast{};
            // THE CLAIMED CONCENTRATION HEAL'S STREAM CAP (animheal phase 2). A heal
            // on the claim road is channelled by the follower's own AI and stopped at
            // full by Harbinger's seat 0x07; this is the bound behind it (exact
            // bounding covers every spell class). Stamped by HealChannelCapped the
            // first lap the engine is seen CHANNELLING this lock's spell, with a cap
            // drawn once from the SAME DrawConcCap band the direct stream uses
            // (8-15 s for a heal); zeroed when the channel is not running, so the cap
            // is per continuous channel. A fresh lock (a new spell or recipient, or
            // CastLock{}) starts it over. Worker-serial (#4).
            std::chrono::steady_clock::time_point channelSince{};
            float channelCap = 0.0f;
            // THE STREAM CAP'S RE-STREAM GAP (MFO-B177; marth 2026-09-30 "Gambit order
            // wins", and rank is carried, never inferred). The cap releases the heal
            // claim and the owning rule re-claims on its NEXT lap. This lock is KEPT
            // through that gap (ReleaseOwnHealClaim with a_keepSpell) and stamped
            // here, so the heal's rank still holds the LEFT hand: CastLockLive answers
            // live for FacetExpiry() from this stamp (the same round-robin-aware
            // window that keeps any lock live between its own rule's laps), so a
            // lower-ranked rule is held off and a higher-ranked one preempts it as
            // usual. `lastSeen` is NOT touched (IncumbentHealCastDone's and the
            // repair's "fired since this claim" window stays the claim's own).
            // Cleared by HoldCastLock (the re-claim) and by any CastLock{} reset;
            // past the window it no longer counts and the lock ages out as before.
            // In memory only, worker-serial (#4).
            std::chrono::steady_clock::time_point restreamAt{};
        };
        struct FollowerCastLocks { CastLock hand[kHandCount]; };
        inline std::unordered_map<RE::FormID, FollowerCastLocks> g_castLock;
        // 11-17b (field Jesper, died holding a concentration heal): a foe is hurting the HEALER now (iaus/Candidates.cpp writes it every lap from
        // Estimate::IncomingOn; Actuation::NoteHealerThreat). CanPreemptHand reads it so a heal's hand lock gives way to a higher-ranked non-heal. Worker-serial
        // like g_castLock: both ends run on the scan's worker; ClearCastLocks empties it on a revert / load.
        inline std::unordered_map<RE::FormID, bool> g_healerThreat;

        // Rate-limited [eval] log -- one line per (follower, hand, spell) per
        // ~2s window, the SAME dedup shape as CasterConsent.cpp's
        // g_lastDenied/g_lastConcDeny, so a rule held off every tick it keeps
        // losing does not spam the log at scan rate. Per-hand now too, so a
        // busy left hand and a busy right hand each get their own dedup entry.
        struct FollowerLockLog {
            std::pair<RE::FormID, std::chrono::steady_clock::time_point> hand[kHandCount];
        };
        inline std::unordered_map<RE::FormID, FollowerLockLog> g_lastLockLog;

        // ── THE IN-FLIGHT REFRESH LINE (F9, 2026-09-08) ─────────────────────────
        // Principle 5: a mechanism that silently changes which rules get a lap
        // must be visible, or the next field log is read against the old model.
        // ONE line the first time a rule goes satisfied-in-flight, then at most
        // one per 2 s for as long as it stays there -- the SAME per-(follower,
        // hand, spell) dedup shape and window as LogCastLockHold above, and its
        // OWN map, so an in-flight refresh and a hold-off on the same hand cannot
        // silence each other. Rate matters here: without a window this fires on
        // every round-robin lap of a multi-second cast (~7.5 Hz solo).
        inline std::unordered_map<RE::FormID, FollowerLockLog> g_lastInFlightLog;

        // Rate-limited [eval] line -- same per-(follower, hand, spell) 2 s dedup as
        // LogCastLockHold, own map so a preemption and a hold-off on the same hand
        // cannot silence each other. Preemption is the event that explains why a
        // cast stopped, so it must be legible in the log it appears in.
        inline std::unordered_map<RE::FormID, FollowerLockLog> g_lastPreemptLog;

        // The animated-heal road's log dedup maps (MFO-B188, MFO-B180's class). They
        // were function-local statics, so a revert could not clear them and a stale
        // stamp suppressed a line for up to 5 s after a load. Namespace-scope here so
        // ClearCastLocks (the revert call) drops them with the rest. Worker-serial
        // (#4), like every log map above. g_heldOffLog: EquipWeapon's HELD OFF line.
        // g_healOutrankLog: CastOn's heal-road "NOT claimed" line. g_releaseHealLog:
        // ReleaseOwnHealClaim's line. g_healRepairLog: LogHealRepair's per-shape slots.
        struct HealRepairLogSlots { std::chrono::steady_clock::time_point at[4]{}; };
        inline std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_heldOffLog;
        inline std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_healOutrankLog;
        inline std::unordered_map<RE::FormID, std::pair<RE::FormID, std::chrono::steady_clock::time_point>> g_releaseHealLog;
        inline std::unordered_map<RE::FormID, HealRepairLogSlots> g_healRepairLog;
        // g_healHoldLog: HealPendingHoldsOffense's `[heal-hold]` line, once per claim (keyed by
        // the claim's lock stamp, so a re-claim logs again). Revert-cleared by ClearCastLocks.
        inline std::unordered_map<std::uint64_t, std::pair<RE::FormID, std::chrono::steady_clock::time_point>> g_healHoldLog;   // key (fid << 1) | heal hand
        // g_freshKeptLog: CanPreemptHand's `[eval] rule N kept the hand: incumbent rule M is fresh` line, once per
        // (follower, asker rule, incumbent rule), re-armed by a new incumbent claim stamp. Worker-serial;
        // cleared by ClearCastLocks.
        inline std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> g_freshKeptLog;

        // An offense charge that sat fully charged on an unsighted foe past the never-
        // observed bound was RELEASED (CastOn, in-flight refresh). Its (spell, target)
        // is refused a re-claim for as long as the target's measured verdict stays
        // Occluded, so the release does not become a four second churn. Worker-serial
        // (#4); cleared with the locks (ClearCastLocks).
        struct UnsightedChargeBlock { RE::FormID spell = 0; RE::FormID target = 0; };
        inline std::unordered_map<RE::FormID, UnsightedChargeBlock> g_unsightedCharge;

        // An OFFENSE claim (Arcane Pull, Turn Lesser Undead ...; any row since 2026-11-19) that never fired was released by CastOn's never-fired bound and the
        // (follower, spell, target) is held off for the rest of the fight: follower -> (spell << 32 | target). The same per-fight latch as
        // BuffRoad's g_neverFired (cast/BuffRoad.cpp), and it ends the same way: ClearCastLock(follower) at combat end,
        // ClearCastLocks on a revert. Worker-serial (#4).
        inline std::unordered_map<RE::FormID, std::unordered_set<std::uint64_t>> g_scriptOffenseNeverFired;   // (spell << 32 | target)
        // Consecutive never-started failures per (follower, spell << 32 | target) on a SEATED row (0 / absent = none): the second one
        // makes g_scriptOffenseNeverFired fight-long; a fire observed on the pair erases it. Same lifetime as the hold-off.
        inline std::unordered_map<RE::FormID, std::unordered_map<std::uint64_t, std::uint8_t>> g_offenseNeverStartedCount;

        // Which hand(s) a (spell,target) request would occupy if it proceeds.
        // Both false never happens on a non-held return (ResolveCastHand always
        // sets at least one before returning std::nullopt).
        // `inFlight` (F9, 2026-09-08): EVERY hand this plan occupies is already
        // locked to this exact (spell,target) AND MFO holds a live cast claim
        // there -- i.e. the rule asking is the incumbent and its cast is already
        // running. The caller must then REFRESH that claim and fall through to
        // the rules below instead of re-claiming and re-firing; see CastOn's
        // in-flight gate for why that is the whole of RC2.
        // `preemptLeft`/`preemptRight` (review finding, 2026-09-08): this plan is
        // only possible if the named hand's incumbent claim is DISPLACED first --
        // recorded here rather than done on the spot, because ResolveCastHand runs
        // well before the asker's own claim call and the asker can still fail
        // transparently in between (an unaffordable self-cast, an APMF refusal, a
        // heal held off by ComposedCast, a Prepare that fails). Committing at
        // resolve time turned every such failure into a hand nobody holds, at lap
        // rate: the incumbent was already released and its lock zeroed, so a rule
        // that deterministically fails killed a working one below it. CastOn
        // commits this immediately before the claim it is for, and not one line
        // earlier -- see CommitPreempt at the call site.
        struct HandPlan {
            bool left = false; bool right = false; bool inFlight = false;
            bool preemptLeft = false; bool preemptRight = false;
        };

        // ── T#76 FORCE-HOLD STATE: DECLARED here, DEFINED in Actuation.cpp ───────
        // g_forcedWeapon / g_forcedMx ALREADY had external linkage (namespace scope,
        // never the anon namespace) and their definitions stay exactly where they were,
        // with their full comment; only these two declarations are new, so
        // Actuation_Hands.cpp's WeaponHandExposure can still read the map across the
        // cut. *** EVERY ACCESS TAKES g_forcedMx *** -- the map has an OFF-THREAD
        // reader (the SKSE save callback, CoSaveForcedWeapons). See the definition.
        //
        // VALUE SHAPE (2026-09-13, dual wield): ONE entry per follower holding up to
        // TWO force-held weapons -- `right` is the T#76 hold exactly as before (the
        // map's whole value until this change), `left` the dual-wield off-hand hold
        // (see EquipWeapon). Either may stand alone: an AI-equipped right hand with
        // an MFO-held left is a real state. An entry EXISTS iff at least one is
        // non-null -- WeaponHandExposure's `contains` keeps its meaning ("MFO force-
        // holds a weapon on this follower"). FWPN co-save layout is UNCHANGED (v1):
        // each non-null hand is written as its own (follower, weapon) pair, and the
        // loader has always released pairs by object, never by slot.
        // `rule` (review round 2, marth's ruling 2026-09-30): the RANK of the equip
        // gambit that holds it, stamped from g_firingRule by EquipWeapon on every lap
        // the rule fires or is satisfied -- the same carried rule index the cast-hand
        // lock keeps (CastLock::owningRule), compared the same way (lower index
        // outranks). IN MEMORY ONLY: the FWPN co-save writes the weapon pairs alone
        // and a session starts hold-free, so nothing about the save changes.
        struct ForcedHold {
            RE::TESBoundObject* right = nullptr;
            RE::TESBoundObject* left  = nullptr;
            int rule = kNoRule;
            // RUNTIME ONLY, NEVER SERIALIZED (FWPN writes only the {follower, weapon} pairs; layout
            // untouched): this hand's weapon was FORCE-equipped by MFO (the legacy T#76 prevent-removal
            // lock: APMF absent / authority off when it was placed). ReleaseForcedWeapon's weighting road
            // keeps the force-UNEQUIP for such a hand, so a hold placed before bApmfEquipAuthority was
            // toggled back on cannot leak its lock (review of e06a54f, SEV-3).
            bool forcedRight = false;
            bool forcedLeft  = false;
            // RUNTIME ONLY (caster posture, marth 2026-11-13): what was in his hands when this hold was first
            // created (a weapon / shield FormID, 0 = a spell, empty or unknown), read by StandDownCasterHands.
            RE::FormID prevRight = 0;
            RE::FormID prevLeft  = 0;
            bool casterStandDown = false;   // StandDownCasterHands marked this hold's release: ReleaseForcedWeapon's non-weighing re-arm puts back prevRight / prevLeft, never the hold's weapon
            bool Empty() const { return !right && !left; }
        };
        extern std::unordered_map<RE::FormID, ForcedHold> g_forcedWeapon;
        extern std::mutex g_forcedMx;

        // IS A CAST HOLDING THIS HAND RIGHT NOW? Defined in Actuation_Hands.cpp
        // (2026-09-13): true when a live APMF cast/heal claim stands on `a_hand`
        // (ClaimLiveOnHand) OR the per-hand cast lock on it is live (CastLockLive:
        // claim, staleness window, or the engine caster mid-cast of the locked
        // spell). THE gate the dual-wield left-hand equip yields to -- read it
        // through this one question so the equip side and the cast side never
        // disagree about who owns the hand. Worker-serial (reads g_castLock).
        bool CastHandHeld(RE::Actor* a_follower, std::size_t a_hand);

        // Is the heal recipient `a_victim` out of `a_follower`'s reach for the INCUMBENT
        // tests (IncumbentTargetLost, CastOn's per-lap recipient check)? REACH ONLY: true
        // when the distance exceeds the spell's HealReach. Line of sight never drops a
        // standing claim's recipient (marth 2026-09-30b: charge, hold, fire when sight
        // clears), so no Sightline read and no build window here. Defined in cast/Hands.cpp.
        bool HealRecipientUnreachable(RE::Actor* a_follower, RE::Actor* a_victim, RE::SpellItem* a_spell);

        // Drop ONLY the dual-wield left-hand hold (force-unequip into the LEFT
        // slot + ledger .left = null; the right hold stays). Defined in
        // Actuation.cpp beside ReleaseForcedWeapon, declared here because CastOn
        // (in the anon namespace above it) hands it to Loadout::Prepare as the
        // LeftHandYield callback -- the left hand's point of no return (Fable F1
        // on f771399) -- and ReconcileForcedWeapon calls it when a cast claim is
        // live on the left. Returns true when a hold was actually released
        // (Prepare books no gear debt for it then, F2). Idempotent: no left hold
        // -> false, nothing touched. Re-stamps the off-hand top-up FLOOR
        // (kOffHandRetry) rather than erasing it, so a refused cast can cost at
        // most one weapon<->spell flicker per 5 s, never one per lap.
        // a_twoHandToo (review round 2, marth's ruling): ALSO yield a two-hander /
        // bow / crossbow RIGHT hold (it occupies the left hand as well). Passed only
        // by the heal claim road, after CastOn has checked that the heal rule
        // OUTRANKS the hold (LeftHoldRule); the equip gambit takes it back after the
        // heal fires (EquipWeapon's HealClaimTakesLeftFrom gate). A true return then
        // also covers that right hold (Prepare books no stow debt for it).
        // a_outLeft / a_outRight (MFO-B187), when non-null, receive the hold objects
        // actually released (LeftHandYield's contract).
        bool YieldForcedLeftHand(RE::Actor* a_follower, const char* a_why, bool a_twoHandToo = false,
                                 RE::TESBoundObject** a_outLeft = nullptr,
                                 RE::TESBoundObject** a_outRight = nullptr);

        // ── GAMBIT ORDER ON THE LEFT HAND: equip hold vs heal claim (review round
        // 2, marth 2026-09-30: "Gambit order wins, so in most cases it's heal. But a
        // poorly ordered gambit board shouldn't be rescued programmatically.") ─────
        // LeftHoldRule: the rank (ForcedHold::rule) of an equip-gambit hold that
        // occupies the LEFT hand -- a dual-wield left hold, or a two-hander / bow /
        // crossbow right hold -- or kNoRule when none does. CastOn's heal road
        // compares it with g_firingRule: a hold that outranks the heal rule keeps
        // the hand and the heal does not claim.
        // HealClaimTakesLeftFrom: does a live heal claim take the left hand from an
        // equip hold of rank a_holdRule right now? True only when the heal's LEFT
        // lock rule does not rank below the hold (the gambit order) AND the heal's
        // cast is pending (ComposedCast::HealTakesLeft: until it fires, from the
        // cooldown's end again, false once the claim ends). The equip side's "is the
        // left hand reserved for a cast" reads (LeftReservedForCast) consult it for
        // a heal claim; an offense claim keeps the old CastHandHeld answer. In the
        // stream cap's one-lap re-stream gap (no claim, the LEFT lock kept with its
        // rank, HealRestreamRule, MFO-B177) both answer by that kept rank, pending.
        // All worker-serial (#4; the ledger under g_forcedMx).
        int  LeftHoldRule(RE::FormID a_follower);
        bool HealClaimTakesLeftFrom(RE::Actor* a_follower, int a_holdRule);
        bool LeftReservedForCast(RE::Actor* a_follower, int a_holdRule);

        // ── THE LOCK'S CROSS-TU ENTRY POINTS ────────────────────────────────────
        // Defined in Actuation_Hands.cpp, each still carrying the doc comment it has
        // always had -- read it THERE, it was not copied here. These six were
        // file-local while one TU held everything; the split gives them external
        // linkage (unchanged bodies, unchanged callers, unchanged order) because
        // CastOn / ConcentrationCast in Actuation.cpp call them across the cut. NOT a
        // public API -- Actuation.h is that; nothing outside the Actuation TUs may
        // call these.
        void LogCastInFlight(RE::FormID a_follower, std::size_t a_hand, RE::FormID a_spell,
                             bool a_dual);
        void HoldCastLock(RE::FormID a_follower, std::size_t a_hand,
                          RE::FormID a_spell, RE::FormID a_target);
        void ClearCastLockHand(RE::FormID a_follower, std::size_t a_hand);
        // ANIMATED BUFF CLAIM ROAD (feat/mfo-remaining-cast-kinds; widened by feat/mfo-claim-road-summon-ally-rowless),
        // defined in cast/BuffRoad.cpp (its file banner carries the rows, the reasons and the gate). Worker-serial (#4).
        // ChooseBuffRoad: NotBuff (not a Buff-kind spell) / Claim (a ch.8b claim, cast by the follower's
        // own AI) / DirectDegrade (Harbinger absent, claims or bEquipToCast off: silent) / DirectNoSeat,
        // DirectNoRow (a kind Harbinger cannot serve: one [buff] line naming why) / DirectNoCap (the kind needs
        // Harbinger's buff / summon / rowless seats, APMFBridge::CastSeatsSupported(), and the resolved Harbinger
        // is older) / DirectNoCombat (no CombatController). a_log false is the quiet predicate. a_recipient: null
        // or the follower = a SELF buff (target 0); another actor = a buff AT that ally / the player (claim
        // target = it). COMBAT TABLE ONLY: asked by CastSelfDirect and CastOn's ally fork under g_firingRule !=
        // kNoRule, and by CastOn's in-flight refresh.
        // BuffClaim / BuffSelfClaim: the claim lap (already-up guard, Loadout::Prepare, consent, ClaimOffenseCast
        // LEFT, [cfc] watch); Applied = claimed. BuffRefreshGate: on a refresh lap, ends the claim when a
        // fire-and-forget buff is up (or an instant spell fired, or a summon hit the limit), or a concentration
        // ward passes its drawn cap; a claim that never fires is released once and held off per fight.
        // BuffPlacementSpell: a Summon / Reanimate spell (target 0, the caster is its own recipient).
        // AUTO FAN SERIES FLAG (marth 2026-10-11, MFO-B230 R3-2: "only in fanning though"): true only while
        // CastAuto's beneficial-buff SERIES hands its pick to CastOn. BuffRefreshGate then ends a claim whose
        // buff landed (or went idle after a fire) WITHOUT taking the spell back, so the series' next recipient
        // finds it already in hand (Loadout::Prepare answers AlreadyReady: no un-equip / re-equip churn). Any
        // single-target buff rule leaves it false and releases as before. Worker-serial (#4).
        inline bool g_autoBuffSeries = false;
        enum class BuffRoad : std::uint8_t { NotBuff, Claim, DirectNoCombat, DirectNoSeat, DirectNoRow, DirectDegrade, DirectNoCap };
        // a_why (optional out): the static text of the reason the answer is not Claim (the same text the `[buff]` line
        // prints), for the UNANIMATED road log (cast/Unanimated.cpp); left untouched when the answer is Claim / NotBuff.
        BuffRoad ChooseBuffRoad(RE::Actor* a_follower, RE::SpellItem* a_spell, bool a_log = true,
                                RE::Actor* a_recipient = nullptr, const char** a_why = nullptr);
        // THE UNANIMATED ROAD LOG (substrate slice S1, cast/Unanimated.cpp; principle 7: never mask). Every
        // in-combat cast that is still delivered on a DIRECT road (CastSpellImmediate, no hand animation) calls
        // this once per cast attempt; it logs `[cast] <id>: UNANIMATED road '<road>' for '<spell>' -- <reason>`
        // at WARN (INFO with Harbinger absent: that is the documented degrade), rate-limited per (follower,
        // spell, road). A no-op off the combat table (g_firingRule == kNoRule: the out-of-combat service is the
        // substrate's slice, not this one). UnanimatedWhy names the reason a Heal / Buff / Offense spell is not
        // on a claim road right now, from the same road choosers the claim forks use (log-free).
        void NoteUnanimatedRoad(RE::Actor* a_follower, const char* a_road, RE::SpellItem* a_spell,
                                std::string_view a_reason);
        std::string UnanimatedWhy(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient);
        // The same, with the reason computed by UnanimatedWhy only once the gate (combat table + rate limit) passes:
        // the road choosers it asks must not run for an out-of-combat caller (MFO-B173).
        void NoteUnanimatedRoadWhy(RE::Actor* a_follower, const char* a_road, RE::SpellItem* a_spell,
                                   RE::Actor* a_recipient, const char* a_prefix = nullptr);
        // THE PARTY-FIGHT GAP HOLD (anim-residue plan A1, cast/PartyGap.cpp). OwnControllerOnlyGap: a NON-HEAL (Buff-kind) cast on the
        // combat table whose ONLY missing gate is his own CombatController (ChooseBuffRoad answers DirectNoCombat, its last test,
        // or a concentration cast whose claim road needs only the controller: PartyGap::OnlyGate); log-free (no log; ChooseBuffRoad
        // still erases g_neverFired on DirectNoCombat). HoldOwnControllerOnlyGap: the same, plus one rate-limited `[cast-hold]` line per (follower, spell, site);
        // true = the caller makes NO direct cast this lap and returns a transparent no-op (asked again every lap, latches nothing).
        // Heals are never held (they keep the instant road, plan decision D1). a_recipient: null / the follower = self.
        bool OwnControllerOnlyGap(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient);
        bool HoldOwnControllerOnlyGap(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient, const char* a_site);
        // ABI v47: would the buff claim of a_spell at a_other (null / the follower = self) be filed fire-once? (BuffFireOnce on the
        // archetype ChooseBuffRoad and BuffClaim classify; false for a non-Buff spell.) The substrate open and the dry run ask it too.
        bool BuffClaimFireOnce(RE::SpellItem* a_spell, bool a_other);
        // a_corpse (CARD G7): the corpse a Reanimate rule's selector chose (cond.corpse_within), else null. With
        // Harbinger ABI >= 42 (APMFBridge::CorpseTargetSupported) the claim's target is that corpse (the bridge sets
        // kCastFlag_CorpseTarget) and the never-fired / fired sets are keyed by the CORPSE, so one corpse the engine
        // refuses does not hold the spell off every other corpse. Below ABI 42, or with no corpse, nothing changes:
        // target 0, the engine picks its own corpse, the sets stay keyed by the caster.
        SelfCast BuffClaim(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient,
                           RE::Actor* a_corpse = nullptr);
        SelfCast BuffSelfClaim(RE::Actor* a_follower, RE::SpellItem* a_spell);
        std::optional<Outcome> BuffRefreshGate(RE::Actor* a_follower, RE::SpellItem* a_spell,
                                               RE::Actor* a_recipient = nullptr, RE::Actor* a_corpse = nullptr);
        bool BuffPlacementSpell(RE::SpellItem* a_spell);
        // PLACED SPELLS M4 (cast/BuffRoad.cpp). SelfBlastClaimSpell: the SHAPE of a spell an IAUS pick sends down the buff claim road although it is Offense-kind: Self delivery,
        // fire-and-forget, ClassifySpell Offense (a hostile flag, or a control archetype: Frost Nova, Fire Storm, Harmony). Record data only. ChooseBuffRoad treats it as a
        // buff only while g_firingIaus is set, so a gambit rule's road is unchanged. NoteSelfBlastDeferred: the one rate-limited line when an IAUS pick of one has no claim road this lap.
        bool SelfBlastClaimSpell(RE::SpellItem* a_spell);
        void NoteSelfBlastDeferred(RE::Actor* a_follower, RE::SpellItem* a_spell, const char* a_why);
        // CARD G7. BuffCorpseTarget: the FormID a Reanimate claim names for a_corpse: the corpse when a_spell has a
        // Reanimate effect, a_corpse is a dead actor other than the caster and Harbinger serves corpse targets
        // (ABI >= 42); else 0 (the pre-G7 target-0 claim). The ONE answer CastOn's dry run, BuffClaim and the
        // per-corpse keys share. BuffCorpseHeldOff: this follower's claim of a_spell on a_corpse never fired this
        // fight (g_neverFired); the selector (cast/Corpse.cpp) skips that corpse. Worker-serial (#4).
        RE::FormID BuffCorpseTarget(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_corpse);
        bool       BuffCorpseHeldOff(RE::FormID a_follower, RE::FormID a_corpse, RE::FormID a_spell);
        // BuffUpTransparent: true when the claim road would take this fire-and-forget buff but it is
        // already up on the recipient (a main-thread-latched read), so CastOn's self / ally fork returns
        // transparent BEFORE commitPreempt (a lower-ranked claim must not be torn down every lap, review F2).
        // ResetBuffRoad: clears the road's session state (from ClearCastLocks).
        bool BuffUpTransparent(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient = nullptr,
                               RE::Actor* a_corpse = nullptr);
        void ResetBuffRoad();
        // cast/SubstrateRoad.cpp (slice S3): its pacing / log-dedup maps, on revert / load (ClearCastLocks).
        void ResetSubstrateRoad();
        void ResetBuffFollower(RE::FormID a_follower);   // ClearCastLock(follower), per lap: g_fired / g_fireSeen only (see EndFightBuffBounds)
        // ANIMATED-HEAL CLAIM ROAD (animheal phase 2), defined in cast/Hands.cpp.
        // ReleaseOwnHealClaim: end THIS rule's heal claim on a_spell now (the claim
        // via ComposedCast::End, and the LEFT lock that names it) -- the recipient
        // left reach, reached full, or is no longer the AUTO pick. It never touches a
        // heal claim on another spell, nor one another rule owns. Logs one line
        // (a_why) per (follower, spell) per 2 s. Returns true when it released.
        // HealChannelCapped: true once the engine has channelled the LEFT lock's
        // concentration heal continuously past its drawn cap (see CastLock::
        // channelSince); a_capSec reports the cap. Both worker-serial (#4).
        // a_keepSpell: the concentration stream cap's re-stream (R2-5) -- ComposedCast::
        // End leaves the spell in the hand, AND the LEFT lock is kept with its rank for
        // the gap to the re-claim (CastLock::restreamAt, MFO-B177; its channel cap
        // starts over). With no claim standing, a call from the rule that owns such a
        // kept lock drops it (the rule decided not to re-claim) and returns false.
        // PER HAND since feat/mfo-perhand-heal: a_hand (kHandLeft / kHandRight) names the
        // heal slot and the lock; everything else is as described above.
        bool ReleaseOwnHealClaim(RE::Actor* a_follower, std::size_t a_hand, RE::FormID a_spell,
                                 const char* a_why, bool a_keepSpell = false);
        bool HealChannelCapped(RE::Actor* a_follower, std::size_t a_hand, RE::FormID a_spell,
                               float& a_capSec);
        // HealRestreamRule (MFO-B177): the owning rule of a LEFT lock in its stream-cap
        // re-stream gap (CastLock::restreamAt within FacetExpiry()), else kNoRule. The
        // equip side's rank read for the gap, when no heal claim stands to ask.
        // Worker-serial (#4).
        int HealRestreamRule(RE::FormID a_follower);
        // HealClaimNeedsRepair (review F1, the part that is needed whatever marth
        // decides): on a lap that has just REFRESHED this rule's standing heal claim
        // (CastOn's in-flight branch -- after the refresh, which is what learns the
        // delivery-flip proxy, round 2 SHADOW R2-1), is the claim's steady state
        // broken? A HealRepair whose `why` is non-null (the reason; the caller logs it
        // with Prepare's REAL verdict through LogHealRepair, once per 5 s per follower
        // per shape: DEBUG while out of hand in the post-fire cooldown, INFO out of
        // hand otherwise, WARN when in hand but unfired past the bound) when the engine is NOT
        // casting it on the LEFT hand AND either (a) neither the heal spell nor the
        // claim's delivery-flip proxy is in the left hand any more (a shield
        // restored on hit, a 2H / bow given back, an equip-gambit declaration, the
        // spell taken back after a fire), or (b) the claim has not fired within
        // APMFBridge::kHealClaimNeverObservedCapMs (4000 ms) of being claimed -- the hold path's
        // kHoldLastSeenCapMs (refreshHeldOwnClaim) is 6500 ms since 2026-10-12 (de-aliased), each named for its own intent. The caller then does not
        // refresh... (round 2) the caller Prepares the heal back into the left hand
        // right there, under the claim the refresh renewed, keeping the lock as it
        // is (no PIN-VOID, no lock re-stamp: R2-3), and returns transparent. Never a
        // direct cast.
        // Round 3 (R3-1/R3-2): `prepare` is true only when the heal is OUT of the left
        // hand -- an in-hand shape (the spell or its learned proxy held) is a
        // heartbeat + log, never a Prepare, which would equip the original over the
        // proxy. Round 4: also true for shape 2 when the held spell is FOREIGN (read as
        // in hand only on the "proxy still 0" guess, stale past the bound). Shape 3 =
        // in hand between casts of a claim that HAS fired since its lock stamp
        // (debug); shape 2 (WARN) = not observed firing since this claim was stamped.
        struct HealRepair {
            const char*  why     = nullptr;
            std::uint8_t shape   = 0;   // 0 cooldown (debug), 1 out of hand (info), 2 never fired (WARN), 3 between casts (debug)
            bool         prepare = false;
            explicit operator bool() const { return why != nullptr; }
        };
        HealRepair HealClaimNeedsRepair(RE::Actor* a_follower, RE::SpellItem* a_spell);
        // HealPendingHoldsOffense (fix/mfo-heal-starve-retreat, P1; per hand since
        // fix/mfo-heal-hold-until-fire): is a STRICTLY HIGHER-RANKED heal claim (lower rule index than
        // a_askerRule) standing on EITHER hand and not yet observed firing since its claim stamp
        // (pending OR charging; a concentration channel holds too)? Then a lower-ranked OFFENSE rule
        // must not take the OTHER hand or pin a foe (that drops Bridge.cpp's idle-hand floor, and the
        // engine interrupts the heal: field 2026-10-01 and 2026-10-06; marth: one spell at a time for
        // now). No age cap. It ends on the observed fire or the claim's release; a claim that never
        // fires is released by HealRoad.cpp's NeverFiredRelease (LoS-free kHoldLastSeenCapMs, both
        // hands), which is the starvation bound. Derived from the lock + claim + watch, no state of
        // its own and no timer. Logs `[heal-hold]` once per claim and once for the exit.
        bool HealPendingHoldsOffense(RE::Actor* a_follower, int a_askerRule, RE::FormID a_askerSpell);
        // fix/mfo-heal-hold-until-fire (cast/HealRoad.cpp): the hold's helpers. HealHoldStands: does
        // a_hand's heal claim (lock a_lk, rank above a_askerRule) still hold the OTHER hand off offense?
        // False (and ONE `[heal-hold] ... hold ENDED` line naming the exit) once the claim is gone or
        // the heal was observed firing (a concentration heal keeps it while its channel runs).
        // HealHoldLapsed: the once-per-hold exit line + g_healHoldLog erase (no-op when none is live).
        bool HealHoldStands(RE::Actor* a_follower, std::size_t a_hand, int a_askerRule, const CastLock& a_lk);
        void HealHoldLapsed(RE::FormID a_follower, std::size_t a_hand, const char* a_why);
        // The never-fired LATCH (cast/HealRoad.cpp): set when NeverFiredRelease frees a hand's claim; while
        // set for that (follower, hand, spell) HealHoldStands is false, so the heal's re-claim next lap
        // does not re-arm the hold. Cleared by an observed fire on the hand, ClearHealNeverFired (a
        // follower's combat end / dismissal, from ClearCastLock) and ResetHealRoad (revert).
        void ClearHealNeverFired(RE::FormID a_follower);

        // ── THE PER-HAND HEAL ROAD (feat/mfo-perhand-heal, cast/HealRoad.cpp) ──────────
        // marth 2026-09-30: "One per follower is fine for this, the other hand would be for
        // a second hurting follower"; "Nothing should ever be locked up, its a very fluid
        // system". ONE recipient per hand: the first takes the LEFT, a DIFFERENT second one
        // takes the RIGHT (displacing its offense by carried rank, never a weapon hand), and
        // the right returns to offense when that heal ends. Everything is re-judged every
        // lap; no cap, no tenure. ALL of it is worker-serial (#4): CastOn / CastAuto / the
        // release helpers run on the AddTask job worker, and ClearCastLocks clears the
        // per-hand records with the pump drained (ResetAllState order).
        //
        // HealRoadLap: CastOn's healClaim lap, before the hand lock. Reconciles the per-hand
        // records, maintains this rule's heal on the OTHER hand (re-judge + heartbeat or
        // release), re-judges this lap's recipient (released claim + transparent outcome when
        // lost), applies the LEFT hand's equip-gambit rank gate, and names the hand this
        // recipient is served on (a_hand). nullopt = carry on with a_hand.
        // a_dual (fix/mfo-heal-archer-dualcast): set when this lap's claim must be a DUAL-CAST heal (both hands,
        // one claim in the LEFT slot) -- a bow / crossbow user with the pool for it, or a dual claim already
        // standing for this spell. A bow user WITHOUT the pool is declined here (Outcome), never given a
        // single-hand claim (marth 2026-10-12: no melee swap).
        std::optional<Outcome> HealRoadLap(RE::Actor* a_follower, RE::SpellItem* a_spell,
                                           RE::Actor* a_target, std::size_t& a_hand, bool& a_dual);
        // HealHandClaimed: a heal claim on a_hand was just minted or refreshed (Try ->
        // Claimed) for a_recipient (0 = self). Logs the hand's assignment once per change.
        void HealHandClaimed(RE::Actor* a_follower, std::size_t a_hand, RE::FormID a_spell,
                             RE::FormID a_recipient, bool a_dual = false);
        // HealHandEnded: a_hand's heal claim ended (a_why). Logs once and drops the record;
        // a RIGHT hand "returns to offense". No-op when no record stands.
        void HealHandEnded(RE::FormID a_follower, std::size_t a_hand, const char* a_why);
        // HealHandsReconcile: drop (and log once) every per-hand record whose claim ended
        // elsewhere (expiry sweep, preempt, combat end). Cheap: one map lookup when none.
        void HealHandsReconcile(RE::FormID a_follower);
        // HealRoad.cpp: heal claims last until the recipient is FULL (ClickUp 86e3m36qr).
        // HealHeldRecipient is AUTO's fallback pick. (HealSustainLap / ReleaseUnheldCastHands /
        // HealHandsCombatEnded are public: Actuation.h.)
        void HealHeldOutOfMagicka(RE::Actor* a_follower, RE::FormID a_spell, const char* a_why);   // CastOn's magicka gates
        void HealHandPreempted(RE::FormID a_follower, std::size_t a_hand, const char* a_why);     // PreemptHand
        RE::Actor* HealHeldRecipient(RE::Actor* a_follower, RE::FormID a_spell);
        // Does a weapon own the follower's right hand (live grip, a live claim, a force-hold
        // coming back, or a Melee/Ranged class without weapon-style control)? cast/Hands.cpp.
        bool RightHandIsWeaponHand(RE::Actor* a_follower);
        void ResetHealRoad();   // ClearCastLocks
        // HealRoad.cpp: this follower is a bow / crossbow user whose heal claim displaced its launcher (the
        // per-fight g_launcherSeen set): stamp the bridge's FULL right floor (APMFBridge::NoteArcherRightFloor).
        // Called for a single-hand LEFT heal only; the dual heal needs no floor.
        void HealNoteLauncherFloor(RE::Actor* a_follower);
        // HealRoad.cpp: did the anim graph's SpellFire event for a_hand land at or after a_since and within
        // a_withinMs of now? A peek (never consumes what HandFireTake hands to NoteObservedCast). Thread-safe.
        bool HandFireSince(RE::FormID a_follower, std::size_t a_hand, std::chrono::steady_clock::time_point a_since,
                           std::uint32_t a_withinMs);
        // Review round 1 (9895a53): the RIGHT hand's in-flight refresh is bounded by the
        // never-observed window (released with a WARN when it never fired; F2), and the
        // equip side asks the rank of a live right-hand heal claim before it puts a weapon
        // in the right (kNoRule = none; F3).
        // HealRefreshGate (review round 2): on a heal claim's in-flight refresh, either hand --
        // release for a re-claim when its Harbinger proxy is no longer known to the actor
        // (R2-2), and on the RIGHT the never-observed bound (F2). nullopt = carry on.
        std::optional<Outcome> HealRefreshGate(RE::Actor* a_follower, std::size_t a_hand, RE::FormID a_spell);
        int RightHealRule(RE::FormID a_follower);
        // An asker that already HOLDS a hand with its own spell (an offense charge in progress) is
        // never held: starving its refresh would kill a running cast, which is not this fix's job.
        const char* HealRepairVerdict(Loadout::Ready a_ready);
        void LogHealRepair(RE::FormID a_follower, RE::FormID a_spell, const HealRepair& a_rep,
                           const char* a_verdict, bool a_failed, const std::string& a_prepareWhy);
        RE::FormID CastProxyOnHand(RE::FormID a_follower, std::size_t a_hand);
        void PreemptHand(RE::Actor* a_follower, std::size_t a_hand, RE::FormID a_wantedSpell);
        // a_urgentHeal (field 2026-09-29): the asker is a HEAL whose recipient is
        // down or under the rule's threshold. It may take a hand from a
        // lower-ranked OFFENSE incumbent at once, mid-charge included (marth's
        // ruling: a heal near the top must take the hand at once). CastOn decides it.
        std::optional<Outcome> ResolveCastHand(RE::Actor* a_follower, Loadout::HandPick a_pick,
                                               RE::FormID a_spell, RE::FormID a_target,
                                               HandPlan& a_out, bool a_urgentHeal = false, bool a_quiet = false);
        // a_quiet (DualCast only): a PROBE. On failure nothing is fed or logged (no refreshHeldOwnClaim, no
        // LogCastLockHold); the returned Outcome's reason names the busy hand, for the caller's own line.

        // ── WAVE-1 SPLIT (2026-09-24): FILE-LOCAL -> SHARED, BODIES UNCHANGED ──────
        // The subsystem-folder split cut Actuation.cpp and Actuation_Direct.cpp by
        // concern. Each symbol below was in an anonymous namespace and is now used
        // from a second cast/*.cpp TU, so it gained external linkage: functions are
        // declared here and defined where they were (unchanged), variables are
        // `extern` here and defined in the file that owns them, and the helpers the
        // compiler INLINED across the new cut moved here whole as `inline` (so every
        // TU still inlines them -- tools/splitcheck proves the generated code is
        // unchanged). Types the shared maps hold moved here with them.
        //
        // CastOn's roads and the equip entry point (were anon in Actuation.cpp):
        std::optional<Outcome> ForceCast(RE::Actor* a_follower, RE::SpellItem* a_spell,
                                         RE::Actor* a_target, bool a_aiCastOther);   // cast/Roads.cpp
        Outcome ConcentrationCast(RE::Actor* a_follower, RE::SpellItem* a_spell,
                                  RE::Actor* a_target);                            // cast/Roads.cpp
        Outcome RestorationCastDirect(RE::Actor* a_follower, RE::SpellItem* a_spell,
                                      RE::Actor* a_target);                        // cast/Roads.cpp
        Outcome CastOn(RE::Actor* a_follower, RE::FormID a_spellID, RE::Actor* a_target,
                       bool a_rangeGate = false);                                 // cast/CastOn.cpp
        Outcome EquipWeapon(RE::Actor* a_follower, bool a_ranged);                  // cast/Equip.cpp
        // SILVER (ClickUp 86e3p2gp9): act.equip_silver, and the hooks the force-hold ledger's
        // lifecycle calls (cast/EquipSilver.cpp).
        // cast/EquipSilver.cpp. a_displaces: Choice::displaces, the claim an act.exploit row gives up once silver has passed every gate (0 = none).
        Outcome EquipSilver(RE::Actor* a_follower, RE::FormID a_displaces = 0);
        // ReleaseForcedWeapon closes the follower's silver episode (if any) with the hold it just
        // erased; returns the MAIN weapon to re-arm when that hold's right hand was the silver
        // gambit's weapon, else 0. Also called with a null hold (no ledger entry) to close it.
        RE::FormID SilverHoldEnded(RE::FormID a_follower, const RE::TESBoundObject* a_heldRight);   // cast/EquipSilver.cpp
        void ClearSilverEpisodes();                                                  // cast/EquipSilver.cpp
        // The ch.17 equip declaration from the ledger (Equip.cpp's anon DeclareFromLedger, named
        // for cast/EquipSilver.cpp). Worker-serial.
        void DeclareLedger(RE::Actor* a_follower, const char* a_why);              // cast/Equip.cpp
        // The shield-by-perks top-up MFO stamped for a_follower (g_shieldRank, MFO-B186), 0 = none.
        // Under g_forcedMx. The ch.26 preference declares it (cast/EquipWeigh.cpp).
        RE::FormID ShieldTopUpFor(RE::FormID a_follower);                          // cast/Equip.cpp
        // WEIGHTING W1 (cast/EquipWeigh.cpp). RefreshPreference: send the ch.26 preference built
        // from the ledger now (send-on-change; empty = release). ServicePreference: the in-combat
        // reconcile lap -- re-declare a pending placement, refresh the preference, log Harbinger's
        // state, and the D4 escalation (force after ~2 s of a scored miss; Outranked = an anomaly,
        // never forced). ClearWeighing: revert. All worker-serial; no-ops unless WeighingEquips().
        void RefreshPreference(RE::Actor* a_follower, const char* a_why);
        void ServicePreference(RE::Actor* a_follower);
        void ClearWeighing();

        // The direct road's shared clock + stream state (were anon in Actuation_Direct.cpp):
        using SelfClock = std::chrono::steady_clock;
        // ── ON-TARGET DIRECT FORCE (package-lock-proof; g_selfCast generalized) ──
        // The SAME known-working force (CastSpellImmediate straight onto the actor +
        // magicka deduct) applied to a NON-self target -- player / ally / foe. It
        // touches NO package, so it beats a package-locked custom follower's §4.6
        // alias lock: Lucien (2F00591F) has a prio-80 quest owning the cast alias,
        // so the package route [pkg]-DECLINED every tick and his on-PLAYER heal never
        // landed (deck, build 5f8e873). Direct force lands it. One stream per follower
        // (single channel, like the package). Worker-serial, no lock (#4 discipline);
        // cleared with g_selfCast on revert. `kind` (cached at start) decides the
        // time cap AND when release DISPELS: a ward/buff (Buff) on any release; a
        // momentary heal/damage's SUSTAINED real effect only at end-of-stream
        // (stale/gone/switch -- it genuinely channels and must die with the
        // stream), never on a cap-only re-stream (the re-arm continues it).
        struct TargetCastState {
            RE::FormID               spell  = 0;
            RE::FormID               target = 0;
            CasterConsent::SpellKind kind   = CasterConsent::SpellKind::Buff;
            SelfClock::time_point    started{};
            SelfClock::time_point    lastFired{};
            SelfClock::time_point    lastApply{};
            float                    cap    = 0.0f;  // per-stream randomized time cap (DrawConcCap)
            // CHARGE FOR TIME (v2.0.12): same meaning as SelfCastState's trio.
            SelfClock::time_point    paidThrough{};
            float                    window = 0.0f;
            bool                     timed  = false;
        };
        extern std::unordered_map<RE::FormID, TargetCastState> g_targetCast;   // cast/Direct.cpp

        // ── THE REAL EFFECT, WITH A SYNTHESIZED DURATION (marth's ruling) ────
        // "Shouldn't you be using the ACTUAL spell effect? It seems like you
        // are trying to recreate it instead." -- correct, and it supersedes two
        // earlier attempts: the per-beat CastSpellImmediate re-cast (dc856ea:
        // HUD churn of duration-0 momentaries, no sustained shader) AND the
        // ApplyConcentrationBeat RestoreActorValue recreation (REMOVED: it only
        // covered value-modifier AVs and could never generalize -- a forced
        // waterbreathing/invisibility/ward concentration is not an AV write).
        //
        // THE PREMISE (field, b63beb9 A/B): a one-shot CastSpellImmediate of a
        // concentration spell creates its REAL ActiveEffect but with duration
        // 0 and no sustaining channel, so it dies within a frame -- a
        // per-second Restore Health accumulates ~0, the shader never sustains,
        // and re-casting per beat just stacks short-lived effects. FF spells
        // are untouched by all of this: a duration-0 FF instant applies its
        // per-CAST magnitude in full through the plain call (field-proven).
        //
        // THE FIX: attach the spell's REAL effect(s) ONCE per stream (plain
        // CastSpellImmediate -- correct effect, shader, HUD entry, resists,
        // hostility, every archetype), then SUSTAIN that single ActiveEffect
        // by pinning a real `duration` (the stream's window) and re-arming
        // `elapsedSeconds` on every beat. Given a real duration the engine
        // runs the effect NORMALLY: a per-second value-modifier accumulates
        // its authored magnitude the ordinary way (a duration'd Restore Health
        // heals magnitude-per-second, exactly like a regen potion), a duration
        // archetype (waterbreathing, invisibility, muffle) simply LASTS, a
        // ward wards. No recreation, no manual math, ALL archetypes. The
        // writes are instance-local on the live AE (the same `duration`/
        // `elapsedSeconds` fields the DoT-recast logic already reads) -- NEVER
        // a shared-form (MGEF/SpellItem) mutation.
        //
        // Returns TRUE if a live effect for this spell was found + re-armed
        // (the caller must NOT re-cast); FALSE -> the caller attaches once via
        // CastSpellImmediate and calls this again to pin it. EVIDENCE
        // COLLECTOR: the caller logs "conc effect ATTACHED" on every attach --
        // if the engine honors the pinned duration that line appears ONCE per
        // stream and the HUD shows one continuous effect; if the engine
        // expires the effect regardless (e.g. a no-duration-flagged MGEF, the
        // open premise CI cannot test), the line repeats every beat and the
        // presentation degrades to the previous per-beat re-attach -- loud in
        // the log, and the fix would be an FF-variant runtime spell, NOT a
        // return to RestoreActorValue. MAIN THREAD only (live AE list).
        inline bool SustainConcentrationEffect(RE::Actor* a_target, RE::SpellItem* a_spell,
                                        float a_window) {
            auto* mt = a_target ? a_target->AsMagicTarget() : nullptr;
            if (!mt || !a_spell) return false;
            MainThread::NoteLiveRead(__FUNCTION__);   // INVARIANTS #84: a live list, main thread only (self-checked)
            auto* list = mt->GetActiveEffectList();
            if (!list) return false;
            bool found = false;
            for (auto* ae : *list) {
                if (!ae || ae->spell != a_spell) continue;
                ae->duration       = a_window;   // real duration -> the engine channels it
                ae->elapsedSeconds = 0.0f;       // rolling re-arm, one beat at a time
                found = true;
            }
            return found;
        }

        // AUTO's pacing + beneficial-recast state (defined in cast/Auto.cpp; ClearSelfCasts
        // in cast/Direct.cpp clears them on revert):
        extern std::unordered_map<RE::FormID, SelfClock::time_point> g_autoCast;
        extern std::map<std::tuple<RE::FormID, RE::FormID, RE::FormID>, SelfClock::time_point> g_autoConcFan;   // M2
        struct BeneficialRecast {
            SelfClock::time_point lastCast{};
            float                 windowSec = 0.0f;
        };
        extern std::unordered_map<std::uint64_t, BeneficialRecast> g_beneficialRecast;

        // READ-BACK (feat/mfo-animheal-p0, 1m(a)). Is an ActiveEffect OF THIS FORM (the
        // form actually cast: the spell, or its ConcProxy) on a_target right now? The
        // same list walk SustainConcentrationEffect makes. MAIN THREAD only.
        inline bool SpellEffectPresentOn(RE::Actor* a_target, const RE::MagicItem* a_form) {
            auto* mt = a_target ? a_target->AsMagicTarget() : nullptr;
            if (!mt || !a_form) return false;
            MainThread::NoteLiveRead(__FUNCTION__);   // INVARIANTS #84: a live list, main thread only (self-checked)
            auto* list = mt->GetActiveEffectList();
            if (!list) return false;
            for (auto* ae : *list)
                if (ae && ae->spell == a_form) return true;
            return false;
        }
        // Does a_spell carry any effect with an authored duration? Only such a spell
        // leaves an ActiveEffect to read back; an instant (duration 0) fire-and-forget
        // heal applies and is gone in the same call, so its landing is not decidable on
        // the apply tick (the [heal-obs] HP read ~1 s later answers it instead).
        inline bool HasDurationEffect(const RE::SpellItem* a_spell) {
            if (!a_spell) return false;
            for (auto* eff : a_spell->effects)
                if (eff && eff->effectItem.duration > 0) return true;
            return false;
        }
        // Does a cast of a_form put its ActiveEffect on the recipient INSIDE the
        // CastSpellImmediate call, so the read-back may decide on the apply tick?
        // Only kSelf and kTargetActor (fix of the 22d735d review, SEV-2). An Aimed or
        // TargetLocation spell LAUNCHES A PROJECTILE and its effect arrives frames
        // later; kTouch is unproven either way. Those are undecidable now: they keep
        // their charge and the [heal-obs] read ~1 s later answers them.
        inline bool DeliveryAppliesInCall(const RE::MagicItem* a_form) {
            if (!a_form) return false;
            const auto d = a_form->GetDelivery();
            return d == RE::MagicSystem::Delivery::kSelf ||
                   d == RE::MagicSystem::Delivery::kTargetActor;
        }
        // Rate limit for the read-back warns (NOT LANDED / NOT ATTACHED): true when that
        // warn for (caster, spell) may print now, at most once per 5 s per line kind;
        // a_suppressed gets how many were held back since the last print. MAIN THREAD
        // (the apply lambdas); cast/HealObs.cpp, cleared with [heal-obs] on load.
        enum class ReadbackWarn : std::uint8_t { NotLanded, NotAttached };
        bool ReadbackWarnDue(RE::FormID a_caster, RE::FormID a_spell, ReadbackWarn a_kind,
                             std::uint32_t& a_suppressed);
        // What a NOT LANDED line says about the money: MFO deducts nothing, but a concentration channel the cast
        // left casting is still paid by the engine (MFO-B1192). Form data only.
        inline const char* NotLandedCharge(const RE::SpellItem* a_sp) {
            return a_sp && a_sp->GetCastingType() == RE::MagicSystem::CastingType::kConcentration
                       ? "MFO charged nothing (a live channel may still drain the engine cost)"
                       : "no magicka spent";
        }
        // The [heal-obs] follow-up sweep (cast/HealObs.cpp). WORKER, called from
        // TargetCastReconcile every pump tick.
        void HealObsSweep();

        inline std::uint64_t RecastKey(RE::FormID a_caster, RE::FormID a_spell) {
            return (static_cast<std::uint64_t>(a_caster) << 32) | a_spell;
        }

        // Does a_spell restore Health to its target? Defined in cast/Direct.cpp (it is
        // inlined into IsRestorationSpell there); cast/Auto.cpp calls it.
        bool SpellHealsHealth(RE::SpellItem* a_spell);

        // The summon verdict ledger (defined in cast/Summon.cpp; ClearSelfCasts in
        // cast/Direct.cpp clears it on revert). See the THREADING note there.
        enum class SummonVerdict : std::uint8_t { None, Cast, Live, Landing, Limit, Failed };
        struct SummonState {
            SummonVerdict      verdict = SummonVerdict::None;
            SelfClock::time_point verdictAt{};    // when the main thread decided
            SelfClock::time_point lastCast{};     // main: the last CastSpellImmediate
            SelfClock::time_point lastSkipLog{};  // main: "still alive" / "landing" throttle
            SelfClock::time_point lastLimitLog{}; // main: "limit reached" throttle
            // 86e3e89w7 S1: the FACTS behind the verdict (main-written with it, under g_summonMx), so a worker asking with a
            // different row count re-judges them (SummonRule::Judge, pure) instead of trusting a verdict made for another count.
            SummonRule::SummonFacts facts{};
            // main: facts.ownEffects when lastCast was stamped (the cast floor, SummonRule::Judge step 4).
            int ownEffectsAtCast = 0;
#ifdef MFO_DEV_SELFTEST
            std::uint32_t devCasts = 0;           // main: direct one-shot casts made (the summon.count_* self-tests)
            std::uint32_t devLimitVerdicts = 0;   // main: Limit verdicts decided
#endif
        };
        // SummonGate (cast/Summon.cpp, MAIN THREAD ONLY): the three questions a summon rule asks before
        // it casts -- Live (this spell's creature is up), Landing (still appearing), Limit (the
        // commanded-actor list is full) or Clear -- WITHOUT casting. SummonOnMain casts on Clear; the
        // animated claim road's up-read (cast/BuffRoad.cpp) treats a non-Clear verdict as "do not claim".
        // 86e3e89w7 S1: the gate is SummonFactsOf (the engine reads) + SummonRule::Judge(facts, a_want) (pure). a_want = the asking
        // row's count; 1 (the default, every caller but SummonOnMain today) is the old gate exactly. live / pending / limit /
        // noCap are now filled on every verdict (they were 0 on Live / Landing; no reader read them there).
        enum class SummonGateVerdict : std::uint8_t { Clear, Live, Landing, Limit };
        struct SummonGateInfo {
            SummonGateVerdict v = SummonGateVerdict::Clear; int live = 0, pending = 0, limit = 0; bool noCap = false;
            SummonRule::SummonFacts facts{};
        };
        // MAIN THREAD ONLY. Every engine read a summon decision needs, as plain facts (SummonRule.h). Takes g_summonMx
        // briefly (leaf, copies) for our own last cast; no engine call under it.
        SummonRule::SummonFacts SummonFactsOf(RE::Actor* a_caster, RE::SpellItem* a_spell);
        SummonGateInfo SummonGate(RE::Actor* a_caster, RE::SpellItem* a_spell, int a_want = 1);
        extern std::mutex                                     g_summonMx;
        extern std::unordered_map<std::uint64_t, SummonState> g_summon;
        extern std::unordered_map<std::uint64_t, SelfClock::time_point> g_summonPosted;

}
