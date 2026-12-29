#pragma once
// selftest/FixtureKinds.h -- the kinds of the fixture ledger and their names in the 'MFST' record (Record.cpp: writer, check and reader).
// No engine type: tools/iaus_harness/probe_rows.cpp tables it. TO ADD A KIND: an enumerator before Count and its name at the same place.
// The names are on disk in dev saves: never rename one.
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string_view>

namespace MFO::SelfTest {

    enum class FixtureKind : std::uint8_t { Item, Spell, Spawn, Hurt, Lend, LendP, NoRegen, Stow, Count };
    inline constexpr const char* kFixtureKindNames[] = { "item", "spell", "spawn", "hurt", "lend", "lendp", "norate", "stow" };
    static_assert(std::size(kFixtureKindNames) == static_cast<std::size_t>(FixtureKind::Count));

    [[nodiscard]] constexpr const char* FixtureKindName(FixtureKind a_kind) { return kFixtureKindNames[static_cast<std::size_t>(a_kind)]; }
    [[nodiscard]] constexpr std::optional<FixtureKind> FixtureKindOf(std::string_view a_name) {
        for (std::size_t i = 0; i < std::size(kFixtureKindNames); ++i)
            if (a_name == kFixtureKindNames[i]) return static_cast<FixtureKind>(i);
        return std::nullopt;
    }

}
