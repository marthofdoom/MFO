#!/usr/bin/env python3
# tools/gpu/w0/patch_gen.py <native dir with kernel/KGenerate.h + KDecide.h (GPU slice G6n)> <out dir> -- the two texts P1 runs, made from the sim's own by the
# substitutions below, each of which must match exactly once (a moved text stops the build here). What they add, and nothing else:
#   KGenerate.h  the book's casts in PARTS: 0 whole (as before), 1 the board's part (his best option on each foe, then one ITEM a (spell, target) pair),
#                2 one item (one candidate a lane), 3 one (offense spell, foe) of the yardstick (his best option on each foe) when the board's part left it to items
#   KDecide.h    a candidate list that carries scores already taken (PreList) is not scored again
import sys, pathlib
src, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]) / "iaus" / "kernel"; out.mkdir(parents=True, exist_ok=True)
def go(name, subs):
    s = (src / "iaus" / "kernel" / name).read_text()
    for a, b in subs:
        if s.count(a) != 1: sys.exit(f"patch_gen: {name}: {s.count(a)} matches of: {a[:90]!r}")
        s = s.replace(a, b)
    (out / name).write_text(s)
go("KGenerate.h", [
 ("    struct GeneratedK : GenScalars {\n", "    struct ItemK { std::uint32_t lane = 0, slot = 0; std::uint16_t entry = 0; std::uint8_t to = 0, kind = 0; };   // W0: one (spell, target) pair\n"
  "    struct GeneratedK : GenScalars {\n        int part = 0; const ItemK* item = nullptr; void* keep = nullptr; ItemK* items = nullptr; int nItems = 0; bool yards = false;   // W0\n"),
 ("            bool fleeRun = false;       // card G3: a non-sneak flee run stands: no offense is generated, his own heals are boosted\n",
  "            bool fleeRun = false;\n            Foes savedFoes; Party savedParty; bool savedCaster = false; float savedOn[Prune::kTopFoes] = {}, savedRaw[Prune::kTopFoes] = {};   // W0\n"),
 ("            typename X::Party party = ScratchList<typename X::Party, Kernel::GenSlot::Party>(x.out); party.push_back(&s.self);",
  "            const int part = x.out.part;\n            typename X::Party party = part == 2 ? x.savedParty : ScratchList<typename X::Party, Kernel::GenSlot::Party>(x.out); if (part != 2) party.push_back(&s.self);"),
 ("            for (const auto& a : s.allies)\n                if (Readable(a)) party.push_back(&a);\n", "            if (part != 2) for (const auto& a : s.allies)\n                if (Readable(a)) party.push_back(&a);\n"),
 ("            bool casterOnMe = false;\n            for (const auto* f : a_foes)", "            bool casterOnMe = part == 2 && x.savedCaster;\n            if (part != 2) for (const auto* f : a_foes)"),
 ("            for (const auto& o : s.book.entries) {\n                if (o.source != SpellSource::Spell || o.drop != Prune::Drop::Keep || o.nature != Prune::Nature::Offense) continue;\n                if (!o.measured",
  "            if (part == 2) for (std::size_t i = 0; i < Prune::kTopFoes; ++i) { bestOn[i] = x.savedOn[i]; bestRaw[i] = x.savedRaw[i]; }\n"
  "            const auto emit = [&](const auto& en, std::size_t to, int kind) { Kernel::ItemK it; it.entry = static_cast<std::uint16_t>(&en - s.book.entries.begin()); it.to = static_cast<std::uint8_t>(to); it.kind = static_cast<std::uint8_t>(kind); x.out.items[x.out.nItems++] = it; };\n"
  "            const bool leave = part == 1 && x.out.yards;\n"
  "            const Kern::KSpan<const typename X::E> yard = part == 3 ? Kern::KSpan<const typename X::E>(s.book.entries.begin() + x.out.item->entry, 1) : Kern::KSpan<const typename X::E>(s.book.entries.begin(), static_cast<int>(s.book.entries.end() - s.book.entries.begin()));\n"
  "            if (part != 2) for (const auto& o : yard) {\n                if (o.source != SpellSource::Spell || o.drop != Prune::Drop::Keep || o.nature != Prune::Nature::Offense) continue;\n                if (!o.measured"),
 ("            for (const auto& e : s.book.entries) {\n                if (e.source == SpellSource::Staff) continue;        // staves: the posture layer\n",
  "            if (part == 1) { x.savedParty = party; x.savedCaster = casterOnMe; for (std::size_t i = 0; i < Prune::kTopFoes; ++i) { x.savedOn[i] = bestOn[i]; x.savedRaw[i] = bestRaw[i]; } }\n"
  "            if (part == 3) { x.savedOn[x.out.item->to] = bestOn[x.out.item->to]; x.savedRaw[x.out.item->to] = bestRaw[x.out.item->to]; return; }\n"
  "            const Kern::KSpan<const typename X::E> lot = part == 2 ? Kern::KSpan<const typename X::E>(s.book.entries.begin() + x.out.item->entry, 1) : Kern::KSpan<const typename X::E>(s.book.entries.begin(), static_cast<int>(s.book.entries.end() - s.book.entries.begin()));\n"
  "            for (const auto& e : lot) {\n                if (e.source == SpellSource::Staff) continue;        // staves: the posture layer\n"),
 ("                if (selfArea) {\n", "                if (selfArea && !leave) {\n"),
 ("                for (std::size_t ti = 0; ti < x.top.size(); ++ti) {\n                    const auto& foe = *x.top[ti];\n",
  "                for (std::size_t ti = part == 3 ? x.out.item->to : 0; ti < (part == 3 ? x.out.item->to + std::size_t{ 1 } : x.top.size()); ++ti) {\n                    if (leave) { emit(o, ti, 5); continue; }\n                    const auto& foe = *x.top[ti];\n"),
 ("                const auto base = [&](const typename X::C* a_target) {\n",
  "                if (part == 1) {   // the pairs' cheap tests; the rest is the item's own\n"
  "                    if (e.nature == Prune::Nature::Offense || e.nature == Prune::Nature::Control) {\n"
  "                        if (x.fleeRun || (!scroll && CloseRefused(x, e)) || CastBarred(x, e)) continue;\n"
  "                        for (std::size_t ti = 0; ti < x.top.size(); ++ti) { const auto* foe = x.top[ti];\n"
  "                            if (foe->noApproach || (e.undeadOnly && !foe->undead) || (e.selfDelivery && e.areaUnits > 0.0f && !(Finite(foe->dist, 1.0e9f) <= e.FoeUnits()))) continue;\n"
  "                            emit(e, ti, e.nature == Prune::Nature::Offense ? 0 : 1); }\n"
  "                    } else if (e.nature == Prune::Nature::Heal || e.nature == Prune::Nature::Buff) {\n"
  "                        const bool heal = e.nature == Prune::Nature::Heal; std::size_t at = 0;\n"
  "                        for (const auto* r : party) { const std::size_t me = at++; const bool self = r == &s.self; if (!self && e.selfDelivery && !e.AllyRoadTo(r->id)) continue;\n"
  "                            if (heal ? !Prune::Hurt(self ? x.selfHp : Pct(r->hp, r->hpMax)) : Kernel::Contains(e.activeOn, r->id)) continue;\n"
  "                            emit(e, me, heal ? 2 : 3); }\n"
  "                    } else emit(e, 0, 4);\n"
  "                    continue;\n                }\n"
  "                const auto base = [&](const typename X::C* a_target) {\n"),
 ("                    if (CastBarred(x, e)) { ++x.out.droppedTarget; break; }   // (the guard / holdQuiet gates were met above; this is the blast-area one)\n                    for (std::size_t ti = 0; ti < x.top.size(); ++ti) {",
  "                    if (CastBarred(x, e)) { ++x.out.droppedTarget; break; }\n                    for (std::size_t ti = part == 2 ? x.out.item->to : 0; ti < (part == 2 ? x.out.item->to + std::size_t{ 1 } : x.top.size()); ++ti) {"),
 ("                    for (const auto* r : party) {\n                        const bool self = r == &s.self;\n                        // self-delivery",
  "                    const Kern::KSpan<const typename X::C* const> whom = part == 2 ? Kern::KSpan<const typename X::C* const>(party.data() + x.out.item->to, 1) : Kern::KSpan<const typename X::C* const>(party.data(), static_cast<int>(party.size()));\n"
  "                    for (const auto* r : whom) {\n                        const bool self = r == &s.self;\n                        // self-delivery"),
 ("            Casts(x, foes);\n        }\n        return;\n", "            Casts(x, foes);\n        }\n        if (out.part == 1) { x.savedFoes = foes; new (out.keep) X(x); }   // W0\n        return;\n"),
])
go("KDecide.h", [
 ("            const detail::ScoreOut o = Kernel::Score(c, recent, pv, tv, SetOf(a_sets, c.family, c.scrollOf), in.rapportRank, bestHeal, mom, cutoff, nullptr);\n            if (o.vetoed) {",
  "            detail::ScoreOut o; bool have = false;\n"
  "            if constexpr (requires { cands.pre; }) if (!DependsOnHeal(c.family)) { have = true; o = cands.pre[i]; o.score *= mom; if (prune && !o.vetoed && o.score < cands.pre.cut) o.pruned = true; }   // W0\n"
  "            if (!have) o = Kernel::Score(c, recent, pv, tv, SetOf(a_sets, c.family, c.scrollOf), in.rapportRank, bestHeal, mom, cutoff, nullptr);\n            if (o.vetoed) {"),
])
