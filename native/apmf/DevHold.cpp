// apmf/DevHold.cpp -- DEV BUILDS ONLY (CMake MFO_DEV_SELFTEST): the strict dev rows' claim road (M-1 slice S2).
// A THIN CALLER of the one strict sender (apmf/MoveOrder.cpp, OrderClient::Dev): it files, reads and releases nothing of its own, so there is
// no second strict filer (plan Docs/research/2026-12/m1-move-order-adoption-plan.md sections 2.1, 4). Ported from origin/feat/anim-test's
// DevHold.cpp strict part, which filed its own RequestEx / Repoint / SetMoveOrder; all of that is now MoveOrderSend / MoveOrderRead / MoveOrderClearBy.
// The rows (selftest/TestsStrict.cpp) own WHEN; this file owns only the mapping of their spec and the decoding of the read.
// NOTHING SHIPPED CALLS THIS. A release DLL does not compile it. Threads: the pump worker (as MoveOrderSend). No state, no lock of its own, nothing saved.
#include "APMFBridge.h"
#include "APMF_API.h"
#include "apmf/MoveOrderRules.h"
#include "apmf/APMFBridge_internal.h"   // g_apmf
#include "apmf/DevHold.h"
#include "MainThread.h"

#include <cstring>

#ifndef MFO_DEV_SELFTEST
#error "apmf/DevHold.cpp is compiled only in a dev build (CMake -DMFO_DEV_SELFTEST=ON)"
#endif

namespace MFO::APMFBridge {

    namespace {
        const char* StateName(std::uint32_t a_s) {
            switch (a_s) {
            case APMF_API::kApproachState_None:          return "None";
            case APMF_API::kApproachState_Waiting:       return "Waiting";
            case APMF_API::kApproachState_Approaching:   return "Approaching";
            case APMF_API::kApproachState_Holding:       return "Holding";
            case APMF_API::kApproachState_Yielded:       return "Yielded";
            case APMF_API::kApproachState_Disabled:      return "Disabled";
            case APMF_API::kApproachState_Leashed:       return "Leashed";
            case APMF_API::kApproachState_Arrived:       return "Arrived";
            case APMF_API::kApproachState_TargetLost:    return "TargetLost";
            case APMF_API::kApproachState_CombatEnded:   return "CombatEnded";
            case APMF_API::kApproachState_EngineDropped: return "EngineDropped";
            case APMF_API::kApproachState_ActorGone:     return "ActorGone";
            case APMF_API::kApproachState_Released:      return "Released";
            case APMF_API::kApproachState_Refused:       return "Refused";
            case APMF_API::kApproachState_Unreachable:   return "Unreachable";
            default:                                     return "?";
            }
        }
    }

    const char* DevHoldFile(RE::Actor* a_follower, const RE::NiPoint3& a_point, float a_radius) {
        if (!a_follower) return "no actor";
        if (MoveOrderStands(a_follower->GetFormID())) return "a dev hold already stands";
        // The implicit Stand the filing IS (MoveOrder.cpp T1: {Stand, pos, leash = claimR, arrive 24}), spelled out as the spec, so the sender sees
        // want == in force and sends nothing: the old rows measured exactly this order.
        OrderSpec spec;
        spec.mode    = OrderMode::Stand;
        spec.point   = a_point;
        spec.leashR  = a_radius;
        spec.arriveR = MoveOrderRules::kDefaultArriveR;
        spec.client  = OrderClient::Dev;
        spec.claimR  = a_radius;
        return MoveOrderSend(a_follower, spec);
    }

    const char* DevOrder(RE::Actor* a_follower, OrderSpec a_spec) {
        a_spec.client = OrderClient::Dev;
        return MoveOrderSend(a_follower, a_spec);
    }

    void DevHoldRelease(RE::FormID a_follower) { MoveOrderClearBy(OrderClient::Dev, a_follower, "dev release"); }

    DevHoldInfo DevHoldRead(RE::FormID a_follower) {
        DevHoldInfo o;
        o.v      = MoveOrderRead(a_follower);
        o.stands = o.v.live;
        o.ours   = o.v.ours;
        if (o.v.ours) {
            const auto s = o.v.approachState;
            o.state       = StateName(s);
            o.waiting     = s == APMF_API::kApproachState_Waiting;
            o.leashed     = s == APMF_API::kApproachState_Leashed;
            o.ended       = s >= APMF_API::kApproachState_Arrived && s <= APMF_API::kApproachState_Unreachable;
            o.dropped     = s == APMF_API::kApproachState_EngineDropped;
            o.combatEnded = s == APMF_API::kApproachState_CombatEnded;
        } else {
            o.state = "(not ours)";
        }
        if (!o.v.live && o.v.ended) {   // Service read the end and cleared the slot: the reason it kept (string literals, MoveOrder.cpp EndName)
            const char* e = o.v.ended;
            o.state       = e;
            o.ended       = true;
            o.dropped     = std::strstr(e, "EngineDropped") != nullptr;
            o.combatEnded = std::strstr(e, "CombatEnded") != nullptr || std::strcmp(e, "combat ended") == 0;   // Harbinger's end, or MFO's own clear (scheduler/CombatScan.cpp)
            o.otherOwns   = std::strstr(e, "another ch.24 claim") != nullptr;
        }
        return o;
    }

    std::shared_ptr<std::atomic<std::int32_t>> DevRawSetMoveOrder(RE::FormID a_follower, const DevRawOrder& a_order) {
        auto out = std::make_shared<std::atomic<std::int32_t>>(kDevRawPending);
        MainThread::Post([a_follower, a_order, out]() {
            const auto* api = g_apmf.load(std::memory_order_relaxed);
            if (!api || api->abiVersion < 48 || !MoveOrderRead(a_follower).ours) { out->store(kDevRawNotOurs); return; }
            const auto* v48 = reinterpret_cast<const APMF_API::APMF_API_v48*>(api);
            APMF_API::APMF_CombatApproachInfo info{};
            info.size = sizeof(info);
            v48->GetCombatApproachState(a_follower, &info);
            APMF_API::APMF_MoveOrder o{};
            o.size          = sizeof(o);
            o.mode          = a_order.mode;
            o.flags         = a_order.flags;
            o.pos[0]        = a_order.pos[0];
            o.pos[1]        = a_order.pos[1];
            o.pos[2]        = a_order.pos[2];
            o.leashR        = a_order.leashR;
            o.arriveR       = a_order.arriveR;
            o.waypointCount = a_order.waypointCount;
            out->store(static_cast<std::int32_t>(v48->SetMoveOrder(info.ownerHandle, &o)));
        });
        return out;
    }

    bool DevClaimLive(std::uint32_t a_handle) {
        const auto* api = g_apmf.load(std::memory_order_relaxed);
        return api && api->abiVersion >= 6 && a_handle != static_cast<std::uint32_t>(APMF_API::kInvalidHandle) &&
               reinterpret_cast<const APMF_API::APMF_API_v6*>(api)->IsClaimLive(a_handle);
    }

    const char* DevPhaseName(std::uint32_t a_p) {
        constexpr const char* n[] = { "none", "PENDING", "TRAVELLING", "STANDING", "RETURNING", "BLOCKED", "YIELDED", "NOT CARRIED", "UNREACHABLE" };
        static_assert(APMF_API::kMovePhase_Unreachable == 8);
        return a_p < std::size(n) ? n[a_p] : "?";
    }
}
