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
//   buffpotion.type_unlocks (marth 2026-11-30: "above 3 of one type unlocks that type"): the follower is given kStockFixture Potions of Resist Fire.
//   The test waits until the real SpellBook measure counts them in his PER-TYPE stock (Kit::buffTypes, BuffTypeStock::Of), then runs the REAL
//   generator on a WEAK fire foe (far below his level: today's rule barely needs the potion) with the SHIPPED WorthTable buff-type rows (a
//   potions.txt edit is logged, not tested):
//     (a) his Resist Fire type stock counts at least the fixture potions;
//     (b) at his stock the type is unlocked: the Resist Fire candidate's worth is 1 (the gate open at any price), HIGHER than with the same book
//         at the reserve (3 of the type: today's emergency rule);
//     (c) with buffTypeRule 0 (the rule off) the worth at his real stock is exactly the at-reserve worth.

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
            // field 1214c saved FAIL ("fire foe 0.000" with 1 carried): since the worth rule (11-13) and the per-type unlock (marth 11-30, "above 3
            // of one type unlocks that type") one potion at full health is the designed 0 (the emergency rule). This test judges the ELEMENT match,
            // so it scores with the shipped buff-type rows on a snapshot whose Resist Fire type is OPEN (BuffStep); buffpotion.type_unlocks judges the unlock.
            Iaus::Tuning t = Iaus::DefaultTuning();
            const Iaus::WorthTable shipped{};
            t.worth.buffTypeReserve = shipped.buffTypeReserve; t.worth.buffTypeRule = shipped.buffTypeRule;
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
            s.book.kit.buffTypes.kind[fi] = static_cast<std::int32_t>(Iaus::WorthTable{}.buffTypeReserve) + 1;   // the type OPEN (see ResistFireScore)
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


        // ── buffpotion.type_unlocks ──
        constexpr std::int32_t kStockFixture = 20;   // well above WorthTable{}.buffTypeReserve (3): the type is unlocked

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
            const std::int32_t stock = book->kit.buffTypes.Of(Iaus::BuffKind::ResistFire, -1);
            Iaus::Tuning t = Iaus::DefaultTuning();
            const Iaus::WorthTable live = t.worth, shipped{};
            t.worth.buffTypeReserve = shipped.buffTypeReserve; t.worth.buffTypeRule = shipped.buffTypeRule;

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
            Iaus::Snapshot reserve = s;
            reserve.book.kit.buffTypes.kind[fi] = static_cast<std::int32_t>(shipped.buffTypeReserve);
            const float atReserve = ResistFireWorth(reserve, t);
            Iaus::Tuning off = t;
            off.worth.buffTypeRule = 0.0f;
            const float offHigh = ResistFireWorth(s, off);
            const std::string ev = std::format("Resist Fire type stock {} (fixture {}, shipped reserve {:.0f} rule {:.0f}; live {:.0f} / {:.0f}); Resist Fire worth vs a weak fire foe: "
                                               "at his stock {:.3f}, at the reserve {:.3f}, rule off {:.3f}",
                                               stock, kStockFixture, shipped.buffTypeReserve, shipped.buffTypeRule, live.buffTypeReserve, live.buffTypeRule, high, atReserve, offHigh);
            if (stock < kStockFixture) return Step::Fail("his per-type stock does not count the fixture potions: " + ev);
            if (!(high == 1.0f && high > atReserve)) return Step::Fail("an unlocked type's worth is not 1 above the at-reserve worth: " + ev);
            if (offHigh != atReserve) return Step::Fail("with the rule off the worth at a high stock is not today's: " + ev);
            return Step::Pass(ev);
        }

    }

    void RegisterBuffPotion() {
        Register({ "buffpotion.resist_scores", "1dfcuabd18f",
                   "(self-setup) one Potion of Resist Fire is added to his pack; the real SpellBook measure + Generate + ScoreOne run on a synthetic fire foe (no spawn, nothing is drunk)",
                   60.0f, BuffPre, BuffFix, BuffStep, nullptr });
        Register({ "buffpotion.type_unlocks", "1dfcuabd18f",
                   "(self-setup) 20 Potions of Resist Fire are added to his pack; the real SpellBook measure counts his per-type stock, Generate runs on a weak synthetic fire foe "
                   "with the shipped buff-type rows (marth 11-30: above 3 of one type unlocks that type; no spawn, nothing is drunk)",
                   60.0f, BuffPre, StockFix, StockStep, nullptr });
    }

}
