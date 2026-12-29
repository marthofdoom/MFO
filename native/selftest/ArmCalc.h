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

    // ── THE WAY BACK of a weapon put into the MFO chest for the run (Fixtures.cpp "stow"). Seconds. ──
    inline constexpr double kStowSettle = 2.0;   // nothing is judged before: a move asked a moment ago has not landed
    inline constexpr double kStowResend = 4.0;   // asked again after
    inline constexpr double kStowGiveUp = 20.0;
    enum class Stow : std::uint8_t { Wait, Send, Done, GiveUp };
    struct StowIn { int before = 0, now = 0, inChest = 0; double waited = 0.0, sinceSent = -1.0; };   // sinceSent < 0 = not asked yet
    struct StowStep { Stow s = Stow::Wait; int n = 0; };
    [[nodiscard]] constexpr StowStep JudgeStow(const StowIn& a_in) {
        if (a_in.waited < kStowSettle) return {};
        const int missing = a_in.before - a_in.now;
        if (missing <= 0) return { Stow::Done, 0 };
        if (a_in.waited >= kStowGiveUp) return { Stow::GiveUp, 0 };
        if (a_in.inChest > 0 && (a_in.sinceSent < 0.0 || a_in.sinceSent >= kStowResend)) return { Stow::Send, std::min(missing, a_in.inChest) };
        return {};
    }

}
