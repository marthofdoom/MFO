#pragma once
// iaus/PotionBuff.h -- THE BUFF-POTION KINDS AND THE RULES THAT NEED NO ENGINE (ClickUp 1dfcuabd18f, branch feat/buff-potions).
//
// marth: "use mfo_items.json to add all valid potions to the weighting". Today IAUS saw three potion counts (health / stamina /
// magicka restores). This header names every other BENEFICIAL effect kind a potion can carry, the plain data the snapshot keeps for
// each (counts, best magnitude and duration), and the pure rules Generate.cpp's buff-potion block uses.
//
// PURE: standard headers only, no RE:: type (the same rule as iaus/Core.h), so tools/iaus_harness and the sim build it with the host
// compiler. An actor value is a plain int whose numbers ARE RE::ActorValue's (and Mutagen's ActorValue enum's: both match, checked on
// 2026-11-12 against the fork's RE/A/ActorValues.h); the engine side (logistics/PotionFx.cpp) fills them, nothing here reads one.
//
// THE KIND is read from the effect's MGEF archetype and actor value (never a name): the patcher (installer/MFO.Synthesis/Catalog.cs
// ClassifyFx) and the runtime fallback (logistics/PotionFx.cpp ClassifyRuntime) apply ONE rule, written twice and kept in step:
//   a potion with a Hostile or Detrimental effect (a drug), a poison, or a food = no kinds at all;
//   archetype CurePoison / CureDisease / Invisibility = that kind;
//   archetype ValueModifier / DualValueModifier / PeakValueModifier on actor value:
//     ResistFire / Frost / Shock / PoisonResist / ResistMagic       -> resist kinds
//     Health / Stamina / Magicka WITH the Recover flag or the Peak archetype -> fortify (a plain restore is NOT a kind: the restore
//                                                                      potions keep their own fields and families)
//     HealRate / StaminaRate / MagickaRate (and the Mult actor values) -> regen kinds
//     the 18 skills: base actor values 6..23, the PowerModifier values 135..152 (-129) and the *Modifier values 96..113 (-90)
//                                                                      -> FortifySkill (av = the BASE skill number 6..23)
//     AttackDamageMult / MeleeDamage / UnarmedDamage                   -> FortifyAttack
//     WaterBreathing                                                   -> WaterBreathing
#include "iaus/kernel/KBuff.h"   // GPU G4c1: the kinds and their pure rules
#include "iaus/kernel/KSnap.h"   // GPU G4c1: Kernel::BuffTypeStockOf (BuffTypeStock::Of's one text)

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace MFO::Iaus {

    // BuffKind, kBuffKinds, the resist / fortify / regen readers, BaseSkillAv, SkillGroup(Of), SkillSchoolOf, BuffRoles, BuffUseful, kSkillLines and
    // SkillLineOf: iaus/kernel/KBuff.h (GPU slice G4c1, moved verbatim: the kernel subset reads them). What stays here is host-only: the names
    // (string_view), PotionFx and the records with their std::array rows and the name (a kernel reads those through kernel/KSnap.h's views).

    [[nodiscard]] inline std::string_view BuffName(BuffKind a_k) {
        constexpr std::string_view n[] = {
            "resist_fire", "resist_frost", "resist_shock", "resist_poison", "resist_magic",
            "fortify_health", "fortify_stamina", "fortify_magicka", "fortify_skill", "fortify_attack",
            "regen_health", "regen_stamina", "regen_magicka",
            "invisibility", "waterbreathing",
            "cure_poison", "cure_disease",
        };
        static_assert(std::size(n) == kBuffKinds, "BuffName out of step with BuffKind");
        const auto i = static_cast<std::size_t>(a_k);
        return i < kBuffKinds ? n[i] : "?";
    }
    // The catalog's kind string -> the kind. false = not a kind this DLL knows (a newer patcher): the row's effect is skipped.
    [[nodiscard]] inline bool BuffFromName(std::string_view a_name, BuffKind& a_out) {
        for (std::size_t i = 0; i < kBuffKinds; ++i)
            if (BuffName(static_cast<BuffKind>(i)) == a_name) { a_out = static_cast<BuffKind>(i); return true; }
        return false;
    }

    // One beneficial effect of one potion (the catalog row, or the runtime fallback's read of the record).
    struct PotionFx {
        BuffKind kind = BuffKind::kCount;
        float    magnitude = 0.0f;
        float    duration = 0.0f;   // seconds
        int      av = -1;           // FortifySkill: the skill's actor value; else -1
    };

    // HIS STOCK PER BUFF TYPE (marth 2026-11-30: "above 3 of one type unlocks that type"). A type is a BuffKind, and FortifySkill per SKILL LINE (fortify
    // smithing and fortify one-handed are two types). Counted per POTION (a food never counts: the rule is about buff potions), each potion ONCE per type
    // however many effects of that type it holds; a mixed potion counts under each type it holds. Filled by Note from the potion's effects (the game:
    // SpellBook.cpp NoteConsumable on Kit::buffTypes, logistics/LootNeed.cpp ReadLootInv on LootInv::types; the sim: Setup.h FillConsumables). Read ONLY
    // through Of.
    struct BuffTypeStock {
        std::array<std::int32_t, kBuffKinds>  kind{};    // potions holding each kind (FortifySkill: any skill line)
        std::array<std::int32_t, kSkillLines> skill{};   // FortifySkill potions per skill line (index = base skill av - 6)
        [[nodiscard]] std::int32_t Of(BuffKind a_k, int a_skillAv) const {
            return Kernel::BuffTypeStockOf(kind, skill, a_k, a_skillAv);   // the one text: kernel/KSnap.h (MFO-B1003)
        }
        template <class Fx> void Note(const Fx& a_fx, std::int32_t a_count) {   // a_fx: the potion's PotionFx effects
            std::array<bool, kBuffKinds> seenKind{};
            std::array<bool, kSkillLines> seenSkill{};
            for (const PotionFx& fx : a_fx) {
                const auto i = static_cast<std::size_t>(fx.kind);
                if (i >= kBuffKinds) continue;
                if (!seenKind[i]) { kind[i] += a_count; seenKind[i] = true; }
                if (fx.kind != BuffKind::FortifySkill) continue;
                const int av = BaseSkillAv(fx.av);
                if (av < 0 || seenSkill[static_cast<std::size_t>(av - 6)]) continue;
                skill[static_cast<std::size_t>(av - 6)] += a_count; seenSkill[static_cast<std::size_t>(av - 6)] = true;
            }
        }
    };

    // Per kind, what the follower carries (Kit::buff). count = potions carried that hold the kind; form / magnitude / duration / av =
    // the BEST such potion (largest magnitude, then longest); active = ANY live potion effect of the kind is on him now (read on the main
    // thread from his active effect list, whatever potion it came from), so a second potion of a live kind is not offered.
    struct PotionBuff {
        std::uint32_t form = 0;
        std::int32_t  count = 0;
        float         magnitude = 0.0f;
        float         duration = 0.0f;
        int           av = -1;
        bool          active = false;
        float         value = 0.0f;           // feat/consumables: the BEST potion's gold value (the worth-the-gold rule, iaus/ConsumableWorth.h)
        std::uint32_t kindMask = 0;           // ... and every BuffKind that potion holds (bit = the kind's number): a mixed item counts each effect
        std::uint8_t  restoreMask = 0;        // ... and every restore family it also restores (bit 0 health, 1 stamina, 2 magicka)
        std::string   name;
    };
    using BuffStock = std::array<PotionBuff, kBuffKinds>;
    // FortifySkill PER SKILL LINE (review N2 of bdad70d2): the same record as BuffStock, one per base skill line (index = base skill av - 6). count = potions
    // holding that line, form / magnitude / ... = the BEST of them. BuffStock[FortifySkill] stays the kind's total (any line); the drink side offers one
    // candidate per line (Generate.cpp BuffPotions), so fortify one-handed is never hidden behind a stronger fortify smithing.
    using BuffSkillStock = std::array<PotionBuff, kSkillLines>;

}
