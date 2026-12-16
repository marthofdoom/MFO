#pragma once
// native/iaus/kernel/KBuff.h -- the buff-potion kinds and their pure rules in the KERNEL SUBSET (GPU slice G4c1, Docs/research/2026-12/gpu-sim-plan.md
// 4 and 8; marth 2026-12-16, option A: one text).
// MOVED VERBATIM from iaus/PotionBuff.h (whose header still documents where each kind comes from): BuffKind, kBuffKinds, the resist / fortify /
// regen readers, BaseSkillAv, SkillGroup, SkillSchoolOf, BuffRoles (plain data: one type for the DLL, the sim and the GPU), BuffUseful,
// kSkillLines and SkillLineOf. The namespace stays Iaus and every name is kept, so every caller is unchanged; iaus/PotionBuff.h includes this
// file and keeps the host-only parts (BuffName / BuffFromName over string_view, PotionFx, and the BuffTypeStock / PotionBuff records with their
// std::array rows and the name: a kernel reads them through the views of kernel/KSnap.h). The only spelling change: MFO_HD on each function.
// TO ADD a kind: BuffKind (APPEND ONLY), BuffName in iaus/PotionBuff.h and one case in BuffUseful, as before.
#include "iaus/kernel/KCore.h"

#include <cstddef>
#include <cstdint>

namespace MFO::Iaus {

    // APPEND ONLY: the value indexes Kit::buff and is in log lines. The catalog stores the NAME (BuffName), never the number.
    enum class BuffKind : std::uint8_t {
        ResistFire = 0, ResistFrost, ResistShock, ResistPoison, ResistMagic,
        FortifyHealth, FortifyStamina, FortifyMagicka, FortifySkill, FortifyAttack,
        RegenHealth, RegenStamina, RegenMagicka,
        Invisibility, WaterBreathing,
        CurePoison, CureDisease,   // catalogued and counted; no IAUS family reads them yet (nothing in the snapshot says he is poisoned or diseased)
        kCount
    };
    inline constexpr std::size_t kBuffKinds = static_cast<std::size_t>(BuffKind::kCount);

    // The element a RESIST kind answers, as the resist actor value an incoming spell's effect names (Prune.h kAvResistFire ...).
    inline constexpr int kAvPoisonResistBuff = 40;
    [[nodiscard]] MFO_HD inline int ResistAvOf(BuffKind a_k) {
        switch (a_k) {
        case BuffKind::ResistFire:   return 41;
        case BuffKind::ResistShock:  return 42;
        case BuffKind::ResistFrost:  return 43;
        case BuffKind::ResistMagic:  return 44;
        case BuffKind::ResistPoison: return kAvPoisonResistBuff;
        default: return -1;
        }
    }
    [[nodiscard]] MFO_HD inline bool IsResist(BuffKind a_k) { return ResistAvOf(a_k) >= 0; }
    [[nodiscard]] MFO_HD inline bool IsFortify(BuffKind a_k) {
        return a_k == BuffKind::FortifyHealth || a_k == BuffKind::FortifyStamina || a_k == BuffKind::FortifyMagicka ||
               a_k == BuffKind::FortifySkill || a_k == BuffKind::FortifyAttack;
    }
    [[nodiscard]] MFO_HD inline bool IsRegen(BuffKind a_k) {
        return a_k == BuffKind::RegenHealth || a_k == BuffKind::RegenStamina || a_k == BuffKind::RegenMagicka;
    }

    // The BASE skill number 6..23 of a skill actor value as a potion's effect names it: the base value itself, the PowerModifier value (135..152, base + 129,
    // what vanilla fortify-skill potions use) or the *Modifier value (96..113, base + 90). -1 = not a skill. The patcher (Catalog.cs) and KindOf write the same rule.
    [[nodiscard]] MFO_HD inline int BaseSkillAv(int a_av) {
        int n = a_av;
        if (n >= 135 && n <= 152) n -= 129; else if (n >= 96 && n <= 113) n -= 90;
        return (n >= 6 && n <= 23) ? n : -1;
    }

    // What a FortifySkill potion's skill is worth to the follower in a fight (the skill actor values 6..23).
    enum class SkillGroup : std::uint8_t { Other = 0, Melee, Ranged, Magic, Stealth };
    [[nodiscard]] MFO_HD inline SkillGroup SkillGroupOf(int a_av) {
        switch (a_av) {
        case 6: case 7: case 9: case 11: case 12: return SkillGroup::Melee;   // one-handed, two-handed, block, heavy and light armor
        case 8:                                   return SkillGroup::Ranged;  // archery
        case 18: case 19: case 20: case 21: case 22: return SkillGroup::Magic;   // alteration, conjuration, destruction, illusion, restoration
        case 13: case 14: case 15:                return SkillGroup::Stealth; // pickpocket, lockpicking, sneak
        default:                                  return SkillGroup::Other;   // smithing, alchemy, speech, enchanting: nothing a fight uses
        }
    }
    // The magic skill's School identity (iaus/Core.h: Destruction 0, Alteration 1, Restoration 2, Illusion 3, Conjuration 4); -1 = not a school.
    [[nodiscard]] MFO_HD inline int SkillSchoolOf(int a_av) {
        switch (a_av) {
        case 20: return 0;
        case 18: return 1;
        case 22: return 2;
        case 21: return 3;
        case 19: return 4;
        default: return -1;
        }
    }

    // WHAT IS USEFUL TO HIS CLASS (marth 2026-11-30, his pick: "Fight buffs useful to his class"): THE ONE judgement of whether a buff type is any use to
    // a follower of his roles. The per-type unlock (Snapshot.h BuffTypeOpen) and the loot scorer's keep targets and aim (iaus/LootNeed.h BuffTarget /
    // BuffAimTarget) both call it, with the SAME roles (Snapshot.h BuffRolesFor, review N1: his class when classes are on, his loadout when off), so a
    // type is looted for exactly the reason it may be drunk. Rules: every resist,
    // fortify health and regen health are useful to all; stamina / attack kinds to a weapon user; magicka kinds to a caster; FortifySkill by its skill
    // line: the melee lines to a melee user, archery to a ranged one, the five schools to a caster, SNEAK to a class that sneaks; pickpocket,
    // lockpicking and the crafting / barter lines (smithing, alchemy, speech, enchanting) never (nothing a fight uses); invisibility to a class that
    // sneaks. Water breathing and the cures: never (no fight drinks them). To add a kind: one case here.
    struct BuffRoles { bool melee = false, ranged = false, caster = false, sneaks = false; };
    [[nodiscard]] MFO_HD inline bool BuffUseful(BuffKind a_k, int a_skillAv, const BuffRoles& a_r) {
        const bool weapon = a_r.melee || a_r.ranged;
        if (IsResist(a_k)) return true;
        switch (a_k) {
        case BuffKind::FortifyHealth: case BuffKind::RegenHealth: return true;
        case BuffKind::FortifyStamina: case BuffKind::FortifyAttack: case BuffKind::RegenStamina: return weapon;
        case BuffKind::FortifyMagicka: case BuffKind::RegenMagicka: return a_r.caster;
        case BuffKind::FortifySkill: {
            const int av = BaseSkillAv(a_skillAv);
            switch (SkillGroupOf(av)) {
            case SkillGroup::Melee:   return a_r.melee;
            case SkillGroup::Ranged:  return a_r.ranged;
            case SkillGroup::Magic:   return a_r.caster;
            case SkillGroup::Stealth: return av == 15 && a_r.sneaks;   // sneak only: pickpocket (13) and lockpicking (14) are no fight skill
            case SkillGroup::Other:   return false;
            }
            return false;
        }
        case BuffKind::Invisibility: return a_r.sneaks;
        default: return false;
        }
    }

    inline constexpr std::size_t kSkillLines = 18;   // the base skill actor values 6..23
    // The line index of a skill av (vanilla's PowerModifier av maps to its base line), -1 when it is no skill.
    [[nodiscard]] MFO_HD inline int SkillLineOf(int a_av) {
        const int av = BaseSkillAv(a_av);
        return av >= 6 && av < 6 + static_cast<int>(kSkillLines) ? av - 6 : -1;
    }

}
