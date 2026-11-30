// THE BUFF-POTION SELF-TEST (dev builds only; feat/buff-potions, ClickUp 1dfcuabd18f). Same rules as TestsT2.cpp: reads only inside step(), the
// runner adds the fixture potion and puts it back. One test:
//
//   buffpotion.resist_scores: the follower is given ONE Potion of Resist Fire (Skyrim.esm, a list-agnostic base form). The test waits until the
//   SpellBook mirror (the real main-thread measure: catalog-first classification, the live-effect read) shows that potion under the Resist Fire
//   kind, then runs the REAL generator and scorer on the book with a synthetic fight:
//     (a) a foe on him whose spell is fire        -> a DrinkBuff candidate for Resist Fire exists and scores above the act floor;
//     (b) the same foe with no element (a plain brawler) -> that candidate scores 0 (buff_threat vetoes: nothing to resist);
//     (c) the kind already live on him            -> it scores 0 (already_active gate).
//   The potion is never drunk and no foe is spawned: what is judged is the family's scoring of the real kit, not the drink road (the road is the
//   restore potions' own EquipObject road, MAP.md "DRINK ROAD").
//
//   buffpotion.stock_loosens (marth 2026-11-30: "Depends on number in stock. A high volume loosens to a cap."): the follower is given kStockFixture
//   Potions of Resist Fire. The test waits until the real SpellBook measure counts them in his BUFF STOCK (Kit::buffPotions, read through BuffStockOf,
//   each potion once), then runs the REAL generator on a WEAK fire foe (far below his level: today's rule barely needs the potion) with the SHIPPED
//   WorthTable buff-stock rows (a potions.txt edit is logged, not tested):
//     (a) BuffStockOf counts at least the fixture potions;
//     (b) the Resist Fire candidate's worth with his real stock is HIGHER than with the same book at stock 0 (the stock lends the kind a need);
//     (c) with buffStockNeed 0 (the rule off) the worth at his real stock is exactly the stock-0 worth (low stock / off = today's rule).

#include "selftest/SelfTest_internal.h"
#include "iaus/Generate.h"
#include "iaus/SpellBook.h"
#include "ItemCatalog.h"
#include "logistics/PotionFx.h"

namespace MFO::SelfTest {

    namespace {

        constexpr RE::FormID kResistFire50Local = 0x0003EAE9;   // ALCH ResistFire50 (Skyrim.esm, verified 2026-11-12 with tools/esp_inspect.py)

        const char* BuffPre(Ctx& c) {
            const RE::FormID pot = VanillaForm(kResistFire50Local);
            auto*            alc = pot ? RE::TESForm::LookupByID<RE::AlchemyItem>(pot) : nullptr;
            if (!alc) return "Skyrim.esm ResistFire50 (0003EAE9) resolvable";
            c.s->set[0] = { pot };
            return nullptr;
        }
        void BuffFix(Ctx& c, FixtureRequest& r) { r.items.push_back({ c.s->set[0][0], 1 }); }

        // The Resist Fire candidate of a generated set, scored with the shared catalogue; -1 = no such candidate.
        float ResistFireScore(const Iaus::Snapshot& a_snap, const Iaus::ClassGate& a_gate) {
            const auto& t = Iaus::DefaultTuning();
            const auto  gen = Iaus::Generate(a_snap, a_gate, t);
            for (const auto& cand : gen.actions)
                if (cand.family == Iaus::Family::DrinkBuff && cand.f.buffKind == static_cast<std::uint8_t>(Iaus::BuffKind::ResistFire))
                    return Iaus::ScoreOne(cand, Iaus::Mind{}, Iaus::Profile{}, t, 3, 0.0f, nullptr);
            return -1.0f;
        }

        Step BuffStep(Ctx& c) {
            const RE::FormID pot = c.s->set[0][0];
            if (CountItem(c.follower, pot) < 1) {
                if (c.elapsed > 20.0f) return Step::Fail("the fixture Potion of Resist Fire never reached his pack");
                return Step::Continue();
            }
            const auto book = Iaus::SpellBook::Read(c.follower);   // posts a refresh when stale; the container sink dirties it on the fixture add
            const std::size_t fi = static_cast<std::size_t>(Iaus::BuffKind::ResistFire);
            if (!book || book->kit.buff[fi].count < 1) {
                if (c.elapsed > 30.0f)
                    return Step::Fail(std::format("the SpellBook never showed the potion under Resist Fire (book {}, count {})", book ? "read" : "none",
                                                  book ? book->kit.buff[fi].count : -1));
                return Step::Continue();
            }
            const Iaus::PotionBuff& b = book->kit.buff[fi];
            if (b.form != pot) return Step::Fail(std::format("Resist Fire's best potion is {:08X}, not the fixture {:08X}", b.form, pot));
            auto* alc = RE::TESForm::LookupByID<RE::AlchemyItem>(pot);
            const bool viaCatalog = Catalog::PotionEffects(pot) != nullptr;

            Iaus::Snapshot s;
            s.hasBook = true;
            s.book = *book;
            s.book.kit.buff[fi].active = false;   // judge the scoring, not whatever he has on at this moment
            s.playerId = 0x14;
            s.drawn = Iaus::PostureKind::Melee;
            s.meleeReach = 200.0f;
            s.combatSec = 0.0f;
            s.self.id = c.id; s.self.hp = s.self.hpMax = 100.0f; s.self.sp = s.self.spMax = 100.0f; s.self.mp = s.self.mpMax = 100.0f; s.self.level = 10;
            Iaus::Combatant foe;
            foe.id = 0x00000F01; foe.hp = foe.hpMax = 100.0f; foe.dist = 300.0f; foe.level = 10; foe.targetId = c.id;
            foe.caster = true; foe.incomingAv = 41;   // a fire mage on him (RE::ActorValue::kResistFire)
            s.foes.push_back(foe);
            const Iaus::ClassGate gate{};   // unresolved: nothing class-gated

            const float fire = ResistFireScore(s, gate);
            s.foes[0].caster = false; s.foes[0].incomingAv = -1;
            const float plain = ResistFireScore(s, gate);
            s.foes[0].caster = true; s.foes[0].incomingAv = 41;
            s.book.kit.buff[fi].active = true;
            const float live = ResistFireScore(s, gate);

            const float floor = Iaus::DefaultTuning().actFloor;
            const std::string ev = std::format("'{}' ({:08X}) classified by the {}: Resist Fire magnitude {:.0f} for {:.0f} s, {} carried; family drink_buff scores: fire foe {:.3f} "
                                               "(act floor {:.2f}), foe with no element {}, kind already live {}",
                                               alc && alc->GetName() ? alc->GetName() : "?", pot, viaCatalog ? "patcher catalog" : "runtime fallback", b.magnitude,
                                               b.duration, b.count, fire, floor, plain <= 0.0f ? "0/none" : std::format("{:.3f}", plain),
                                               live <= 0.0f ? "0/none" : std::format("{:.3f}", live));
            if (!(fire > floor)) return Step::Fail("the matching threat does not score above the act floor: " + ev);
            if (plain > 0.0f) return Step::Fail("a foe with no element still scores the resist potion: " + ev);
            if (live > 0.0f) return Step::Fail("a kind already live still scores: " + ev);
            return Step::Pass(ev);
        }


        // ── buffpotion.stock_loosens ──
        constexpr std::int32_t kStockFixture = 20;   // = WorthTable{}.buffStockFull: the stock's full loosening (checked in the step)

        void StockFix(Ctx& c, FixtureRequest& r) { r.items.push_back({ c.s->set[0][0], kStockFixture }); }

        // The Resist Fire candidate's Facts::consumableWorth under a_t; -2 = no such candidate.
        float ResistFireWorth(const Iaus::Snapshot& a_snap, const Iaus::Tuning& a_t) {
            const auto gen = Iaus::Generate(a_snap, Iaus::ClassGate{}, a_t);
            for (const auto& cand : gen.actions)
                if (cand.family == Iaus::Family::DrinkBuff && cand.f.buffKind == static_cast<std::uint8_t>(Iaus::BuffKind::ResistFire)) return cand.f.consumableWorth;
            return -2.0f;
        }

        Step StockStep(Ctx& c) {
            const RE::FormID pot = c.s->set[0][0];
            if (CountItem(c.follower, pot) < kStockFixture) {
                if (c.elapsed > 20.0f) return Step::Fail(std::format("the {} fixture Potions of Resist Fire never reached his pack", kStockFixture));
                return Step::Continue();
            }
            const auto book = Iaus::SpellBook::Read(c.follower);
            const std::size_t fi = static_cast<std::size_t>(Iaus::BuffKind::ResistFire);
            if (!book || book->kit.buff[fi].count < kStockFixture) {
                if (c.elapsed > 30.0f)
                    return Step::Fail(std::format("the SpellBook never counted the fixture potions under Resist Fire (book {}, count {})", book ? "read" : "none",
                                                  book ? book->kit.buff[fi].count : -1));
                return Step::Continue();
            }
            const std::int32_t stock = Iaus::BuffStockOf(book->kit);
            Iaus::Tuning t = Iaus::DefaultTuning();
            const Iaus::WorthTable live = t.worth, shipped{};
            t.worth.buffStockFrom = shipped.buffStockFrom; t.worth.buffStockFull = shipped.buffStockFull; t.worth.buffStockNeed = shipped.buffStockNeed;

            Iaus::Snapshot s;
            s.hasBook = true;
            s.book = *book;
            s.book.kit.buff[fi].active = false;
            s.playerId = 0x14;
            s.drawn = Iaus::PostureKind::Melee;
            s.meleeReach = 200.0f;
            s.combatSec = 0.0f;
            s.self.id = c.id; s.self.hp = s.self.hpMax = 100.0f; s.self.sp = s.self.spMax = 100.0f; s.self.mp = s.self.mpMax = 100.0f; s.self.level = 30;
            Iaus::Combatant foe;
            foe.id = 0x00000F01; foe.hp = foe.hpMax = 100.0f; foe.dist = 300.0f; foe.level = 2; foe.targetId = c.id;   // a weak fire mage on him
            foe.caster = true; foe.incomingAv = 41;
            s.foes.push_back(foe);

            const float high = ResistFireWorth(s, t);
            Iaus::Snapshot zero = s;
            zero.book.kit.buffPotions = 0;
            const float none = ResistFireWorth(zero, t);
            Iaus::Tuning off = t;
            off.worth.buffStockNeed = 0.0f;
            const float offHigh = ResistFireWorth(s, off);
            const std::string ev = std::format("buff stock {} (fixture {}, shipped from {:.0f} full {:.0f} need {:.2f}; live {:.0f} / {:.0f} / {:.2f}); Resist Fire worth vs a weak fire foe: "
                                               "at his stock {:.3f}, at stock 0 {:.3f}, rule off {:.3f} (lent need {:.3f})",
                                               stock, kStockFixture, shipped.buffStockFrom, shipped.buffStockFull, shipped.buffStockNeed, live.buffStockFrom, live.buffStockFull,
                                               live.buffStockNeed, high, none, offHigh, Iaus::BuffStockNeed(stock, t.worth));
            if (stock < kStockFixture) return Step::Fail("BuffStockOf does not count the fixture potions: " + ev);
            if (!(high > none)) return Step::Fail("a high stock does not raise the buff potion's worth: " + ev);
            if (offHigh != none) return Step::Fail("with the rule off the worth at a high stock is not today's: " + ev);
            return Step::Pass(ev);
        }

    }

    void RegisterBuffPotion() {
        Register({ "buffpotion.resist_scores", "1dfcuabd18f",
                   "(self-setup) one Potion of Resist Fire is added to his pack; the real SpellBook measure + Generate + ScoreOne run on a synthetic fire foe (no spawn, nothing is drunk)",
                   60.0f, BuffPre, BuffFix, BuffStep, nullptr });
        Register({ "buffpotion.stock_loosens", "1dfcuabd18f",
                   "(self-setup) 20 Potions of Resist Fire are added to his pack; the real SpellBook measure counts his buff stock, Generate runs on a weak synthetic fire foe "
                   "with the shipped buff-stock rows (marth 11-30: a high stock loosens buff drinking, capped; no spawn, nothing is drunk)",
                   60.0f, BuffPre, StockFix, StockStep, nullptr });
    }

}
