// THE 1208 SWEEP (dev builds only; marth 2026-12-08: "add the tests for the existing fixes, as well as anything else untested to the dev build").
// Merged fixes that never had a self-test row, each setting up its own state and judging from MFO.log-observable state. Same rules as
// TestsChecks.cpp: anything changed outside the runner's ledger is saved in the Scratch and put back by `teardown` on every end.
//
//   fix.fortify_health_buff   (836678f6) the ONE heal reader CasterConsent::EffectRestoresHealth against the REAL records: every kRecover
//                             (Fortify-type) beneficial Health effect is a buff (never a heal), every plain one is a heal, and
//                             CasterConsent::ClassifySpell agrees on the real single-effect spells of both kinds. Pure reads of the loaded game
//                             data. Display names ('Fortify Health' / 'Restore Health') are reported, not judged (1214b: list records disagree).
//   csty.dual_wield_gate      (85195f26) MFO_MeleeStyle 0x833 allows dual wielding, the twin MFO_MeleeSingleStyle 0x916 does not, and the twin
//                             differs from it in nothing else the AI scores by (same CSGD / CSME / CSCR / CSLR / CSFL). The follower's own vote
//                             (CombatStyleFor offHand == 2) is evidence. Pure reads.
//   iaus.follower_toggle      (I5 / I6) the per-follower IAUS combat switch: in a spawned fight with the switch ON the IAUS source publishes readouts
//                             (the cadence is measured: 3 fresh publishes, max gap), with it OFF no new readout is published for longer than
//                             max(4 s, 3 x that gap) while party combat stays live (the table source runs); the FLWR byte codec carries the bit.
//                             The switch is a DEV OVERRIDE (SetIausCombatOverride, read at the one #ifdef in CombatScan.cpp), NEVER the co-saved
//                             FollowerState::iausCombat: nothing a save could capture is written.
//
// MANUAL rows for what the DLL cannot judge: SweepManualItems().

#include "selftest/SelfTest_internal.h"
#include "CasterConsent.h"
#include "Config.h"
#include "FlwrEnabledByte.h"
#include "Forms.h"
#include "Followers.h"
#include "Scheduler.h"
#include "iaus/Engine.h"
#include "logistics/Logistics.h"

#include <cmath>
#include <cstring>
#include <mutex>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace MFO::SelfTest {

    namespace {

        // ═══ fix.fortify_health_buff ═════════════════════════════════════════════════════════════
        bool StartsWith(const char* a_s, const char* a_p) { return a_s && std::strncmp(a_s, a_p, std::strlen(a_p)) == 0; }

        // Whether a record is the shape the reader judges: a beneficial effect whose primary AV is Health.
        bool IsHealthBeneficial(const RE::EffectSetting* m) {
            return m && m->data.primaryAV == RE::ActorValue::kHealth && !m->IsDetrimental() && !m->IsHostile();
        }
        bool HasRecover(const RE::EffectSetting* m) { return m->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kRecover); }

        Step FortifyStep(Ctx&) {
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) return Step::RetryCant("no data handler");
            int fortN = 0, restN = 0, recoverN = 0, plainN = 0, nameOff = 0;
            std::string bad, names;
            auto addBad = [&](std::string t) { if (bad.size() < 600) bad += t + "; "; };
            // 1214b: the display NAME is not an oracle on a modded list. Tuxborn's 'Fortify Health' 0403D303 / 2D06AF1E carry no kRecover and its
            // 'Restore Health' 1D03E85A carries it; the engine applies the FLAG (a recovering value modifier raises the maximum for the effect's
            // life, a non-recovering one restores the current value), which is exactly what the reader follows. A name / flag disagreement is
            // list data, reported with the verdict, never a FAIL; the FAIL is the reader leaving its flag contract or the classifier routing.
            auto addName = [&](std::string t) { ++nameOff; if (names.size() < 400) names += t + "; "; };
            // Only effects a CASTABLE spell uses are judged (SpellItem of type spell): an ability / enchantment / disease effect a mod leaves without
            // kRecover is data no cast ever reads.
            std::unordered_set<const RE::EffectSetting*> castable;
            for (auto* sp : dh->GetFormArray<RE::SpellItem>()) {
                if (!sp || sp->GetSpellType() != RE::MagicSystem::SpellType::kSpell) continue;
                for (auto* e : sp->effects) if (e && e->baseEffect) castable.insert(e->baseEffect);
            }
            for (auto* m : dh->GetFormArray<RE::EffectSetting>()) {
                if (!IsHealthBeneficial(m) || !castable.count(m)) continue;
                const bool restores = CasterConsent::EffectRestoresHealth(m);
                if (HasRecover(m)) ++recoverN; else ++plainN;
                // the contract (836678f6): kRecover = a buff, never a heal; no kRecover = a heal
                if (restores == HasRecover(m))
                    addBad(std::format("'{}' ({:08X}) kRecover {} but read as {}", m->GetName() ? m->GetName() : "?", m->GetFormID(),
                                       HasRecover(m) ? "set" : "clear", restores ? "a HEAL" : "NOT a heal"));
                // the display name (vanilla English; a translated list finds none): a data note only, see above
                const char* n = m->GetName();
                if (StartsWith(n, "Fortify Health")) { ++fortN; if (restores) addName(std::format("'{}' ({:08X}) has no kRecover (a heal by its flag)", n, m->GetFormID())); }
                if (StartsWith(n, "Restore Health")) { ++restN; if (!restores) addName(std::format("'{}' ({:08X}) has kRecover (a buff by its flag)", n, m->GetFormID())); }
            }
            // The spells: ClassifySpell on a single beneficial Health effect reduces to the same reader, so its agreement here is by construction
            // (a regression guard on the routing, not an independent check); the name oracle above is the independent half.
            int buffSp = 0, healSp = 0;
            std::string exB, exH;
            for (auto* sp : dh->GetFormArray<RE::SpellItem>()) {
                if (!sp || sp->GetSpellType() != RE::MagicSystem::SpellType::kSpell || sp->effects.size() != 1 || !sp->effects[0] || !IsHealthBeneficial(sp->effects[0]->baseEffect)) continue;
                const auto* m = sp->effects[0]->baseEffect;
                const auto  k = CasterConsent::ClassifySpell(sp);
                const bool  wantHeal = CasterConsent::EffectRestoresHealth(m);
                if (wantHeal) { ++healSp; if (exH.empty()) exH = std::format("{} ({:08X})", sp->GetName() ? sp->GetName() : "?", sp->GetFormID()); }
                else          { ++buffSp; if (exB.empty()) exB = std::format("{} ({:08X})", sp->GetName() ? sp->GetName() : "?", sp->GetFormID()); }
                if ((k == CasterConsent::SpellKind::Heal) != wantHeal)
                    addBad(std::format("spell '{}' ({:08X}) classified {} but its effect {}", sp->GetName() ? sp->GetName() : "?", sp->GetFormID(),
                                       k == CasterConsent::SpellKind::Heal ? "Heal" : "not-Heal", wantHeal ? "restores health" : "is a fortify/buff"));
            }
            const std::string nameNote = nameOff == 0 ? std::string(" | every 'Fortify Health' / 'Restore Health' name agrees with its flag")
                                                      : std::format(" | LIST DATA (not judged): {} record(s) whose name and kRecover disagree, the engine and the reader follow the flag: {}",
                                                                    nameOff, names);
            if (!bad.empty()) return Step::Fail("the heal reader left its kRecover contract or the classifier disagrees with it: " + bad + nameNote);
            if (recoverN == 0 || plainN == 0)
                return Step::Info(std::format("the loaded data has {} kRecover and {} plain Health effects: one side of the rule has no record to judge ({} 'Fortify Health', {} 'Restore Health' by name){}",
                                              recoverN, plainN, fortN, restN, nameNote));
            return Step::Pass(std::format("{} beneficial Health effects used by castable spells: {} kRecover all read as NOT a heal, {} plain all read as a heal ({} named 'Fortify Health', {} named 'Restore Health'); "
                                          "ClassifySpell agrees (by construction) on {} single-effect buff spell(s) (e.g. {}) and {} single-effect heal spell(s) (e.g. {}){}",
                                          recoverN + plainN, recoverN, plainN, fortN, restN, buffSp, exB.empty() ? "none" : exB, healSp, exH.empty() ? "none" : exH, nameNote));
        }

        // ═══ csty.dual_wield_gate ════════════════════════════════════════════════════════════════
        template <class T> bool SameBytes(const T& a, const T& b) { return std::memcmp(&a, &b, sizeof(T)) == 0; }
        const char* CstyPre(Ctx&) {
            if (!Forms::g_meleeStyle || !Forms::g_meleeSingleStyle) return "MFO.esp's MFO_MeleeStyle (0x833) and MFO_MeleeSingleStyle (0x916) resolved";
            return nullptr;
        }
        Step CstyStep(Ctx& c) {
            using F = RE::TESCombatStyle::FLAG;
            auto* dual = Forms::g_meleeStyle;
            auto* one  = Forms::g_meleeSingleStyle;
            if (!dual || !one) return Step::Fail(std::format("MFO.esp is missing a melee style: 0x833 {} / 0x916 {} (old ESP?)", dual ? "ok" : "MISSING", one ? "ok" : "MISSING"));
            if (dual == one) return Step::Fail("0x833 and 0x916 resolve to the same record");
            if (!dual->flags.any(F::kAllowDualWielding)) return Step::Fail(std::format("MFO_MeleeStyle 0x833 DATA {:#x} does not allow dual wielding", dual->flags.underlying()));
            if (one->flags.any(F::kAllowDualWielding))   return Step::Fail(std::format("MFO_MeleeSingleStyle 0x916 DATA {:#x} allows dual wielding: an unperked follower would dual wield two one-handers", one->flags.underlying()));
            // The twin must differ in nothing else: same scoring blocks, same other flags.
            std::string diff;
            if (!SameBytes(dual->generalData, one->generalData))     diff += "CSGD ";
            if (!SameBytes(dual->meleeData, one->meleeData))         diff += "CSME ";
            if (!SameBytes(dual->closeRangeData, one->closeRangeData)) diff += "CSCR ";
            if (!SameBytes(dual->longRangeData, one->longRangeData)) diff += "CSLR ";
            if (!SameBytes(dual->flightData, one->flightData))       diff += "CSFL ";
            const auto otherDual = dual->flags.underlying() & ~static_cast<std::uint32_t>(F::kAllowDualWielding);
            if (otherDual != one->flags.underlying()) diff += std::format("DATA(other bits {:#x} vs {:#x}) ", otherDual, one->flags.underlying());
            if (!diff.empty()) return Step::Fail("the single-weapon twin differs from 0x833 in more than the dual-wield bit: " + diff);
            std::string vote = "his own vote unreadable";
            if (c.follower && c.state) {
                const auto w = Logistics::CombatStyleFor(c.follower, *c.state);
                vote = std::format("his vote offHand={} -> the melee stance writes {}", w.offHand, w.offHand == 2 ? "0x833 (dual allowed)" : "0x916 (single only)");
            }
            return Step::Pass(std::format("0x833 DATA {:#x} allows dual wielding, 0x916 DATA {:#x} does not, and every scoring block (CSGD CSME CSCR CSLR CSFL) is byte-identical; {} "
                                          "(the live write is CombatStyle.cpp StyleFor; the fight itself is a human look)", dual->flags.underlying(), one->flags.underlying(), vote));
        }

        // ═══ iaus.follower_toggle ════════════════════════════════════════════════════════════════
        // The switch is a DEV OVERRIDE (SelfTest.h IausCombatOverride, read by CombatScan.cpp inside #ifdef MFO_DEV_SELFTEST), never
        // FollowerState::iausCombat (FLWR bit 3, co-saved: a save during the run would persist "Sentient AI ON"). Nothing persists.
        // Scratch: b[0] override set (teardown clears), n[0] phase (0 ON, 1 OFF), n[1] run s when the phase began, n[2] last observed
        // publish (run s), n[3] max gap between observed publishes (s), n[4] publishes observed during ON. note = evidence.
        constexpr double kFreshSec = 2.0, kStaleMinSec = 4.0, kStaleGapMul = 3.0, kPhaseMaxSec = 25.0;
        constexpr int    kCadencePublishes = 3;
        void ToggleTeardown(RE::FormID a_id, Scratch& s) {
            if (!s.b[0]) return;
            s.b[0] = false;
            ClearIausCombatOverride(a_id);
            spdlog::info("[selftest] iaus.follower_toggle {:08X}: IAUS switch override cleared (the stored switch was never touched)", a_id);
        }
        const char* TogglePre(Ctx&) {
            if (!Config::g_iausAvailable.load()) return "bIausAvailable ON (the global IAUS gate)";
            return nullptr;
        }
        void ToggleFix(Ctx&, FixtureRequest& r) { r.spawn.on = true; }
        Step ToggleStep(Ctx& c) {
            auto& s  = *c.s;
            auto  it = g_followers.find(c.id);
            if (it == g_followers.end()) return Step::RetryCant("the follower's record is not resolvable");
            if (!c.inCombat) return Step::Retry("combat ended first; " + s.note);
            if (!s.b[0]) {
                s.b[0] = true; s.n[0] = 0; s.n[1] = c.elapsed; s.n[2] = -1.0; s.n[3] = 0.0; s.n[4] = 0.0;
                SetIausCombatOverride(c.id, true);
                // the FLWR byte codec carries the bit both ways and writes 0 for a disabled follower
                using namespace FlwrEnabledByte;
                const bool codec = Decode(Encode(true, 0, true)).iausCombat && !Decode(Encode(true, 0, false)).iausCombat &&
                                   Encode(false, 0, true) == 0 && !Decode(Encode(false, 0, true)).iausCombat;
                if (!codec) return Step::Fail("FlwrEnabledByte does not round-trip the IAUS bit (bit 3)");
                s.note = "FLWR byte codec carries bit 3; ";
                return Step::Continue();
            }
            const bool on = static_cast<int>(s.n[0]) == 0;
            SetIausCombatOverride(c.id, on);   // asserted every step (idempotent); the scan reads it on this same worker
            Iaus::Readout ro;
            double age = 0.0;
            const bool have = Iaus::Engine::ReadReadout(c.id, ro, &age);
            const double inPhase = c.elapsed - s.n[1];
            if (on) {
                // Observe the cadence: each DISTINCT publish moment (run s) after the override went on. A step that misses one overstates the
                // gap, which only makes the OFF window longer (conservative).
                if (have && age < kFreshSec) {
                    const double pub = c.elapsed - age;
                    if (pub > s.n[1] + 0.25 && (s.n[2] < 0.0 || pub > s.n[2] + 0.05)) {
                        if (s.n[2] >= 0.0) s.n[3] = std::max(s.n[3], pub - s.n[2]);
                        s.n[2] = pub;
                        s.n[4] += 1.0;
                    }
                }
                if (static_cast<int>(s.n[4]) >= kCadencePublishes) {
                    s.note += std::format("ON: {} IAUS readouts published after the override (max gap {:.1f} s), last pick '{}' verdict {}; ", static_cast<int>(s.n[4]), s.n[3],
                                          ro.pick.empty() ? "(none)" : ro.pick, static_cast<int>(ro.verdict));
                    s.n[0] = 1; s.n[1] = c.elapsed;
                    return Step::Continue();
                }
                if (inPhase > kPhaseMaxSec) {
                    if (static_cast<int>(s.n[4]) == 0)
                        return Step::Fail(std::format("the IAUS switch ON for {:.0f} s in a fight and the IAUS source published no readout (have {}, age {:.1f} s): the switch does not route the scan; {}", inPhase, have, age, s.note));
                    return Step::Retry(std::format("only {} IAUS readout(s) in {:.0f} s: the publish cadence cannot be sized for the OFF verdict; {}", static_cast<int>(s.n[4]), inPhase, s.note));
                }
                return Step::Continue();
            }
            // OFF: silence must exceed 3x the observed max publish gap AND 4 s, and is judged only while party combat is live (a stall of the
            // IAUS source for any other reason, e.g. the party combat dropping, must not look like the switch being honoured).
            const double need = std::max(kStaleMinSec, kStaleGapMul * s.n[3]);
            if (!Scheduler::PartyCombat()) {
                if (inPhase > kPhaseMaxSec) return Step::Retry(std::format("party combat was not live long enough to judge the OFF silence; {}", s.note));
                s.n[1] = c.elapsed;   // the silence clock restarts: only silence DURING live party combat counts
                return Step::Continue();
            }
            if (have && age < inPhase && age <= need) {   // a publish after the override went OFF
                if (inPhase > kPhaseMaxSec) return Step::Fail(std::format("the IAUS switch OFF for {:.0f} s and the IAUS source is still publishing (last readout {:.1f} s ago): the switch is not honoured; {}", inPhase, age, s.note));
                return Step::Continue();
            }
            if (inPhase > need && (!have || age > need))
                return Step::Pass(std::format("{}OFF: no readout for {:.1f} s (needed more than {:.1f} s = max(4 s, 3 x the {:.1f} s ON gap)) while party combat stayed live (the table source ran)", s.note, have ? age : inPhase, need, s.n[3]));
            if (inPhase > kPhaseMaxSec) return Step::Retry(std::format("no verdict inside the OFF window; {}", s.note));
            return Step::Continue();
        }
        Step ToggleTimeout(Ctx& c) { return Step::Retry("the window ended before a verdict; " + c.s->note); }

    }

    // DEV IAUS switch override (SelfTest.h): worker + leaf lock; the map is empty outside iaus.follower_toggle.
    namespace {
        std::mutex                           g_iausOvMx;
        std::unordered_map<RE::FormID, bool> g_iausOv;
    }
    std::optional<bool> IausCombatOverride(RE::FormID a_follower) {
        std::lock_guard lk(g_iausOvMx);
        const auto it = g_iausOv.find(a_follower);
        return it == g_iausOv.end() ? std::nullopt : std::optional<bool>(it->second);
    }
    void SetIausCombatOverride(RE::FormID a_follower, bool a_on) { std::lock_guard lk(g_iausOvMx); g_iausOv[a_follower] = a_on; }
    void ClearIausCombatOverride(RE::FormID a_follower) { std::lock_guard lk(g_iausOvMx); g_iausOv.erase(a_follower); }
    void ClearIausCombatOverrides() { std::lock_guard lk(g_iausOvMx); g_iausOv.clear(); }

    const std::vector<ManualItem>& SweepManualItems() {
        static const std::vector<ManualItem> k = {
            { "soulgem.charge", "1dfcuabd3m3 (acd9d8e9)",
              "needs an enchanted weapon whose ExtraCharge the follower has really drained in a fight, and the IAUS loot need reading it; an inventory ExtraDataList write is not a fixture the runner can undo",
              "'[iaus-loot] ... charge ...' lines: a drained enchanted weapon shows a fraction under 1 and makes soul gems a need; a copy that cannot drain (MEO costOverride 0 socket) logs '[skipped: cannot drain]'" },
            { "apmf.weapon_admission", "86e394134 (APMF bbe5c0f)",
              "the ch.15 0x0F seat is Harbinger's own; MFO only observes its effect, and an over-suppression check needs a long ordinary fight (b1a.weapon_stays_right covers the forced-weapon half)",
              "APMF.log shows the weapon-admission seat installed; across one ordinary fight a follower still re-draws his weapon after a spell/staff use (no stuck empty hand) and an equip order's weapon is not swapped away" },
            { "runtime.1_7_104", "86e3940y5 (1ca3157b)",
              "no 1.7.104 install exists on the test machines; the id rows are proven by disassembly only",
              "on a real 1.7.104: MFO.log has no 'seat refused' for 1.7.104 rows and the self-test suite runs" },
        };
        return k;
    }

    void RegisterSweep() {
        Register({ "fix.fortify_health_buff", "836678f6 (Fortify Health is a buff)",
                   "(self-setup, pure) every beneficial Health effect in the loaded data against the heal reader; ClassifySpell on the real single-effect spells",
                   30.0f, nullptr, nullptr, FortifyStep });
        Register({ "csty.dual_wield_gate", "86e3940yv (85195f26)",
                   "(self-setup, pure) MFO.esp's 0x833 / 0x916 combat styles: dual-wield bit, identical scoring blocks, the follower's own vote as evidence",
                   30.0f, CstyPre, nullptr, CstyStep });
        Register({ "iaus.follower_toggle", "1dfcuabcr1d (I5/I6)",
                   "(self-setup) bIausAvailable on, a spawned fight; the per-follower IAUS switch is a DEV override turned ON then OFF (the stored switch is never written); judged on the IAUS readout cadence",
                   90.0f, TogglePre, ToggleFix, ToggleStep, ToggleTimeout, ToggleTeardown });
    }

}
