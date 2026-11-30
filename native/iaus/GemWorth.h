#pragma once
// iaus/GemWorth.h -- IAUS GEM CHOICE: which loose MEO gem a follower sockets into an empty slot of his worn gear, and when a loose gem
// is worth swapping in for a socketed one (branch fix/gem-picker).
//
// marth 2026-10-18 (card): "gem preference is too strong towards something, and should look at gambits to help decide, and more strongly
// prefer elemental damage, or even notice weaknesses and accommodate". marth 2026-11-30: "Any decision making like gems or equipment ... can
// be made via iaus even with sentient AI off." marth 2026-11-30 (damage gems): "a follower can pick a favorite, for example a mage who
// specializes in fire may want a fire on his knife as well, or may still be partial to fire in a hybrid or melee role if he has that class
// equipped. But we would only want it to change for undead, or immunities. We dont expect them to carry a gem catalog, but to loot and keep
// the best options equipped long term". So damage gems follow ONE stable FAVORITE ELEMENT (GemOwner::favoriteElement, from his own gambit
// rows, the equipped class's rows included), not foe weaknesses and not "highest damage wins"; only the holy lean (undead) moves him off
// it, and only while the undead context holds (an undead-lair location or a recent undead fight, marth 11-30). An IMMUNITY input is not
// built (no out-of-combat foe memory exists; Docs/REVIEW-BACKLOG.md). This is an IAUS scorer that needs no IAUS runtime: it runs whenever
// MEO answers ABI v4 (review F3, coordinator 11-30: not gated on bIausAvailable, never on the per-follower Sentient AI bit), called by BOTH
// roads of MEOBridge.cpp ReconcileLooseGems (the empty-socket pick and the swap-up). Below MEO ABI v4 (no gem theme) the pass keeps the
// old text heuristic (MEOBridge.cpp GemBonus).
//
// PURE: standard headers only, no RE:: type (the iaus/Core.h rule), so tools/iaus_harness builds it with the host compiler. MEOBridge.cpp
// fills GemFacts from MEO's catalog answer (GetGemTheme through GemThemeOf) and GemOwner from GemReconcilePrefs (the worker's answers).
//
// THE SCORE (relevance units, higher = better), as IAUS considerations over one class row:
//   class row    the gem family's utility for this owner (GemTuning rows below; the direction / theme considerations pick the row);
//   + sub-order  x subStep (perk ranks of a skill gem, Health > Stamina > ... of an armor attribute gem; clamp 0..9);
//   + level      x levelStep (1..5, the cross-family value scale; raw magnitudes are not comparable across families);
//   + leans      weapon-domain gems only: his favorite element, the holy lean (only in the undead context: an undead-lair location or a
//                recent fight with undead, UndeadContext).
// A support gem scores 0 of its own (its link value is the caller's, GemTuning::linkStep). An inactive gem scores `inert`.
//
// EVERY NUMBER IN GemTuning IS A LABELLED PLACEHOLDER (the sim does not model gems; nothing here is sim-derived). To retune, edit the row;
// to add a gem kind, add a row and one branch in GemClassRow; to add an owner input, add a GemOwner field and one consideration term.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace MFO::Iaus {

    // MEO's catalog taxonomy as numbers (MEO_API.h kTheme_* / kGemClass_*; frozen by MEO's ABI). MEOBridge.cpp static_asserts they match.
    // Any value not listed here reads as "other".
    namespace GemTheme {
        inline constexpr std::uint8_t Fire = 0, Frost = 1, Shock = 2, Arcane = 3, Drain = 4, Martial = 5, Roguish = 6, Holy = 7, Utility = 8;
    }
    namespace GemClass {
        inline constexpr std::uint8_t Skill = 0, Linear = 1, Resist = 2, Binary = 3, Absorb = 4, Control = 5, Stagger = 6, SoulTrap = 7,
                                      Support = 8, Other = 9;
    }
    // Element bits (MEO_API.h kElement_*): Fire/Frost/Shock themes set their bit, Chaos sets all three. Element index e = bit (1 << e).
    inline constexpr int kGemElements = 3;
    inline constexpr std::int8_t kGemElementNone = -1, kGemElementFire = 0, kGemElementFrost = 1, kGemElementShock = 2;

    // Skill bit i = skill (RE::ActorValue kOneHanded + i), 18 skills; bit 18 = Unarmed (MEOBridge.h kGemSkillUnarmed, same value).
    inline constexpr std::uint32_t kGemSkillBitUnarmed = 1u << 18;
    inline constexpr int kGemSkillHeavyArmor = 5, kGemSkillLightArmor = 6;   // skill indices (bit = 1 << index)

    struct GemTuning {
        // CLASS ROWS (PLACEHOLDERS, relevance units). Order is the design: first Health > a used combat skill > an armor skill on the
        // direction > a weapon elemental > other weapon damage / absorb / own-theme armor attribute > a reused skill record > resist ...
        float firstHealth     = 5.0f;   // Fortify Health while no OTHER Health gem is socketed (marth 2026-10-12 ruling 3)
        float combatSkill     = 4.0f;   // a Skill gem on his direction: weapon / Block / Sneak / Unarmed / school (perk direction, F3)
        float armorSkill      = 3.8f;   // Heavy / Light Armor skill gem on his armor class: below a used combat skill (marth 11-30, B)
        float lowTierSkill    = 1.0f;   // Alchemy / Smithing / Enchanting / Speech / Pickpocket / Lockpicking on his direction (Q2)
        float offDirection    = 0.0f;   // a Skill gem off his direction
        // A REUSED SKILL RECORD: the gem's catalog id names a skill but its live effect name does not (Requiem-style lists repurpose the
        // vanilla MGEF at its FormKey, e.g. 'Fortify Light Armor' -> 'Fortify Armor Penetration'; MEO relabels the gem from the winning
        // record, MEO plugin.cpp GemName). What it does is unknown to MFO, so it is direction-free and never outranks a used combat skill,
        // an armor skill, an elemental pick or an own-theme attribute gem by default.
        float reusedSkill     = 2.5f;
        float weaponElemental = 3.5f;   // weapon Linear with element bits (Fire / Frost / Shock / Chaos, and Weakness to an element)
        float weaponLinear    = 3.0f;   // weapon Linear without elements (Drain: Magicka / Stamina damage, Sun, Weakness to Poison)
        float absorb          = 3.0f;   // Absorb Health / Magicka / Stamina
        float armorOwnTheme   = 3.0f;   // armor attribute of his own theme (Martial; Arcane for a caster)
        float casterMartial   = 2.0f;   // a caster's Martial attribute gem
        float armorOther      = 1.0f;   // any other armor attribute theme
        float nonCasterArcane = 0.0f;   // a non-caster's Arcane attribute gem
        float resist          = 2.0f;
        float stagger         = 2.0f;
        float control         = 1.0f;   // Fear / Banish / Turn Undead
        float otherClass      = 0.0f;   // Binary, SoulTrap, Other, any class this build does not know
        float unknownFamily   = 0.0f;   // MEO could not classify the gid (catalog not built / unknown): level only
        float inert           = -10.0f; // the gem's effect record did not resolve in this load order
        // ORDER INSIDE A ROW (PLACEHOLDERS). INVARIANT (review F1 on 121edc4c, harness-checked): the WHOLE in-row spread,
        // 9 x subStep + 4 x levelStep, stays below the smallest gap between two distinct class rows (today combatSkill - armorSkill
        // = 0.2), so a perk-rank / sub-order / level difference never lifts a gem over the next row (an armor-skill gem with 9 ranks
        // still sits below a used combat skill with 0); and subStep > 4 x levelStep, so the sub-order outranks the level inside a row
        // (Health L1 above Stamina L5).
        float subStep         = 0.02f;  // per sub-order step (0..9): spread 0.18
        float levelStep       = 0.002f; // per gem level (1..5): spread 0.008
        // LINK (F2): a support gem is worth this only through a working Focus / Echo link (the caller adds it).
        float linkStep        = 1.0f;
        // LEANS (PLACEHOLDERS), weapon-domain gems only. Must stay above swapMargin, or a favorite never swaps in for another element.
        float favoriteW       = 0.4f;   // a damage gem of his FAVORITE element (Chaos carries every element, so it counts too)
        float holyLeanW       = 1.2f;   // UNDEAD CONTEXT (UndeadContext below): Holy theme gems (Sun, Turn Undead). With the level spread,
                                        // weaponLinear + holyLeanW + levelStep > weaponElemental + favoriteW + 5 x levelStep + swapMargin,
                                        // so undead is the one thing that moves him off his favorite (marth 11-30)
        // UNDEAD CONTEXT (marth 2026-11-30: "Undead location or recent fight"): the holy lean is NOT a standing identity. It holds while
        // he stands in an undead-lair location, or for this many seconds after he last fought an undead foe; then he goes back to his
        // favorite element on the next reconcile.
        float holyAfterUndeadS = 300.0f;
        // FAVORITE ELEMENT TALLY (FavoriteElementOf, review F2 on 121edc4c). His MAIN cast line decides: a cast row under any condition
        // but cond.foe_weak_<element> counts favMainRowW for its spell's damage element. A weakness-exploit row (cond.foe_weak_<e>)
        // counts favWeakRowW for <e> and NOTHING for its spell (one row, one vote: no double count), so an opportunistic
        // "foe weak to fire -> cast fire" row never outvotes a frost main line.
        float favMainRowW     = 2.0f;
        float favWeakRowW     = 0.5f;
        // SWAP-UP HYSTERESIS: a loose gem of ANOTHER family replaces a socketed one only when it scores more than this above it, so a small
        // input wobble (a lean, a perk rank, a sub-order step) never swaps a gem out and back. The same family upgrades on level / magnitude
        // with no margin (a level never goes down, so that cannot ping-pong). It does NOT cover a change of ROW (review F7 on 121edc4c,
        // Docs/REVIEW-BACKLOG.md): a GENUINE Heavy / Light Armor skill gem whose armor direction flips falls armorSkill -> offDirection and
        // is swapped out on that tick; the 10-17 LoreRim ping-pong is gone because those gems read as reused records (direction-free), not
        // because of this margin. The undead context entering / leaving moves Holy gems on purpose (marth 11-30).
        float swapMargin      = 0.25f;
    };
    [[nodiscard]] inline const GemTuning& DefaultGemTuning() { static const GemTuning t; return t; }

    // One gem family + level as the scorer sees it (MEOBridge.cpp MakeGemFacts fills it; the harness hand-builds it).
    struct GemFacts {
        bool          known = false;      // MEO classified the gid (ABI v4 GetGemTheme answered)
        bool          active = true;      // its effect resolved in this load order
        bool          isArmor = false;    // domain
        bool          isSupport = false;
        std::uint8_t  theme = GemTheme::Utility;
        std::uint8_t  gemClass = GemClass::Other;
        std::uint8_t  elements = 0;       // element bits
        std::uint8_t  level = 1;          // 1..5
        int           skill = -1;         // Skill gem: skill index (0..17, 18 = Unarmed), -1 = none / unreadable
        bool          lowTier = false;    // the skill is crafting / social / thief utility (relevance lowTierSkill)
        bool          reusedSkill = false;// the catalog id names a skill, the live effect name does not (see GemTuning::reusedSkill)
        bool          health = false;     // the Fortify Health family
        int           linearSub = 0;      // armor attribute sub-order (Health 4 > Stamina 3 > ...; Magicka 1 > Magicka Rate 0)
    };

    // The follower, as the gem choice reads him (MEOBridge GemReconcilePrefs + the worn-gear fallback of BuildGemOwner).
    struct GemOwner {
        bool          caster = false;
        std::uint32_t skills = 0;                       // skill bits on his direction
        std::array<std::uint8_t, 18> skillRanks{};      // owned perk ranks per skill: a skill gem's sub-order
        // His FAVORITE element (kGemElement*; None = no favorite), from his own gambit rows (FavoriteElementOf over the rows
        // Logistics::GemReconcilePrefsFor reads). Stable: it changes only when his rows change (a class equip writes rows).
        std::int8_t   favoriteElement = kGemElementNone;
        float         holyLean = 0.0f;                  // 0..1: the undead context holds (UndeadContext)
    };

    // ── the one reader of a gem's skill identity (gid / live name) ─────────────────────────────────────────────────────────────────
    namespace GemWorthDetail {
        inline bool ContainsCI(const char* a_hay, const char* a_needle) {
            if (!a_hay || !a_needle || !*a_needle) return false;
            const std::size_t n = std::strlen(a_needle);
            for (const char* p = a_hay; *p; ++p) {
                std::size_t i = 0;
                while (i < n && p[i] && std::tolower(static_cast<unsigned char>(p[i])) == std::tolower(static_cast<unsigned char>(a_needle[i]))) ++i;
                if (i == n) return true;
            }
            return false;
        }
        struct SkillWords { int skill; const char* words[3]; bool lowTier; };
        // The skill a Skill-class gem fortifies, matched case-insensitively (MEO's catalog gids and names; GemTheme carries no skill id).
        inline constexpr SkillWords kSkillWords[] = {
            { 0,  { "onehanded", "one handed", "one-handed" }, false },
            { 1,  { "twohanded", "two handed", "two-handed" }, false },
            { 2,  { "archery", "marksman", nullptr },          false },
            { 3,  { "block", nullptr, nullptr },               false },
            { 4,  { "smithing", nullptr, nullptr },            true  },
            { 5,  { "heavyarmor", "heavy armor", nullptr },    false },
            { 6,  { "lightarmor", "light armor", nullptr },    false },
            { 7,  { "pickpocket", nullptr, nullptr },          true  },
            { 8,  { "lockpicking", nullptr, nullptr },         true  },
            { 9,  { "sneak", nullptr, nullptr },               false },
            { 10, { "alchemy", nullptr, nullptr },             true  },
            { 11, { "speech", "persuasion", "articulation" },  true  },
            { 12, { "alteration", nullptr, nullptr },          false },
            { 13, { "conjuration", nullptr, nullptr },         false },
            { 14, { "destruction", nullptr, nullptr },         false },
            { 15, { "illusion", nullptr, nullptr },            false },
            { 16, { "restoration", nullptr, nullptr },         false },
            { 17, { "enchanting", nullptr, nullptr },          true  },
            { 18, { "unarmed", "pugilist", nullptr },          false },
        };
        // Index into kSkillWords matched on ONE string, or -1.
        inline int SkillRowOf(const char* a_s) {
            for (int r = 0; r < static_cast<int>(std::size(kSkillWords)); ++r)
                for (const char* w : kSkillWords[r].words)
                    if (w && ContainsCI(a_s, w)) return r;
            return -1;
        }
        inline int LinearSubOrder(const char* a_gid) {
            static constexpr struct { const char* gid; int sub; } kOrder[] = {
                { "fortifyhealth", 4 }, { "fortifystamina", 3 }, { "fortifystaminarate", 2 },
                { "fortifyhealrate", 1 }, { "fortifycarry", 0 },
                { "fortifymagicka", 1 }, { "fortifymagickarate", 0 } };
            if (!a_gid) return 0;
            for (const auto& o : kOrder) if (std::strcmp(a_gid, o.gid) == 0) return o.sub;
            return 0;
        }
    }
    [[nodiscard]] inline bool IsHealthGemGid(const char* a_gid) { return a_gid && std::strcmp(a_gid, "fortifyhealth") == 0; }
    [[nodiscard]] inline std::uint32_t GemSkillBit(int a_skill) { return a_skill == 18 ? kGemSkillBitUnarmed : (a_skill >= 0 && a_skill < 18 ? 1u << a_skill : 0u); }

    // The skill identity of a Skill-class gem, read at RUNTIME from MEO's gem data: the catalog id (gid) and the LIVE name (MEO relabels a
    // gem from its winning effect record when neither name contains the other, MEO plugin.cpp GemName). The live name is the truth:
    //   name names a skill            -> that skill (it may differ from the gid's on a list that reassigns the record);
    //   gid names one, the name none,
    //     and the name still reads as an English "Fortify ..." label -> a REUSED record: its effect is something else (reusedSkill);
    //   otherwise (a translated name, a gid-only match) -> the gid's skill (the old reading).
    // Never a list-specific table: no FormID, plugin or list name is consulted.
    inline void ReadGemSkill(const char* a_gid, const char* a_name, GemFacts& a_f) {
        using namespace GemWorthDetail;
        a_f.skill = -1; a_f.lowTier = false; a_f.reusedSkill = false;
        const int byName = SkillRowOf(a_name);
        const int byGid  = SkillRowOf(a_gid);
        int row = byName >= 0 ? byName : byGid;
        if (byName < 0 && byGid >= 0 && a_name && *a_name && ContainsCI(a_name, "fortify")) { a_f.reusedSkill = true; row = -1; }
        if (row >= 0) { a_f.skill = kSkillWords[row].skill; a_f.lowTier = kSkillWords[row].lowTier; }
    }

    // Build the facts of one gem from MEO's answers. a_known = GetGemTheme answered (theme / class / elements / active valid).
    [[nodiscard]] inline GemFacts MakeGemFacts(const char* a_gid, const char* a_name, std::uint8_t a_level, bool a_isArmor, bool a_isSupport,
                                               bool a_known, std::uint8_t a_theme, std::uint8_t a_class, std::uint8_t a_elements, bool a_active) {
        GemFacts f;
        f.known = a_known; f.isArmor = a_isArmor; f.isSupport = a_isSupport; f.level = a_level;
        if (a_known) { f.theme = a_theme; f.gemClass = a_class; f.elements = a_elements; f.active = a_active; }
        f.health = IsHealthGemGid(a_gid);
        f.linearSub = GemWorthDetail::LinearSubOrder(a_gid);
        if (f.gemClass == GemClass::Skill) ReadGemSkill(a_gid, a_name, f);
        return f;
    }

    // ── the favorite element: ONE pure tally (review F2) ──────────────────────────────────────────────────────────────────────────
    // One enabled gambit row as the tally sees it. castElement: the damage element of the row's cast spell (kGemElement*; None = not a
    // cast row, or a spell without a fire / frost / shock damage effect). weakFor: the element of its cond.foe_weak_<element> condition
    // (None = any other condition).
    struct GemElementRow {
        std::int8_t castElement = kGemElementNone;
        std::int8_t weakFor     = kGemElementNone;
    };
    // His favorite element from his rows (see GemTuning::favMainRowW / favWeakRowW). The most counted wins; a tie keeps the first of
    // fire / frost / shock, so the answer moves only when his rows do. Nothing counted -> None.
    [[nodiscard]] inline std::int8_t FavoriteElementOf(const GemElementRow* a_rows, std::size_t a_n, const GemTuning& a_t = DefaultGemTuning()) {
        float tally[kGemElements] = {};
        auto valid = [](std::int8_t e) { return e >= 0 && e < kGemElements; };
        for (std::size_t i = 0; i < a_n; ++i) {
            const GemElementRow& r = a_rows[i];
            if (valid(r.weakFor))          tally[r.weakFor] += a_t.favWeakRowW;       // a weakness-exploit row: its condition's element only
            else if (valid(r.castElement)) tally[r.castElement] += a_t.favMainRowW;   // his main line
        }
        std::int8_t best = kGemElementNone;
        float       bestN = 0.0f;
        for (int e = 0; e < kGemElements; ++e)
            if (tally[e] > bestN) { bestN = tally[e]; best = static_cast<std::int8_t>(e); }
        return best;
    }

    // ── the undead context: when the holy lean applies (review F4, marth 11-30 "Undead location or recent fight") ─────────────────
    // a_inUndeadLair: his current location (or one it sits in) carries an undead-lair location type (LocationTypes::IsUndeadLair).
    // a_secondsSinceUndeadFight: seconds since he was last SEEN fighting an unholy foe this session (Followers::SecondsSinceUndeadFight;
    // a huge value = never). Pure, so the harness tests the window edges.
    [[nodiscard]] inline bool UndeadContext(bool a_inUndeadLair, float a_secondsSinceUndeadFight, const GemTuning& a_t = DefaultGemTuning()) {
        return a_inUndeadLair || (a_secondsSinceUndeadFight >= 0.0f && a_secondsSinceUndeadFight <= a_t.holyAfterUndeadS);
    }

    struct GemWorthOut {
        float       score = 0.0f;
        float       row = 0.0f;       // the class row's value
        float       lean = 0.0f;      // the leans' sum
        const char* rowName = "?";
    };

    // CONSIDERATION 1: the class row (domain, class, direction, theme, first Health).
    inline float GemClassRow(const GemFacts& a_f, const GemOwner& a_o, bool a_firstHealth, const GemTuning& a_t, const char*& a_name, int& a_sub) {
        a_sub = 0;
        switch (a_f.gemClass) {
        case GemClass::Skill: {
            if (a_f.reusedSkill) { a_name = "reusedSkill"; return a_t.reusedSkill; }
            if (a_f.skill < 0 || !(a_o.skills & GemSkillBit(a_f.skill))) { a_name = "offDirection"; return a_t.offDirection; }
            if (a_f.skill < 18) a_sub = a_o.skillRanks[static_cast<std::size_t>(a_f.skill)];
            if (a_f.lowTier) { a_name = "lowTierSkill"; return a_t.lowTierSkill; }
            if (a_f.skill == kGemSkillHeavyArmor || a_f.skill == kGemSkillLightArmor) { a_name = "armorSkill"; return a_t.armorSkill; }
            a_name = "combatSkill"; return a_t.combatSkill;
        }
        case GemClass::Linear: {
            if (!a_f.isArmor) {
                if (a_f.elements & 0x7u) { a_name = "weaponElemental"; return a_t.weaponElemental; }
                a_name = "weaponLinear"; return a_t.weaponLinear;
            }
            a_sub = a_f.linearSub;
            if (a_firstHealth && a_f.health) { a_name = "firstHealth"; return a_t.firstHealth; }
            const std::uint8_t own = a_o.caster ? GemTheme::Arcane : GemTheme::Martial;
            if (a_f.theme == own) { a_name = "armorOwnTheme"; return a_t.armorOwnTheme; }
            if (a_o.caster && a_f.theme == GemTheme::Martial) { a_name = "casterMartial"; return a_t.casterMartial; }
            if (!a_o.caster && a_f.theme == GemTheme::Arcane) { a_name = "nonCasterArcane"; return a_t.nonCasterArcane; }
            a_name = "armorOther"; return a_t.armorOther;
        }
        case GemClass::Absorb:  a_name = "absorb";  return a_t.absorb;
        case GemClass::Resist:  a_name = "resist";  return a_t.resist;
        case GemClass::Stagger: a_name = "stagger"; return a_t.stagger;
        case GemClass::Control: a_name = "control"; return a_t.control;
        default:                a_name = "other";   return a_t.otherClass;
        }
    }

    // CONSIDERATION 2: the leans (weapon domain only: armor Resist gems share an element theme but answer a different question).
    inline float GemLeans(const GemFacts& a_f, const GemOwner& a_o, const GemTuning& a_t) {
        if (a_f.isArmor) return 0.0f;
        const bool fav = a_o.favoriteElement >= 0 && a_o.favoriteElement < kGemElements &&
                         (a_f.elements & (1u << static_cast<unsigned>(a_o.favoriteElement)));
        const float holy = a_f.theme == GemTheme::Holy ? std::clamp(a_o.holyLean, 0.0f, 1.0f) : 0.0f;
        return (fav ? a_t.favoriteW : 0.0f) + holy * a_t.holyLeanW;
    }

    // THE SCORE of one gem for one owner. a_firstHealth: no OTHER Fortify Health gem stays socketed on his worn gear (the caller counts,
    // excluding the evictee / the gem itself, so the loose and the socketed value of one gem are always the same formula).
    [[nodiscard]] inline GemWorthOut ScoreGem(const GemFacts& a_f, const GemOwner& a_o, bool a_firstHealth, const GemTuning& a_t = DefaultGemTuning()) {
        GemWorthOut w;
        const float level = static_cast<float>(std::clamp<int>(a_f.level, 1, 5)) * a_t.levelStep;
        if (a_f.isSupport) { w.rowName = "support"; w.score = 0.0f; return w; }
        if (!a_f.known)    { w.rowName = "unknown"; w.row = a_t.unknownFamily; w.score = w.row + level; return w; }
        if (!a_f.active)   { w.rowName = "inert";   w.row = a_t.inert;         w.score = w.row; return w; }
        int sub = 0;
        w.row  = GemClassRow(a_f, a_o, a_firstHealth, a_t, w.rowName, sub);
        w.lean = GemLeans(a_f, a_o, a_t);
        w.score = w.row + static_cast<float>(std::clamp(sub, 0, 9)) * a_t.subStep + level + w.lean;
        return w;
    }

    // THE SWAP-UP VERDICT: does loose candidate (score a_cand, base magnitude a_candMag) replace the socketed gem (a_inc, a_incMag)?
    // Another family must clear swapMargin; the SAME family (a_sameFamily: same gid) upgrades on score, then on magnitude.
    [[nodiscard]] inline bool GemSwapWins(float a_cand, float a_candMag, float a_inc, float a_incMag, bool a_sameFamily,
                                          const GemTuning& a_t = DefaultGemTuning()) {
        if (a_sameFamily) return a_cand > a_inc || (a_cand == a_inc && a_candMag > a_incMag);
        return a_cand > a_inc + a_t.swapMargin;
    }
}
