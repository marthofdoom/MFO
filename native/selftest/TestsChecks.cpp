// THE 1207 SELF-TEST CHECKS (dev builds only; marth 2026-12-07: "I just boot in and load it. If you need something tested it'll have to be in the
// dev gambit"). Three checks that used to be field items, each setting up its own state and reporting a verdict in MFO.log:
//
//   substrate.ooc_quiet_window  MFO's side of Harbinger's OUT-OF-COMBAT SUBSTRATE cast (the nameless anchor): the runner holds a QUIET window
//                               (TestDef::quiet: no other run exists, none starts or spawns), the follower is out of combat and knows Candlelight
//                               (a Self, fire-and-forget buff); the test files the pair through the REAL road (Actuation::TrySubstrateCast, the
//                               same call the out-of-combat table makes) and judges what MFO sees: the pair FIRED (apmf/Substrate.cpp
//                               NoteSubstrateCastFired, from the TESSpellCastEvent sink) = PASS; closed / aged out without a fire = FAIL.
//   rapport.bias_abilities      RapportBias on a real follower: rank III, V, I (bias on), then V with the bias OFF; after each step he holds exactly
//                               MFO's matching Confidence / Assistance abilities and his value is evidence only (one-sided). Restored at teardown (and on load).
//   classinfo.hud_line          Board::ClassInfoLine (the text DrawHud draws; display-only) against the classes API, for a classless and a classed
//                               follower, with bClassInfo on and off. The HUD LAYOUT (where / how it is drawn) is a human look, not judged here.
//
// TO ADD A CHECK LIKE THESE: write precondition / (fixtures) / step / (teardown) in the anonymous namespace below, one Register() in
// RegisterChecks(). Anything the test changes outside the runner's ledger (a Config toggle, a DEV override) is saved in the Scratch on the
// first step and put back by the `teardown` callback, which the runner calls on every end. A test that needs the whole runner idle sets
// `quiet = true`. Pure reads / worker-side state writes only (INVARIANTS #83: the engine writes here are the production roads' own).

#include "selftest/SelfTest_internal.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"
#include "classes/Classes.h"
#include "Board_internal.h"     // Board::ClassInfoLine: the HUD's own line (display-only, read-only)
#include "i18n/Strings.h"
#include "Followers.h"
#include "Forms.h"
#include "Config.h"
#include "RapportBias.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>
#include <unordered_map>

namespace MFO::SelfTest {

    namespace {

        double NowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
        std::chrono::steady_clock::time_point FromMs(double a_ms) {
            return std::chrono::steady_clock::time_point(std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double, std::milli>(a_ms)));
        }

        // ═══ 1. substrate.ooc_quiet_window ══════════════════════════════════════════════════════════════════════════════════════════════
        // Candlelight, SPEL 00043324 in Skyrim.esm (tools/esp_query.py byedid, 2026-12-07: SPIT cast type fire-and-forget, delivery Self, cost 21,
        // effect duration 60 s). A Self fire-and-forget buff is what the substrate road converts (cast/SubstrateRoad.cpp "WHICH CASTS").
        constexpr RE::FormID kCandlelight = 0x00043324;

        // WINDOWS, sized from the real cadence (nothing here is a guess):
        //   fire window  = apmf/Substrate.cpp kBackstopSec: Harbinger times the substrate from tree start (floor kBackstopTreeStartSec 10 s), the cast
        //                  claim then lives its TTL (APMF_API::kCastMaxTtlMs, 15 s) and MFO's close grace is 2.5 s (measured claim fire -> sink lag
        //                  0.33..2.02 s): 10 + 15 + 2.5 = 27.5 s. A pair that has neither fired nor closed by then is a pair MFO's own backstop
        //                  would release with an ERROR.
        //   file window  = one whole pair of the follower's OWN (the out-of-combat table may be casting for him: the PENDING latch refuses a second
        //                  pair for up to the fire window) + the road's short pace floor (cast/SubstrateRoad.cpp ShortPaceSecs = max(3, fCastCooldown)).
        constexpr double kFireWindowSec = 10.0 + APMF_API::kCastMaxTtlMs / 1000.0 + 2.5;
        double FileWindowSec() { return kFireWindowSec + std::max(3.0f, Config::g_castCooldown.load()); }
        constexpr double kClosedSettleSteps = 6;   // 6 steps x 0.5 s = 3 s > the 2.5 s close grace: a fire the sink reports late is still seen

        // The test's spell: Candlelight, or Oakflesh (SPEL 0005AD5C, a self Armor buff) when Candlelight's effect is already on him.
        constexpr RE::FormID kQuietSpells[] = { kCandlelight, 0x0005AD5C };

        RE::SpellItem* PickedSpell(const Scratch& s) {
            return s.set[0].empty() ? nullptr : RE::TESForm::LookupByID<RE::SpellItem>(s.set[0][0]);
        }

        const char* SubstratePre(Ctx& c) {
            if (!Config::g_substrateCasts.load()) return "bSubstrateCasts ON";
            if (!VanillaForm(kCandlelight)) return "Skyrim.esm Candlelight resolvable";
            if (APMFBridge::SubstrateAvailability() != APMFBridge::SubstrateAvail::Available) return "Harbinger ABI >= 27 with the combat substrate available";
            if (c.inCombat || (c.follower && c.follower->IsInCombat())) return "the follower out of combat (a quiet window)";
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (!pc || pc->IsInCombat()) return "the player out of combat (a quiet window)";
            c.s->set[0].clear();
            std::string up;
            for (const auto local : kQuietSpells) {
                const RE::FormID id = VanillaForm(local);
                auto*            sp = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;
                if (!sp) continue;
                const auto n = UpEffectNote(c.follower, sp);
                if (!n) return "a readable list of his active effects";
                if (n->empty()) { c.s->set[0] = { id }; break; }
                up += (up.empty() ? "" : "; ") + *n;
            }
            if (!up.empty() && c.s->note != up) spdlog::info("[selftest] substrate.ooc_quiet_window {:08X}: {}", c.id, c.s->note = up);
            return nullptr;   // none free: the step says so
        }
        void SubstrateFix(Ctx& c, FixtureRequest& r) {
            if (!c.s->set[0].empty()) r.spells.push_back(c.s->set[0][0]);   // taught only if he does not know it, taken back after
            r.fillMagicka = true;                                                             // FileSubstrateCast refuses a cast he cannot afford
        }
        // Scratch: n[0] run seconds at the first file attempt; n[1] NowMs() when the pair was filed; n[2] steps since the pair stopped pending;
        // n[3] attempts; b[0] filed. note = the last attempt's result.
        Step SubstrateStep(Ctx& c) {
            auto* sp = PickedSpell(*c.s);
            if (!sp) return Step::RetryCant("no test spell whose effect is not already on him: " + c.s->note);
            if (!c.follower) return Step::RetryCant("the follower is not resolvable");
            const RE::FormID fid = c.id, spell = sp->GetFormID();
            const RE::FormID tgt = sp->GetDelivery() == RE::MagicSystem::Delivery::kSelf ? 0u : fid;   // the ch.8b target convention (apmf/APMFBridge.h)
            auto& s = *c.s;
            const bool realCombat = APMFBridge::InCombat(c.follower) || [] { auto* pc = RE::PlayerCharacter::GetSingleton(); return pc && pc->IsInCombat(); }();

            if (!s.b[0]) {
                if (realCombat) return Step::RetryCant("no quiet window: combat began before the pair was filed (nothing judged); " + s.note);
                if (c.elapsed > FileWindowSec())
                    return Step::RetryCant(std::format("no quiet window: the road did not file a pair within {:.1f} s ({} attempts; last: {}). Not a verdict: the world never allowed the open "
                                                  "(player sneaking, he cannot act, effect already up, pace floor, party combat...); the [substrate] lines in MFO.log name the refusal",
                                                  FileWindowSec(), static_cast<int>(s.n[3]), s.note.empty() ? "none" : s.note));
                // field 1214c saved FAIL (1214b logs-before MFO.log:547): Jesper's OWN ooc Candlelight substrate pair opened at Cicero 0.3 s before the
                // test's (holders 2), so the window was not quiet. Another party member's standing pair = wait (the file window bounds it, then RETRY).
                for (const auto& h : Followers::g_active) {   // worker read, the runner's own pattern (Runner.cpp)
                    auto p = h.get();
                    if (p && p->GetFormID() != fid && APMFBridge::SubstrateCastPending(p->GetFormID())) {
                        s.note = std::format("another follower {:08X} had a substrate pair standing (not a quiet window)", p->GetFormID());
                        return Step::Continue();
                    }
                }
                const double before = NowMs();
                const auto   t = Actuation::TrySubstrateCast(c.follower, sp, nullptr, true, "selftest");
                s.n[3] += 1;
                switch (t) {
                case Actuation::SubstrateTry::Filed:
                    s.b[0] = true; s.n[1] = before;
                    spdlog::info("[selftest] substrate.ooc_quiet_window {:08X}: pair filed through the real road after {:.1f} s ({} attempt(s)); waiting up to {:.1f} s for the fire",
                                 fid, c.elapsed, static_cast<int>(s.n[3]), kFireWindowSec);
                    break;
                case Actuation::SubstrateTry::NotTaken: s.note = "NotTaken (the road does not serve this cast: [substrate] line)"; break;
                case Actuation::SubstrateTry::Skipped: {
                    const auto n = UpEffectNote(c.follower, sp);
                    s.note = !n ? "Skipped (his effects not read yet)" : n->empty() ? "Skipped (pacing / an earlier gate: [substrate] line)" : "Skipped: " + *n;
                    break;
                }
                default:                                s.note = "Refused (follower-wide gate: [substrate] line)"; break;
                }
                return Step::Continue();
            }

            const auto since = FromMs(s.n[1]);
            const double sinceMs = NowMs() - s.n[1];
            if (APMFBridge::SubstrateFiredSince(fid, spell, tgt, since))
                return Step::Pass(std::format("the substrate opened and the cast FIRED {:.0f} ms after the open (apmf/Substrate.cpp NoteSubstrateCastFired, the TESSpellCastEvent sink); "
                                              "TESSpellCastEvent saw {} cast(s) of the spell by him since the open (fire seen by MFO's own evidence, not Harbinger's API result)",
                                              sinceMs, CastsSince(fid, spell, s.n[1])));
            if (const auto seen = CastsSince(fid, spell, s.n[1]); seen > 0)
                return Step::Pass(std::format("the cast LANDED ({} TESSpellCastEvent(s) of the spell by him {:.0f} ms after the open); MFO's substrate pair did not record the fire "
                                              "(PASS on the cast-landed evidence only)", seen, sinceMs));
            if (!APMFBridge::SubstrateCastPending(fid)) {
                if (APMFBridge::SubstrateUnfiredWithin(fid, spell, tgt, static_cast<std::uint32_t>(sinceMs) + 1000))
                    return realCombat ? Step::RetryCant(std::format("the pair closed unfired after {:.0f} ms but real combat began meanwhile (a real fight drops the substrate); nothing judged", sinceMs))
                                      : Step::Fail(std::format("the substrate OPENED and CLOSED without the cast firing ({:.0f} ms after the open, out of combat, in a quiet window): the "
                                                               "behaviour tree never ran or the claim was never taken; APMF.log '[substrate]' lines name the close reason", sinceMs));
                if (++s.n[2] >= kClosedSettleSteps)
                    return Step::Fail(std::format("the pair is gone ({:.0f} ms after the open) with neither a fire nor an unfired-close record: MFO's pair state and Harbinger disagree", sinceMs));
                return Step::Continue();
            }
            s.n[2] = 0;
            if (sinceMs > kFireWindowSec * 1000.0)
                return Step::Fail(std::format("the pair stood {:.1f} s (window {:.1f} s = 10 s tree start + 15 s claim TTL + 2.5 s grace) without a fire or a close", sinceMs / 1000.0, kFireWindowSec));
            return Step::Continue();
        }
        Step SubstrateTimeout(Ctx& c) {
            if (!c.s->b[0]) return Step::RetryCant(std::format("no quiet window: the run ended before a pair was filed ({} attempts; last: {})", static_cast<int>(c.s->n[3]), c.s->note.empty() ? "none" : c.s->note));
            return Step::Fail("the pair was filed and the test window ended with no fire and no close");
        }

        // ═══ 2. rapport.bias_abilities ══════════════════════════════════════════════════════════════════════════════════════════════════
        struct RStage { std::uint8_t rank; bool biasOn; const char* name; };
        constexpr RStage kRStages[] = { { 3, true, "rank III" }, { 5, true, "rank V" }, { 1, true, "rank I" }, { 5, false, "rank V, bias OFF" } };
        // SETTLE: MFO writes the change on its next diagnostics pump (kPumpMs = 133 ms), the posted AddSpell / RemoveSpell drain in the player's next
        // UNPAUSED per-frame update, and its own read-back runs one unpaused pump after that. A state that matches on two steps in a row (0.5 s apart)
        // is settled; 8 s = ~60 pumps is a floor (principle 9), not an expiry: it only decides when a still-wrong state becomes a FAIL.
        constexpr double kRapportSettleSec = 8.0;

        // Scratch: n[0] his stored rank (evidence only, never written); n[1] the stage index; n[2] run seconds when the stage began; n[3] consecutive matches;
        // b[0] saved (teardown restores), b[1] the original bRapportBias, b[2] some stage expected a non-zero step (else the room was 0: nothing proven).
        // note = the per-stage results.
        void RapportTeardown(RE::FormID a_id, Scratch& s) {
            if (!s.b[0]) return;
            s.b[0] = false;
            Config::g_rapportBias.store(s.b[1]);
            ClearRapportRankOverride(a_id);   // his stored rank was never touched (the override is read only by RapportBias::Tick)
            spdlog::info("[selftest] rapport.bias_abilities {:08X}: dropped the rank override and restored bRapportBias {}", a_id, s.b[1] ? "on" : "off");
        }
        const char* RapportPre(Ctx& c) {
            if (!Config::g_rapportBias.load()) return "bRapportBias ON";
            if (Config::g_rapportBiasStrength.load() <= 0.0f) return "fRapportBiasStrength > 0";
            if (c.seenFor < 5.0f) return "5 s in the party (his first-sight reconcile has run)";
            return nullptr;
        }
        Step RapportStep(Ctx& c) {
            auto& s  = *c.s;
            auto  it = g_followers.find(c.id);
            if (it == g_followers.end() || !c.follower) return Step::RetryCant("the follower's record is not resolvable");
            auto* avo = c.follower->AsActorValueOwner();
            if (!avo) return Step::RetryCant("he has no actor-value owner");
            using namespace RapportBias;
            if (!s.b[0]) {   // first step: save, enter stage 0
                s.b[0] = true; s.b[1] = Config::g_rapportBias.load(); s.n[0] = it->second.rank; s.n[1] = 0; s.n[2] = c.elapsed; s.n[3] = 0;
                SetRapportRankOverride(c.id, kRStages[0].rank);
                return Step::Continue();
            }
            int stage = static_cast<int>(s.n[1]);
            const auto& st  = kRStages[stage];
            // the stage is entered here: the rank override (never his stored rank) and the toggle are (re)asserted each step (idempotent)
            Config::g_rapportBias.store(st.biasOn);
            if (RapportRankOverride(c.id) != std::optional<std::uint8_t>(st.rank)) { SetRapportRankOverride(c.id, st.rank); s.n[3] = 0; }

            const float strength = std::clamp(Config::g_rapportBiasStrength.load(), 0.0f, 2.0f);
            std::string detail;
            bool        match = true;
            int         expectSum = 0;
            for (std::size_t i = 0; i < kRows; ++i) {
                const auto& row = kRapportBiasRows[i];
                const float perm = avo->GetPermanentActorValue(row.av), cur = avo->GetActorValue(row.av);
                const int room = static_cast<int>(std::floor(row.engineMax - perm + 0.0001f));
                const int want = st.biasOn ? std::clamp(std::min(BiasStep(row, st.rank, strength), room), 0, kMaxStep) : 0;
                expectSum += want;
                std::string held;
                for (int stp = 1; stp <= kMaxStep; ++stp) {
                    auto* ab = Forms::g_rapportAbility[i][stp - 1];
                    if (!ab) return Step::Blocked(std::format("MFO.esp lacks the {} +{} ability (Forms::g_rapportAbility[{}][{}] is null: an MFO.esp older than this DLL is deployed; 1214b: the Deck ESP of 12-06 lacks 0x91C-0x91F)", row.name, stp, i, stp - 1));   // a deploy input, not a result
                    const bool has = c.follower->HasSpell(ab);
                    if (has) held += std::format("+{} ", stp);
                    if (has != (stp == want)) match = false;
                }
                // the VALUE is evidence only (never a verdict), one-sided like RapportBias.cpp ReadBack: another effect (Courage, a list ability) may add to it,
                // so only a value BELOW permanent + step is flagged; the verdict is the exact ability set above.
                const bool low = want > 0 && cur + 0.05f < perm + static_cast<float>(want);
                detail += std::format("{} wants +{} holds [{}] value {:.2f} (permanent {:.2f}, room {}{}); ", row.name, want, held.empty() ? "none" : held.substr(0, held.size() - 1), cur, perm, room,
                                      low ? ", VALUE BELOW expected" : (cur > perm + static_cast<float>(want) + 0.05f ? ", value above expected (other effects)" : ""));
            }
            if (expectSum > 0) s.b[2] = true;
            if (!match) {
                s.n[3] = 0;
                if (c.elapsed - s.n[2] > kRapportSettleSec)
                    return Step::Fail(std::format("{}: not as expected after {:.0f} s: {}| earlier: {}", st.name, kRapportSettleSec, detail, s.note.empty() ? "none" : s.note));
                return Step::Continue();
            }
            if (++s.n[3] < 2) return Step::Continue();   // matched once: confirm on the next step
            s.note += std::format("[{}: {}] ", st.name, detail);
            if (++stage >= static_cast<int>(std::size(kRStages))) {
                if (!s.b[2]) return Step::Info("every stage expected step 0 (his permanent Confidence / Assistance leave no room, or the strength rounds to 0): the removal checks passed, the add path was not exercised; " + s.note);
                return Step::Pass(s.note);
            }
            s.n[1] = stage; s.n[2] = c.elapsed; s.n[3] = 0;
            return Step::Continue();
        }
        Step RapportTimeout(Ctx& c) { return Step::Fail("timeout: stage " + std::to_string(static_cast<int>(c.s->n[1])) + " never settled; " + c.s->note); }

        // ═══ 3. classinfo.hud_line ══════════════════════════════════════════════════════════════════════════════════════════════════════
        // The expected line is built here straight from the classes API and the string table (NOT by calling ClassInfoLine), then compared for equality.
        std::string ExpectedLine(RE::FormID a_fid, bool a_infoOn) {
            if (!a_infoOn || !Classes::Active()) return {};
            const std::uint8_t eq = Classes::GetEquipped(a_fid);
            if (eq >= Classes::kClassCount) return {};
            const auto id  = static_cast<Classes::Id>(eq);
            std::string out(Classes::Get(id).name);
            const std::uint8_t cap = Classes::LevelCap(id);
            if (cap == 0) return out + "  " + Str::Get(Str::K::Cl_LevelNone);
            const auto pr  = Classes::GetProgress(a_fid, id);
            const int  lvl = std::clamp<int>(pr.level, 0, cap);
            out += "  " + Str::Fmt(Str::K::Cl_Level, { lvl, static_cast<int>(cap) });
            const auto curve = Classes::XpCurve(id);
            if (lvl >= cap) out += std::string("  ") + Str::Get(Str::K::Cl_HudMastered);
            else if (static_cast<std::size_t>(lvl) < curve.size()) out += "  " + Str::Fmt(Str::K::Cl_HudXp, { static_cast<unsigned>(pr.xp), static_cast<unsigned>(curve[lvl]) });
            return out;
        }
        enum class Cl : int { Classless, Warrior, WarriorMastered, Dragonborn };
        struct CStage { Cl cls; bool infoOn; const char* name; };
        constexpr CStage kCStages[] = {
            { Cl::Classless, true, "no class, bClassInfo on" },          { Cl::Classless, false, "no class, bClassInfo off" },
            { Cl::Warrior, true, "Warrior L7, bClassInfo on" },          { Cl::Warrior, false, "Warrior L7, bClassInfo off" },
            { Cl::WarriorMastered, true, "Warrior mastered, on" },       { Cl::Dragonborn, true, "Dragonborn (no level), on" },
        };
        // Scratch: n[0] the stage index; b[0] saved (teardown restores bClassInfo), b[1] the original bClassInfo. note = per-stage results.
        void ClassInfoTeardown(RE::FormID a_id, Scratch& s) {
            if (!s.b[0]) return;
            s.b[0] = false;
            Config::g_classInfo.store(s.b[1]);
            spdlog::info("[selftest] classinfo.hud_line {:08X}: restored bClassInfo {} (his class state is restored by the runner's class snapshot)", a_id, s.b[1] ? "on" : "off");
        }
        const char* ClassInfoPre(Ctx&) {
            if (!Classes::Active()) return "the class add-on live (MFO_Classes.esl + bClassTree=1, Harbinger new enough)";
            if (!Classes::Writable()) return "the class add-on Writable (MCLS not read-only)";
            return nullptr;
        }
        void ClassInfoFix(Ctx&, FixtureRequest& r) { r.cls.snapshot = true; }
        Step ClassInfoStep(Ctx& c) {
            auto& s = *c.s;
            if (!s.b[0]) { s.b[0] = true; s.b[1] = Config::g_classInfo.load(); }
            const int  i  = static_cast<int>(s.n[0]);
            const auto& st = kCStages[i];
            std::string why;
            bool        ok = true;
            switch (st.cls) {
            case Cl::Classless:
                ok = Classes::ClearEquipped(c.id);
                if (ok) Followers::RepublishActiveMirror();
                if (!ok) why = "ClearEquipped refused";
                break;
            case Cl::Warrior:         Classes::SetMastered(c.id, 0); ok = ApplyClass(c.id, "warrior", 7, false, why); break;
            case Cl::WarriorMastered: ok = ApplyClass(c.id, "warrior", 0, true, why); break;
            case Cl::Dragonborn:      ok = ApplyClass(c.id, "dragonborn", 0, false, why); break;
            }
            if (!ok) {   // a writer refused: the case is not judged, said in the evidence (the class state is the runner's to restore)
                s.note += std::format("[{}: NOT RUN ({})] ", st.name, why);
            } else {
                Config::g_classInfo.store(st.infoOn);
                const std::string got = Board::ClassInfoLine(c.id), want = ExpectedLine(c.id, st.infoOn);
                if (got != want)
                    return Step::Fail(std::format("{}: ClassInfoLine '{}' but the classes API says '{}'", st.name, got, want));
                // the shape itself, not only agreement with the mirror: an empty line exactly when it should be, the class name first otherwise
                if (st.cls == Cl::Classless || !st.infoOn) {
                    if (!got.empty()) return Step::Fail(std::format("{}: the line must be empty, got '{}'", st.name, got));
                } else {
                    const std::uint8_t eq = Classes::GetEquipped(c.id);
                    if (eq >= Classes::kClassCount || got.rfind(std::string(Classes::Get(static_cast<Classes::Id>(eq)).name), 0) != 0)
                        return Step::Fail(std::format("{}: '{}' does not start with his equipped class name", st.name, got));
                    if (st.cls == Cl::WarriorMastered && got.find(Str::Get(Str::K::Cl_HudMastered)) == std::string::npos)
                        return Step::Fail(std::format("{}: a mastered class must say 'mastered': '{}'", st.name, got));
                    if (st.cls == Cl::Warrior && got.find("XP") == std::string::npos && got.find(Str::Get(Str::K::Cl_HudMastered)) == std::string::npos)
                        return Step::Fail(std::format("{}: no XP-to-next part: '{}'", st.name, got));
                    if (st.cls == Cl::Dragonborn && got.find(Str::Get(Str::K::Cl_LevelNone)) == std::string::npos)
                        return Step::Fail(std::format("{}: Dragonborn has no level, the line must say so: '{}'", st.name, got));
                }
                s.note += std::format("[{}: '{}'] ", st.name, got);
            }
            if (++s.n[0] < static_cast<double>(std::size(kCStages))) return Step::Continue();
            const bool anyNotRun = s.note.find("NOT RUN") != std::string::npos;
            const std::string tail = " | text only: the HUD layout (where DrawHud puts the line) is a human look, not judged here";
            if (anyNotRun) return Step::Info("some cases could not be set up: " + s.note + tail);
            return Step::Pass(s.note + tail);
        }
        Step ClassInfoTimeout(Ctx& c) { return Step::Fail("timeout at stage " + std::to_string(static_cast<int>(c.s->n[0])) + "; " + c.s->note); }

    }

    // DEV rank override (SelfTest.h): worker + leaf lock; the map is empty outside the rapport check.
    namespace {
        std::mutex                                       g_rankOvMx;
        std::unordered_map<RE::FormID, std::uint8_t>     g_rankOv;
    }
    std::optional<std::uint8_t> RapportRankOverride(RE::FormID a_follower) {
        std::lock_guard lk(g_rankOvMx);
        const auto it = g_rankOv.find(a_follower);
        return it == g_rankOv.end() ? std::nullopt : std::optional<std::uint8_t>(it->second);
    }
    void SetRapportRankOverride(RE::FormID a_follower, std::uint8_t a_rank) { std::lock_guard lk(g_rankOvMx); g_rankOv[a_follower] = a_rank; }
    void ClearRapportRankOverride(RE::FormID a_follower) { std::lock_guard lk(g_rankOvMx); g_rankOv.erase(a_follower); }
    void ClearRapportRankOverrides() { std::lock_guard lk(g_rankOvMx); g_rankOv.clear(); }

    void RegisterChecks() {
        // The quiet test FIRST: it is judged before the rest of a pick pass (TestDef::quiet).
        TestDef q;
        q.id = "substrate.ooc_quiet_window"; q.ref = "Harbinger OOC substrate, nameless anchor (marth 2026-12-07)";
        q.needs = "(self-setup) Harbinger ABI 27+ substrate available, bSubstrateCasts, a quiet runner (no other test running or spawning), follower and player out of combat; Candlelight is taught";
        q.timeoutSec = static_cast<float>(FileWindowSec() + kFireWindowSec + 5.0);
        q.precondition = SubstratePre; q.fixtures = SubstrateFix; q.step = SubstrateStep; q.onTimeout = SubstrateTimeout; q.quiet = true;
        q.peace = true;   // out of combat (review F4 of 69fd1931); quiet already keeps every other run out while it runs
        Register(q);
        Register({ "rapport.bias_abilities", "card 1dfcuabc4pq (5945ef00)",
                   "(self-setup) bRapportBias on, 5 s in the party; the DEV rank override (his stored rank is never written) is III, V, I (bias on) then V (bias off), then dropped",
                   90.0f, RapportPre, nullptr, RapportStep, RapportTimeout, RapportTeardown });
        Register({ "classinfo.hud_line", "card C11 (c9f3ce4c)",
                   "(self-setup) the class add-on live and Writable; a classless follower, Warrior L7, Warrior mastered, Dragonborn; bClassInfo on and off",
                   60.0f, ClassInfoPre, ClassInfoFix, ClassInfoStep, ClassInfoTimeout, ClassInfoTeardown });
    }

}
