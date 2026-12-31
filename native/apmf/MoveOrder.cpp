// apmf/MoveOrder.cpp -- THE ONE STRICT MOVE-ORDER SENDER (Harbinger ch.24 kApproach_Strict, ABI v48). M-1 slice S1.
// Plan: Docs/research/2026-12/m1-move-order-adoption-plan.md section 2 (marth's decisions 2026-12-13 at its end).
//
// WHAT IT DOES. A client (the dev rows S2, M-2's pass, a later gambit, S5's run under an order) declares an OrderSpec; this file
// files ONE strict ch.24 claim per follower (RequestEx kIntent_CombatApproach, ival Strict|Point|Hold, pos, fval = claimR) and
// changes its order in place with SetMoveOrder. It never fixes a spec up, never re-files on its own after an end (the client
// decides, principle 7) and never files a plain area claim when strict orders are not served (an older Harbinger = no orders:
// a documented degrade, said once per load).
// TRAPS (plan "Traps"): T1 the filing IS an order (the implicit Stand at pos, leash fval): a Stand / GoTo / Kite files at ITS
// point, a Free files at his own position, never at a placeholder. T2 Free's leash is the CLAIM's R, Free sends radii 0. T3 the
// claim is not found for ~100 ms: nothing is sent before GetCombatApproachState names our handle, so a BadHandle after that is a
// real fault, never retried. T4 a spec bit-identical to the one in force is never re-sent. T5 counters belong to `gen`, and an accepted order's gen is
// published at Harbinger's NEXT ch.24 sweep (ackGen pending until Service sees it). T6
// Unreachable ends the whole claim. T8 Returning under Free is not travel (MoveOrderRefusesAttacks).
// A RUN UNDER AN ORDER (M2 = S5b, plan 3.1): a Send by OrderClient::Run (apmf/Disengage.cpp, the one caller) takes over from any client. The
// order it replaced is kept in the slot (`resume`) and MoveOrderRunEnd sends it back with the client it had; with nothing to give back the
// claim is released. `resume` is a field of the slot, so it cannot outlive the claim. Rank and the run rows: MoveOrderRules.h.
// WHO ELSE HOLDS ch.24: apmf/MoveClaim.h, client Order (Send asks before it files and releases the lower clients once accepted).
// HIS HIDE HOLD (plan trap T7, read in Harbinger core/MoveOrderLogic.h BodyBits): a block of the path is excused only by a melee attack, a
// knock, a stagger or a scripted move. The G2 hold's ch.1 movement block is NOT an excuse: over a travelling order it would count three
// blocks and end the claim Unreachable. So filing an order releases his hold, and ServiceHideHold and the taunt (TauntClaims.cpp) file no
// ch.1 while one holds his body (MoveOrderHoldsBody: any but a leashed Free, which counts no block).
// THREADS. Send / Service / Clear / RunEnd: the pump's AddTask worker (as every other ch.24 client). The SetMoveOrder closure: the MAIN
// thread (MainThread::RunOrPost; the worker tick always posts), at most ONE per follower in flight, newest spec wins, so nothing
// piles up before a save (INVARIANTS #83; plugin.cpp's kSaveGame drains the queue). Read / Stands / HoldsBody / RefusesAttacks /
// UnservedWhy: any thread (GetMoveOrderState and GetCombatApproachState are lock-free / own-lock reads in Harbinger). ClearAll:
// ClearTransientState, under g_mx (lock order g_mx -> g_orderMx). g_orderMx is a LEAF: no Harbinger call, no log, no other
// lock while it is held. Copy out, call, write back.
// NOTHING IS SAVED. Harbinger drops every claim at its own kPreLoadGame; ClearAll empties the table on the same boundary and
// releases every handle (it also runs mid-session, Diagnostics PostCriticalRelease, where Harbinger drops nothing).
// TO ADD A CLIENT: one row of kOrderClients + its OrderClient value. TO ADD A MODE. Both: MoveOrderRules.h.
#include "APMFBridge.h"
#include "APMFBridge_internal.h"
#include "APMF_API.h"
#include "Concealment.h"   // M1: BarStrictOrders / StrictOrdersBarred, the per-fight "off the menu" set
#include "MainThread.h"
#include "apmf/MoveOrderRules.h"
#include "iaus/PartyPicture.h"   // Iaus::Move::MoveMode: the lab's order vocabulary, asserted equal below

#include <atomic>
#include <chrono>
#include <cstring>
#include <iterator>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <spdlog/spdlog.h>

namespace MFO::APMFBridge {

    namespace R = MoveOrderRules;

    // One vocabulary, three copies: Harbinger's (the wire), the lab's (iaus), the sender's.
    static_assert(static_cast<std::uint32_t>(OrderMode::Free)  == APMF_API::kMove_Free  && R::kModeFree  == APMF_API::kMove_Free);
    static_assert(static_cast<std::uint32_t>(OrderMode::Stand) == APMF_API::kMove_Stand && R::kModeStand == APMF_API::kMove_Stand);
    static_assert(static_cast<std::uint32_t>(OrderMode::GoTo)  == APMF_API::kMove_GoTo  && R::kModeGoTo  == APMF_API::kMove_GoTo);
    static_assert(static_cast<std::uint32_t>(OrderMode::Kite)  == APMF_API::kMove_Kite  && R::kModeKite  == APMF_API::kMove_Kite);
    static_assert(static_cast<std::uint32_t>(Iaus::Move::MoveMode::Free)  == APMF_API::kMove_Free);
    static_assert(static_cast<std::uint32_t>(Iaus::Move::MoveMode::Stand) == APMF_API::kMove_Stand);
    static_assert(static_cast<std::uint32_t>(Iaus::Move::MoveMode::GoTo)  == APMF_API::kMove_GoTo);
    static_assert(static_cast<std::uint32_t>(Iaus::Move::MoveMode::Kite)  == APMF_API::kMove_Kite);
    // MFO's own mark on an order (iaus/kernel/KMoveTypes.h), never on the wire: no flag of Harbinger's may take its bit
    static_assert((Iaus::Move::kOrderLeashFree & (APMF_API::kMove_AttackInPlace | APMF_API::kMove_NoDodge | APMF_API::kMove_HoldAttacks)) == 0);
    static_assert(R::kPhaseTravelling == APMF_API::kMovePhase_Travelling && R::kPhaseReturning == APMF_API::kMovePhase_Returning);
    static_assert(R::kPhaseStanding == APMF_API::kMovePhase_Standing && R::kPhaseYielded == APMF_API::kMovePhase_Yielded &&
                  R::kPhaseNotCarried == APMF_API::kMovePhase_NotCarried);
    static_assert(R::kPhaseCount == APMF_API::kMovePhase_Unreachable + 1);
    static_assert(R::kMinArriveR == APMF_API::kMoveMinArriveR && R::kDefaultArriveR == APMF_API::kMoveDefaultArriveR);
    static_assert(R::kWhyNoArea == APMF_API::kMoveNotCarried_NoArea && R::kWhyOtherArea == APMF_API::kMoveNotCarried_OtherArea &&
                  R::kWhyAreaOff == APMF_API::kMoveNotCarried_AreaOff && R::kWhyAreaDisabled == APMF_API::kMoveNotCarried_AreaDisabled &&
                  R::kWhyStoodDown == APMF_API::kMoveNotCarried_StoodDown);

    namespace {
        constexpr std::uint32_t kOrderMinAbi = 48;   // kApproach_Strict, SetMoveOrder, GetMoveOrderState, ServeInfo::moveCaps

        // The client table (rank, giving back) is MoveOrderRules.h kOrderClients.
        using R::RowOf;

        const char* ModeName(OrderMode a_m) {
            switch (a_m) {
            case OrderMode::Free:  return "Free";
            case OrderMode::Stand: return "Stand";
            case OrderMode::GoTo:  return "GoTo";
            case OrderMode::Kite:  return "Kite";
            default:               return "?";
            }
        }

        // ch.24 states that END a claim (APMF_API CombatApproachState).
        const char* EndName(std::uint32_t a_state) {
            switch (a_state) {
            case APMF_API::kApproachState_Arrived:       return "Arrived (a strict claim should never end so)";
            case APMF_API::kApproachState_TargetLost:    return "TargetLost";
            case APMF_API::kApproachState_CombatEnded:   return "CombatEnded";
            case APMF_API::kApproachState_EngineDropped: return "EngineDropped";
            case APMF_API::kApproachState_ActorGone:     return "ActorGone";
            case APMF_API::kApproachState_Released:      return "Released";
            case APMF_API::kApproachState_Refused:       return "Refused";
            case APMF_API::kApproachState_Unreachable:   return "Unreachable";
            default:                                     return nullptr;
            }
        }

        struct Slot {
            APMF_API::Handle handle = APMF_API::kInvalidHandle;
            OrderSpec     want{};               // the newest spec a client sent
            OrderSpec     sent{};               // the order in force: the implicit Stand at filing, then the last ACCEPTED one
            OrderSpec     flying{};             // the spec of the closure in flight
            OrderSpec     refused{};            // the last spec Harbinger answered non-zero: never sent again (no retry)
            bool          hasRefused = false;
            OrderSpec     resume{};             // M2: want.client is Run and it took over THIS order, given back when the run ends
            bool          hasResume = false;
            std::uint32_t inFlightSeq = 0;      // 0 = no closure in flight
            std::chrono::steady_clock::time_point sentAt{};   // when inFlightSeq was posted
            std::uint32_t inFlightLaps = 0;     // Service laps while it is in flight (F6 detector)
            bool          stuckSaid = false;    // the lost-post ERROR was said for this send
            std::uint32_t sentSeq = 0, ackSeq = 0;
            // T5 (review F1): Harbinger publishes an accepted order's gen at its NEXT ch.24 sweep, not inside SetMoveOrder. The
            // closure reads the published gen BEFORE the call (preGen); Service latches ackGen the first lap the record names our
            // handle with a different gen. genSeq = the accepted send the gen belongs to; genPending = not latched yet.
            std::uint32_t ackGen = 0, genSeq = 0, preGen = 0;
            bool          genPending = false;
            std::int32_t  lastResult = -1;      // -1 = nothing answered yet
            bool          ackPending = false;   // the closure wrote an answer Service has not acted on yet
            bool          visible = false;      // GetCombatApproachState has named our handle
            std::uint32_t hiddenLaps = 0;       // Service laps before it did
            std::chrono::steady_clock::time_point filedAt{};
            std::uint32_t cannotStartWhy = 0;   // M1: the CannotStartWhy read on this claim (0 = none); nothing more is sent on it
            std::uint32_t whySaid = 0;          // M1: bit per MoveNotCarriedWhy already named in the log for this claim
        };
        struct Ended { const char* why = nullptr; OrderClient client = OrderClient::Dev; std::uint32_t state = 0; };   // state: the ch.24 end state, 0 = MFO ended it
        // Whose order the claim is: a run's end is news for the client whose order it carried.
        OrderClient Owner(const Slot& a_s) { return a_s.hasResume ? a_s.resume.client : a_s.want.client; }

        std::mutex                            g_orderMx;   // LEAF. Guards everything below but the atomics
        std::unordered_map<RE::FormID, Slot>  g_orders;
        std::unordered_map<RE::FormID, Ended> g_ended;     // why his last claim ended, until his next Send
        std::uint32_t                         g_seq = 0;   // the send sequence, never reset (a stale closure never matches)

        // Served, per load. g_served: the CanServe dry run (0 not asked, 1 served, 2 not served). g_loadUnserved: SetMoveOrder
        // answered NotInstalled, or ModeNotServed before any accepted order (a string literal). g_anyAccepted: an order was taken.
        std::atomic<int>         g_served{ 0 };
        std::atomic<const char*> g_loadUnserved{ nullptr };
        std::atomic<bool>        g_anyAccepted{ false };

        const APMF_API::APMF_API_v48* OrderApi() {
            const auto* api = g_apmf.load(std::memory_order_relaxed);
            if (!api || api->abiVersion < kOrderMinAbi) return nullptr;
            return reinterpret_cast<const APMF_API::APMF_API_v48*>(api);
        }

        bool SameBits(float a_a, float a_b) { return std::memcmp(&a_a, &a_b, sizeof(float)) == 0; }

        // T4: the whole spec, bit for bit. Free compares by mode only (its point and radii are not read). claimR is the claim's.
        bool Same(const OrderSpec& a_a, const OrderSpec& a_b) {
            if (a_a.mode != a_b.mode) return false;
            if (a_a.mode == OrderMode::Free) return true;
            return SameBits(a_a.point.x, a_b.point.x) && SameBits(a_a.point.y, a_b.point.y) && SameBits(a_a.point.z, a_b.point.z) &&
                   SameBits(a_a.leashR, a_b.leashR) && SameBits(a_a.arriveR, a_b.arriveR);
        }

        APMF_API::APMF_MoveOrder ToWire(const OrderSpec& a_s) {
            APMF_API::APMF_MoveOrder o{};   // zero: flags, faceTarget, waypoints, reserved
            o.size = sizeof(APMF_API::APMF_MoveOrder);
            o.mode = static_cast<std::uint32_t>(a_s.mode);
            if (a_s.mode != OrderMode::Free) {   // Free: pos not read, radii 0 (anything else answers BadRadii)
                o.pos[0] = a_s.point.x;
                o.pos[1] = a_s.point.y;
                o.pos[2] = a_s.point.z;
                o.leashR = a_s.leashR;
                o.arriveR = a_s.arriveR;
            }
            return o;
        }

        float AgeS(const Slot& a_s) {
            return std::chrono::duration<float>(std::chrono::steady_clock::now() - a_s.filedAt).count();
        }

        // Erase his slot when it still holds a_handle, and keep why it ended. Under g_orderMx.
        void DropLocked(RE::FormID a_id, APMF_API::Handle a_handle, const char* a_why, OrderClient a_client, std::uint32_t a_state = 0) {
            const auto it = g_orders.find(a_id);
            if (it != g_orders.end() && it->second.handle == a_handle) g_orders.erase(it);
            g_ended[a_id] = Ended{ a_why, a_client, a_state };
        }

        // The SetMoveOrder closure (MAIN thread). It re-finds the slot by FormID and drops itself when the handle or the send
        // changed (a Clear, an end, a re-file or a load came first). The ack is written only to the send it belongs to.
        void RunSend(RE::FormID a_id, APMF_API::Handle a_handle, std::uint32_t a_seq, APMF_API::APMF_MoveOrder a_wire) {
            {
                std::scoped_lock lk(g_orderMx);
                const auto it = g_orders.find(a_id);
                if (it == g_orders.end() || it->second.handle != a_handle || it->second.inFlightSeq != a_seq) return;
            }
            const auto* api = OrderApi();
            // T5 / review F1: the gen published NOW is the order being replaced (or 0). SetMoveOrder stores the new order's gen on
            // the ch.24 entry and Harbinger's ch.24 sweep publishes it later; that sweep runs on this same main thread, so none can
            // fall between this read and the call. Every accepted call takes a new gen (a same-spec re-send too, and a re-point
            // would, but this sender never re-points: a new R is a release and a re-file).
            std::uint32_t preGen = 0;
            if (api) {
                APMF_API::APMF_MoveOrderInfo mi{};
                mi.size = sizeof(mi);
                api->GetMoveOrderState(a_id, &mi);
                preGen = mi.gen;
            }
            const std::uint32_t r = api ? api->SetMoveOrder(a_handle, &a_wire) : static_cast<std::uint32_t>(APMF_API::kMoveOrder_NotInstalled);
            if (r == APMF_API::kMoveOrder_Ok) g_anyAccepted.store(true, std::memory_order_release);
            {
                std::scoped_lock lk(g_orderMx);
                const auto it = g_orders.find(a_id);
                if (it != g_orders.end() && it->second.handle == a_handle && it->second.inFlightSeq == a_seq) {
                    Slot& s = it->second;
                    s.inFlightSeq = 0;
                    s.ackSeq = a_seq;
                    s.lastResult = static_cast<std::int32_t>(r);
                    if (r == APMF_API::kMoveOrder_Ok) {
                        s.sent = s.flying;
                        s.ackGen = 0;           // pending until Service sees Harbinger publish it
                        s.genSeq = a_seq;
                        s.preGen = preGen;
                        s.genPending = true;
                    } else {   // a refused send leaves the accepted order's gen (latched or pending) as it was
                        s.refused = s.flying;
                        s.hasRefused = true;
                    }
                    s.ackPending = true;
                }
            }
            if (r == APMF_API::kMoveOrder_Ok)
                spdlog::info("[order] {:08X}: ACK #{} result 0 (replaces gen {}; its own gen is published at Harbinger's next ch.24 "
                             "sweep and logged as GEN #{})", a_id, a_seq, preGen, a_seq);
            else if (r == APMF_API::kMoveOrder_WrongThread)
                spdlog::error("[order] {:08X}: ACK #{} result 11 (WrongThread): SetMoveOrder ran off the game's main thread, so "
                              "MainThread's seat check is wrong. Mode {} at {:.0f},{:.0f},{:.0f} leash {:.0f} arrive {:.0f}",
                              a_id, a_seq, a_wire.mode, a_wire.pos[0], a_wire.pos[1], a_wire.pos[2], a_wire.leashR, a_wire.arriveR);
            else
                spdlog::warn("[order] {:08X}: ACK #{} result {} (the order in force is unchanged; not sent again). Mode {} at "
                             "{:.0f},{:.0f},{:.0f} leash {:.0f} arrive {:.0f}",
                             a_id, a_seq, r, a_wire.mode, a_wire.pos[0], a_wire.pos[1], a_wire.pos[2], a_wire.leashR, a_wire.arriveR);
        }
    }

    const char* MoveOrderUnservedWhy() {
        const auto* api = OrderApi();
        if (!api) return "Harbinger absent or older than ABI 48 (no strict move orders)";
        if (const char* w = g_loadUnserved.load(std::memory_order_acquire)) return w;
        int s = g_served.load(std::memory_order_acquire);
        if (s == 0) {
            // The dry run of the filing the sender makes. moveCaps is filled on every query, whatever the verdict.
            APMF_API::APMF_Param p{};
            p.ival = static_cast<std::int32_t>(APMF_API::kApproach_Strict | APMF_API::kApproach_Point | APMF_API::kApproach_Hold);
            p.fval = R::kOrderTuning.devClaimR;
            APMF_API::APMF_ServeQuery q{};
            q.size   = sizeof(q);
            q.call   = APMF_API::kServeCall_RequestEx;
            q.actor  = 0x14;   // the player: the question is about the install, not an actor
            q.intent = APMF_API::kIntent_CombatApproach;
            q.basis  = kOwnBasis;
            q.param  = &p;
            APMF_API::APMF_ServeInfo info{};
            info.size = sizeof(info);
            const std::uint32_t v = api->CanServe(&q, &info);
            if (v == APMF_API::kServe_Failed) return "Harbinger could not answer the strict-order dry run (asked again next time)";
            const bool served = (info.moveCaps & APMF_API::kMoveCaps_Strict) != 0;
            int expected = 0;
            if (g_served.compare_exchange_strong(expected, served ? 1 : 2, std::memory_order_acq_rel)) {
                info.why[sizeof(info.why) - 1] = '\0';
                if (served)
                    spdlog::info("[order] Harbinger serves strict move orders on this game (moveCaps {:#x}; asked once per load)",
                                 info.moveCaps);
                else
                    spdlog::warn("[order] Harbinger does NOT serve strict move orders on this game (moveCaps {:#x}{}{}): no order is "
                                 "filed this load, and none is replaced by a plain area claim. Said once per load.",
                                 info.moveCaps, info.why[0] ? ", " : "", info.why);
            }
            s = g_served.load(std::memory_order_acquire);
        }
        return s == 2 ? "Harbinger does not serve strict move orders on this game (MFO.log said why, once per load)" : nullptr;
    }

    const char* MoveOrderSend(RE::Actor* a_follower, const OrderSpec& a_spec) {
        if (!a_follower) return "no actor";
        if (const char* why = MoveOrderUnservedWhy()) return why;   // said once per load where it was learnt
        const auto* api = OrderApi();
        if (!api) return "Harbinger absent or older than ABI 48 (no strict move orders)";
        const RE::FormID id = a_follower->GetFormID();
        const R::ClientRow& row = RowOf(a_spec.client);
        if (const char* bad = R::SpecInvalid(static_cast<std::uint32_t>(a_spec.mode), a_spec.point.x, a_spec.point.y, a_spec.point.z,
                                              a_spec.leashR, a_spec.arriveR, a_spec.claimR)) {
            spdlog::warn("[order] {:08X}: REFUSED {} for {}: {} (point {:.0f},{:.0f},{:.0f} leash {} arrive {} claimR {})", id,
                         ModeName(a_spec.mode), row.name, bad, a_spec.point.x, a_spec.point.y, a_spec.point.z, a_spec.leashR,
                         a_spec.arriveR, a_spec.claimR);
            return bad;
        }
        // M1: after a "cannot start" his strict orders are off the menu until the fight ends. A Free is not one.
        if (a_spec.mode != OrderMode::Free && Concealment::StrictOrdersBarred(id))
            return "an order of his could not start in this fight (no strict orders until it ends)";
        // Decide under the leaf lock; every Harbinger call after it.
        APMF_API::Handle old = APMF_API::kInvalidHandle;
        float oldClaimR = 0.0f;
        const char* outranked = nullptr;
        const char* tookOver = nullptr;   // M2: the client whose standing order a run just took over
        bool        givesBack = false;
        bool        taken = false, stood = false;
        {
            std::scoped_lock lk(g_orderMx);
            const auto it = g_orders.find(id);
            if (it != g_orders.end()) {
                Slot& s = it->second;
                stood = true;
                const bool isRun = a_spec.client == OrderClient::Run;
                if (R::SendRefused(a_spec.client, s.want.client)) {
                    outranked = RowOf(s.want.client).name;
                } else if (isRun || SameBits(s.want.claimR, a_spec.claimR)) {
                    if (isRun && s.want.client != OrderClient::Run) tookOver = RowOf(s.want.client).name;
                    R::TakeSlot(s.want, s.resume, s.hasResume, a_spec);   // the same claim: the newest spec wins, Service sends it once the claim is visible
                    givesBack = s.hasResume;
                    g_ended.erase(id);
                    taken = true;
                } else {
                    old = s.handle;
                    oldClaimR = s.want.claimR;
                    g_orders.erase(it);
                }
            }
            if (!outranked) g_ended.erase(id);
        }
        if (taken) {
            if (tookOver)
                spdlog::info("[order] {:08X}: a run takes over the {} order on the same claim ({} to {:.0f},{:.0f},{:.0f}); {}", id, tookOver,
                             ModeName(a_spec.mode), a_spec.point.x, a_spec.point.y, a_spec.point.z,
                             givesBack ? "it is given back when the run ends" : "it is NOT given back: the claim ends with the run and that client decides again");
            return nullptr;
        }
        // Nothing of ours stands: the ch.24 precedence table (apmf/MoveClaim.h). An earlier claim that outranks an order would keep the channel.
        if (!stood) {
            if (const auto v = MoveClaim::Ask(MoveClaim::Client::Order, MoveClaim::When::File, id)) {
                const char* why = v.by == MoveClaim::Client::Heal ? "a held heal's walk to its recipient stands (it outranks a move order)"
                                                                  : "a disengage run stands (on the plain claim, or its own order has just ended)";
                spdlog::info("[order] {:08X}: REFUSED {} for {}: {}", id, ModeName(a_spec.mode), row.name, why);
                return why;
            }
        }
        if (outranked) {
            spdlog::info("[order] {:08X}: REFUSED {} for {}: a {} order stands (it outranks {})", id, ModeName(a_spec.mode), row.name,
                         outranked, row.name);
            return "a higher-ranked client's order stands";
        }
        if (old != APMF_API::kInvalidHandle) {
            api->Release(old);
            spdlog::info("[order] {:08X}: CLEARED (claimR {:.0f} -> {:.0f} for {}: the claim's R is fixed, so a release and a re-file)",
                         id, oldClaimR, a_spec.claimR, row.name);
        }
        // T1: the filing is the implicit order {Stand, pos, leash = claimR, arrive 24}. A Free files at his own position.
        const RE::NiPoint3 at = a_spec.mode == OrderMode::Free ? a_follower->GetPosition() : a_spec.point;
        if (!R::PointOk(at.x, at.y, at.z)) {
            spdlog::warn("[order] {:08X}: REFUSED {} for {}: his own position is not a valid point", id, ModeName(a_spec.mode), row.name);
            return "his own position is not a valid point";
        }
        APMF_API::APMF_Param prm{};
        prm.ival = static_cast<std::int32_t>(APMF_API::kApproach_Strict | APMF_API::kApproach_Point | APMF_API::kApproach_Hold);
        prm.fval = a_spec.claimR;
        prm.posX = at.x;
        prm.posY = at.y;
        prm.posZ = at.z;
        const APMF_API::Handle h = api->RequestEx(id, APMF_API::kIntent_CombatApproach, kOwnBasis, &prm);
        if (h == APMF_API::kInvalidHandle) {
            // The why from the dry run of the same call (filed nothing).
            APMF_API::APMF_ServeQuery q{};
            q.size   = sizeof(q);
            q.call   = APMF_API::kServeCall_RequestEx;
            q.actor  = id;
            q.intent = APMF_API::kIntent_CombatApproach;
            q.basis  = kOwnBasis;
            q.param  = &prm;
            APMF_API::APMF_ServeInfo info{};
            info.size = sizeof(info);
            api->CanServe(&q, &info);
            info.why[sizeof(info.why) - 1] = '\0';
            spdlog::warn("[order] {:08X}: REFUSED {} for {}: Harbinger refused the strict claim at the call: {}", id,
                         ModeName(a_spec.mode), row.name, info.why[0] ? info.why : "(the dry run gave no reason; APMF.log says why)");
            return "Harbinger refused the strict claim at the call (MFO.log and APMF.log say why)";
        }
        Slot s;
        s.handle  = h;
        s.want    = a_spec;
        s.sent    = OrderSpec{ OrderMode::Stand, at, a_spec.claimR, R::kDefaultArriveR, a_spec.client, a_spec.claimR };
        s.filedAt = std::chrono::steady_clock::now();
        {
            std::scoped_lock lk(g_orderMx);
            g_orders[id] = s;
        }
        // ACCEPTED. Only now does anything of his change: the lower ch.24 clients end (the EARLIER claim would keep the channel), and his hide hold.
        MoveClaim::Take(MoveClaim::Client::Order, MoveClaim::When::Accepted, id, "a move order takes the ch.24 channel");
        ReleaseHideHold(id, "a move order takes his movement");
        spdlog::info("[order] {:08X}: FILED h={} at {:.0f},{:.0f},{:.0f} claimR {:.0f} for {} (wants {})", id, h, at.x, at.y, at.z,
                     a_spec.claimR, row.name, ModeName(a_spec.mode));
        return nullptr;
    }

    void MoveOrderService(RE::FormID a_follower) {
        Slot s;
        {
            std::scoped_lock lk(g_orderMx);
            const auto it = g_orders.find(a_follower);
            if (it == g_orders.end()) return;   // no order: nothing is asked of Harbinger
            s = it->second;
        }
        const auto* api = OrderApi();
        if (!api) {
            {
                std::scoped_lock lk(g_orderMx);
                DropLocked(a_follower, s.handle, "Harbinger is gone", Owner(s));
            }
            spdlog::warn("[order] {:08X}: ENDED h={}: Harbinger is gone after {:.1f} s ({})", a_follower, s.handle, AgeS(s),
                         RowOf(s.want.client).name);
            return;
        }
        const char* endWhy = nullptr;
        bool        endIsError = false;
        bool        endIsWarn  = false;
        // 1. The SetMoveOrder answer the closure wrote: the per-load "not served" rule (NotInstalled, or ModeNotServed before any
        // accepted order) ends the claim and stops all orders this load. Any other answer was said by the closure, nothing more.
        if (s.ackPending) {
            const bool accepted = g_anyAccepted.load(std::memory_order_acquire);
            const char* loadWhy = nullptr;
            if (s.lastResult == static_cast<std::int32_t>(APMF_API::kMoveOrder_NotInstalled))
                loadWhy = "Harbinger answered SetMoveOrder NotInstalled: no strict move orders this load";
            else if (s.lastResult == static_cast<std::int32_t>(APMF_API::kMoveOrder_ModeNotServed) && !accepted)
                loadWhy = "this Harbinger serves the implicit Stand only (SetMoveOrder ModeNotServed): no strict move orders this load";
            if (loadWhy) {
                const char* expected = nullptr;
                if (g_loadUnserved.compare_exchange_strong(expected, loadWhy, std::memory_order_acq_rel))
                    spdlog::warn("[order] {}. Said once per load.", loadWhy);
                endWhy = loadWhy;
            }
        }
        // 2. Visibility (T3) and the ends Harbinger reports for OUR handle.
        APMF_API::APMF_CombatApproachInfo info{};
        info.size = sizeof(info);
        api->GetCombatApproachState(a_follower, &info);
        const bool mine = info.ownerHandle == s.handle;
        bool nowVisible = s.visible;
        std::uint32_t hiddenLaps = s.hiddenLaps;
        if (!endWhy) {
            if (mine) {
                nowVisible = true;
                if (const char* e = EndName(info.state)) {
                    endWhy = e;
                    endIsError = info.state == APMF_API::kApproachState_EngineDropped;   // no strict claim should end so
                }
            } else if (s.visible) {
                endWhy = info.ownerHandle == 0 ? "the claim is gone from Harbinger's ch.24 record" : "another ch.24 claim owns him";
            } else {
                ++hiddenLaps;
                const float ageMs = AgeS(s) * 1000.0f;
                if (ageMs >= static_cast<float>(R::kOrderTuning.visibleWaitMs) && hiddenLaps >= R::kOrderTuning.visibleWaitLaps) {
                    // Review F5: a record naming a DIFFERENT live owner means another ch.24 claim won the channel at filing
                    // (ours never became the owner): a lost arbitration, said as a WARN. No owner at all is the real fault.
                    if (info.ownerHandle != 0) {
                        endWhy = "another ch.24 claim won the channel at filing (ours never owned him)";
                        endIsWarn = true;
                    } else {
                        endWhy = "Harbinger's ch.24 record never named the claim";
                        endIsError = true;
                    }
                }
            }
        }
        if (endWhy) {
            const bool missed = mine && s.cannotStartWhy == 0 &&
                                R::CannotStartMissed(info.state == APMF_API::kApproachState_EngineDropped, api->abiVersion, AgeS(s));
            api->Release(s.handle);   // a no-op on a claim Harbinger already ended
            {
                std::scoped_lock lk(g_orderMx);
                DropLocked(a_follower, s.handle, endWhy, Owner(s), mine ? info.state : 0u);
            }
            if (endIsError)
                spdlog::error("[order] {:08X}: ENDED h={} {} after {:.1f} s ({}; ch.24 state {}, owner h={})", a_follower, s.handle, endWhy,
                              AgeS(s), RowOf(s.want.client).name, info.state, info.ownerHandle);
            else if (endIsWarn)   // the winner as Harbinger's record names it (handle, flags, target / point, R)
                spdlog::warn("[order] {:08X}: ENDED h={} {} after {:.1f} s ({}; the winner is h={} flags {:#x}{} target {:08X} R {:.0f}, "
                             "ch.24 state {}; ours is released, nothing re-filed)", a_follower, s.handle, endWhy, AgeS(s),
                             RowOf(s.want.client).name, info.ownerHandle, info.flags,
                             (info.flags & APMF_API::kApproach_Strict) != 0 ? " (strict)" : "", info.target, info.radius, info.state);
            else
                spdlog::info("[order] {:08X}: ENDED h={} {} after {:.1f} s ({})", a_follower, s.handle, endWhy, AgeS(s),
                             RowOf(s.want.client).name);
            if (missed) {   // M1, the same bar: Harbinger ended it between two laps, its reason went with it (APMF.log has it)
                spdlog::error("[order] {:08X}: CANNOT START: the {} client's {} order at {:.0f},{:.0f},{:.0f} (h={}): Harbinger ended it "
                              "{:.1f} s after filing, sooner than its 3 s stall floor can (the reason was missed, APMF.log names it). No "
                              "waiting cures that: his strict orders are off the menu until this fight ends.", a_follower,
                              RowOf(s.want.client).name, ModeName(s.want.mode), s.want.point.x, s.want.point.y, s.want.point.z, s.handle, AgeS(s));
                Concealment::BarStrictOrders(a_follower);
            }
            return;
        }
        // 3. The accepted order's gen (T5, review F1): the first lap Harbinger's record names our handle with a gen other than
        // the one read before the send. Out of the live window (not in combat, leashed) nothing is published and it stays pending.
        // M1: the same read says why his area does not carry the order (ABI v51; an older Harbinger leaves 0).
        std::uint32_t seenGen = 0;
        bool          genSeen = false;
        std::uint32_t why = 0;
        {
            APMF_API::APMF_MoveOrderInfo mi{};
            mi.size = sizeof(mi);
            api->GetMoveOrderState(a_follower, &mi);
            if (mi.ownerHandle == s.handle) {
                why = mi.notCarriedWhy;
                if (s.genPending && mi.gen != s.preGen) {
                    seenGen = mi.gen;
                    genSeen = true;
                }
            }
        }
        // 4. Write back what this lap learnt, and take the send when one is due: visible, nothing in flight, the newest spec is
        // not the one in force (T4) and not one Harbinger already refused (no retry).
        bool send = false;
        bool genLatched = false, stuck = false;
        bool cannotStart = false, nameWhy = false;
        std::uint32_t seq = 0, stuckSeq = 0, stuckLaps = 0;
        float stuckS = 0.0f;
        OrderSpec spec{};
        {
            std::scoped_lock lk(g_orderMx);
            const auto it = g_orders.find(a_follower);
            if (it == g_orders.end() || it->second.handle != s.handle) return;   // cleared meanwhile (a closure never clears)
            Slot& live = it->second;
            live.visible = nowVisible;
            live.hiddenLaps = hiddenLaps;
            if (s.ackPending && live.ackSeq == s.ackSeq) live.ackPending = false;   // acted on; a newer ack waits for the next lap
            if (genSeen && live.genPending && live.genSeq == s.genSeq) {   // a newer accepted send re-arms its own pre-read
                live.ackGen = seenGen;
                live.genPending = false;
                genLatched = true;
            }
            if (R::WhyName(why)) {
                if (R::CannotStartWhy(why)) {
                    cannotStart = live.cannotStartWhy == 0;
                    live.cannotStartWhy = why;
                } else if ((live.whySaid & (1u << why)) == 0) {
                    live.whySaid |= 1u << why;
                    nameWhy = true;
                }
            }
            // F6: a detector only (no retry, no clearing): the closure in flight has not run after the tuned wait.
            if (live.inFlightSeq != 0) {
                ++live.inFlightLaps;
                const float waitedS = std::chrono::duration<float>(std::chrono::steady_clock::now() - live.sentAt).count();
                if (!live.stuckSaid && waitedS * 1000.0f >= static_cast<float>(R::kOrderTuning.stuckWaitMs) &&
                    live.inFlightLaps >= R::kOrderTuning.stuckWaitLaps) {
                    live.stuckSaid = true;
                    stuck = true;
                    stuckSeq = live.inFlightSeq;
                    stuckLaps = live.inFlightLaps;
                    stuckS = waitedS;
                }
            }
            if (live.cannotStartWhy == 0 && live.visible && live.inFlightSeq == 0 && !live.ackPending && !Same(live.want, live.sent) &&
                !(live.hasRefused && Same(live.want, live.refused))) {
                seq = ++g_seq;
                if (seq == 0) seq = ++g_seq;   // 0 means "none in flight"
                live.inFlightSeq = seq;
                live.sentAt = std::chrono::steady_clock::now();
                live.inFlightLaps = 0;
                live.stuckSaid = false;
                live.sentSeq = seq;
                live.flying = live.want;
                spec = live.want;
                send = true;
            }
        }
        if (genLatched)
            spdlog::info("[order] {:08X}: GEN #{} = {} (Harbinger published the accepted order; it replaced gen {})", a_follower, s.genSeq,
                         seenGen, s.preGen);
        if (nameWhy)
            spdlog::info("[order] {:08X}: h={} is not carried: {} (the usual wait applies)", a_follower, s.handle, R::WhyName(why));
        if (cannotStart) {   // loud, and no retry (principle 7): the claim is left to end as Harbinger ends it, or with its run
            spdlog::error("[order] {:08X}: CANNOT START: the {} client's {} order at {:.0f},{:.0f},{:.0f} (h={}): {}. No waiting cures "
                          "that: his strict orders are off the menu until this fight ends.", a_follower, RowOf(s.want.client).name,
                          ModeName(s.want.mode), s.want.point.x, s.want.point.y, s.want.point.z, s.handle, R::WhyName(why));
            Concealment::BarStrictOrders(a_follower);
        }
        if (stuck)
            spdlog::error("[order] {:08X}: SENT #{} never ran on the main thread after {:.1f} s and {} laps (a lost post: MainThread not "
                          "live, or the closure threw). No later order is sent for him while it stands; nothing is retried or cleared.",
                          a_follower, stuckSeq, stuckS, stuckLaps);
        if (!send) return;
        spdlog::info("[order] {:08X}: SENT #{} {} at {:.0f},{:.0f},{:.0f} leash {:.0f} arrive {:.0f} ({})", a_follower, seq,
                     ModeName(spec.mode), spec.point.x, spec.point.y, spec.point.z, spec.leashR, spec.arriveR, RowOf(spec.client).name);
        const APMF_API::Handle h = s.handle;
        const RE::FormID id = a_follower;
        const APMF_API::APMF_MoveOrder wire = ToWire(spec);
        MainThread::RunOrPost([id, h, seq, wire]() { RunSend(id, h, seq, wire); });   // the worker tick always posts (#83)
    }

    OrderView MoveOrderRead(RE::FormID a_follower) {
        OrderView v{};
        APMF_API::Handle h = APMF_API::kInvalidHandle;
        {
            std::scoped_lock lk(g_orderMx);
            if (const auto it = g_orders.find(a_follower); it != g_orders.end()) {
                const Slot& s = it->second;
                v.live       = true;
                v.client     = s.want.client;
                v.sentSeq    = s.sentSeq;
                v.ackSeq     = s.ackSeq;
                v.lastResult = s.lastResult;
                v.ackGen     = s.ackGen;
                v.ackGenPending = s.genPending;
                v.handle     = s.handle;
                v.wantInForce = s.inFlightSeq == 0 && Same(s.want, s.sent);
                v.wantRefused = s.hasRefused && Same(s.want, s.refused);
                v.cannotStartWhy = s.cannotStartWhy;
                h            = s.handle;
            }
            if (const auto eit = g_ended.find(a_follower); eit != g_ended.end()) {
                v.ended = eit->second.why;
                v.endState = eit->second.state;
                if (!v.live) v.client = eit->second.client;
            }
        }
        const auto* api = OrderApi();
        if (!api) return v;
        APMF_API::APMF_MoveOrderInfo mi{};
        mi.size = sizeof(mi);
        v.phase          = api->GetMoveOrderState(a_follower, &mi);   // read with or without a slot (a load check needs None)
        v.mode           = mi.mode;
        v.gen            = mi.gen;
        v.arrivedCount   = mi.arrivedCount;
        v.blockedCount   = mi.blockedCount;
        v.lastBlockWhy   = mi.lastBlockWhy;
        v.displacedCount = mi.displacedCount;
        v.sinceMs        = mi.sinceMs;
        v.passed         = mi.passedThrough;
        v.notCarriedWhy  = mi.notCarriedWhy;
        v.dist           = mi.dist;
        v.stopError      = mi.stopError;
        v.ours = v.live && h != APMF_API::kInvalidHandle && mi.ownerHandle == h;
        if (v.ours) {
            APMF_API::APMF_CombatApproachInfo ai{};
            ai.size = sizeof(ai);
            api->GetCombatApproachState(a_follower, &ai);
            if (ai.ownerHandle == h) v.approachState = ai.state;
        }
        return v;
    }

    // The LIFECYCLE clear (combat end, retreat, dismissal, the source toggle, the held heal through MoveClaim): whoever's order it is, a
    // run's and what it kept included. A client that only wants its own order gone calls MoveOrderClearBy.
    void MoveOrderClear(RE::FormID a_follower, const char* a_why) {
        Slot s;
        {
            std::scoped_lock lk(g_orderMx);
            const auto it = g_orders.find(a_follower);
            if (it == g_orders.end()) return;   // no order: no call, no line
            s = it->second;
            g_orders.erase(it);
            g_ended[a_follower] = Ended{ a_why, Owner(s) };
        }
        if (const auto* api = OrderApi()) api->Release(s.handle);
        spdlog::info("[order] {:08X}: CLEARED h={} ({}) after {:.1f} s ({})", a_follower, s.handle, a_why ? a_why : "", AgeS(s),
                     RowOf(s.want.client).name);
    }

    // Worker only, as every writer of a slot's client: nothing can change it between the test and the clear.
    bool MoveOrderClearBy(OrderClient a_client, RE::FormID a_follower, const char* a_why) {
        const char* standing = nullptr;
        {
            std::scoped_lock lk(g_orderMx);
            const auto it = g_orders.find(a_follower);
            if (it == g_orders.end()) return true;
            if (R::ClearRefused(a_client, it->second.want.client)) standing = RowOf(it->second.want.client).name;
        }
        if (standing) {
            spdlog::info("[order] {:08X}: the {} client's clear is REFUSED: a {} order stands ({})", a_follower, RowOf(a_client).name, standing,
                         a_why ? a_why : "");
            return false;
        }
        MoveOrderClear(a_follower, a_why);
        return true;
    }

    // The run is over (arrived, failed, given up): the order it took over comes back with its own client, sent by the next Service like any
    // newest spec (nothing is posted here). Nothing to give back: the claim is released and the engine's movement is his own again.
    void MoveOrderRunEnd(RE::FormID a_follower, const char* a_why) {
        Slot s;
        bool back = false;
        const bool barred = Concealment::StrictOrdersBarred(a_follower);   // M1: a strict order is not given back into a barred fight
        {
            std::scoped_lock lk(g_orderMx);
            const auto it = g_orders.find(a_follower);
            if (it == g_orders.end() || it->second.want.client != OrderClient::Run) return;   // the claim ended, or another client has the slot
            Slot& live = it->second;
            back = R::GiveBack(live.want, live.resume, live.hasResume, barred || (live.hasRefused && Same(live.resume, live.refused)));
            s = live;
        }
        if (!back) {
            spdlog::info("[order] {:08X}: the run is over ({}): no order to give back, the claim is released", a_follower, a_why ? a_why : "");
            MoveOrderClear(a_follower, "the run is over");   // a literal: g_ended keeps the pointer, and a run's own reason may be a temporary
            return;
        }
        spdlog::info("[order] {:08X}: the run is over ({}): the {} order comes back ({} at {:.0f},{:.0f},{:.0f}, h={})", a_follower,
                     a_why ? a_why : "", RowOf(s.want.client).name, ModeName(s.want.mode), s.want.point.x, s.want.point.y, s.want.point.z, s.handle);
    }

    bool MoveOrderStands(RE::FormID a_follower) {
        std::scoped_lock lk(g_orderMx);
        return g_orders.find(a_follower) != g_orders.end();
    }

    bool MoveOrderHoldsBody(RE::FormID a_follower) {
        std::scoped_lock lk(g_orderMx);
        const auto it = g_orders.find(a_follower);
        return it != g_orders.end() &&
               R::HoldsBody(static_cast<std::uint32_t>(it->second.want.mode), static_cast<std::uint32_t>(it->second.sent.mode));
    }

    bool MoveOrderRefusesAttacks(RE::FormID a_follower) {
        APMF_API::Handle h = APMF_API::kInvalidHandle;
        {
            std::scoped_lock lk(g_orderMx);
            const auto it = g_orders.find(a_follower);
            if (it == g_orders.end()) return false;   // no order of ours: no Harbinger call, nothing refused
            h = it->second.handle;
        }
        const auto* api = OrderApi();
        if (!api) return false;
        APMF_API::APMF_MoveOrderInfo mi{};
        mi.size = sizeof(mi);
        const std::uint32_t phase = api->GetMoveOrderState(a_follower, &mi);
        return mi.ownerHandle == h && R::RefusesAttacks(mi.mode, phase);
    }

    // Review F2: ClearTransientState also runs MID-SESSION (Diagnostics PostCriticalRelease), where Harbinger drops nothing, so
    // every handle is RELEASED, as ClearHealApproaches / ClearOffenseApproaches do. At kPreLoadGame / revert Harbinger drops every
    // claim of the outgoing world itself, and a stale Release is a no-op. Copied under the leaf lock, released after it.
    void MoveOrderClearAll() {
        std::vector<APMF_API::Handle> handles;
        {
            std::scoped_lock lk(g_orderMx);
            handles.reserve(g_orders.size());
            for (const auto& [id, s] : g_orders)
                if (s.handle != APMF_API::kInvalidHandle) handles.push_back(s.handle);
            g_orders.clear();   // g_seq is never reset (a stale closure never matches)
            g_ended.clear();
            g_served.store(0, std::memory_order_release);   // "served?" is asked again after a load
            g_loadUnserved.store(nullptr, std::memory_order_release);
            g_anyAccepted.store(false, std::memory_order_release);
        }
        if (const auto* api = OrderApi())
            for (const auto h : handles) api->Release(h);
    }
}
