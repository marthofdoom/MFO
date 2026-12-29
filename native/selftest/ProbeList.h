#pragma once
// selftest/ProbeList.h -- the tests of the iaus-five plan's measuring slices (Docs/SELFTEST.md section 16). Each runs once, needs under three
// minutes and is picked before everything that repeats, so one short session has them all. PURE. TO ADD ONE: a name here.
#include <string_view>

namespace MFO::SelfTest::ProbeCalc {

    inline constexpr std::string_view kProbes[] = { "light.point", "area.census", "area.live", "arm.search", "arm.follower" };
    [[nodiscard]] constexpr bool IsProbe(std::string_view a_id) {
        for (const auto p : kProbes)
            if (p == a_id) return true;
        return false;
    }

}
