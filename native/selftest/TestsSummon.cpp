// THE SUMMON COUNT SELF-TESTS (dev builds only; ClickUp 86e3e89w7 slice S1, plan Docs/research/2026-12/summon-count-plan.md
// section 5). They run the per-gambit summon count on the DIRECT ONE-SHOT road (the logistics table, out of combat), before any
// board UI exists:
//   summon.count_one_holds   count 1, limit lifted to 2: exactly one familiar, one cast, the same creature for 15 s (want 1 is
//                            today's behaviour: the "23 Matrons" regression class would show here as a second cast).
//   summon.count_two_oneshot count 2, limit 2: two familiars of the SAME spell alive at once, exactly two casts. This OBSERVES
//                            engine fact F2 (principle 5: a path is observed running before anything is built on it): does the
//                            engine keep two same-spell summons alive, or does the second dismiss the first? Its log answers that
//                            whatever the verdict ("[selftest] summon F2 ..." lines + the evidence).
//   summon.count_capped      count 2, the list's own limit 1 (no lift): one familiar, a Limit verdict seen, one cast, the first
//                            familiar never replaced. INFO (complete, nothing judged) when the list's own limit is 2 or more.
//
// The spell is vanilla Conjure Familiar (Skyrim.esm SPEL 000640B6 "ConjureFamiliar", cost 107, fire-and-forget, effect MGEF
// 000640B4 SummonFamiliar, 60 s; read from the master with tools/esp_inspect.py, 2026-12-08). Nothing list specific.
//
// What the runner changes for a run (SelfTest_internal.h SummonSpec), all memory only and all put back: a temp LOGISTICS row
// "always -> cast Conjure Familiar on self" with the test's count (a run row: the FLWR writer skips it), the spell taught if he
// lacks it, GMST iMaxSummonedCreatures lifted when his limit is below 2, permanent Magicka lent to cover three casts at the cost-parity
// price (magickaLendCover, field 1214c) and kept full, bSubstrateCasts off. The cleanup dispels the run's familiars. NOTHING is written
// to any co-save. A summon run never runs beside a spawn (fight) run (Runner.cpp NeedsPeace, field 1214c): another follower's spawned
// foe puts the whole party in combat, and the logistics row stops in combat.
//
// Reads in step() are pure: the effect mirror (INVARIANTS #84; the commanded actor's FormID and liveness per effect), the summon
// ledger's dev counters (Actuation::DevReadSummon, a copy under its leaf lock) and the summon slot (g_mx).

#include "selftest/SelfTest_internal.h"
#include "iaus/EffectMirror.h"   // INVARIANTS #84
#include "Config.h"
#include "Runtime.h"
#include "Vocabulary.h"
#include "Followers.h"
#include "classes/Classes.h"
#include "cast/Actuation.h"
#include "cast/SummonRule.h"

#include <algorithm>

namespace MFO::SelfTest {

    namespace {

        constexpr RE::FormID kConjureFamiliar = 0x000640B6;   // Skyrim.esm SPEL ConjureFamiliar (verified in the master, 2026-12-08)

        // Scratch slots (Scratch::n / b), per run.
        enum : int {
            kFirstLiveAt = 0,   // run seconds the first familiar was seen live (0 = not yet)
            kIdA         = 1,   // the first familiar's FormID
            kIdB         = 2,   // the second familiar's FormID (count 2)
            kTwoLiveAt   = 3,   // run seconds two were first seen live together (0 = never)
            kMaxLive     = 4,   // the most live at once
            kALostAt     = 5,   // run seconds the first familiar was first seen NOT live (0 = never)
            kLimitsAtA   = 6,   // the ledger's Limit-verdict count when the first familiar was first seen live
            kSecondCast  = 7,   // run seconds the second cast was first counted (0 = never)
        };
        enum : int { kF2Logged = 0, kTwoLogged = 1 };

        struct Live {
            std::vector<RE::FormID> ids;      // this spell's live commanded creatures
            int                     effects = 0;   // this spell's summon effects on him, any state
            bool                    read = false;
        };
        Live LiveFamiliars(RE::Actor* a_follower, RE::FormID a_spell) {
            Live out;
            const auto fx = EffectMirror::Get(a_follower);
            if (!fx) return out;
            out.read = true;
            for (const auto& e : fx->fx) {
                if (!e.spell || e.spell->GetFormID() != a_spell || !e.summon) continue;
                ++out.effects;
                if (e.commandedLive && e.commandedId) out.ids.push_back(e.commandedId);
            }
            return out;
        }
        bool Has(const Live& a_l, RE::FormID a_id) { return std::find(a_l.ids.begin(), a_l.ids.end(), a_id) != a_l.ids.end(); }
        std::string Ids(const Live& a_l) {
            std::string o;
            for (const auto id : a_l.ids) o += std::format("{}{:08X}", o.empty() ? "" : " ", id);
            return o.empty() ? std::string("none") : o;
        }
        SummonRunSlot Slot() {
            std::lock_guard lk(g_mx);
            return g_summonSlot;
        }
        const char* VerdictWord(int a_v) {
            static constexpr const char* k[] = { "none", "cast", "live", "landing", "limit", "failed" };
            return a_v >= 0 && a_v < 6 ? k[a_v] : "?";
        }
        // The common evidence tail: casts, verdicts, the facts behind the last verdict, the slot's limit, the live creatures.
        std::string Facts(const Ctx& c, const Live& a_l) {
            const RE::FormID sp = c.s->set[0].empty() ? 0 : c.s->set[0][0];
            const auto       v  = Actuation::DevReadSummon(c.id, sp);
            const auto       sl = Slot();
            return std::format("casts {}, Limit verdicts {}, last verdict {} (facts: own live {}, own effects {}, listed {}, limit {}); "
                               "limit at setup {} -> {}{}; live now {} ({} effect(s)); max live {:.0f}",
                               v.casts, v.limitVerdicts, VerdictWord(v.lastVerdict), v.ownLive, v.ownEffects, v.listed, v.limit,
                               sl.limitBefore, sl.limitAfter, sl.lifted ? std::format(" (GMST lifted {} -> {})", sl.gmstBefore, sl.gmstSet) : "",
                               Ids(a_l), a_l.effects, c.s->n[kMaxLive]);
        }
        // The row never cast in the window (SELFTEST.md 8.1 item 5). The setup is in place for the whole run (the temp row, the spell taught,
        // Magicka kept full, the limit read, bSubstrateCasts off) and the step RETRYs the moment combat starts, so out of combat at the
        // timeout a zero cast count is the product not acting (the exclusive logistics seam, logistics/Service.cpp ServiceRunRowsOnly, or
        // the summon road itself): FAIL. In combat at the timeout: RETRY (the logistics row stops in combat).
        // A spell no longer on him is the FIXTURE gone (the teach), not the product: RETRY (review F3 of 1d9fca2b). Every skip of the seam
        // (cannot act, a substrate pair, the spell) has its own [logistics] self-test run row line for the run.
        Step NeverCast(Ctx& c, const Live& a_l) {
            const auto why = std::format("the row never cast in {:.0f} s (see the [summon] and [logistics] self-test run row lines): {}", c.timeout,
                                         Facts(c, a_l));
            auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(c.s->set[0][0]);
            if (!sp || !c.follower->HasSpell(sp)) return Step::Retry("fixture: the taught Conjure Familiar is not on him at the timeout; " + why);
            return c.inCombat ? Step::Retry("combat at the timeout; " + why) : Step::Fail(why);
        }

        // ── shared precondition + fixtures ─────────────────────────────────────────────────────────────────────────────
        const char* SummonPre(Ctx& c) {
            if (c.inCombat) return "out of combat (the summon row is a logistics row)";
            if (!Config::g_logistics.load()) return "bLogistics = 1 (the summon row is a logistics row; the switch stops every logistics row)";
            if (!Runtime::CastPathsVerified()) return "a runtime whose cast paths are verified (1.6.1170 / 1.6.1179 / 1.5.97 / 1.7.104)";
            const RE::FormID spID = VanillaForm(kConjureFamiliar);
            auto*            sp   = spID ? RE::TESForm::LookupByID<RE::SpellItem>(spID) : nullptr;
            if (!sp || !Actuation::IsSummonSpell(sp)) return "Skyrim.esm Conjure Familiar (000640B6) resolvable as a summon spell";
            {
                std::lock_guard lk(g_mx);
                if (g_summonSlot.token != 0) return "no other summon run in flight (the summon slot is busy)";
            }
            const auto fx = EffectMirror::Get(c.follower);
            if (!fx) return "his active effects readable (the effect mirror, next tick)";
            for (const auto& e : fx->fx)
                if (e.summon || e.reanimate) return "no summoned / reanimated creature of his own (wait for it to end)";
            // Magicka: NOT a precondition any more (field 1214c, both followers FAILed "magicka ran short before the cast" on every lap).
            // The direct road's main-thread gate (cast/Summon.cpp SummonOnMain) refuses a pool under the COST-PARITY price P (Tuxborn:
            // E 38.85, P 91.54, his permanent 64 / 67), while this check read the engine cost E, which the worker gate passes. The fixture
            // now LENDS permanent magicka to cover P (magickaLendCover, sized on the main thread where P can be read), and the run keeps it full.
            auto* avo = c.follower->AsActorValueOwner();
            if (!avo) return "an actor value owner";
            c.s->set[0] = { spID };
            // No CalculateMagickaCost here (review F3 of 69fd1931): this runs on the WORKER and the engine cost runs the perk entry point,
            // main thread only. The lend is sized on the main thread (magickaLendCover), which is where his real cost is read.
            c.s->note   = std::format("Conjure Familiar (the fixture lends permanent magicka for the parity cost on the main thread), reserve {:.2f}",
                                      Config::g_magickaReserve.load());
            return nullptr;
        }
        void SummonFix(Ctx& c, FixtureRequest& r, std::uint8_t a_count, bool a_lift) {
            const RE::FormID sp = c.s->set[0][0];
            r.spells.push_back(sp);
            r.magickaLendCover.push_back(sp);   // field 1214c: permanent magicka for the PARITY cost (three casts), taken back at teardown
            TempRow row;
            row.table       = Table::Logistics;
            row.cond        = Vocab::kCondAlways;
            row.act         = Vocab::kActCastSelf;
            row.form        = sp;
            row.summonCount = a_count;
            r.rows.push_back(row);
            r.summon.on           = true;
            r.summon.spell        = sp;
            r.summon.liftTo2      = a_lift;
            r.summon.manaKeepFull = true;
            r.summon.substrateOff = true;
        }
        void FixOne(Ctx& c, FixtureRequest& r) { SummonFix(c, r, 1, true); }
        void FixTwo(Ctx& c, FixtureRequest& r) { SummonFix(c, r, 2, true); }
        void FixCapped(Ctx& c, FixtureRequest& r) { SummonFix(c, r, 2, false); }

        // Track the first familiar (A), the max live, when A was lost. Common to the three steps.
        void Track(Ctx& c, const Live& a_l) {
            auto& n = c.s->n;
            n[kMaxLive] = std::max<double>(n[kMaxLive], static_cast<double>(a_l.ids.size()));
            if (n[kIdA] == 0.0 && !a_l.ids.empty()) {
                n[kIdA]         = a_l.ids.front();
                n[kFirstLiveAt] = c.elapsed;
                n[kLimitsAtA]   = Actuation::DevReadSummon(c.id, c.s->set[0][0]).limitVerdicts;
            }
            const auto a = static_cast<RE::FormID>(n[kIdA]);
            if (a && n[kALostAt] == 0.0 && !Has(a_l, a)) n[kALostAt] = c.elapsed;
        }

        // ── summon.count_one_holds ────────────────────────────────────────────────────────────────────────────────────
        Step OneStep(Ctx& c) {
            if (c.inCombat) return Step::Retry("combat started (the logistics row stops)");
            const auto l = LiveFamiliars(c.follower, c.s->set[0][0]);
            if (!l.read) return Step::Continue();
            Track(c, l);
            const auto v = Actuation::DevReadSummon(c.id, c.s->set[0][0]);
            const auto a = static_cast<RE::FormID>(c.s->n[kIdA]);
            if (l.ids.size() >= 2 || v.casts >= 2)
                return Step::Fail(std::format("count 1 made MORE than one: {}", Facts(c, l)));
            if (a && c.s->n[kALostAt] != 0.0)
                return Step::Retry(std::format("the familiar {:08X} ended before 15 s (t={:.1f}s): {}", a, c.s->n[kALostAt], Facts(c, l)));
            if (a && v.casts == 1 && c.elapsed - c.s->n[kFirstLiveAt] >= 15.0)
                return Step::Pass(std::format("one familiar {:08X} held {:.1f}s, one cast, with room for two: {}", a,
                                              c.elapsed - c.s->n[kFirstLiveAt], Facts(c, l)));
            return Step::Continue();
        }
        Step OneTimeout(Ctx& c) {
            const auto l = LiveFamiliars(c.follower, c.s->set[0][0]);
            const auto v = Actuation::DevReadSummon(c.id, c.s->set[0][0]);
            if (v.casts == 0) return NeverCast(c, l);
            return Step::Fail(std::format("no familiar held 15 s: {}", Facts(c, l)));
        }

        // ── summon.count_two_oneshot (observes F2) ────────────────────────────────────────────────────────────────────
        Step TwoStep(Ctx& c) {
            if (c.inCombat) return Step::Retry("combat started (the logistics row stops)");
            const RE::FormID sp = c.s->set[0][0];
            const auto l = LiveFamiliars(c.follower, sp);
            if (!l.read) return Step::Continue();
            Track(c, l);
            auto&      n = c.s->n;
            const auto v = Actuation::DevReadSummon(c.id, sp);
            const auto a = static_cast<RE::FormID>(n[kIdA]);
            if (v.casts >= 2 && n[kSecondCast] == 0.0) n[kSecondCast] = c.elapsed;
            if (v.casts >= 3)
                return Step::Fail(std::format("a THIRD cast (count 2, limit 2): {}", Facts(c, l)));
            // F2, NEGATIVE: the second cast landed and the first familiar is gone (the engine dismissed it).
            if (a && n[kSecondCast] != 0.0 && n[kALostAt] >= n[kSecondCast] && !l.ids.empty() && !Has(l, a)) {
                if (!c.s->b[kF2Logged]) {
                    c.s->b[kF2Logged] = true;
                    spdlog::warn("[selftest] summon F2 OBSERVED NEGATIVE on {:08X}: the first familiar {:08X} is gone {:.1f}s after the second "
                                 "cast (t={:.1f}s), live now {} -- the engine does NOT keep two of the same spell here", c.id, a,
                                 n[kALostAt] - n[kSecondCast], n[kSecondCast], Ids(l));
                }
                return Step::Fail(std::format("F2 NEGATIVE: the first familiar {:08X} was dismissed when the second landed: {}", a, Facts(c, l)));
            }
            if (l.ids.size() >= 2) {
                if (n[kTwoLiveAt] == 0.0) {
                    n[kTwoLiveAt] = c.elapsed;
                    n[kIdB]       = (l.ids[0] == a) ? l.ids[1] : l.ids[0];
                }
                if (!c.s->b[kTwoLogged]) {
                    c.s->b[kTwoLogged] = true;
                    spdlog::info("[selftest] summon F2 OBSERVED on {:08X}: two familiars of '{}' alive at once ({}) at t={:.1f}s, the first "
                                 "{:08X} {}", c.id, FormName(sp), Ids(l), c.elapsed, a, Has(l, a) ? "still among them" : "NOT among them");
                }
                if (a && Has(l, a) && v.casts == 2 && c.elapsed - n[kTwoLiveAt] >= 3.0)
                    return Step::Pass(std::format("F2 POSITIVE: two familiars of the same spell alive together {:.1f}s ({:08X} first, "
                                                  "{:08X} second), exactly two casts: {}",
                                                  c.elapsed - n[kTwoLiveAt], a, static_cast<RE::FormID>(n[kIdB]), Facts(c, l)));
            } else {
                n[kTwoLiveAt] = 0.0;   // the pair must hold 3 s in a row
            }
            return Step::Continue();
        }
        Step TwoTimeout(Ctx& c) {
            const RE::FormID sp = c.s->set[0][0];
            const auto l = LiveFamiliars(c.follower, sp);
            const auto v = Actuation::DevReadSummon(c.id, sp);
            const auto a = static_cast<RE::FormID>(c.s->n[kIdA]);
            if (v.casts == 0) return NeverCast(c, l);
            // The F2 answer, whatever the verdict: what happened after the second cast.
            const std::string f2 = v.casts < 2 ? std::string("F2 NOT REACHED: no second cast (the gate held it; the last verdict and facts say why)")
                                 : c.s->n[kMaxLive] >= 2.0 ? std::string("F2: two were alive together, but not for 3 s with the first among them")
                                 : std::format("F2 NEGATIVE-SHAPED: a second cast was made at t={:.1f}s but two were never alive together; the "
                                               "first {:08X} {}", c.s->n[kSecondCast], a, Has(l, a) ? "is still live" : "is gone");
            spdlog::warn("[selftest] summon F2 on {:08X} at timeout: {}", c.id, f2);
            return Step::Fail(std::format("{}: {}", f2, Facts(c, l)));
        }

        // ── summon.count_capped ───────────────────────────────────────────────────────────────────────────────────────
        Step CappedStep(Ctx& c) {
            if (c.inCombat) return Step::Retry("combat started (the logistics row stops)");
            const auto sl = Slot();
            if (sl.limitRead && sl.limitBefore >= 2)
                return Step::Info(std::format("skipped: the list's own summon limit for him is {} (>= 2), so the cap cannot be shown "
                                              "without lowering it (never lowered)", sl.limitBefore));
            const RE::FormID sp = c.s->set[0][0];
            const auto l = LiveFamiliars(c.follower, sp);
            if (!l.read || !sl.limitRead) return Step::Continue();
            Track(c, l);
            const auto v = Actuation::DevReadSummon(c.id, sp);
            const auto a = static_cast<RE::FormID>(c.s->n[kIdA]);
            if (v.casts >= 2) return Step::Fail(std::format("a second cast into a full list (count 2, limit {}): {}", sl.limitBefore, Facts(c, l)));
            if (l.ids.size() >= 2) return Step::Fail(std::format("two live with limit {}: {}", sl.limitBefore, Facts(c, l)));
            if (a && c.s->n[kALostAt] != 0.0)
                return Step::Retry(std::format("the familiar {:08X} ended (t={:.1f}s) before the cap was shown: {}", a, c.s->n[kALostAt], Facts(c, l)));
            if (a && v.casts == 1 && v.limitVerdicts > static_cast<std::uint32_t>(c.s->n[kLimitsAtA]) &&
                c.elapsed - c.s->n[kFirstLiveAt] >= 10.0)
                return Step::Pass(std::format("count 2 capped by limit {}: one familiar {:08X} held {:.1f}s, a Limit verdict after it was "
                                              "up, one cast: {}", sl.limitBefore, a, c.elapsed - c.s->n[kFirstLiveAt], Facts(c, l)));
            return Step::Continue();
        }
        Step CappedTimeout(Ctx& c) {
            const RE::FormID sp = c.s->set[0][0];
            const auto l = LiveFamiliars(c.follower, sp);
            const auto v = Actuation::DevReadSummon(c.id, sp);
            if (v.casts == 0) return NeverCast(c, l);
            return Step::Fail(std::format("no Limit verdict with one familiar held 10 s: {}", Facts(c, l)));
        }

        // ── class.conjurer_summons (fix/summon-rows) ──────────────────────────────────────────────────────────────────
        // The Conjurer's default COMBAT table (the gambit-table road, iausCombat off) must summon in a fight: cond.self_no_summon -> cast a
        // summon on self, and cast again after the creature falls. The run does NOT add a row: it equips the class through the real road
        // (Classes::EquipClass lays the class's default table and queues the spell pick), taught Conjure Familiar + lent magicka, in a spawned
        // fight; the follower's own table acts (no temp row, so no exclusive mode). PASS = a summon of his own is live within 20 s of COMBAT
        // time (seconds spent in combat since the summon row was armed), the run dispels it, and a NEW creature is live within 20 combat
        // seconds, the first one gone. FAIL = the table has no summon row, the row never got a spell, or a window of combat passed with no
        // summon. The follower must not already be a Conjurer (the run swaps his table and hands it back at the end).
        enum : int {
            kCjArmedAt   = 0,   // run seconds the summon row was found enabled with a spell (0 = not yet)
            kCjCombatSec = 1,   // combat seconds counted since the current window opened
            kCjLastTick  = 2,   // run seconds of the last step (for the combat-second delta)
            kCjFirstId   = 3,   // the first creature's FormID
            kCjFirstAt   = 4,   // run seconds the first creature was first seen live
            kCjPrior     = 5,   // the class he had before + 1 (0 = none); read before the equip
            kCjDispelled = 6,   // run seconds the dispel was posted (0 = not yet)
            kCjEquipAt   = 7,   // run seconds the class was equipped
        };
        enum : int { kCjEquipped = 0, kCjHadStored = 1 };
        constexpr float kCjWindowCombatSec = 20.0f;

        const char* ConjurerPre(Ctx& c) {
            if (!Classes::Active()) return "the class add-on live (MFO_Classes.esl + bClassTree = 1)";
            if (!Classes::Writable()) return "MCLS writable (the loaded record was newer than this DLL: read-only)";
            if (!c.state || c.state->iausCombat) return "the gambit-table road (his combat IAUS switch off)";
            if (!Runtime::CastPathsVerified()) return "a runtime whose cast paths are verified (1.6.1170 / 1.6.1179 / 1.5.97 / 1.7.104)";
            if (Classes::GetEquipped(c.id) == static_cast<std::uint8_t>(Classes::Id::Conjurer)) return "a follower who is not already a Conjurer (the run swaps his table)";
            if (Classes::HasStoredTable(c.id, Classes::Id::Conjurer)) return "a follower with no remembered Conjurer table (the run needs the first-equip defaults)";
            const RE::FormID spID = VanillaForm(kConjureFamiliar);
            auto*            sp   = spID ? RE::TESForm::LookupByID<RE::SpellItem>(spID) : nullptr;
            if (!sp || !Actuation::IsSummonSpell(sp)) return "Skyrim.esm Conjure Familiar (000640B6) resolvable as a summon spell";
            const auto fx = EffectMirror::Get(c.follower);
            if (!fx) return "his active effects readable (the effect mirror, next tick)";
            for (const auto& e : fx->fx)
                if (e.summon || e.reanimate) return "no summoned / reanimated creature of his own (wait for it to end)";
            c.s->set[0] = { spID };
            return nullptr;
        }
        void ConjurerFix(Ctx& c, FixtureRequest& r) {
            r.cls.snapshot = true;
            r.spells.push_back(c.s->set[0][0]);
            r.magickaLend   = 600.0f;   // permanent, taken back: covers any summon he picks at the cost-parity price
            r.fillMagicka   = true;
            r.spawn.on       = true;
            r.spawn.respawns = 6;
        }
        std::string TableText(const std::vector<Gambit>& a_rows) {
            std::string o;
            for (const auto& g : a_rows)
                o += std::format("{}[{} -> {}{} {}]", o.empty() ? "" : " ", g.conditionOpcode, g.actionOpcode, g.enabled ? "" : " (off)",
                                 g.actionParamForm ? std::format("{:08X}", g.actionParamForm) : std::string("no spell"));
            return o.empty() ? std::string("empty") : o;
        }
        // The first live summon of his own whose creature is not `a_not` and whose spell is `a_only` (0 = any): its id and spell. Only the G5
        // row's spell counts, so another source casting a different summon cannot satisfy the verdict (12-07 "only test actions").
        // a_notLive = a_not itself is still live. a_read = the effect mirror was readable.
        bool OwnSummon(RE::Actor* a_follower, RE::FormID a_only, RE::FormID a_not, RE::FormID& a_id, RE::FormID& a_spell, bool& a_read, bool& a_notLive) {
            a_notLive = false;
            const auto fx = EffectMirror::Get(a_follower);
            a_read = fx != nullptr;
            if (!fx) return false;
            bool found = false;
            for (const auto& e : fx->fx) {
                if (!e.summon || !e.spell || !e.commandedLive || !e.commandedId) continue;
                if (a_only && e.spell->GetFormID() != a_only) continue;
                if (e.commandedId == a_not) { a_notLive = true; continue; }
                if (!found) { a_id = e.commandedId; a_spell = e.spell->GetFormID(); found = true; }
            }
            return found;
        }
        std::string ConjurerFacts(Ctx& c) {
            const RE::FormID sp = c.s->set[1].empty() ? c.s->set[0][0] : c.s->set[1][0];
            const auto       v  = Actuation::DevReadSummon(c.id, sp);
            auto*            avo = c.follower->AsActorValueOwner();
            return std::format("combat seconds in this window {:.1f}; his table: {}; casts of {:08X} {}, last verdict {}; magicka now {:.0f}", c.s->n[kCjCombatSec],
                               TableText(c.state->combat()), sp, v.casts, VerdictWord(v.lastVerdict), avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : -1.0f);
        }
        Step ConjurerStep(Ctx& c) {
            auto& s = *c.s;
            PostManaTopUp(c.id);   // the run keeps his magicka full (the lend raises the cap; the damage comes off every step)
            if (!s.b[kCjEquipped]) {
                const auto it = g_followers.find(c.id);
                if (it == g_followers.end()) return Step::RetryCant("his follower record is not there");
                const auto prior = Classes::GetEquipped(c.id);
                s.b[kCjHadStored] = Classes::HasStoredTable(c.id, Classes::Id::Conjurer);
                if (!Classes::SetUnlocked(c.id, Classes::GetUnlocked(c.id) | Classes::Bit(Classes::Id::Conjurer)))
                    return Step::RetryCant("could not unlock the Conjurer class on him (a Classes writer refused)");
                const auto res = Classes::EquipClass(c.id, Classes::Id::Conjurer, it->second);
                if (res != Classes::EquipResult::Defaults)
                    return Step::RetryCant("the Conjurer equip did not lay the first-equip DEFAULT table (a refusal, or a remembered table was handed back)");
                s.n[kCjPrior] = prior < Classes::kClassCount ? prior + 1.0 : 0.0;
                s.b[kCjEquipped] = true;
                s.n[kCjEquipAt]  = c.elapsed;
                s.n[kCjLastTick] = c.elapsed;
                return Step::Continue();
            }
            // Armed = the default table has its summon row, enabled, with the spell the pick chose.
            if (s.n[kCjArmedAt] == 0.0) {
                const Gambit* row = nullptr;
                for (const auto& g : c.state->combat())
                    if (g.conditionOpcode == Vocab::kCondSelfNoSummon && g.actionOpcode == Vocab::kActCastSelf) { row = &g; break; }
                if (!row) return Step::Fail("the Conjurer default combat table has NO summon row (cond.self_no_summon -> act.cast_self): " + TableText(c.state->combat()));
                if (row->enabled && row->actionParamForm != 0) {
                    // Only the G5 row may summon in this run (12-07 "only test actions"; the run adds no temp row, so exclusive mode is off and
                    // his other tables still act): another enabled row of his casting a summon spell could satisfy the verdict for it.
                    const auto otherSummon = [&](const std::vector<Gambit>& a_rows) -> const Gambit* {
                        for (const auto& g : a_rows) {
                            if (&g == row || !g.enabled || !g.actionParamForm) continue;
                            if (auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(g.actionParamForm); sp && Actuation::IsSummonSpell(sp)) return &g;
                        }
                        return nullptr;
                    };
                    if (const auto* o = otherSummon(c.state->combat()); o)
                        return Step::RetryCant(std::format("another enabled summon row in his combat table ({:08X}): it could satisfy the verdict instead of the G5 row", o->actionParamForm));
                    if (const auto* o = otherSummon(c.state->logistics()); o)
                        return Step::RetryCant(std::format("an enabled summon row in his logistics table ({:08X}): it could satisfy the verdict instead of the G5 row", o->actionParamForm));
                    s.n[kCjArmedAt] = c.elapsed;
                    s.set[1] = { row->actionParamForm };
                    s.set[2] = { row->uid };   // the G5 row's identity: the teardown's read-back proves the Conjurer table is gone by it
                    spdlog::info("[selftest] class.conjurer_summons {:08X}: the summon row is armed with {:08X} at t={:.1f}s; table: {}", c.id,
                                 row->actionParamForm, c.elapsed, TableText(c.state->combat()));
                } else if (c.elapsed - s.n[kCjEquipAt] > 20.0f) {
                    return Step::Fail("the summon row never got a spell 20 s after the equip (he knows Conjure Familiar by the fixture): " + TableText(c.state->combat()));
                }
                s.n[kCjLastTick] = c.elapsed;
                return Step::Continue();
            }
            const float dt = static_cast<float>(c.elapsed - s.n[kCjLastTick]);
            s.n[kCjLastTick] = c.elapsed;
            if (c.inCombat && dt > 0.0f && dt < 5.0f) s.n[kCjCombatSec] += dt;
            RE::FormID id = 0, spell = 0;
            bool       read = false, firstLive = false;
            const auto first = static_cast<RE::FormID>(s.n[kCjFirstId]);
            const bool seen  = OwnSummon(c.follower, s.set[1].empty() ? 0 : s.set[1][0], first, id, spell, read, firstLive);
            if (!read) return Step::Continue();
            if (first == 0) {
                if (seen) {
                    s.n[kCjFirstId] = id;
                    s.n[kCjFirstAt] = c.elapsed;
                    s.set[1]        = { spell };
                    spdlog::info("[selftest] class.conjurer_summons {:08X}: summon #1 {:08X} of {:08X} live after {:.1f} combat s (t={:.1f}s)", c.id, id,
                                 spell, s.n[kCjCombatSec], c.elapsed);
                    return Step::Continue();
                }
                if (s.n[kCjCombatSec] >= kCjWindowCombatSec) return Step::Fail("no summon of his own in 20 combat seconds: " + ConjurerFacts(c));
                return Step::Continue();
            }
            if (s.n[kCjDispelled] == 0.0) {
                if (c.elapsed - s.n[kCjFirstAt] >= 2.0f) {
                    PostDispelSummons(c.id, s.set[1][0], "class.conjurer_summons: the run dispels his first summon");
                    s.n[kCjDispelled] = c.elapsed;
                    s.n[kCjCombatSec] = 0.0;   // the second window opens at the dispel
                }
                return Step::Continue();
            }
            if (seen && !firstLive) {
                return Step::Pass(std::format("a summon {:08X} of {:08X} within the window, dispelled; a NEW summon {:08X} live {:.1f} combat s after the dispel; {}", first,
                                              s.set[1][0], id, s.n[kCjCombatSec], ConjurerFacts(c)));
            }
            if (s.n[kCjCombatSec] >= kCjWindowCombatSec) return Step::Fail("not re-summoned in 20 combat seconds after the first fell: " + ConjurerFacts(c));
            return Step::Continue();
        }
        Step ConjurerTimeout(Ctx& c) {
            if (c.s->n[kCjArmedAt] == 0.0) return Step::Retry("the class equip / spell pick was not complete before the timeout; " + ConjurerFacts(c));
            return Step::Retry("the fight did not give the window the run needs (the spawned foe fell before the combat seconds were counted); " + ConjurerFacts(c));
        }
        // Every end: dispel his creature, hand the tables back (his prior class's, or classes OFF), forget the Conjurer table the run made.
        // The runner calls this BEFORE the setup teardown (whose class restore only sets `equipped` raw, with no table swap). From
        // SelfTest::ClearAll (a load / revert) g_followers is already empty: the follower is gone, so nothing is dispelled (a dispel would
        // land in the NEXT world) and no table is touched.
        void ConjurerTeardown(RE::FormID a_id, Scratch& s) {
            if (!s.b[kCjEquipped]) return;
            const auto it = g_followers.find(a_id);
            if (it == g_followers.end()) return;
            if (!s.set[1].empty()) PostDispelSummons(a_id, s.set[1][0], "class.conjurer_summons teardown");
            const bool hadPrior = s.n[kCjPrior] > 0.0;
            bool       done     = true;
            if (hadPrior) done = Classes::EquipClass(a_id, static_cast<Classes::Id>(static_cast<int>(s.n[kCjPrior]) - 1), it->second, true) != Classes::EquipResult::Refused;
            else done = Classes::UnequipClass(a_id, it->second);
            if (!s.b[kCjHadStored]) Classes::ClearStoredTable(a_id, Classes::Id::Conjurer);
            // Read-back (never masked): he is on his prior class again and his live combat table no longer holds the Conjurer default's G5 row.
            const std::uint8_t want = hadPrior ? static_cast<std::uint8_t>(static_cast<int>(s.n[kCjPrior]) - 1) : static_cast<std::uint8_t>(Classes::kNoClass);
            bool tableGone = true;
            if (!s.set[2].empty())
                for (const auto& g : it->second.combat())
                    if (g.uid == s.set[2][0]) { tableGone = false; break; }
            if (!done || Classes::GetEquipped(a_id) != want || !tableGone)
                spdlog::error("[selftest] class.conjurer_summons {:08X}: TEARDOWN DID NOT HAND THE TABLE BACK (swap {}, equipped {} want {}, live table {}): he may keep the "
                              "Conjurer default table while MCLS names another class", a_id, done ? "done" : "REFUSED", Classes::GetEquipped(a_id), want,
                              tableGone ? "is not the Conjurer default" : "STILL HOLDS THE CONJURER G5 ROW");
        }

    }

    void RegisterSummon() {
        Register({ "class.conjurer_summons", "fix/summon-rows (T2 diagnosis item 1)",
                   "(self-setup) the class add-on live, his combat on the gambit table, not already a Conjurer: the runner equips Conjurer through the real road, "
                   "teaches Conjure Familiar, lends magicka and spawns a hostile; his default table summons in the fight and again after the first falls",
                   240.0f, ConjurerPre, ConjurerFix, ConjurerStep, ConjurerTimeout, ConjurerTeardown });
        Register(Peaceful({ "summon.count_one_holds", "86e3e89w7",
                   "(self-setup) out of combat, no creature of his own up, no fight test running (magicka lent for the parity cost): a count-1 logistics row with room for "
                   "two holds exactly one familiar",
                   60.0f, SummonPre, FixOne, OneStep, OneTimeout }));
        Register(Peaceful({ "summon.count_two_oneshot", "86e3e89w7",
                   "(self-setup) as summon.count_one_holds: a count-2 row with limit 2 keeps two familiars of the same spell alive "
                   "(observes engine fact F2)",
                   60.0f, SummonPre, FixTwo, TwoStep, TwoTimeout }));
        Register(Peaceful({ "summon.count_capped", "86e3e89w7",
                   "(self-setup) as summon.count_one_holds, and his own summon limit 1: a count-2 row is capped by the limit",
                   45.0f, SummonPre, FixCapped, CappedStep, CappedTimeout }));
    }

}
