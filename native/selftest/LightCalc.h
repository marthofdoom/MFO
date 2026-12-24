#pragma once
// selftest/LightCalc.h -- the PURE half of light.point and [light-why] (TestsLight.cpp; Docs/SELFTEST.md section 16). No engine type:
// tools/iaus_harness/probe_rows.cpp tables it.
//
// THE FORMULA is the game's own, read in the disassembly of 1.6.1170 and 1.5.97 (section 16 names every address): the light at a point is
// 100 x (every light's share + the sun's ambient part + the sun's direct part x the image space's sunlight scale).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace MFO::SelfTest::LightCalc {

    enum class Array : std::uint8_t { Active, Shadow };   // the scene's two light arrays; the engine sums BOTH

    struct Lamp {
        float colour = 0.0f;    // diffuse r + g + b
        float fade = 0.0f;
        float radius = 0.0f;
        float dist = 0.0f;      // light to point
        bool  point = true;     // false: no falloff with distance
        Array array = Array::Active;
        bool  reaches = true;   // a shadow light counts only with a free line to the point; an active one always
    };
    struct Sun {
        float ambient = 0.0f;   // ambient r + g + b
        float direct = 0.0f;    // diffuse r + g + b, times its fade
        float scale = 1.0f;     // the image space's sunlight scale
        bool  counted = true;   // false: outdoors and something solid stands between the point and the sun
    };

    // One light's share (id 108292 / 101303).
    [[nodiscard]] inline float Share(const Lamp& a_l) {
        float part = 1.0f;
        if (a_l.point) {
            if (!(a_l.radius > 0.0f)) return 0.0f;
            const float x = std::min(1.0f, a_l.dist / a_l.radius);
            part = 1.0f - x * x;
        }
        return a_l.colour * a_l.fade * part / 3.0f;
    }
    // The level at the point (ids 106362 / 99725 and 39946 / 38900).
    [[nodiscard]] inline float Level(std::span<const Lamp> a_lamps, const Sun& a_sun) {
        float sum = 0.0f;
        for (const Lamp& l : a_lamps)
            if (l.array == Array::Active || l.reaches) sum += Share(l);
        return 100.0f * (sum + a_sun.ambient / 3.0f + (a_sun.counted ? a_sun.scale * a_sun.direct / 3.0f : 0.0f));
    }

    // TOLERANCE: 2 points of light or 5% of the game's value, whichever is more (a flickering flame moves between two frames).
    inline constexpr float kAbsTol = 2.0f, kRelTol = 0.05f;
    [[nodiscard]] inline bool Agree(float a_ours, float a_game) {
        return std::isfinite(a_ours) && std::isfinite(a_game) && std::fabs(a_ours - a_game) <= std::max(kAbsTol, kRelTol * std::fabs(a_game));
    }

    // When they do not agree: is there ANY choice of "this shadow light reaches him" / "the sun reaches him" that gives the game's value? Then the
    // formula holds and only our line test differs from the game's. More than kMaxChoice shadow lights in reach are not searched (false).
    inline constexpr std::size_t kMaxChoice = 8;
    [[nodiscard]] inline bool SomeLineTestAgrees(std::span<const Lamp> a_lamps, const Sun& a_sun, float a_game) {
        float       rest = 0.0f, opt[kMaxChoice + 1] = {};
        std::size_t n = 0;
        for (const Lamp& l : a_lamps) {
            const float v = 100.0f * Share(l);
            if (l.array == Array::Active) { rest += v; continue; }
            if (!(v > 0.0f)) continue;
            if (n >= kMaxChoice) return false;
            opt[n++] = v;
        }
        rest += 100.0f * a_sun.ambient / 3.0f;
        opt[n++] = 100.0f * a_sun.scale * a_sun.direct / 3.0f;
        for (std::uint32_t mask = 0; mask < (1u << n); ++mask) {
            float v = rest;
            for (std::size_t i = 0; i < n; ++i)
                if (mask & (1u << i)) v += opt[i];
            if (Agree(v, a_game)) return true;
        }
        return false;
    }

    // THE VERDICT over the samples. A sample is TELLING when a lamp gives at least 5 points: a place with none only tests the sun's part.
    inline constexpr int   kSamples = 100, kFewest = 60;
    inline constexpr float kTelling = 5.0f, kNeed = 0.95f;
    struct Tally { int n = 0, agree = 0, lineOnly = 0, telling = 0, tellingAgree = 0; };
    inline void Count(Tally& a_t, bool a_agree, bool a_lineOnly, bool a_telling) {
        ++a_t.n;
        a_t.agree += a_agree ? 1 : 0;
        a_t.lineOnly += !a_agree && a_lineOnly ? 1 : 0;
        a_t.telling += a_telling ? 1 : 0;
        a_t.tellingAgree += a_telling && a_agree ? 1 : 0;
    }
    enum class End : std::uint8_t { Few, Holds, LineTest, Wrong };
    [[nodiscard]] inline End Judge(const Tally& a_t) {
        if (a_t.n < kFewest) return End::Few;
        const float n = static_cast<float>(a_t.n);
        if (static_cast<float>(a_t.agree) >= kNeed * n) return End::Holds;
        if (static_cast<float>(a_t.agree + a_t.lineOnly) >= kNeed * n) return End::LineTest;
        return End::Wrong;
    }

    // ── [light-why]: which of the plan's four causes stops this light spell for this recipient (iaus-five plan, section 1.1) ──
    enum Cause : unsigned { kD1 = 1u, kD2 = 2u, kD3 = 4u, kD4 = 8u, kOther = 16u };
    struct WhyIn {
        bool self = false;          // the recipient is the caster himself
        bool selfDelivery = false;  // the spell's delivery is Self
        bool aimed = false;         // aimed or location: no claim road for a light
        bool controller = false;    // the caster has a combat controller now
        bool served = false;        // the road takes the spell to THIS recipient now
        bool asked = false;         // the answer IAUS uses for every ally: the road's answer for the player
        bool bookLight = false;     // the book marks the spell as a light
    };
    [[nodiscard]] inline unsigned Why(const WhyIn& a_i) {
        unsigned w = 0;
        if (a_i.aimed) w |= kD4;
        if (!a_i.self && a_i.selfDelivery && !a_i.aimed) {
            if (!a_i.served) w |= a_i.controller ? kOther : kD1;
            if (a_i.asked != a_i.served) w |= kD3;
        }
        if (!a_i.bookLight) w |= kD2;
        return w;
    }

}
