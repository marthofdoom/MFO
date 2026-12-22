#pragma once
// apmf/DevHold.h -- DEV BUILDS ONLY (CMake MFO_DEV_SELFTEST). The one dev road the sender cannot serve: strict.goto's six REFUSALS
// (Harbinger's row spec) are SetMoveOrder calls MoveOrderSend would never make (an unserved mode, a bad flag, bad radii, a NaN point).
// The rest of the dev claim road (DevHoldFile / DevOrder / DevHoldRead / DevHoldRelease) is declared in APMFBridge.h.
#ifndef MFO_DEV_SELFTEST
#error "apmf/DevHold.h is for dev builds only (CMake -DMFO_DEV_SELFTEST=ON)"
#endif

#include <atomic>
#include <cstdint>
#include <memory>

namespace MFO::APMFBridge {

    struct DevRawOrder {
        std::uint32_t mode = 0, flags = 0, waypointCount = 0;
        float         pos[3]{};
        float         leashR = 0.0f, arriveR = 0.0f;
    };
    inline constexpr std::int32_t kDevRawPending = -1, kDevRawNotOurs = -2;

    // Posts ONE SetMoveOrder of exactly these fields on the follower's live dev claim (MAIN thread; nothing is filed, changed or retried).
    // The answer: kDevRawPending until the closure ran, then Harbinger's MoveOrderResult, or kDevRawNotOurs when the claim is not ours.
    std::shared_ptr<std::atomic<std::int32_t>> DevRawSetMoveOrder(RE::FormID a_follower, const DevRawOrder& a_order);
}
