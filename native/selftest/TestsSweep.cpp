// THE 1208 SWEEP (dev builds only; marth 2026-12-08: "add the tests for the existing fixes, as well as anything else untested to the dev build").
// Merged fixes that never had a self-test row, each setting up its own state and judging from MFO.log-observable state. Same rules as
// TestsChecks.cpp: anything changed outside the runner's ledger is saved in the Scratch and put back by `teardown` on every end.
//
//   fix.fortify_health_buff   (836678f6) the ONE heal reader CasterConsent::EffectRestoresHealth against the REAL records: every Fortify Health
//                             effect is a buff (never a heal), every Restore Health effect is a heal, and CasterConsent::ClassifySpell agrees on
//                             the real single-effect spells of both kinds. Pure reads of the loaded game data.
//   csty.dual_wield_gate      (85195f26) MFO_MeleeStyle 0x833 allows dual wielding, the twin MFO_MeleeSingleStyle 0x916 does not, and the twin
//                             differs from it in nothing else the AI scores by (same CSGD / CSME / CSCR / CSLR / CSFL). The follower's own vote
//                             (CombatStyleFor offHand == 2) is evidence. Pure reads.
//   iaus.follower_toggle      (I5 / I6) the per-follower IAUS combat switch (FollowerState::iausCombat, FLWR bit 3): in a spawned fight with the switch ON the
//                             IAUS source publishes its readout every lap (fresh), with it OFF no new readout is published (the table source runs);
//                             the FLWR byte codec carries the bit. The switch is put back at the end.
//
// MANUAL rows for what the DLL cannot judge: SweepManualItems().

#include "selftest/SelfTest_internal.h"
#include "CasterConsent.h"
#include "Config.h"
#include "FlwrEnabledByte.h"
#include "Forms.h"
#include "Followers.h"
#include "iaus/Engine.h"
#include "logistics/Logistics.h"

#include <cmath>
#include <cstring>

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
            int fortN = 0, restN = 0, recoverN = 0, plainN = 0;
            std::string bad;
            auto addBad = [&](std::string t) { if (bad.size() < 600) bad += t + "; "; };
            for (auto* m : dh->GetFormArray<RE::EffectSetting>()) {
                if (!IsHealthBeneficial(m)) continue;
                const bool restores = CasterConsent::EffectRestoresHealth(m);
                if (HasRecover(m)) ++recoverN; else ++plainN;
                // an independent oracle: the display name (vanilla English; a translated list simply finds none)
                const char* n = m->GetName();
                if (StartsWith(n, "Fortify Health")) { ++fortN; if (restores) addBad(std::format("'{}' ({:08X}) is a Fortify Health effect read as a HEAL", n, m->GetFormID())); }
                if (StartsWith(n, "Restore Health")) { ++restN; if (!restores) addBad(std::format("'{}' ({:08X}) is a Restore Health effect NOT read as a heal", n, m->GetFormID())); }
            }
            // The spells: every single-effect spell on one of those effects must classify the way the reader says.
            int buffSp = 0, healSp = 0;
            std::string exB, exH;
            for (auto* sp : dh->GetFormArray<RE::SpellItem>()) {
                if (!sp || sp->effects.size() != 1 || !sp->effects[0] || !IsHealthBeneficial(sp->effects[0]->baseEffect)) continue;
                const auto* m = sp->effects[0]->baseEffect;
                const auto  k = CasterConsent::ClassifySpell(sp);
                const bool  wantHeal = CasterConsent::EffectRestoresHealth(m);
                if (wantHeal) { ++healSp; if (exH.empty()) exH = std::format("{} ({:08X})", sp->GetName() ? sp->GetName() : "?", sp->GetFormID()); }
                else          { ++buffSp; if (exB.empty()) exB = std::format("{} ({:08X})", sp->GetName() ? sp->GetName() : "?", sp->GetFormID()); }
                if ((k == CasterConsent::SpellKind::Heal) != wantHeal)
                    addBad(std::format("spell '{}' ({:08X}) classified {} but its effect {}", sp->GetName() ? sp->GetName() : "?", sp->GetFormID(),
                                       k == CasterConsent::SpellKind::Heal ? "Heal" : "not-Heal", wantHeal ? "restores health" : "is a fortify/buff"));
                if (!wantHeal && k == CasterConsent::SpellKind::Heal) addBad("a Fortify spell waits for a hurt ally again");
            }
            if (!bad.empty()) return Step::Fail("the heal reader and the records disagree: " + bad);
            if (recoverN == 0 || plainN == 0)
                return Step::Info(std::format("the loaded data has {} kRecover and {} plain Health effects: one side of the rule has no record to judge ({} 'Fortify Health', {} 'Restore Health' by name)",
                                              recoverN, plainN, fortN, restN));
            return Step::Pass(std::format("{} beneficial Health effects: {} kRecover (buffs: {} named 'Fortify Health') all read as NOT a heal, {} plain (heals: {} named 'Restore Health') all read as a heal; "
                                          "ClassifySpell agrees on {} single-effect buff spell(s) (e.g. {}) and {} single-effect heal spell(s) (e.g. {})",
                                          recoverN + plainN, recoverN, fortN, plainN, restN, buffSp, exB.empty() ? "none" : exB, healSp, exH.empty() ? "none" : exH));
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
        // Scratch: b[0] saved (teardown restores), b[1] the original iausCombat, n[0] phase (0 ON, 1 OFF), n[1] run s when the phase began,
        // n[2] ON phase: the readout freshness seen; b[2] ON proven. note = evidence.
        constexpr double kFreshSec = 2.0, kStaleSec = 4.0, kPhaseMaxSec = 25.0;
        void ToggleTeardown(RE::FormID a_id, Scratch& s) {
            if (!s.b[0]) return;
            s.b[0] = false;
            if (auto it = g_followers.find(a_id); it != g_followers.end()) it->second.iausCombat = s.b[1];
            spdlog::info("[selftest] iaus.follower_toggle {:08X}: restored iausCombat {}", a_id, s.b[1] ? "on" : "off");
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
                s.b[0] = true; s.b[1] = it->second.iausCombat; s.n[0] = 0; s.n[1] = c.elapsed;
                it->second.iausCombat = true;
                // the FLWR byte codec carries the bit both ways and writes 0 for a disabled follower
                using namespace FlwrEnabledByte;
                const bool codec = Decode(Encode(true, 0, true)).iausCombat && !Decode(Encode(true, 0, false)).iausCombat &&
                                   Encode(false, 0, true) == 0 && !Decode(Encode(false, 0, true)).iausCombat;
                if (!codec) return Step::Fail("FlwrEnabledByte does not round-trip the IAUS bit (bit 3)");
                s.note = "FLWR byte codec carries bit 3; ";
                return Step::Continue();
            }
            const bool on = static_cast<int>(s.n[0]) == 0;
            it->second.iausCombat = on;   // asserted every step (idempotent); the scan reads it on this same worker
            Iaus::Readout ro;
            double age = 0.0;
            const bool have = Iaus::Engine::ReadReadout(c.id, ro, &age);
            const double inPhase = c.elapsed - s.n[1];
            if (on) {
                if (have && age < kFreshSec && inPhase > 0.5) {   // a readout newer than the toggle can only come from the IAUS source's lap
                    s.note += std::format("ON: IAUS readout published {:.1f} s ago, pick '{}' verdict {}; ", age, ro.pick.empty() ? "(none)" : ro.pick, static_cast<int>(ro.verdict));
                    s.n[0] = 1; s.n[1] = c.elapsed;
                    return Step::Continue();
                }
                if (inPhase > kPhaseMaxSec) return Step::Fail(std::format("iausCombat ON for {:.0f} s in a fight and the IAUS source published no readout (have {}, age {:.1f} s): the switch does not route the scan; {}", inPhase, have, age, s.note));
                return Step::Continue();
            }
            // OFF: after kStaleSec with no new readout while he is still in combat, the table source is running
            if (!have) return Step::Pass(s.note + "OFF: no readout at all (the table source ran)");
            if (inPhase > kStaleSec && age > kStaleSec) return Step::Pass(std::format("{}OFF: no new readout for {:.1f} s while he stayed in combat (the table source ran)", s.note, age));
            if (inPhase > kPhaseMaxSec) return Step::Fail(std::format("iausCombat OFF for {:.0f} s and the IAUS source is still publishing (last readout {:.1f} s ago): the switch is not honoured; {}", inPhase, age, s.note));
            return Step::Continue();
        }
        Step ToggleTimeout(Ctx& c) { return Step::Retry("the window ended before a verdict; " + c.s->note); }

    }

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
                   "(self-setup) bIausAvailable on, a spawned fight; the per-follower IAUS switch is turned ON then OFF in memory and put back; judged on the IAUS readout's freshness",
                   90.0f, TogglePre, ToggleFix, ToggleStep, ToggleTimeout, ToggleTeardown });
    }

}
