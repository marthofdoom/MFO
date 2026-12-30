#pragma once
// DEV BUILDS ONLY (CMake MFO_DEV_SELFTEST): the claims of foe.probe (selftest/FoeProbe.cpp) on THE FOE A SELF-TEST SPAWNED, and on nobody
// else: the calls take no actor, he is the one DevFoeOpen was given, and each filing asks IsRunSpawn again. ONE place files the claims and ONE
// call releases them all; after that call nothing is filed until the next DevFoeOpen. The follower is moved by MFO's own roads only.
// Rules: native/selftest/FoeProbeCalc.h (Claims, ReleaseAll). ANY THREAD (Harbinger's calls are enqueues; one leaf lock of its own).
#ifndef MFO_DEV_SELFTEST
#error "apmf/DevFoe.h is for dev builds only (CMake -DMFO_DEV_SELFTEST=ON)"
#endif
#include "PCH.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace MFO::APMFBridge {

    // Opens the run's ledger for this one actor. He must be a spawn of a running self-test. "" = open, else why not.
    std::string DevFoeOpen(RE::FormID a_foe);

    // Each files one claim or move; "" = taken, else Harbinger's own reason (nothing was filed).
    std::string DevFoePin(RE::FormID a_target);                              // ch.20
    std::string DevFoeStand(const RE::NiPoint3& a_point, float a_radius);    // ch.24 strict: go there and stand; again = another point
    std::string DevFoeGuard(float a_sec, std::uint32_t& a_handle);           // ch.31 kCombatMove_Block
    std::string DevFoePower(RE::FormID a_target, std::uint32_t& a_handle);   // ch.31 kCombatMove_PowerAttack, once
    void        DevFoeLower();                                               // ends the guard now

    // What became of a move (GetCombatMoveState). permanent: asking again cannot help, with any foe.
    struct DevMove {
        bool        live = false, refused = false, over = false, permanent = false;   // none set: not run yet
        const char* why = "";
    };
    DevMove     DevFoeMove(std::uint32_t a_handle);
    bool        DevFoePinLive(std::uint32_t& a_endReason);   // false + reason (ClaimEndReason) = it ended; false + 0 = gone, or not engaged yet (a frame)
    const char* DevFoeStandState(bool& a_there);             // the ch.24 state by name

    // EVERY way out calls this. Returns how many claims stood.
    std::size_t DevFoeReleaseAll(const char* a_why);
}
