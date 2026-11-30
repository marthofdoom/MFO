#pragma once
// iaus/SkillGrant.h -- IAUS SKILL GRANT: WHERE a follower's auto skill points (and, with bAutoPerks, his auto perk picks) go each level.
// Branch fix/progression-auto-skill, 2026-11-30. NOT gated on Sentient AI (marth 11-30: "via iaus even with sentient AI off").
//
// marth 2026-11-30 (verbatim):
//   "It would need to be better. 1 is good. But hybrids need relevant magic skill points, everyone needs crafting as a minor add, sneaking
//    classes need sneak, and pickpocket etc."
//   "mastered classes are a minor pull, and should be used to determine what the followers true path is. but the majority of the points go
//    into what he is trying to be each level"
//   "Class + what he uses"
//   (perks) "go ahead and have it trained by the same metrics as the skills via iaus"
//
// THE SHAPE (one scorer, considerations multiplied into blocks, every number in GrantTuning):
//   BASE (the majority, GrantTuning::equippedShare):
//     classes ON for him (the add-on active and a class equipped) -> his EQUIPPED class's fit (FitOf: weapons, armor, schools incl. a
//       hybrid's school parents, sneak / thief skills). The Progression tab's Melee / Ranged / Mage list is NOT read.
//     classes OFF for him -> the Progression tab class's list (SkillScale.cpp WeightsFor). No list = no grant.
//   Cons USE ("what he uses"): every base skill's fit x (1 + usePush x use), use in 0..1 from what he holds / wears / knows (UseOf).
//     Usage only PUSHES a skill the base already fits: the class decides fit.
//   Cons TRUE PATH: the fits of his MASTERED classes summed (his long-run direction, normalized to max 1); the base is leaned by
//     x (1 + truePathLean x path) and the sibling picks (1H / 2H, Heavy / Light) break near-ties by it.
//   MASTERED (minor, GrantTuning::masteredShare): the mastered classes' (minus the equipped one) fit, as its own small block.
//   CRAFTING (minor, GrantTuning::craftShare): EVERY follower, split over Smithing / Enchanting / Alchemy still under craftCeiling.
//   A block with nothing in it hands its share to the base (no mastered class, every crafting skill over the ceiling).
//
// PERKS (bAutoPerks, default OFF): PerkTreeOrder ranks the skill trees by the SAME weights; Verbs.cpp AllocateNextEligible walks it.
//
// PURE: standard headers only, no RE:: type (the iaus/Core.h rule), so tools/iaus_harness builds it with the host compiler. The engine side
// (progression/SkillScale.cpp GrantWeightsFor, MAIN thread) fills ClassRow / UseFacts / GrantIn from the class table and the actor.
// Nothing here is serialized: weights decide where FUTURE points go, placed points never move (PRGN v8 unchanged).
//
// EVERY NUMBER IN GrantTuning IS A LABELLED PLACEHOLDER (tools/iaus_sim has no progression model yet; no TuningFile rows).
// TO CHANGE: shares / units / pushes = GrantTuning; what a class row implies = FitOf; what usage reads = UseOf (+ the filler in SkillScale.cpp).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace MFO::Iaus::SkillGrant {

    // The 18 skills in the engine's ActorValue order: index = actor value - kFirstSkillAv (OneHanded 6 ... Enchanting 23).
    inline constexpr int kFirstSkillAv = 6;
    enum class Skill : std::uint8_t {
        OneHanded, TwoHanded, Archery, Block, Smithing, HeavyArmor, LightArmor, Pickpocket, Lockpicking, Sneak, Alchemy, Speech,
        Alteration, Conjuration, Destruction, Illusion, Restoration, Enchanting, kCount
    };
    inline constexpr std::size_t kSkills = static_cast<std::size_t>(Skill::kCount);
    static_assert(kSkills == 18, "18 skills");
    using Vec = std::array<float, kSkills>;
    [[nodiscard]] constexpr std::size_t I(Skill a_s) { return static_cast<std::size_t>(a_s); }

    [[nodiscard]] inline const char* SkillName(std::size_t a_i) {
        constexpr const char* n[] = { "OneHanded", "TwoHanded", "Archery", "Block", "Smithing", "HeavyArmor", "LightArmor", "Pickpocket",
                                      "Lockpicking", "Sneak", "Alchemy", "Speech", "Alteration", "Conjuration", "Destruction", "Illusion",
                                      "Restoration", "Enchanting" };
        static_assert(std::size(n) == kSkills, "SkillName out of step with Skill");
        return a_i < kSkills ? n[a_i] : "?";
    }

    // The five schools in skill order (Alteration .. Restoration = Skill::Alteration + i).
    inline constexpr std::size_t kGrantSchools = 5;
    [[nodiscard]] constexpr std::size_t SchoolSkill(std::size_t a_school) { return I(Skill::Alteration) + a_school; }

    // Class weapon bits: the SAME values as classes/Classes.h Weapon:: (SkillScale.cpp static_asserts each one).
    namespace Wpn {
        inline constexpr std::uint16_t kDagger = 1 << 0, kOneHand = 1 << 1, kTwoHand = 1 << 2, kBow = 1 << 3, kCrossbow = 1 << 4,
                                       kStaff = 1 << 5, kShield = 1 << 6, kUnrestricted = 1 << 15;
    }
    enum class Line : std::uint8_t { Melee, Ranged, Mage, Hybrid };        // = Classes::Line ordinals (static_asserted in the filler)
    enum class Root : std::uint8_t { None = 0, Melee = 1, Ranged = 2, Mage = 3 };   // = Classes::RootT1 values

    // One class, as the grant reads it. The simulator / harness writes any class by hand; the game fills it from the class table.
    struct ClassRow {
        bool          valid = false;
        Line          line = Line::Melee;
        Root          root = Root::None;
        std::uint16_t weapons = 0;      // Wpn:: bits
        bool          sneaks = false;   // Flag::kSneakAlways: a sneak class
        bool          dark = false;     // Classes::WantsDark without kSneakAlways (the Nightblade): a class that sneaks for light
        bool          steals = false;   // a default act.steal row
        bool          picksLocks = false;   // a default act.pick_locks row
        std::array<std::uint8_t, kGrantSchools> ownSchoolRows{};      // its declared cast rows per school (pendingRuling rows skipped)
        std::array<std::uint8_t, kGrantSchools> parentSchoolRows{};   // the same over the CASTING classes it is built from (a hybrid's school parent)
        bool          hybridParent = false;   // built from a HYBRID-line class (a direct parent): it inherits casting (FitOf, review F2)
    };

    // What he actually uses (the filler reads it on the main thread at grant time). Weapon kinds: 0 OneHanded, 1 TwoHanded, 2 Archery, 3 Block.
    struct UseFacts {
        std::array<bool, 4> equipped{};       // in a hand now (Block: a shield worn)
        std::array<bool, 4> carried{};        // in his inventory, not in a hand
        std::uint8_t        heavyWorn = 0;    // worn armor pieces by type (body / hands / feet / head)
        std::uint8_t        lightWorn = 0;
        std::array<std::uint8_t, kGrantSchools> spellsKnown{};   // known spells (type spell) per school
    };

    // ── THE TUNABLES (one table). EVERY value is a PLACEHOLDER (marth's words set the order of size, nothing is sim-derived). ──
    struct GrantTuning {
        // block shares (they sum to 1 with the base taking the rest)
        float masteredShare = 0.12f;   // PLACEHOLDER "mastered classes are a minor pull"
        float craftShare = 0.06f;      // PLACEHOLDER "everyone needs crafting as a minor add" (total over the three; 0 = off)
        float craftCeiling = 50.0f;    // PLACEHOLDER a crafting skill at or above this base takes no crafting share
        // FitOf units
        float weaponUnit = 2.0f;           // PLACEHOLDER a class weapon
        float backupWeaponUnit = 0.5f;     // PLACEHOLDER a Ranged-ROOT class's 1H (the archer set: Archer, Ranger, Witchhunter, Scout, Jaqspur): backup only
        float unrestrictedHybridUnit = 1.0f;   // PLACEHOLDER Dragonborn (no fixed root): each weapon kind
        float shieldUnit = 1.0f;           // PLACEHOLDER Block for a shield class
        float armorUnit = 1.0f;            // PLACEHOLDER armor (melee: Heavy + Light, the sibling pick keeps one; bow / dagger only: Light)
        float schoolUnitPerRow = 1.0f;     // PLACEHOLDER each own declared cast row of a school
        float parentSchoolUnitPerRow = 0.5f;   // PLACEHOLDER each cast row of a casting parent (a hybrid's school side)
        float casterFallbackSchoolUnit = 0.4f; // PLACEHOLDER a casting class with no declared school (T1 Mage, Dragonborn): each school, usage decides
        float hybridMagicFloor = 0.30f;    // PLACEHOLDER a Hybrid-line class's schools hold at least this share of its fit ("hybrids need relevant magic")
        float inheritedMagicShare = 0.25f; // PLACEHOLDER a NON-casting class built from hybrids (Jaqspur, Nightingale, Listener, Ebony Warrior): its
                                           // inherited schools hold exactly this share of its fit, so the weapon side stays its line (review F2)
        float sneakUnit = 1.0f;            // PLACEHOLDER Sneak for a sneak class
        float thiefSkillUnit = 0.75f;      // PLACEHOLDER Pickpocket and Lockpicking for a sneak class (and a steal / pick-locks row)
        float darkSneakUnit = 0.5f;        // PLACEHOLDER Sneak for a dark (light-only) class: the Nightblade
        // Cons USE
        float usePush = 1.0f;          // PLACEHOLDER a fully used fitted skill weighs x (1 + usePush)
        float useCarried = 0.5f;       // PLACEHOLDER a weapon kind carried but not in hand
        float spellsFullUse = 4.0f;    // PLACEHOLDER known spells of a school that count as full use
        // Cons TRUE PATH
        float truePathLean = 0.5f;     // PLACEHOLDER the base leans x (1 + lean x path) toward his mastered direction
        // sibling picks (1H / 2H, Heavy / Light): key = base skill + bonus x use + bonus x path; the higher keeps the share
        float siblingUseBonus = 15.0f;   // PLACEHOLDER skill points a fully used sibling is worth
        float siblingPathBonus = 5.0f;   // PLACEHOLDER skill points his true path is worth (a near-tie breaker)
    };
    inline constexpr GrantTuning kGrantTuning{};

    namespace detail {
        inline float Sum(const Vec& a_v) { float t = 0.0f; for (const float x : a_v) t += x; return t; }
        inline void Normalize(Vec& a_v) {
            const float t = Sum(a_v);
            if (!(t > 0.0f) || !std::isfinite(t)) { a_v.fill(0.0f); return; }
            for (float& x : a_v) x /= t;
        }
        inline void NormalizeMax(Vec& a_v) {
            float m = 0.0f;
            for (const float x : a_v) m = (std::max)(m, x);
            if (!(m > 0.0f)) { a_v.fill(0.0f); return; }
            for (float& x : a_v) x /= m;
        }
        inline float Clamp01(float a_x) { return std::isfinite(a_x) ? (std::min)(1.0f, (std::max)(0.0f, a_x)) : 0.0f; }
    }

    // What a class row implies (unnormalized; all zero = the row implies nothing). Pure.
    [[nodiscard]] inline Vec FitOf(const ClassRow& a_c, const GrantTuning& a_t = kGrantTuning) {
        Vec v{};
        if (!a_c.valid) return v;
        // A casting class casts; so does a class BUILT FROM a hybrid (marth 11-30, review F2 "Yes, hybrids": Jaqspur and Nightingale, and
        // by the same rule Listener and Ebony Warrior, take their hybrid parents' schools in the base). The filler collects those parents'
        // rows into parentSchoolRows for any such class; the hybrid magic FLOOR stays a Hybrid-line rule.
        const bool casting = a_c.line == Line::Mage || a_c.line == Line::Hybrid || a_c.hybridParent;
        bool melee = false, light = false;
        if (a_c.weapons & Wpn::kUnrestricted) {
            switch (a_c.line) {
            case Line::Melee:  v[I(Skill::OneHanded)] += a_t.weaponUnit; v[I(Skill::TwoHanded)] += a_t.weaponUnit; melee = true; break;
            case Line::Ranged: v[I(Skill::Archery)] += a_t.weaponUnit; light = true; break;
            case Line::Hybrid:   // Dragonborn: every weapon kind, no fixed side
                v[I(Skill::OneHanded)] += a_t.unrestrictedHybridUnit; v[I(Skill::TwoHanded)] += a_t.unrestrictedHybridUnit;
                v[I(Skill::Archery)] += a_t.unrestrictedHybridUnit; melee = true; break;
            case Line::Mage: break;   // T1 Mage: schools only
            }
        } else {
            if (a_c.weapons & Wpn::kOneHand) {
                if (a_c.root == Root::Ranged) { v[I(Skill::OneHanded)] += a_t.backupWeaponUnit; light = true; }   // the archer set's 1H is a backup: no melee armor
                else { v[I(Skill::OneHanded)] += a_t.weaponUnit; melee = true; }
            }
            if (a_c.weapons & Wpn::kTwoHand) { v[I(Skill::TwoHanded)] += a_t.weaponUnit; melee = true; }
            if ((a_c.weapons & Wpn::kDagger) && a_c.line != Line::Mage) { v[I(Skill::OneHanded)] += a_t.weaponUnit; light = true; }   // the thief's dagger
            if (a_c.weapons & (Wpn::kBow | Wpn::kCrossbow)) { v[I(Skill::Archery)] += a_t.weaponUnit; light = true; }
            if (a_c.weapons & Wpn::kShield) { v[I(Skill::Block)] += a_t.shieldUnit; melee = true; }
        }
        if (melee) { v[I(Skill::HeavyArmor)] += a_t.armorUnit; v[I(Skill::LightArmor)] += a_t.armorUnit; }
        else if (light) v[I(Skill::LightArmor)] += a_t.armorUnit;

        float magic = 0.0f;
        for (std::size_t s = 0; s < kGrantSchools; ++s) {
            float w = a_t.schoolUnitPerRow * static_cast<float>(a_c.ownSchoolRows[s]);
            if (casting) w += a_t.parentSchoolUnitPerRow * static_cast<float>(a_c.parentSchoolRows[s]);
            v[SchoolSkill(s)] += w;
            magic += w;
        }
        if (casting && !(magic > 0.0f)) {
            for (std::size_t s = 0; s < kGrantSchools; ++s) v[SchoolSkill(s)] += a_t.casterFallbackSchoolUnit;
            magic = a_t.casterFallbackSchoolUnit * static_cast<float>(kGrantSchools);
        }

        if (a_c.sneaks) {
            v[I(Skill::Sneak)] += a_t.sneakUnit;
            v[I(Skill::Pickpocket)] += a_t.thiefSkillUnit;
            v[I(Skill::Lockpicking)] += a_t.thiefSkillUnit;
        } else {
            if (a_c.dark) v[I(Skill::Sneak)] += a_t.darkSneakUnit;
            if (a_c.steals) v[I(Skill::Pickpocket)] += a_t.thiefSkillUnit;
            if (a_c.picksLocks) v[I(Skill::Lockpicking)] += a_t.thiefSkillUnit;
        }

        // "hybrids need relevant magic skill points": the schools hold at least hybridMagicFloor of a Hybrid-line fit. A class that only
        // INHERITS casting from hybrid parents (review F2) holds exactly inheritedMagicShare: its parents' rows add up over two or three
        // parents (an N-of unlock lists every candidate), so the raw sum would outweigh its own weapon side.
        const bool inheritedOnly = a_c.hybridParent && a_c.line != Line::Mage && a_c.line != Line::Hybrid;
        if ((a_c.line == Line::Hybrid || inheritedOnly) && magic > 0.0f) {
            const float total = detail::Sum(v), rest = total - magic;
            const float share = detail::Clamp01(inheritedOnly ? a_t.inheritedMagicShare : a_t.hybridMagicFloor);
            if (rest > 0.0f && share < 1.0f && (inheritedOnly || magic / total < share)) {   // inherited: 0 = none
                const float k = share * rest / ((1.0f - share) * magic);   // magic' / (rest + magic') = share
                for (std::size_t s = 0; s < kGrantSchools; ++s) v[SchoolSkill(s)] *= k;
            }
        }
        return v;
    }

    // Cons USE: 0..1 per skill. Pure.
    [[nodiscard]] inline Vec UseOf(const UseFacts& a_u, const GrantTuning& a_t = kGrantTuning) {
        Vec u{};
        constexpr Skill kWeapon[4] = { Skill::OneHanded, Skill::TwoHanded, Skill::Archery, Skill::Block };
        for (std::size_t k = 0; k < 4; ++k)
            u[I(kWeapon[k])] = a_u.equipped[k] ? 1.0f : (a_u.carried[k] ? detail::Clamp01(a_t.useCarried) : 0.0f);
        const float worn = static_cast<float>(a_u.heavyWorn) + static_cast<float>(a_u.lightWorn);
        if (worn > 0.0f) {
            u[I(Skill::HeavyArmor)] = static_cast<float>(a_u.heavyWorn) / worn;
            u[I(Skill::LightArmor)] = static_cast<float>(a_u.lightWorn) / worn;
        }
        const float full = (std::max)(1.0f, a_t.spellsFullUse);
        for (std::size_t s = 0; s < kGrantSchools; ++s) u[SchoolSkill(s)] = detail::Clamp01(static_cast<float>(a_u.spellsKnown[s]) / full);
        return u;
    }

    // The crafting skills in the scorer's crafting order (the craft share's walk, and the craft-point perk tail below).
    inline constexpr std::array<std::size_t, 3> kCraftSkills = { I(Skill::Smithing), I(Skill::Enchanting), I(Skill::Alchemy) };

    struct GrantIn {
        bool                  classesOn = false;   // his class tree is on (the add-on active AND a class equipped on him)
        ClassRow              equipped;            // classesOn: the equipped class
        std::vector<ClassRow> mastered;            // classesOn: every MASTERED class except the equipped one
        Vec                   list{};              // classes OFF: the Progression tab class's weights (WeightsFor); all zero = no list
        Vec                   skill{};             // his base skill values now (sibling picks, crafting ceiling)
        UseFacts              use;
    };

    struct GrantOut {
        Vec   w{};             // the grant weights, sum 1; all zero = no grant
        bool  any = false;
        Vec   base{}, path{}, use{};   // for the log: the base block (after use + lean, before shares), the true path, the use read
        float baseShare = 0.0f, masteredShare = 0.0f, craftShare = 0.0f;
        int   craftUnder = 0;
        bool  fromClass = false;   // the base is the equipped class (else the Progression list)
        std::size_t weaponPick = kSkills, armorPick = kSkills;   // the sibling kept (kSkills = no pick made)
    };

    namespace detail {
        // The sibling pick: the key = base skill + use + path bonuses; a tie keeps a_tieKeeps (OneHanded / LightArmor, the old rule).
        inline std::size_t PickSibling(const GrantIn& a_in, const Vec& a_use, const Vec& a_path, std::size_t a_a, std::size_t a_b, std::size_t a_tieKeeps,
                                       const GrantTuning& a_t) {
            auto key = [&](std::size_t s) { return a_in.skill[s] + a_t.siblingUseBonus * a_use[s] + a_t.siblingPathBonus * a_path[s]; };
            const float ka = key(a_a), kb = key(a_b);
            if (ka == kb) return a_tieKeeps;
            return ka > kb ? a_a : a_b;
        }
        inline void DropLoser(Vec& a_v, std::size_t a_a, std::size_t a_b, std::size_t a_keep) {
            if (a_keep >= kSkills) return;
            if (a_v[a_a] > 0.0f && a_v[a_b] > 0.0f) a_v[a_keep == a_a ? a_b : a_a] = 0.0f;
        }
    }

    // THE SCORER. Pure; the same inputs give the same weights (no clock, no random).
    [[nodiscard]] inline GrantOut Grant(const GrantIn& a_in, const GrantTuning& a_t = kGrantTuning) {
        GrantOut o;
        o.use = UseOf(a_in.use, a_t);

        // TRUE PATH: the fits of his mastered classes (GrantIn::mastered: the filler leaves the equipped one out, the base already is it).
        Vec masteredFit{};
        if (a_in.classesOn) {
            for (const auto& m : a_in.mastered) {
                Vec f = FitOf(m, a_t);
                detail::Normalize(f);
                for (std::size_t s = 0; s < kSkills; ++s) masteredFit[s] += f[s];
            }
        }
        o.path = masteredFit;
        detail::NormalizeMax(o.path);

        // BASE: the equipped class (classes ON) or the Progression list (classes OFF).
        Vec base{};
        if (a_in.classesOn) { base = FitOf(a_in.equipped, a_t); o.fromClass = true; }
        else base = a_in.list;
        for (float& x : base) if (!(x > 0.0f) || !std::isfinite(x)) x = 0.0f;
        if (!(detail::Sum(base) > 0.0f)) return o;   // no class fit and no list: nothing to grant (the caller logs it)
        detail::Normalize(base);
        for (std::size_t s = 0; s < kSkills; ++s)
            if (base[s] > 0.0f) base[s] *= (1.0f + (std::max)(0.0f, a_t.usePush) * o.use[s]) * (1.0f + (std::max)(0.0f, a_t.truePathLean) * o.path[s]);

        // SIBLING PICKS, once, applied to every block.
        constexpr std::size_t k1H = I(Skill::OneHanded), k2H = I(Skill::TwoHanded), kHv = I(Skill::HeavyArmor), kLt = I(Skill::LightArmor);
        auto both = [&](std::size_t a, std::size_t b) { return (base[a] > 0.0f && base[b] > 0.0f) || (masteredFit[a] > 0.0f && masteredFit[b] > 0.0f); };
        if (both(k1H, k2H)) o.weaponPick = detail::PickSibling(a_in, o.use, o.path, k1H, k2H, k1H, a_t);
        if (both(kHv, kLt)) o.armorPick = detail::PickSibling(a_in, o.use, o.path, kHv, kLt, kLt, a_t);
        detail::DropLoser(base, k1H, k2H, o.weaponPick);
        detail::DropLoser(base, kHv, kLt, o.armorPick);
        detail::DropLoser(masteredFit, k1H, k2H, o.weaponPick);
        detail::DropLoser(masteredFit, kHv, kLt, o.armorPick);
        detail::Normalize(base);
        detail::Normalize(masteredFit);
        o.base = base;

        // SHARES: a block with nothing in it hands its share to the base.
        for (const auto s : kCraftSkills) if (a_in.skill[s] < a_t.craftCeiling) ++o.craftUnder;
        o.craftShare    = o.craftUnder > 0 ? (std::min)(0.5f, detail::Clamp01(a_t.craftShare)) : 0.0f;
        o.masteredShare = detail::Sum(masteredFit) > 0.0f ? (std::min)(0.45f, detail::Clamp01(a_t.masteredShare)) : 0.0f;
        o.baseShare     = 1.0f - o.craftShare - o.masteredShare;   // the table keeps it the majority ("the majority of the points go into what he is trying to be")

        for (std::size_t s = 0; s < kSkills; ++s) o.w[s] = base[s] * o.baseShare + masteredFit[s] * o.masteredShare;
        if (o.craftUnder > 0)
            for (const auto s : kCraftSkills) if (a_in.skill[s] < a_t.craftCeiling) o.w[s] += o.craftShare / static_cast<float>(o.craftUnder);
        detail::Normalize(o.w);
        o.any = detail::Sum(o.w) > 0.0f;
        return o;
    }

    // THE PERK PICK ORDER (bAutoPerks): the skill trees by the SAME grant weights, highest first; a tie goes to the lower skill index. Only
    // skills the grant weighs are listed (a tree the grant gives nothing is never auto-picked into).
    [[nodiscard]] inline std::vector<std::size_t> PerkTreeOrder(const Vec& a_w) {
        std::vector<std::size_t> out;
        for (std::size_t s = 0; s < kSkills; ++s) if (a_w[s] > 0.0f) out.push_back(s);
        std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) { return a_w[a] > a_w[b]; });
        return out;
    }

    // THE CRAFT-POINT TAIL (review F3): the crafting trees the weights do NOT list (every one at or over craftCeiling takes no crafting
    // share, so PerkTreeOrder leaves it out), in kCraftSkills order. The perk pick walks it AFTER PerkTreeOrder and ONLY to spend a CRAFT
    // point (Verbs.cpp AllocateNextEligible): a craft point is SPENT on a crafting tree even when every crafting skill is at the
    // ceiling, never stranded; a general point never goes here (it waits for the trees the grant weighs).
    [[nodiscard]] inline std::vector<std::size_t> CraftPerkTail(const Vec& a_w) {
        std::vector<std::size_t> out;
        for (const auto s : kCraftSkills) if (!(a_w[s] > 0.0f)) out.push_back(s);
        return out;
    }

    // The log: "Archery 34% Alteration 21% ... | base class 82% mastered 12% craft 6% (3 under 50) | path Destruction".
    [[nodiscard]] inline std::string Explain(const GrantOut& a_o, std::size_t a_top = 8) {
        std::string s;
        const auto order = PerkTreeOrder(a_o.w);
        char buf[96];
        for (std::size_t i = 0; i < order.size() && i < a_top; ++i) {
            std::snprintf(buf, sizeof(buf), "%s%s %.0f%%", s.empty() ? "" : " ", SkillName(order[i]), 100.0 * static_cast<double>(a_o.w[order[i]]));
            s += buf;
        }
        std::snprintf(buf, sizeof(buf), " | base %s %.0f%% mastered %.0f%% craft %.0f%% (%d under)", a_o.fromClass ? "class" : "list",
                      100.0 * static_cast<double>(a_o.baseShare), 100.0 * static_cast<double>(a_o.masteredShare),
                      100.0 * static_cast<double>(a_o.craftShare), a_o.craftUnder);
        s += buf;
        std::size_t p = kSkills;
        for (std::size_t i = 0; i < kSkills; ++i) if (a_o.path[i] >= 1.0f) { p = i; break; }
        s += " | path ";
        s += p < kSkills ? SkillName(p) : "none";
        return s;
    }
}
