#pragma once
// selftest/ArmCalc.h -- the PURE half of arm.search (TestsArmSearch.cpp; Docs/SELFTEST.md section 16). No engine type:
// tools/iaus_harness/probe_rows.cpp tables it. Times in seconds since the weapon lay on the ground, distances in units.
#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>

namespace MFO::SelfTest::ArmCalc {

    struct Look { float t = 0.0f, gap = 0.0f; };   // one look: his distance to the weapon

    // WHEN DID HE SET OFF FOR IT? The game's own choice cannot be read without a hook, so it is INFERRED from his feet: the start of the approach that
    // ends at the last look: he came kCloser nearer and never fell back by kBack after it. -1 = no such approach.
    inline constexpr float kCloser = 60.0f, kBack = 60.0f;
    struct Approach { float start = -1.0f, from = 0.0f, nearest = 0.0f; int turnedBack = 0; };
    [[nodiscard]] inline Approach ApproachOf(std::span<const Look> a_v) {
        Approach a;
        if (a_v.empty()) return a;
        float topT = a_v[0].t, top = a_v[0].gap, low = a_v[0].gap;
        a.nearest = a_v[0].gap;
        for (const Look& l : a_v) {
            a.nearest = std::min(a.nearest, l.gap);
            if (a.start < 0.0f) {
                if (l.gap >= top) { top = l.gap; topT = l.t; }
                else if (top - l.gap >= kCloser) { a.start = topT; a.from = top; low = l.gap; }
                continue;
            }
            low = std::min(low, l.gap);
            if (l.gap - low >= kBack) {   // he went away from it again
                a.start = -1.0f;
                ++a.turnedBack;
                top  = l.gap;
                topT = l.t;
            }
        }
        return a;
    }

    enum class Out : std::uint8_t { TookIt, SomeoneElse, WentNotTaken, NeverWent, Void };
    inline constexpr const char* kOutName[] = { "took-it", "someone-else-took-it", "went-but-did-not-take-it", "never-went", "void" };
    struct Facts {
        bool  valid = true;        // he lived, was in the fight and had no weapon when it was put down
        bool  took = false, other = false;
        Approach way;
    };
    [[nodiscard]] constexpr Out OutOf(const Facts& a_f) {
        if (a_f.took) return Out::TookIt;     // whatever else happened, this is an observation
        if (!a_f.valid) return Out::Void;
        if (a_f.other) return Out::SomeoneElse;
        return a_f.way.start >= 0.0f && a_f.way.nearest <= 160.0f ? Out::WentNotTaken : Out::NeverWent;
    }

    // An animation is SHOWN when his animation graph sent at least one event that is no footstep and no sound between reaching the weapon and having it.
    [[nodiscard]] constexpr bool IsNoise(std::string_view a_tag) {
        const auto starts = [&](std::string_view p) { return a_tag.size() >= p.size() && a_tag.substr(0, p.size()) == p; };
        return a_tag.empty() || starts("Foot") || starts("foot") || starts("Sound") || starts("sound") || starts("SoundPlay");
    }

    // ── arm.follower: WHICH of the two swords did he take? ──
    struct Sign {                  // what says that he took THIS sword
        bool used = false;         // he activated it
        bool moved = false;        // the container event named it, to him
        bool stamp = false;        // the sword in his pack carries its owner
        bool gone = false;         // it lies there no more (says nothing about who)
    };
    enum class Take : std::uint8_t { None, Unowned, Owned, Both, Unknown };
    inline constexpr const char* kTakeName[] = { "none", "unowned", "owned", "both", "unknown" };
    // a_has = he holds one of the two. A sword he has and nothing names is UNKNOWN, never "unowned".
    [[nodiscard]] constexpr Take TakeOf(bool a_has, const Sign& a_owned, const Sign& a_unowned) {
        const bool o = a_owned.used || a_owned.moved || a_owned.stamp || (a_has && a_owned.gone);
        const bool u = a_unowned.used || a_unowned.moved || (a_has && a_unowned.gone);
        if (o) return u ? Take::Both : Take::Owned;
        if (u) return Take::Unowned;
        return a_has ? Take::Unknown : Take::None;
    }
    [[nodiscard]] constexpr int OwnedTaken(Take a_t) { return a_t == Take::Owned || a_t == Take::Both ? 1 : a_t == Take::Unknown ? -1 : 0; }

    // A watch that ended early with nothing taken says nothing about him: it is asked again, never stored as "none".
    [[nodiscard]] constexpr bool CutShort(Take a_t, double a_watched, double a_whole) { return a_t == Take::None && a_watched < a_whole; }

    // ── THE STAND-IN'S END (Fixtures.cpp, one call per cleanup pass). He is a teammate; deleted with the flag on, the player's teammate count stays one too
    // high until the next load. So: delete only when his disabling has been seen long enough AND the flag reads false. A flag that was seen true went
    // false by our "dismiss" call. One never seen true proves nothing (the "true" call may still be queued): it is waited for until the bound.
    enum class Gone : std::uint8_t { Wait, Delete, Leave };
    [[nodiscard]] constexpr Gone StandInGoneOf(bool a_disabledLong, bool a_teammate, bool a_seenTeammate, bool a_atBound) {
        if (a_disabledLong && !a_teammate && (a_seenTeammate || a_atBound)) return Gone::Delete;
        return a_atBound ? Gone::Leave : Gone::Wait;   // Leave = not deleted, said loudly
    }

    // ── THE VERDICT of arm.follower. A teammate's theft is charged to the PLAYER, so a rise of his bounty fails the run however else it ended. ──
    // Bounty = crime gold over all factions; -1 = not read (never taken for a rise).
    [[nodiscard]] constexpr bool BountyRose(std::int64_t a_before, std::int64_t a_after) { return a_before >= 0 && a_after > a_before; }
    enum class FolEnd : std::uint8_t { Fail, Retry, Info };
    [[nodiscard]] constexpr FolEnd FolEndOf(bool a_rose, bool a_notJudged) { return a_rose ? FolEnd::Fail : a_notJudged ? FolEnd::Retry : FolEnd::Info; }

}
