#pragma once
// iaus/SpellWorthTable.h -- THE NAMED TABLE of the spell-worth reader (iaus/SpellWorth.h). Split out of SpellWorth.h only because iaus/Core.h's Tuning holds
// it by value and SpellWorth.h includes iaus/Snapshot.h (which includes Core.h). Standard headers only. Every number is a labelled PLACEHOLDER; the sim's
// `spells` stage searches them (tools/iaus_sim/tune_driver.py SW_KNOBS). SHIPPED INERT: `live` = 0 keeps every decision on today's estimate.
#include "iaus/kernel/KSpellWorth.h"   // GPU G4c1: the table itself (plain floats) lives in the kernel subset with the reader
#include <cstddef>
#include <string_view>

namespace MFO::Iaus {

    // THE NAMED TABLE SpellWorth (one name per field, `sw.<field>`): iaus/kernel/KSpellWorth.h (GPU slice G4c1, moved verbatim: the reader the kernel
    // subset runs reads it). What stays here is the by-name surface (string_view: host only), defined in iaus/SpellWorth.cpp.

    // `sw.<field>` by name (the WorthTable / LootTuning pattern). false = unknown name or not a finite number.
    [[nodiscard]] bool SetSpellWorthKnob(SpellWorth& a_t, std::string_view a_name, float a_v);
    [[nodiscard]] bool GetSpellWorthKnob(const SpellWorth& a_t, std::string_view a_name, float& a_out);
    [[nodiscard]] std::string_view SpellWorthKnobName(std::size_t a_i);   // the names one by one ("" past the end): a list that cannot drift from Set / Get

}
