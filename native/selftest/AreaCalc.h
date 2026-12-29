#pragma once
// selftest/AreaCalc.h -- the PURE half of area.census, area.live and [use-kinds] (TestsArea.cpp; Docs/SELFTEST.md section 16). No engine type:
// tools/iaus_harness/probe_rows.cpp tables it. Everything is decided from a spell's RECORDS, never from a list of names.
// TO ADD A KIND of use: a Use, its name in kUseName and its line in UseOf.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace MFO::SelfTest::AreaCalc {

    // Does the area move with its caster, stay where it was cast, or is it over at once? Unknown always has a reason.
    enum class Kind : std::uint8_t { None, Follows, Fixed, Instant, Unknown };
    inline constexpr const char* kKindName[] = { "none", "follows", "fixed", "instant", "unknown" };

    struct Fx {                       // one effect, distances in game units
        bool  cloak = false;          // archetype Cloak
        bool  script = false;         // archetype Script
        bool  spawnsHazard = false;   // archetype SpawnHazard ...
        bool  hazardRead = false;     // ... and its hazard record is there
        bool  barrier = false;        // its projectile is a wall
        bool  groundHazard = false;   // an impact hazard that drops to the ground, or a hazard its explosion places
        bool  explosion = false;      // an explosion that carries damage or an enchantment
        float area = 0.0f;            // the effect's own area
        float cloakReach = 0.0f;      // a cloak's magnitude as feet: the engine's reach (READ 1.6.1170, CloakEffect update 0x5B5670: magnitude x 21.33)
        float hazardRadius = 0.0f, explosionRadius = 0.0f;
        float duration = 0.0f;        // seconds
        float hazardLife = 0.0f;      // seconds, 0 = none of its own
        bool  hazardInherits = false; // the hazard lasts as long as the effect
    };
    struct SpellIn {
        bool self = false;            // delivery Self
        bool stream = false;          // concentration
        bool rune = false;            // a placed trap (SpellShape::Rune)
    };
    struct Answer {
        Kind        kind = Kind::None;
        const char* why = "";
        float       radius = 0.0f, duration = 0.0f;
    };

    [[nodiscard]] inline Answer OfEffect(const SpellIn& a_s, const Fx& a_f) {
        if (a_f.cloak) {
            const float r = a_f.cloakReach > 0.0f ? a_f.cloakReach : a_f.area;   // the engine reaches by the magnitude, not by the area
            return r > 0.0f ? Answer{ Kind::Follows, "cloak", r, a_f.duration } : Answer{ Kind::Unknown, "cloak-without-a-radius", 0.0f, a_f.duration };
        }
        const float life = a_f.hazardInherits || !(a_f.hazardLife > 0.0f) ? a_f.duration : a_f.hazardLife;
        const float wide = a_f.hazardRadius > 0.0f ? a_f.hazardRadius : a_f.area;
        if (a_f.spawnsHazard) {
            if (!a_f.hazardRead) return { Kind::Unknown, "spawned-hazard-record-missing", a_f.area, a_f.duration };
            return wide > 0.0f ? Answer{ Kind::Fixed, "spawned-hazard", wide, life } : Answer{ Kind::Unknown, "hazard-without-a-radius", 0.0f, life };
        }
        if (a_f.groundHazard) return { Kind::Fixed, a_f.barrier ? "wall" : "hazard-where-it-lands", wide, life };
        if (a_f.barrier) return { Kind::Unknown, "wall-without-a-ground-hazard", a_f.area, a_f.duration };
        const float blast = a_f.explosion ? std::max(a_f.area, a_f.explosionRadius) : a_f.area;
        if (a_s.rune) return blast > 0.0f ? Answer{ Kind::Fixed, "rune-until-touched", blast, 0.0f } : Answer{ Kind::Unknown, "rune-without-a-radius", 0.0f, 0.0f };
        if (!(blast > 0.0f)) return {};
        if (a_f.script) return { Kind::Unknown, "a-script-decides", blast, a_f.duration };
        if (a_s.self && a_s.stream) return { Kind::Follows, "self-stream", blast, 0.0f };
        return { Kind::Instant, "burst", blast, 0.0f };
    }

    // The whole spell: a lasting area outranks a burst; two lasting kinds in one spell are a named unknown; the widest of the winning kind is given.
    [[nodiscard]] inline Answer OfSpell(const SpellIn& a_s, std::span<const Fx> a_fx) {
        Answer best[5];
        for (const Fx& f : a_fx) {
            const Answer a = OfEffect(a_s, f);
            Answer&      b = best[static_cast<std::size_t>(a.kind)];
            if (b.kind == Kind::None || a.radius > b.radius) b = a;
        }
        const auto at = [&](Kind k) -> const Answer& { return best[static_cast<std::size_t>(k)]; };
        if (at(Kind::Follows).kind == Kind::Follows && at(Kind::Fixed).kind == Kind::Fixed)
            return { Kind::Unknown, "both-follows-and-fixed", std::max(at(Kind::Follows).radius, at(Kind::Fixed).radius), at(Kind::Fixed).duration };
        for (const Kind k : { Kind::Follows, Kind::Fixed, Kind::Unknown, Kind::Instant })
            if (at(k).kind == k) return at(k);
        return {};
    }

    // ── THE LIVE CHECK: did the area do what its records say? ──
    struct Trace {
        bool  seen = false;           // the area was found in the world
        float casterMoved = 0.0f;     // the farthest he was from the place he cast at
        float areaMoved = 0.0f;       // the farthest the area was from where it was first seen
    };
    enum class Live : std::uint8_t { NotSeen, NotTested, Confirmed, Contradicted };
    inline constexpr float kWalked = 200.0f;   // he must have walked this far
    inline constexpr float kStill = 40.0f;     // an area that moved less stayed
    [[nodiscard]] inline Live JudgeLive(Kind a_said, const Trace& a_t) {
        if (!a_t.seen) return Live::NotSeen;
        if (a_t.casterMoved < kWalked) return Live::NotTested;
        const bool stayed = a_t.areaMoved < kStill, went = a_t.areaMoved >= 0.5f * a_t.casterMoved;
        if (a_said == Kind::Fixed) return stayed ? Live::Confirmed : Live::Contradicted;
        if (a_said == Kind::Follows) return went ? Live::Confirmed : Live::Contradicted;
        return Live::NotTested;
    }

    // Seconds a placed area has left: its own lifetime, else the records' duration, less its age. 0 = over.
    [[nodiscard]] inline float SecondsLeft(float a_lifetime, float a_recordSec, float a_age) {
        return std::max(0.0f, (a_lifetime > 0.0f ? a_lifetime : a_recordSec) - a_age);
    }

    // ── FOLLOWING THE CIRCLE TO ITS END. Never guessed: an area that is lost from sight is not "gone". ──
    inline constexpr double kFollowSec = 90.0;     // watched this long, it is said to have stayed
    inline constexpr float  kExpirySlack = 1.5f;   // a reference that no longer resolves was over when its age had reached its life less this
    enum class End : std::uint8_t { Standing, Gone, Lost, Never };
    struct Sight {
        bool   resolves = false, off = false, attached = false;   // off = deleted or disabled; attached = its cell is
        float  lastAge = 0.0f, life = 0.0f;                       // the age last read; its lifetime
        double watched = 0.0;
    };
    [[nodiscard]] constexpr End EndOf(const Sight& a_s) {
        if (!a_s.resolves) return a_s.life > 0.0f && a_s.lastAge >= a_s.life - kExpirySlack ? End::Gone : End::Lost;
        if (a_s.off) return End::Gone;
        if (!a_s.attached) return End::Lost;
        return a_s.watched >= kFollowSec ? End::Never : End::Standing;
    }

    // HOW OFTEN DID HE CAST IT? Every new circle of his is kept (the first is the test's own cast); the engine's cast events are a second
    // count, and either alone can miss one.
    struct Circles {
        std::vector<std::uint32_t> ids;
        bool Add(std::uint32_t a_id) {   // true = not seen before
            if (std::find(ids.begin(), ids.end(), a_id) != ids.end()) return false;
            ids.push_back(a_id);
            return true;
        }
        [[nodiscard]] int Further() const { return ids.empty() ? 0 : static_cast<int>(ids.size()) - 1; }
    };
    [[nodiscard]] constexpr int Casts(int a_events, int a_furtherCircles) { return std::max(a_events, a_furtherCircles); }

    // ── [use-kinds]: what an Alteration effect is for ──
    // The ordinals are the game's (TestsArea.cpp asserts each against the CommonLib enumerations).
    namespace Arch { enum : int { kValue = 0, kDualValue = 5, kLight = 12, kDarkness = 13, kNightEye = 14, kDetectLife = 19, kTelekinesis = 20, kParalysis = 21,
                                  kValueAndParts = 31, kPeakValue = 34, kSlowTime = 37 }; }
    namespace Av { enum : int { kSpeedMult = 30, kDamageResist = 39, kPoisonResist = 40, kResistDisease = 45, kNightEye = 55, kWaterBreathing = 57, kWaterWalking = 58 }; }
    enum class Use : std::uint8_t { Armor, Resist, Detect, Water, Light, Dark, Slow, Paralyse, Telekinesis, Rest };
    inline constexpr const char* kUseName[] = { "armor", "resist", "detect", "water", "light", "dark", "slow", "paralyse", "telekinesis", "rest" };
    [[nodiscard]] constexpr Use UseOf(int a_archetype, int a_av, bool a_harms) {
        switch (a_archetype) {
        case Arch::kLight: return Use::Light;
        case Arch::kNightEye: return Use::Light;   // sees in the dark: the same need
        case Arch::kDarkness: return Use::Dark;
        case Arch::kDetectLife: return Use::Detect;
        case Arch::kTelekinesis: return Use::Telekinesis;
        case Arch::kParalysis: return Use::Paralyse;
        case Arch::kSlowTime: return Use::Slow;
        case Arch::kValue: case Arch::kDualValue: case Arch::kValueAndParts: case Arch::kPeakValue: break;
        default: return Use::Rest;
        }
        if (a_harms) return a_av == Av::kSpeedMult ? Use::Slow : Use::Rest;
        if (a_av == Av::kDamageResist) return Use::Armor;
        if (a_av >= Av::kPoisonResist && a_av <= Av::kResistDisease) return Use::Resist;
        if (a_av == Av::kWaterBreathing || a_av == Av::kWaterWalking) return Use::Water;
        if (a_av == Av::kNightEye) return Use::Light;
        return Use::Rest;
    }

}
