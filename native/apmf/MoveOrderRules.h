#pragma once
// apmf/MoveOrderRules.h -- the PURE rules of the strict move-order sender (apmf/MoveOrder.cpp, M-1 slice S1). No engine type,
// no Harbinger call, no state: the self-test row strict.attack_predicate tables RefusesAttacks, and the sender and its clients
// read the one tuning table from here. Every Harbinger value below is a copy of APMF_API.h's, static_assert'ed in MoveOrder.cpp.
// Plan: Docs/research/2026-12/m1-move-order-adoption-plan.md section 2.1.
// TO ADD A MODE: its value here, the OrderMode value in APMFBridge.h, and its row in SpecInvalid. TO RETUNE: a kOrderTuning field.
// TO ADD A CLIENT: its OrderClient value and its kOrderClients row. TO CHANGE HOW A RUN IS CARRIED: its kRunRows row.
// tools/iaus_harness/harness.cpp MoveOrderRuleRows tables the rank rule, the restore and the run's reading.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace MFO::APMFBridge::MoveOrderRules {

    // APMF_API::MoveMode (the modes the sender sends) and APMF_API::MovePhase.
    inline constexpr std::uint32_t kModeFree = 0, kModeStand = 1, kModeGoTo = 2, kModeKite = 3;
    inline constexpr std::uint32_t kModeCount = 4;   // Free..Kite: the modes OrderMode carries
    inline constexpr std::uint32_t kPhaseTravelling = 2, kPhaseStanding = 3, kPhaseReturning = 4, kPhaseYielded = 6, kPhaseNotCarried = 7;
    inline constexpr std::uint32_t kPhaseCount = 9;  // None..Unreachable
    // APMF_API::MoveNotCarriedWhy (ABI v51). 0 = carried, or a Harbinger older than v51 (no reason known).
    inline constexpr std::uint32_t kWhyNoArea = 1, kWhyOtherArea = 2, kWhyAreaOff = 3, kWhyAreaDisabled = 4, kWhyStoodDown = 6;
    // M1: no waiting cures these two. The order CANNOT START at the first read of one (apmf/MoveOrder.cpp MoveOrderService).
    constexpr bool CannotStartWhy(std::uint32_t a_why) { return a_why == kWhyNoArea || a_why == kWhyAreaOff; }
    // ... and these keep the usual timing, with the reason named in the log. Waiting and NotAsked say nothing new.
    constexpr const char* WhyName(std::uint32_t a_why) {
        switch (a_why) {
        case kWhyNoArea:       return "he has no standard combat area of his own";
        case kWhyOtherArea:    return "another combat area is current (a package's hold position)";
        case kWhyAreaOff:      return "his standard combat area is off and could not be repaired";
        case kWhyAreaDisabled: return "the engine disabled his combat area (fleeing, or not high process)";
        case kWhyStoodDown:    return "the claim does not outrank the area's source (APMF_Sources.ini)";
        default:               return nullptr;
        }
    }
    // The reason was MISSED: the claim (ABI v51 on) ended EngineDropped before a lap read it. Harbinger ends a claim so in two cases
    // (channels/CombatApproach.cpp Poll): the order cannot start (1 s of NoArea / AreaOff its repair refused), or its stall floor: more
    // than 3 s without an update of his area, which a paused combat update does too and which says nothing about the next order. The
    // end state does not tell them apart, the claim's age does: the floor counts from the claim's first sweep at the earliest, on a
    // clock never faster than ours, so a claim that ends younger than that could not start. An older one is left unjudged (never barred).
    inline constexpr std::uint32_t kWhyMinAbi = 51;
    inline constexpr float         kStallFloorS = 2.8f;   // Harbinger's 3 s, less what filing takes before our own clock starts
    constexpr bool CannotStartMissed(bool a_engineDropped, std::uint32_t a_abi, float a_ageS) {
        return a_engineDropped && a_abi >= kWhyMinAbi && a_ageS < kStallFloorS;
    }
    // APMF_API kMoveMinArriveR / kMoveDefaultArriveR and SetMoveOrder's point bound.
    inline constexpr float kMinArriveR = 8.0f;
    inline constexpr float kDefaultArriveR = 24.0f;
    inline constexpr float kMaxCoord = 4000000.0f;

    // THE TUNING TABLE (one place). visibleWaitMs + visibleWaitLaps: a filed claim that Harbinger's ch.24 record still does not
    // name after BOTH (wall time and that many not-visible Service laps, so a pause or a menu never counts) is an ERROR and is
    // released. Harbinger finds a claim at its first sweep, about 100 ms after filing; a lap is 133 ms x party size.
    // devClaimR: the dev rows' claim R (S2 DevHold). defaultClaimR: a LABELLED PLACEHOLDER for the leashed Free of a pass tactic
    // (marth 2026-12-13 Q1: the sim derives it before any production caller uses it).
    // stuckWaitMs + stuckWaitLaps: a SetMoveOrder closure still not run after BOTH (wall time and that many Service laps while it
    // is in flight) is said ONCE as an ERROR (a lost post: MainThread not live, or the closure threw). A detector only: nothing is
    // retried or cleared (principle 7). A post runs at the player's next Update (one frame, 16-33 ms); a lap is 133 ms x party
    // size, and neither a lap nor that Update runs under a pause, so the laps keep a menu from counting.
    struct OrderTuning {
        std::uint32_t visibleWaitMs   = 1000;
        std::uint32_t visibleWaitLaps = 4;
        std::uint32_t stuckWaitMs     = 5000;
        std::uint32_t stuckWaitLaps   = 8;
        float         devClaimR       = 64.0f;
        float         defaultClaimR   = 450.0f;   // PLACEHOLDER (sim-derived later)
    };
    inline constexpr OrderTuning kOrderTuning{};

    // ── WHO SENDS (M2 = S5b; movement-plan section 8 decision 4) ─────────────────────────────────────────────────────
    enum class OrderClient : std::uint8_t { Dev = 0, Run = 1, Pass = 2, Gambit = 3 };
    // rank: tested only between DIFFERENT clients. While one client's order stands, a Send or a Clear by a client of LOWER rank is
    // refused. The one exception is a Run's Send: it takes over from any client and gives the order back when it ends.
    // givesBack: whether that client's order comes back after a run (false = the claim is released and the client decides again).
    // The held heal stands above every client (MoveClaim.h), and the lifecycle sites (MoveOrderClear) never ask.
    struct ClientRow { OrderClient client; const char* name; std::uint8_t rank; bool givesBack; };
    inline constexpr ClientRow kOrderClients[] = {
        { OrderClient::Dev,    "dev",    3, true  },   // dev builds only
        { OrderClient::Run,    "run",    2, false },
        { OrderClient::Pass,   "pass",   0, false },
        { OrderClient::Gambit, "gambit", 1, true  },
    };
    constexpr bool ClientRowsSound() {
        for (std::size_t i = 0; i < std::size(kOrderClients); ++i)
            if (static_cast<std::size_t>(kOrderClients[i].client) != i) return false;
        return std::size(kOrderClients) == 4;
    }
    static_assert(ClientRowsSound(), "kOrderClients is indexed by OrderClient");
    constexpr const ClientRow& RowOf(OrderClient a_c) {
        const auto i = static_cast<std::size_t>(a_c);
        return kOrderClients[i < std::size(kOrderClients) ? i : 0];
    }
    constexpr bool ClearRefused(OrderClient a_asker, OrderClient a_standing) {
        return a_asker != a_standing && RowOf(a_asker).rank < RowOf(a_standing).rank;
    }
    constexpr bool SendRefused(OrderClient a_asker, OrderClient a_standing) {
        return a_asker != OrderClient::Run && ClearRefused(a_asker, a_standing);
    }
    // Can a run that takes over this order give it back? Not a Free: its leash centre is the LAST order's point, which is the run's by then.
    constexpr bool GivesBack(OrderClient a_client, std::uint32_t a_mode) { return RowOf(a_client).givesBack && a_mode != kModeFree; }

    // THE SLOT WHILE A RUN HAS IT. TakeSlot: the newest spec goes on the standing claim. A run that takes over another client's order keeps that
    // order in a_resume (a_hasResume = it comes back); a higher client that takes the slot from a run voids what the run had kept. The claim's R
    // is fixed, so a_want keeps it (a run's own claimR counts only when it files). GiveBack: the run is over; the kept order is a_want again,
    // with the client that sent it. a_refused = Harbinger refused that order before the run: it is not in force and would not be sent again, so
    // giving it back would leave the RUN's order holding him. false = nothing comes back, the claim is released.
    // Templates on the spec (client, mode, claimR) so the harness runs the shipped text without the engine types of OrderSpec.
    template <class Spec>
    constexpr void TakeSlot(Spec& a_want, Spec& a_resume, bool& a_hasResume, const Spec& a_newest) {
        if (a_newest.client != OrderClient::Run) {
            a_hasResume = false;
        } else if (a_want.client != OrderClient::Run) {
            a_hasResume = GivesBack(a_want.client, static_cast<std::uint32_t>(a_want.mode));
            a_resume    = a_want;
        }
        const float claimR = a_want.claimR;
        a_want        = a_newest;
        a_want.claimR = claimR;
    }
    template <class Spec>
    constexpr bool GiveBack(Spec& a_want, const Spec& a_resume, bool& a_hasResume, bool a_refused) {
        if (!a_hasResume || a_refused) return false;
        a_want      = a_resume;
        a_hasResume = false;
        return true;
    }

    // Does a standing order hold his BODY (so a stand-still block over it would stop its travel)? Not a leashed Free. Both the newest spec
    // and the one in force are asked: until Harbinger has taken a Free, the order before it still walks him.
    constexpr bool HoldsBody(std::uint32_t a_wantMode, std::uint32_t a_sentMode) { return a_wantMode != kModeFree || a_sentMode != kModeFree; }

    // ── A RUN AS AN ORDER (M2; apmf/Disengage.cpp is the one caller) ─────────────────────────────────────────────────
    enum class RunKind : std::uint8_t { Hide = 0, Step = 1, Flee = 2, BackOff = 3 };
    // mode: GoTo and Kite both refuse his new MELEE attacks on the way, shots and casts pass (Harbinger APMF_API-REFERENCE "Attacks on the
    //   way"). Kite = GoTo with the engine's aim kept on his foe: the same walk today, and the one that still faces the foe once Harbinger
    //   lets GoTo turn away (H-M3; its core/MoveOrder.cpp, above SetOrder). Kite asks for nothing GoTo does not (faceTarget must be 0, no foe
    //   is tested, both came in one build), so a back-off with no foe to face needs no other mode. Turn and run (kMove_Disengage) is not
    //   served yet: it is this one field when it is.
    // arriveR: 24 = the point is the reason (hiding, cover), he goes onto it. 0 = the run's R: "away from there", inside R is there (marth
    //   2026-12-21: "500u is not a lot. Unless there's a tactical reason to be in exactly one spot").
    // maxBlocks: the run ends at this many counted blocks. Harbinger counts one for a failed path (core/MoveOrder.cpp, the return path's end)
    //   or a path that ends outside the leash (core/MoveOrderLogic.h Step), never for standing still: the 2.5 s of its MoveSuppressLogic.h
    //   kStallMs only allows his attacks again for 4 s. He stands 1 s after each, and the third inside 10 s ends the whole claim, with the
    //   order to give back. So never over 2. A short run ends at the first; a flee or a hide, which costs a 25 s cooldown, gets a second try.
    // fights: he goes on fighting on the way (RunAsOrder).
    struct RunRow { RunKind kind; std::uint32_t mode; float arriveR; std::uint32_t maxBlocks; bool fights; };
    inline constexpr RunRow kRunRows[] = {
        { RunKind::Hide,    kModeGoTo, kDefaultArriveR, 2, false },
        { RunKind::Step,    kModeGoTo, kDefaultArriveR, 1, false },
        { RunKind::Flee,    kModeGoTo, 0.0f,            2, false },
        { RunKind::BackOff, kModeKite, 0.0f,            1, true  },
    };
    constexpr bool RunRowsSound() {
        for (std::size_t i = 0; i < std::size(kRunRows); ++i)
            if (static_cast<std::size_t>(kRunRows[i].kind) != i || kRunRows[i].maxBlocks < 1 || kRunRows[i].maxBlocks > 2) return false;
        return std::size(kRunRows) == 4;
    }
    static_assert(RunRowsSound(), "kRunRows is indexed by RunKind, and ends a run before the third block ends the claim");
    constexpr const RunRow& RunRowOf(RunKind a_k) {
        const auto i = static_cast<std::size_t>(a_k);
        return kRunRows[i < std::size(kRunRows) ? i : 0];
    }
    // The order's arriveR for a run of radius a_r (never over the leash, which is a_r).
    constexpr float RunArriveR(RunKind a_k, float a_r) {
        const float want = RunRowOf(a_k).arriveR;
        return want > 0.0f && want < a_r ? want : a_r;
    }
    // WHICH ROAD, once the order road is on and served. A run he fights through stays on the plain claim while he holds a melee weapon or fights with his fists:
    // every strict mode refuses his swings on the way, and a man backing off from two foes keeps swinging. A bow or a spell loses nothing.
    // While an order stands every run is an order: the plain claim would be the later one on the channel and never own him.
    constexpr bool RunAsOrder(RunKind a_k, bool a_swings, bool a_orderStands) {
        return a_orderStands || !(RunRowOf(a_k).fights && a_swings);
    }
    // Fists swing too: nothing (or the hand-to-hand weapon) in the right hand, and no spell in the left.
    constexpr bool SwingsOnTheWay(bool a_melee, bool a_rightBare, bool a_leftSpell) { return a_melee || (a_rightBare && !a_leftSpell); }

    // What a run's order says this lap.
    enum class RunReads : std::uint8_t {
        Running,    // on the way, waiting for the claim or the ack, or held up by a block Harbinger excused
        Arrived,
        Blocked,    // its row's maxBlocks counted blocks: the run ends HERE, while the claim lives and what it took over can come back
        Stalled,    // something the order never overrides owns him, or his area does not carry the point. The caller gives it a moment
        Refused,    // Harbinger answered SetMoveOrder with a refusal: the run's order never was in force
        CannotStart,   // M1: the sender read a reason no waiting cures (CannotStartWhy): the run fails now
        Replaced,   // another client's order stands in the slot
        Ended,      // no claim any more (Unreachable, combat ended, a held heal, ...)
    };
    struct RunFacts {
        bool          live = false;       // an order of ours stands for him
        bool          isRun = false;      // ... and it is the run's
        bool          refused = false;    // the newest spec is the one Harbinger refused
        bool          inForce = false;    // the newest spec was accepted and the record shows ITS gen (trap T5)
        bool          uncarried = false;  // ch.24 reads Yielded, Leashed or Disabled
        bool          cannotStart = false;   // the sender latched a CannotStartWhy on this claim
        std::uint32_t phase = 0, arrivedCount = 0, blockedCount = 0;   // of the run's own gen
        std::uint32_t maxBlocks = 1;      // its kRunRows row's
        float         dist = -1.0f, radius = 0.0f;
    };
    constexpr RunReads ReadRun(const RunFacts& a) {
        if (!a.live) return RunReads::Ended;
        if (!a.isRun) return RunReads::Replaced;
        if (a.refused) return RunReads::Refused;
        if (a.cannotStart) return RunReads::CannotStart;
        if (a.inForce && (a.arrivedCount != 0 || (a.phase == kPhaseStanding && a.dist >= 0.0f && a.dist <= a.radius))) return RunReads::Arrived;
        if (a.inForce && a.blockedCount >= a.maxBlocks) return RunReads::Blocked;
        if (a.uncarried || (a.inForce && (a.phase == kPhaseYielded || a.phase == kPhaseNotCarried))) return RunReads::Stalled;
        return RunReads::Running;
    }

    // Harbinger refuses attacks while a strict order (Stand, GoTo, Kite; never Free) is Travelling or Returning. Under Free,
    // Returning means the engine's own return walk and nothing is refused (APMF_API-REFERENCE "kMove_Free", trap T8).
    constexpr bool RefusesAttacks(std::uint32_t a_mode, std::uint32_t a_phase) {
        const bool strict = a_mode == kModeStand || a_mode == kModeGoTo || a_mode == kModeKite;
        return strict && (a_phase == kPhaseTravelling || a_phase == kPhaseReturning);
    }

    inline bool PointOk(float a_x, float a_y, float a_z) {
        return std::isfinite(a_x) && std::isfinite(a_y) && std::isfinite(a_z) && std::fabs(a_x) <= kMaxCoord &&
               std::fabs(a_y) <= kMaxCoord && std::fabs(a_z) <= kMaxCoord;
    }

    // The sender's validation, by the header's own rules (APMF_API.h "ABI v48" block and the reference's kMove_Free paragraph).
    // nullptr = valid, else why not (a string literal). The sender never fixes a spec up.
    inline const char* SpecInvalid(std::uint32_t a_mode, float a_x, float a_y, float a_z, float a_leashR, float a_arriveR,
                                   float a_claimR) {
        if (a_mode >= kModeCount) return "unknown mode";
        if (!std::isfinite(a_claimR) || a_claimR < kDefaultArriveR) return "claimR not finite or under 24 (Harbinger refuses the filing)";
        if (a_mode == kModeFree) {
            if (a_leashR != 0.0f || a_arriveR != 0.0f) return "Free carries leashR 0 and arriveR 0 (the claim's R is its leash)";
            return nullptr;   // Free's point is not read
        }
        if (!PointOk(a_x, a_y, a_z)) return "point not finite or beyond 4,000,000 units";
        if (!std::isfinite(a_leashR) || !std::isfinite(a_arriveR)) return "radii not finite";
        if (a_arriveR < kMinArriveR) return "arriveR under 8 (radii are always explicit, never 0)";
        if (a_leashR < a_arriveR) return "leashR under arriveR";
        return nullptr;
    }
}
