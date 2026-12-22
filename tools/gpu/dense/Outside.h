#pragma once
// tools/gpu/dense/Outside.h -- THE PLANTS OF THE REFUSALS: each row puts a board outside the domain of the dense text in one way. check --outside N wants every changed board
// refused for the row's own reason (Prep.h Why), or, where `why` is wKinds, the rule is WRITTEN and the changed board is answered like the reference. TO ADD A REFUSAL: a row
// (plants.sh runs them all). `f` changes the board or the file's tuning and says whether it did.
#include "gpu/dense/Gen.h"
#include "gpu/dense/Prep.h"
namespace Dn {
    struct OutsideRow { const char* name; int why; bool (*f)(Boards&, BoardK&, Keep&); };
    template <class T> T& Rw(const T& x) { return const_cast<T&>(x); }
    inline Kernel::SpellEntryView* BookRow(BoardK& b, int skip = 0) { for (const auto& e : b.sn.book.entries) if (e.source == SpellSource::Spell && e.drop == Prune::Drop::Keep && Prune::FamilyOf(e.nature) != Family::kCount && skip-- == 0) return &Rw(e); return nullptr; }
    inline bool Curve_(Boards& B, Cons c, auto&& f) { f(B.T.curve[static_cast<std::size_t>(c)]); return true; }
#define DN_O(name, why, ...) { name, why, [](Boards& B, BoardK& b, Keep& keep) -> bool { (void)B; (void)b; (void)keep; __VA_ARGS__ } }
#define DN_FOE(name, why, ...) DN_O(name, why, if (!b.sn.foes.count) return false; auto& f = Rw(b.sn.foes[b.sn.foes.count - 1]); __VA_ARGS__; return true;)
#define DN_ROW(name, why, ...) DN_O(name, why, auto* e = BookRow(b); if (!e) return false; __VA_ARGS__; return true;)
#define DN_T(name, why, ...) DN_O(name, why, __VA_ARGS__; return true;)
    inline constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
    inline const OutsideRow kOutsideRows[] = {
        DN_T("the live spell worth is on", wLive, B.T.spellWorth.live = 0.5f), DN_O("one foe too many", wActors, if (!b.sn.foes.count) return false; std::vector<Kernel::CombatantView> l; for (int i = 0; i <= kFoes; ++i) { l.push_back(b.sn.foes[i % b.sn.foes.count]); if (i >= b.sn.foes.count) l.back().id += 0x700000u + static_cast<u32>(i); } b.sn.foes = Keep::Put(keep.fo, std::move(l)); return true;),
        DN_O("one ally too many", wActors, if (!b.sn.allies.count) return false; std::vector<Kernel::CombatantView> l; for (int i = 0; i <= kAllies; ++i) { l.push_back(b.sn.allies[i % b.sn.allies.count]); if (i >= b.sn.allies.count) l.back().id += 0x700000u + static_cast<u32>(i); } b.sn.allies = Keep::Put(keep.fo, std::move(l)); return true;),
        DN_ROW("a resist of actor value 39", wElement, e->resistAv = 39), DN_FOE("a foe without a health maximum", wBody, f.hpMax = 0.0f), DN_FOE("a foe without an id", wBody, f.id = 0u), DN_O("one form twice in the book", wTwice, auto *e = BookRow(b), *g = BookRow(b, 1); if (!g) return false; g->form = e->form; return true;),
        DN_T("seven tries", wKeep, B.T.maxTries = 7), DN_T("one try at rank V", wKeep, B.T.maxTries = 1; b.in.rapportRank = 5), DN_T("a gate that does not close (WillWork)", wGate, Curve_(B, Cons::WillWork, [](Curve& c) { c.a = 0.3f; })), DN_T("a gate with a floor (HealReach)", wGate, Curve_(B, Cons::HealReach, [](Curve& c) { c.floor = 0.1f; })), DN_T("a gate that never opens (HandFree)", wGate, Curve_(B, Cons::HandFree, [](Curve& c) { c.b = 0.0f; })),
        DN_T("a curve that is not a number", wCurve, Curve_(B, Cons::FoeThreat, [](Curve& c) { c.a = kNaN; })), DN_T("a power that falls", wCurve, Curve_(B, Cons::FoeThreat, [](Curve& c) { c = Curve{}; c.kind = CurveKind::Pow; c.a = -1.0f; })), DN_T("a negative family weight", wCurve, B.T.actionWeight[static_cast<std::size_t>(Family::Attack)] = -1.0f), DN_T("an infinite family weight", wCurve, B.T.actionWeight[static_cast<std::size_t>(Family::Attack)] = kInf),
        DN_T("a negative act floor", wTuning, B.T.actFloor = -0.1f), DN_T("a negative margin", wTuning, B.T.preemptMargin = -0.1f), DN_T("a momentum that is not a number", wTuning, B.T.momentum = kNaN), DN_T("a worth table with a hole", wTuning, B.T.worth.hurtWeight = kNaN), DN_T("an infinite rank floor", wTuning, B.T.sharp[2].floor = kInf),
        DN_FOE("a foe at an infinite distance", wNumber, f.dist = kInf), DN_FOE("a foe whose place is not a number", wNumber, f.x = kNaN), DN_FOE("a foe whose damage is not a number", wNumber, f.hit = kNaN), DN_FOE("a foe whose armour is not a number", wNumber, f.armor = kNaN), DN_FOE("a foe whose magic resist is infinite", wNumber, f.magicResist = kInf), DN_T("his health is not a number", wNumber, b.sn.self.hp = kNaN), DN_T("his health is negative", wNumber, b.sn.self.hp = -1.0f), DN_T("his magicka is not a number", wNumber, b.sn.self.mp = kNaN),
        DN_ROW("a spell of infinite range", wNumber, e->reach = kInf), DN_ROW("a spell whose price is not a number", wNumber, e->cost = kNaN), DN_ROW("a spell with a negative price", wNumber, e->cost = -1.0f), DN_T("an infinite melee reach", wNumber, b.sn.meleeReach = kInf), DN_T("the purse is not a number", wNumber, b.sn.book.kit.gold = kNaN),
        DN_O("a bystander whose place is not a number", wNumber, std::vector<AreaActor> l(1); l[0].id = 0xA00u; l[0].x = kNaN; b.sn.areaPicture = AreaPicture::Ready; b.sn.areaActors = Keep::Put(keep.ar, std::move(l)); return true;),
        DN_T("he has no level", wLevel, b.sn.self.level = 0), DN_O("two foes with one id", wTwin, if (b.sn.foes.count < 2) return false; Rw(b.sn.foes[1]).id = b.sn.foes[0].id; return true;), DN_FOE("a foe with his own id", wTwin, f.id = b.sn.self.id),
        // the rules that are written
        DN_T("written: he has no stamina", wKinds, b.sn.self.sp = b.sn.self.spMax = 0.0f), DN_T("written: he has no magicka", wKinds, b.sn.self.mp = b.sn.self.mpMax = 0.0f), DN_T("an act floor of 0", wTuning, B.T.actFloor = 0.0f), DN_T("written: the act floor is next to nothing", wKinds, B.T.actFloor = 1e-30f), DN_T("written: the foes have no level", wKinds, for (const auto& f : b.sn.foes) Rw(f).level = 0), DN_T("written: every foe 14,000 units away or more", wKinds, for (const auto& f : b.sn.foes) Rw(f).dist = std::max(f.dist, 14000.0f)),
        DN_O("written: the end of the commit window to a part in a billion", wKinds, if (!b.mind.hasRunning) return false; b.in.commitWindowSec = b.in.now - b.mind.firedAt + ((b.in.seed & 1u) ? 1e-9 : -1e-9); return true;) };
    inline constexpr int kOutsides = static_cast<int>(sizeof kOutsideRows / sizeof kOutsideRows[0]);
    inline bool PutOutside(Boards& B, std::size_t i, int n, Keep& keep) { return n >= 1 && n <= kOutsides && kOutsideRows[n - 1].f(B, B.host[i], keep); }
}
