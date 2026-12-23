#pragma once
// iaus_sim/GearFacts.h -- WHAT THE GEAR ROUND READS (EQ-4, gear_round.py): the subject's outfit as the judge sees it, one number a row of the table. HOST-ONLY, moves no fight.
//   --gear-facts            after each seed's line: `GEARX <seed> <fights> <dry> <column>...`, the mean over the seed's natural fights
//   --gear-list <cell,..>   every piece a follower of the cell could wear: `GEARPIECE<TAB>cell<TAB>slot<TAB>level<TAB>parts<TAB>rating<TAB>columns<TAB>id`
//   --gear-flip <cell,..>   the swap margin's test: `GEARFLIP <cell> <margin> <flips> <wearers> <looks>`
//   --levels <lo>:<hi>      the natural fights' level band (Setup.h RandomFight); --gear-join <level> the level a follower joined at; --no-guard-refusal (World.h CanGuard)
// A COLUMN is his outfit's worth under a table where that row's unit is 1 and every other unit 0 (KGear.h, read from his bare build as with fromWearer = 1), castingLead 1. So a
// fighter's or a mage's total worth is the sum of unit x column, and a fit of the fights on the columns IS a fit of the table. Counted are the effects the lab plays (Dress.h
// FateOf) and nothing else: an effect that is not played here has no column to be read as worthless from. armorWeight's column is the armor of the outfit up to his ceiling.
// The last column, `harmful`, is what the outfit's harmful effects would cost at the default units: the fit takes it out of the others' way, no row is fitted from it.
// TO ADD A ROW THE ROUND FITS: a row in kGearColumns (gear_round.py RANGES holds its range and says so when the two differ).
#include "iaus_sim/Dress.h"

namespace Sim {

    inline bool g_gearFacts = false;
    inline int g_levelLo = 12, g_levelHi = 45;   // Setup.h RandomFight. --levels

    inline constexpr GearRowName kGearColumns[] = { { "unitHealth", &GJ::GearTuning::unitHealth }, { "unitStamina", &GJ::GearTuning::unitStamina }, { "unitMagicka", &GJ::GearTuning::unitMagicka },
        { "unitHealRate", &GJ::GearTuning::unitHealRate }, { "unitStaminaRate", &GJ::GearTuning::unitStaminaRate }, { "unitMagickaRate", &GJ::GearTuning::unitMagickaRate },
        { "unitHealRateMult", &GJ::GearTuning::unitHealRateMult }, { "unitStaminaRateMult", &GJ::GearTuning::unitStaminaRateMult }, { "unitMagickaRateMult", &GJ::GearTuning::unitMagickaRateMult },
        { "unitSchoolCost", &GJ::GearTuning::unitSchoolCost }, { "unitSchoolPower", &GJ::GearTuning::unitSchoolPower }, { "unitSkill", &GJ::GearTuning::unitSkill },
        { "unitResistElement", &GJ::GearTuning::unitResistElement }, { "unitResistMagic", &GJ::GearTuning::unitResistMagic }, { "unitResistPoison", &GJ::GearTuning::unitResistPoison },
        { "unitArmorRating", &GJ::GearTuning::unitArmorRating }, { "armorWeight", &GJ::GearTuning::armorWeight } };
    inline constexpr int kGearCols = static_cast<int>(std::size(kGearColumns)) + 1;   // + harmful
    struct GearFactRow { double x[kGearCols] = {}; };

    // The table's switches as the owner's ruling implies them for IAUS on, no unit set.
    [[nodiscard]] inline GJ::GearTuning ComputedSwitches() { GJ::GearTuning t; t.clothingByValue = 0.0f; t.goldTie = t.wholeOutfit = t.fromWearer = t.ratedEffects = 1.0f; t.swapMargin = 0.05f; t.castingLead = 1.0f; return t; }

    // pieces: what he wears of the list; plain: the ratings of his kit's pieces he still wears.
    [[nodiscard]] inline GearFactRow FactsOfOutfit(const GearWorld& G, const GJ::WearerFacts& w, const std::vector<const GearPiece*>& pieces, float plain, bool heavyKit) {
        GearFactRow o; GJ::GearTuning zero = ComputedSwitches(), all = zero; for (const GearRowName& c : kGearColumns) zero.*(c.at) = 0.0f;
        double armor = plain > 0.0f ? static_cast<double>(GJ::ArmorScore(plain, heavyKit ? GJ::ArmorType::Heavy : GJ::ArmorType::Light, w.heavyBias, w.lightBias)) : 0.0;
        GJ::GearTuning harm = all; harm.harmful = 1.0f;
        for (const GearPiece* p : pieces) {
            GJ::PieceFacts f = p->f; f.fx.count = 0; for (std::size_t i = 0; i < p->fx.size() && i < static_cast<std::size_t>(p->f.fx.size()); ++i) if (FateOf(G, p->fx[i], G.followerReads) == Fate::Played) f.fx.Push(p->f.fx[static_cast<int>(i)]);
            armor += static_cast<double>(GJ::ArmorScore(f.rating, f.type, w.heavyBias, w.lightBias)); f.rating = 0.0f;
            for (int c = 0; c + 2 < kGearCols; ++c) { GJ::GearTuning t = zero; t.*(kGearColumns[c].at) = 1.0f; o.x[c] += static_cast<double>(GJ::EffectSum(f, w, t)); }
            o.x[kGearCols - 1] += static_cast<double>(GJ::EffectSum(f, w, harm)) - static_cast<double>(GJ::EffectSum(f, w, all));
        }
        if (w.armorRoom >= 0.0f) armor = std::min(armor, static_cast<double>(w.armorRoom));
        o.x[kGearCols - 2] = armor * static_cast<double>(GJ::Relative(w.armorPct, zero.refArmorPct));
        return o;
    }
    // The outfit Dress gave the subject last, on this thread. RandomFight builds him anew for every encounter it tries, each time the same: the last one is the fight's.
    inline thread_local GearFactRow g_gearFactLast;
    inline void NoteOutfit(const Data& D, const Dressed& d, bool heavyKit) {
        std::vector<const GearPiece*> on; float plain = 0.0f;
        for (int s = 0; s < GJ::kSlots; ++s) { plain += d.plain[s]; if (!d.worn[s].empty() && d.worn[s] != "kit") on.push_back(D.gear->Find(d.worn[s], s)); }
        g_gearFactLast = FactsOfOutfit(*D.gear, d.w, on, plain, heavyKit);
    }

    // --levels lo:hi
    inline bool SetLevels(const char* text) {
        char tail = 0; int lo = 0, hi = 0; if (std::sscanf(text, "%d:%d%c", &lo, &hi, &tail) != 2 || lo < 1 || hi < lo || hi > 100) { std::fprintf(stderr, "--levels %s: <lowest>:<highest> level of the natural fights, 1 to 100\n", text); return false; }
        g_levelLo = lo; g_levelHi = hi; return true;
    }

}
