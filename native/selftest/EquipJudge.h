#pragma once
// selftest/EquipJudge.h -- the PURE judging rules of strict.deny_staff and strict.bow_quiver (TestsEquip.cpp). No engine type, no
// MFO type: the Harbinger lines they read and the counters in, a verdict out. Harness-tabled (tools/iaus_harness/harness.cpp) on lines of
// the 12-22 Deck APMF.log. Spec: Harbinger's bow-ammo / denied-staff self-test spec as corrected by its review F1 (FAIL first, then
// RETRY, then PASS; both tests reach FAIL on a Harbinger without the two fixes).
#include <format>
#include <string>
#include <string_view>

#include "selftest/StrictJudge.h"   // LogLines: every part on ONE line

namespace MFO::SelfTest::EquipJudge {

    enum class V { Pass, Fail, Retry };
    struct Out { V v = V::Retry; const char* why = ""; };

    // ── strict.deny_staff ───────────────────────────────────────────────────────
    struct StaffLog { int denies = 0, loops = 0, asked = 0; };
    // a_him / a_staff: 8 hex digits, upper case.
    inline StaffLog ReadStaffLog(std::string_view a_log, const std::string& a_him, const std::string& a_staff) {
        StaffLog out;
        const std::string obs = "[apmf][equip-obs] actor=" + a_him, item = "item=" + a_staff;
        out.denies = Judge::LogLines(a_log, { obs, item, "path=CombatNode", "verdict=deny" });
        const std::string loop = "[equip sink] LOOP 0x" + a_him;
        out.loops = Judge::LogLines(a_log, { loop });
        const std::string seat = "[equipauth 0x0F] 0x" + a_him, st = "CheckShouldEquip Staff item=0x" + a_staff;
        out.asked = Judge::LogLines(a_log, { seat, st, "on the item deny list", "asked before the engine" });
        return out;
    }
    struct StaffFacts {
        bool     logRead = false;
        bool     absent = false;      // Harbinger's "the staff deny at selection is ABSENT" install line
        StaffLog log{};
        float    staffSec = 0.0f;     // in either hand
        int      attacks = 0;
        float    combatSec = 0.0f, reachSec = 0.0f;
        float    heldAfterFlip = 0.0f;   // leg B: how long after the flip the staff was last seen in a hand
        bool     heldBefore = false;     // leg B: the allowed staff was in a hand before the flip
    };
    inline constexpr float kStaffCombatSec = 15.0f;
    inline constexpr int   kStaffAttacks = 5;
    inline constexpr float kStaffOutSec = 3.0f;
    // Leg A: the staff denied from the start.
    constexpr Out StaffLegA(const StaffFacts& f) {
        if (f.absent) return { V::Fail, "Harbinger says the staff deny at selection is ABSENT" };
        if (f.log.denies >= 2) return { V::Fail, "the combat AI's equip of the denied staff was refused at the sink again and again" };
        if (f.log.loops > 0) return { V::Fail, "Harbinger's equip sink reports a LOOP on him" };
        if (f.staffSec > 0.0f) return { V::Fail, "the denied staff was in his hand" };
        if (f.combatSec >= kStaffCombatSec && f.reachSec >= kStaffCombatSec && f.attacks < kStaffAttacks) return { V::Fail, "he hardly attacked with the foe in reach" };
        if (f.combatSec < kStaffCombatSec) return { V::Retry, "too little live combat" };
        if (f.logRead && f.log.asked == 0) return { V::Retry, "the AI never offered the staff (no 0x0F refusal line)" };
        if (f.attacks < kStaffAttacks) return { V::Retry, "the foe was not in reach long enough" };
        if (f.log.denies > 0) return { V::Retry, "one sink refusal: neither clean nor a loop" };
        return { V::Pass, "" };
    }
    // Leg B: the staff declared first, denied from the flip on (the log is read from the flip).
    constexpr Out StaffLegB(const StaffFacts& f) {
        if (f.absent) return { V::Fail, "Harbinger says the staff deny at selection is ABSENT" };
        if (f.log.denies >= 2) return { V::Fail, "two or more sink refusals of the staff after the flip" };
        if (f.log.loops > 0) return { V::Fail, "Harbinger's equip sink reports a LOOP on him after the flip" };
        if (f.heldAfterFlip > kStaffOutSec) return { V::Fail, "the staff was still in his hand 3 s after the deny" };
        if (!f.heldBefore) return { V::Retry, "the allowed staff was never in his hand before the flip" };
        if (f.combatSec < kStaffCombatSec) return { V::Retry, "too little live combat after the flip" };
        return { V::Pass, "" };
    }

    // ── strict.bow_quiver ───────────────────────────────────────────────────────
    inline constexpr int kNoEquipLine = -1, kNoCountField = 0;
    // The count of the LAST ch.17 equip line for the arrows on him: kNoEquipLine, kNoCountField (a Harbinger that writes none), or n.
    inline int ReadArrowCount(std::string_view a_log, const std::string& a_him, const std::string& a_arrow) {
        const std::string who = "[apmf][equip-auth] actor=0x" + a_him, what = "-> equip 0x" + a_arrow;
        int out = kNoEquipLine;
        for (std::size_t at = 0; at < a_log.size();) {
            auto end = a_log.find('\n', at);
            if (end == std::string_view::npos) end = a_log.size();
            const auto line = a_log.substr(at, end - at);
            at = end + 1;
            if (line.find(who) == std::string_view::npos || line.find(what) == std::string_view::npos) continue;
            out = kNoCountField;
            if (const auto c = line.rfind(" count="); c != std::string_view::npos) {
                int n = 0;
                for (std::size_t i = c + 7; i < line.size() && line[i] >= '0' && line[i] <= '9'; ++i) n = n * 10 + (line[i] - '0');
                out = n;
            }
        }
        return out;
    }
    struct BowFacts {
        bool  logRead = false;
        int   count = kNoEquipLine;
        int   carried = 0;            // his arrows of that kind when they were declared
        int   releases = 0;
        float longestGap = 0.0f;      // between releases, on clear-lane time
        float laneSec = 0.0f, legSec = 0.0f, badFoeSec = 0.0f;   // badFoeSec: the foe dead or closer than 250 units
    };
    inline constexpr float kBowLaneNeed = 20.0f, kBowGapMost = 12.0f, kBowLaneShare = 0.8f;
    inline constexpr int   kBowReleases = 4;
    constexpr Out BowLeg(const BowFacts& f) {
        // He cannot release more arrows than were there.
        const int need = f.carried > 0 && f.carried < kBowReleases ? f.carried : kBowReleases;
        if (f.logRead && f.carried > 1 && (f.count == kNoCountField || f.count == 1))
            return { V::Fail, "Harbinger equipped the arrows with no count or a count of 1 while he carried more" };
        if (f.laneSec >= kBowLaneNeed && (f.releases < need || f.longestGap > kBowGapMost))
            return { V::Fail, "with a clear lane he stopped shooting (the plan's passive probe is the next step)" };
        if (f.legSec > 0.0f && f.badFoeSec >= 0.5f * f.legSec) return { V::Retry, "the foe was dead or on top of him for half the leg" };
        if (f.laneSec < kBowLaneShare * f.legSec) return { V::Retry, "the lane to the foe was clear for under 80% of the leg" };
        // No equip line = the engine had put them on already. Two shots from more than one arrow show the stack was worn:
        // the count clause has nothing to read and is skipped.
        if (f.logRead && f.count == kNoEquipLine && !(f.releases >= 2 && f.carried > 1))
            return { V::Retry, "no ch.17 equip line for the arrows (already worn)" };
        if (f.releases < need || f.longestGap > kBowGapMost) return { V::Retry, "too little clear lane to judge the shooting" };
        return { V::Pass, "" };
    }

}
