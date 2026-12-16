// iaus/SpellWorth.cpp -- the spell-worth reader's by-name knobs (the reader is iaus/kernel/KSpellWorth.h since GPU slice G4c1; iaus/SpellWorth.h has the design and the unit). PURE: no RE::, no SKSE. Every term answers "not known"
// (< 0, or Worth{ known = false }) when its input was not read; none invents a number. SHIPPED INERT: Generate.cpp reads it only while
// Tuning::spellWorth.live > 0.
#include "iaus/SpellWorth.h"

#include <cmath>
#include <iterator>

namespace MFO::Iaus {

    namespace {
        struct Knob { std::string_view name; float SpellWorth::* m; };
        // ONE TABLE of names: Set / Get, the tuning file, the tuner and the sim's knob list all read these.
        constexpr Knob kKnobs[] = {
            { "sw.live", &SpellWorth::live }, { "sw.armorPctPerPoint", &SpellWorth::armorPctPerPoint }, { "sw.armorMitigationCap", &SpellWorth::armorMitigationCap },
            { "sw.landSecBase", &SpellWorth::landSecBase }, { "sw.landSecOffense", &SpellWorth::landSecOffense }, { "sw.landSecControl", &SpellWorth::landSecControl },
            { "sw.landSecHeal", &SpellWorth::landSecHeal }, { "sw.landSecBuff", &SpellWorth::landSecBuff }, { "sw.landSecSummon", &SpellWorth::landSecSummon },
            { "sw.landSecWard", &SpellWorth::landSecWard }, { "sw.recoverSec", &SpellWorth::recoverSec }, { "sw.channelUptime", &SpellWorth::channelUptime },
            { "sw.channelMinSec", &SpellWorth::channelMinSec }, { "sw.areaFoesIntoDamage", &SpellWorth::areaFoesIntoDamage }, { "sw.areaFriendPenalty", &SpellWorth::areaFriendPenalty },
            { "sw.dotLifeShare", &SpellWorth::dotLifeShare }, { "sw.foeLifeFloorSec", &SpellWorth::foeLifeFloorSec }, { "sw.controlDpsScale", &SpellWorth::controlDpsScale },
            { "sw.buffDpsScale", &SpellWorth::buffDpsScale }, { "sw.wardDpsScale", &SpellWorth::wardDpsScale }, { "sw.summonDpsScale", &SpellWorth::summonDpsScale },
            { "sw.summonLifeSec", &SpellWorth::summonLifeSec }, { "sw.redundantEffectScale", &SpellWorth::redundantEffectScale }, { "sw.killConfirmBonus", &SpellWorth::killConfirmBonus },
            { "sw.magickaHorizonSec", &SpellWorth::magickaHorizonSec }, { "sw.magickaDryPenalty", &SpellWorth::magickaDryPenalty }, { "sw.failedStartSec", &SpellWorth::failedStartSec },
        };
    }

    bool SetSpellWorthKnob(SpellWorth& a_t, std::string_view a_name, float a_v) {
        if (!std::isfinite(a_v)) return false;
        for (const Knob& k : kKnobs) if (a_name == k.name) { a_t.*(k.m) = a_v; return true; }
        return false;
    }
    bool GetSpellWorthKnob(const SpellWorth& a_t, std::string_view a_name, float& a_out) {
        for (const Knob& k : kKnobs) if (a_name == k.name) { a_out = a_t.*(k.m); return true; }
        return false;
    }

    std::string_view SpellWorthKnobName(std::size_t a_i) { return a_i < std::size(kKnobs) ? kKnobs[a_i].name : std::string_view{}; }

    // The reader itself (SpellWorthOn, its terms and the snapshot inputs): iaus/kernel/KSpellWorth.h (GPU slice G4c1). This file keeps the knob table.


}
