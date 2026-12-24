#include "PCH.h"
#include "Config.h"
#include "Gait.h"

#include <cctype>
#include <charconv>
#include <fstream>
#include <sstream>

namespace MFO::Config {

    namespace {

        constexpr const char* kSeedPath = "Data/SKSE/Plugins/MFO.ini";
        constexpr const char* kMCMPath  = "Data/MCM/Settings/MFO.ini";
        constexpr const char* kClassesMCMPath = "Data/MCM/Settings/MFO_Classes.ini";   // MCM Helper store of the class add-on (cards C4 / C11)

        // Skip unparseable values -- never apply 0.0 (INVARIANTS #38).
        // strtof's silent 0.0 zeroed features in MEO.
        bool ParseFloat(const std::string& a_s, float& a_out) {
            try {
                size_t idx = 0;
                const float v = std::stof(a_s, &idx);
                while (idx < a_s.size() && std::isspace(static_cast<unsigned char>(a_s[idx]))) ++idx;
                if (idx != a_s.size()) return false;
                a_out = v;
                return true;
            } catch (...) {
                return false;
            }
        }

        bool ParseInt(const std::string& a_s, int& a_out) {
            try {
                size_t idx = 0;
                const int v = std::stoi(a_s, &idx);
                while (idx < a_s.size() && std::isspace(static_cast<unsigned char>(a_s[idx]))) ++idx;
                if (idx != a_s.size()) return false;
                a_out = v;
                return true;
            } catch (...) {
                return false;
            }
        }

        // WALK-TO-LOOT GAIT: MCM OPTION -> ENGINE BYTE (field 2026-09-29, marth:
        // "just walk, jog, and run"). The engine's PKDT preferredSpeed values are
        // 0=Walk 1=Jog 2=Run 3=FastWalk, fastest last in the order Walk < FastWalk
        // < Jog < Run, and in the field each one LOOKED one step faster than its
        // name: engine FastWalk read as a jog, engine Jog read as a run, engine
        // Run read as a sprint. So the MCM offers three options, in speed order,
        // named for what the player sees:
        //   0 "Walk" -> engine Walk     (0)
        //   1 "Jog"  -> engine FastWalk (3)
        //   2 "Run"  -> engine Jog      (1)
        // Engine Run (the sprint) is no longer offered. The INI key iTravelGait
        // is unchanged. LEGACY stored values keep their LABEL: an old 0/1/2 was
        // shown as Walk/Jog/Run and reads as Walk/Jog/Run here. An old 3 ("Fast
        // walk") keeps its ENGINE value (FastWalk, now shown as Jog); the MCM
        // enum has no fourth option, so EnsureMcmDefaults also rewrites a stored
        // 3 to 1 before MCM Helper reads the store. g_travelGait (every consumer:
        // Gait::Apply, the loot / deposit legs to APMF ch.19) stays the engine byte.
        int GaitEngineFromSetting(int a_setting) {
            switch (a_setting) {
            case 0:  return 0;   // Walk -> engine Walk
            case 1:  return 3;   // Jog  -> engine FastWalk
            case 2:  return 1;   // Run  -> engine Jog
            default: return 3;   // legacy 3 "Fast walk" -> engine FastWalk (shown as Jog)
            }
        }

        std::string Trim(std::string s) {
            const auto b = s.find_first_not_of(" \t\r\n");
            if (b == std::string::npos) return {};
            const auto e = s.find_last_not_of(" \t\r\n");
            return s.substr(b, e - b + 1);
        }

        void Apply(const std::string& a_key, const std::string& a_val, const char* a_src) {
            float f = 0.0f;
            int   i = 0;

            // INI-ONLY legacy-cast keys (marth 2026-10-20): they have no MCM control, so a stale value
            // left in MCM Helper's store (Data/MCM/Settings/MFO.ini) must never apply. Only the seed
            // SKSE/Plugins/MFO.ini (read first in Read()) may set them.
            if ((a_key == "bLegacyCastHybrid" || a_key == "bForceCastOnMiss") &&
                std::string_view(a_src) != kSeedPath) {
                spdlog::debug("[config] {}: ignoring {} (INI-only key, read from {} only)", a_src, a_key, kSeedPath);
                return;
            }

            auto setF = [&](std::atomic<float>& dst, float lo, float hi) {
                if (!ParseFloat(a_val, f)) {
                    spdlog::warn("[config] {}: unparseable value for {} ('{}') -- keeping default",
                                 a_src, a_key, a_val);
                    return;
                }
                // Clamp AT PARSE. A hostile or mistyped value must never become
                // an out-of-range one (INVARIANTS #38).
                dst.store(std::clamp(f, lo, hi));
            };
            auto setI = [&](std::atomic<int>& dst, int lo, int hi) {
                if (!ParseInt(a_val, i)) {
                    spdlog::warn("[config] {}: unparseable value for {} ('{}') -- keeping default",
                                 a_src, a_key, a_val);
                    return;
                }
                dst.store(std::clamp(i, lo, hi));
            };
            auto setB = [&](std::atomic<bool>& dst) {
                if (!ParseInt(a_val, i)) {
                    spdlog::warn("[config] {}: unparseable value for {} ('{}') -- keeping default",
                                 a_src, a_key, a_val);
                    return;
                }
                dst.store(i != 0);
            };
            // Unsigned/hex parse (base 0 so a 0x.. FormID string works). For the
            // merchant-perk FormID key; keeps the default on a bad value.
            auto setU = [&](std::atomic<std::uint32_t>& dst) {
                try {
                    dst.store(static_cast<std::uint32_t>(std::stoul(a_val, nullptr, 0)));
                } catch (...) {
                    spdlog::warn("[config] {}: unparseable value for {} ('{}') -- keeping default",
                                 a_src, a_key, a_val);
                }
            };

#ifdef MFO_DEV_SELFTEST
            // Card C5c (DEV BUILDS ONLY): the dev class-equip list; compiled out of a release DLL, key name included.
            if (a_key == "sDevClassEquip") {
                std::lock_guard lk(g_devClassEquipMx);
                g_devClassEquip = a_val;
                return;
            }
#endif

            // CLASS ADD-ON MCM keys (cards C4 / C11): sequential ifs, not part of the else-if chains below (C1061).
            if (a_key == "fClassXpRate")      { setF(g_classXpRate,      0.0f, 10.0f);   return; }   // default 1.0; MCM (MFO_Classes)
            if (a_key == "bClassInfo")        { setB(g_classInfo);                       return; }   // default ON; MCM; the combat HUD class line (Board_Classes.cpp ClassInfoLine)
            if (a_key == "fPriestSunPerSec")  { setF(g_priestSunPerSec,  0.0f, 1000.0f); return; }   // default 2/s
            if (a_key == "fSaintHealPerSec")  { setF(g_saintHealPerSec,  0.0f, 1000.0f); return; }   // default 30/s
            if (a_key == "fSaintUndeadPerSec") { setF(g_saintUndeadPerSec, 0.0f, 1000.0f); return; } // default 30/s

            // N0 PASSIVE PROBES ([Probes], INI-only): sequential ifs, not the else-if chains below (C1061). Default ON in a dev DLL only.
            if (a_key == "bProbeTraversal")   { setB(g_probeTraversal);  return; }   // [probe-trav]
            if (a_key == "bProbeDrop")        { setB(g_probeDrop);       return; }   // [probe-drop]
            if (a_key == "bProbeRayCost")     { setB(g_probeRayCost);    return; }   // [probe-ray]
            if (a_key == "bProbeTrust")       { setB(g_probeTrust);      return; }   // [probe-trust]
            if (a_key == "bProbePoint")       { setB(g_probePoint);      return; }   // [probe-point]
            if (a_key == "iProbeLinesPerMin") { setI(g_probeLinesPerMin, 1, 600); return; }

            // TOWN ERRANDS (R1a): a chain of its own -- the main chain below is already long enough that one more
            // `else if` per key risks MSVC's nested-block limit (C1061).
            if      (a_key == "bTownErrands")       { setB(g_townErrands);   return; }   // default ON; OFF = the old proximity trade
            else if (a_key == "bProximityTrading")  { setB(g_proximityTrading); return; }   // default OFF; INI-only
            else if (a_key == "bFollowerCatchUp")   { setB(g_followerCatchUp); return; }   // default ON; INI-only
            else if (a_key == "bTownToasts")        { setB(g_townToasts);    return; }   // default OFF; HUD lines for errand events
            else if (a_key == "bClassTree")         { setB(g_classTree);     return; }   // default ON; INI-only; class add-on tree (classes/)
            else if (a_key == "bClassStrict")       { setB(g_classStrict);   return; }   // default ON; INI-only; strict adherence (needs the tree)
            else if (a_key == "bAimBudget")         { setB(g_aimBudget);     return; }   // default ON; INI-only; card H5 ch.29 miss budgets for ranged classes
            else if (a_key == "iAimBudgetArcher")   { setI(g_aimBudgetArcher, 0, 10);      return; }   // misses allowed in 10 (0 = never, 10 = observe)
            else if (a_key == "iAimBudgetScout")    { setI(g_aimBudgetScout, 0, 10);       return; }
            else if (a_key == "iAimBudgetWitchhunter") { setI(g_aimBudgetWitchhunter, 0, 10); return; }
            else if (a_key == "iAimBudgetRanger")   { setI(g_aimBudgetRanger, 0, 10);      return; }   // marth 2026-11-10: at most 3
            else if (a_key == "iAimBudgetJaqspur")  { setI(g_aimBudgetJaqspur, 0, 10);     return; }   // marth 2026-11-10: at most 1 (0 ok)
            else if (a_key == "bClassAversion")     { setB(g_classAversion); return; }   // default ON; INI-only; card H2 ch.32 aversion (Conjurer / Healer passive)
            else if (a_key == "fAversionConjurer")  { setF(g_aversionConjurer, 0.0f, 0.95f); return; }   // default 0.25; 0 = off for that class
            else if (a_key == "fAversionHealer")    { setF(g_aversionHealer, 0.0f, 0.95f);   return; }   // default 0.25
            else if (a_key == "bClassStyles")       { setB(g_classStyles);   return; }   // default ON; INI-only; card C8 per-class CSTY (tier 2+)
            else if (a_key == "bClassAttackMix")    { setB(g_classAttackMix); return; }  // default ON; INI-only; card C8 ch.18 class power share
            else if (a_key == "fClassLeashMult")    { setF(g_classLeashMult, 0.1f, 1.0f); return; }   // default 0.5; card C8 ch.23 short / near-player classes
            else if (a_key == "bAttackMixProbe")    { setB(g_attackMixProbe); return; }  // default OFF; INI-only; "[mix]" state line / 30 s
            else if (a_key == "bAimProbe")          { setB(g_aimProbe);      return; }   // default OFF; INI-only; "[aim]" state line / 30 s
            else if (a_key == "bSneakInCombat")     { setB(g_sneakInCombat); return; }   // default OFF, INI-only DEV switch: card G1 act.sneak in combat
            else if (a_key == "bClassCoSaveSelfTest") { setB(g_classCoSaveSelfTest); return; }   // default OFF; INI-only DEBUG; MCLS round-trip self-test at load
            else if (a_key == "iErrandMinSellGold") { setI(g_errandMinSellGold, 0, 100000);    return; }
            else if (a_key == "iErrandMinPurse")    { setI(g_errandMinPurse,    0, 1000000);   return; }
            else if (a_key == "iFencePerkID")       { setU(g_fencePerkID);                 return; }   // R6: the follower's fence perk (default vanilla 0x00058F79)
            else if (a_key == "fErrandSettleSec")   { setF(g_errandSettleSec,   0.0f, 600.0f); return; }
            else if (a_key == "fErrandCooldownSec") { setF(g_errandCooldownSec, 0.0f, 3600.0f); return; }
            else if (a_key == "fErrandMaxGameMin")  { setF(g_errandMaxGameMin,  10.0f, 1440.0f); return; }
            else if (a_key == "iErrandTradeGameMin") { setI(g_errandTradeGameMin, 1, 240); return; }   // legacy: read, no longer used
            else if (a_key == "fErrandTradeRealSec") { setF(g_errandTradeRealSec, 1.0f, 120.0f); return; }
            else if (a_key == "bErrandSmith")       { setB(g_errandSmith); return; }                          // R8: smithing / tempering errands, default ON
            else if (a_key == "iSmithWorkGameMin")  { setI(g_smithWorkGameMin, 1, 240); return; }            // legacy: read, no longer used
            else if (a_key == "fSmithWorkRealSec")  { setF(g_smithWorkRealSec, 1.0f, 600.0f); return; }
            else if (a_key == "bErrandSmithFurniture") { setB(g_errandSmithFurniture); return; }            // R8: station animation via Harbinger (P-SMITH-1)
            else if (a_key == "bOffClassStorage") { setB(g_offClassStorage); return; }                     // off-class storage (86e3t212u), default ON
            else if (a_key == "bErrandInn")         { setB(g_errandInn);     return; }   // R7, default ON, INI-only
            else if (a_key == "iInnMeals")          { setI(g_innMeals, 0, 5);      return; }
            else if (a_key == "iInnFoodStock")      { setI(g_innFoodStock, 0, 20); return; }
            else if (a_key == "iTempleGameMin")     { setI(g_templeGameMin, 1, 240); return; }   // legacy: read, no longer used
            else if (a_key == "fTempleRealSec")     { setF(g_templeRealSec, 1.0f, 600.0f); return; }
            else if (a_key == "bSubstrateBlockedInTowns") { setB(g_substrateBlockedInTowns); return; }   // opt-in town hold (ClickUp 1dfcuabc4dn)
            else if (a_key == "bFollowerSpellCostParity") { setB(g_followerSpellCostParity); return; }   // cost parity (CostParity.cpp), INI-only, default ON
            else if (a_key == "bSubstrateCasts")    { setB(g_substrateCasts); return; }   // OOC casts on the ch.27 substrate (S3), INI-only, default ON

            if      (a_key == "bAllowSummons")      setB(g_allowSummons);
            else if (a_key == "fRapportRate")       setF(g_rapportRate,       0.0f, 100.0f);
            else if (a_key == "fRapportKill")       setF(g_rapportKill,       0.0f, 1000.0f);
            else if (a_key == "fRapportBossMult")   setF(g_rapportBossMult,   0.0f, 1000.0f);
            else if (a_key == "fRapportDragonMult") setF(g_rapportDragonMult, 0.0f, 1000.0f);
            else if (a_key == "fSharedRadius")      setF(g_sharedRadius,      0.0f, 1000000.0f);
            else if (a_key == "iBossLevelDelta")    setI(g_bossLevelDelta, 1, 1000);   // 0 would make every equal-level kill a boss
            else if (a_key == "iRapportRank2")      setI(g_rank2, 1, 100000000);
            else if (a_key == "iRapportRank3")      setI(g_rank3, 1, 100000000);
            else if (a_key == "iRapportRank4")      setI(g_rank4, 1, 100000000);
            else if (a_key == "iRapportRank5")      setI(g_rank5, 1, 100000000);
            else if (a_key == "bEnableLogging")     setB(g_enableLogging);
            else if (a_key == "iMenuStyle")         setI(g_menuStyle, 0, 3);
            else if (a_key == "bShowHud")           setB(g_showHud);
            else if (a_key == "bSeedTestData")      setB(g_seedTestData);
            else if (a_key == "bSeedEvaluatorRules") setB(g_seedEvaluatorRules);
            else if (a_key == "bDebugUnlockSlots")   setB(g_debugUnlockSlots);
            else if (a_key == "bProfileEvaluator")  setB(g_profileEvaluator);
            else if (a_key == "fSuppressWindow")    setF(g_suppressWindow, 0.0f, 60.0f);
            else if (a_key == "iCastSource")        setI(g_castSource, 0, 3);
            else if (a_key == "bEquipToCast")       setB(g_equipToCast);
            else if (a_key == "fAiCastGrace")       setF(g_aiCastGrace, 0.0f, 30.0f);
            else if (a_key == "fMagickaReserve")    setF(g_magickaReserve, 0.0f, 0.9f);
            else if (a_key == "fCastCooldown")      setF(g_castCooldown, 0.0f, 60.0f);
            else if (a_key == "fDotRecastBurstRatio") setF(g_dotRecastBurstRatio, 0.0f, 10.0f);
            else if (a_key == "fBeneficialRecastFrac")   setF(g_beneficialRecastFrac, 0.1f, 2.0f);
            else if (a_key == "fBeneficialRecastJitter") setF(g_beneficialRecastJitter, 0.0f, 0.9f);
            else if (a_key == "bDriveCaster")       setB(g_driveCaster);
            else if (a_key == "bProbeCastStyle")    setB(g_probeCastStyle);   // P1 probe, dev-only
            else if (a_key == "bCastSelf")          setB(g_castSelf);         // forced self-cast gate, dev-only
            else if (a_key == "bProgProbe")         setB(g_progProbe);        // progression sinker probe, dev-only
            else if (a_key == "bAttackObserve")     setB(g_attackObserve);    // [atk-obs] passive attack-event probe, INI-only
            else if (a_key == "bCrimeGoldProbe")    setB(g_crimeGoldProbe);   // [crime-probe] passive bounty probe, INI-only, default OFF
            else if (a_key == "bPerkEntryProbe")    setB(g_perkEntryProbe);   // [perk-probe] passive perk-entry probe, INI-only, default OFF
            else if (a_key == "bInheritPerkCensus") setB(g_inheritPerkCensus);   // [inherit-census] hidden-perk census, log only, INI-only, default ON
            else if (a_key == "bHeartbeat")         setB(g_heartbeat);        // [hb] 5 s liveness line, INI-only, default ON
            else if (a_key == "bIausAvailable")     setB(g_iausAvailable);    // global IAUS gate, MCM, default ON (the per-follower bit stays default OFF)
            else if (a_key == "bAreaSummonsBlock")  setB(g_areaSummonsBlock);   // party summons / the player's horse count as area bystanders, MCM, default OFF
            else if (a_key == "bIausLoot")          setB(g_iausLoot);         // IAUS looting for Sentient AI followers, INI-only, default ON
            else if (a_key == "bIausThiefNeedSteal") setB(g_iausThiefNeedSteal);   // thief-class need-steal inside IAUS looting, MCM, default ON
            else if (a_key == "bIausTown")          setB(g_iausTown);         // IAUS town restock + the town table, INI-only, default ON (town redo T1)
            else if (a_key == "bIausExplain")       setB(g_iausExplain);      // [iaus-why] per-candidate breakdown, INI-only, default OFF
            else if (a_key == "bIausFillProbe")     setB(g_iausFillProbe);    // [iaus-fill] measured inputs next to reality, log only, INI-only, default OFF
            else if (a_key == "bIausFillArmor")     setB(g_iausFillArmor);    // the IAUS engine fills, one input each, INI-only, all default OFF
            else if (a_key == "bIausFillHit")       setB(g_iausFillHit);
            else if (a_key == "bIausFillLoss")      setB(g_iausFillLoss);
            else if (a_key == "bIausFillSwing")     setB(g_iausFillSwing);
            else if (a_key == "bIausFillCasting")   setB(g_iausFillCasting);
            else if (a_key == "bIausFillSpells")    setB(g_iausFillSpells);
            else if (a_key == "bIausFillMortal")    setB(g_iausFillMortal);
            else if (a_key == "bIausReachLearn")    setB(g_iausReachLearn);   // ruling Q68 + marth 2026-11-17: the learned reach (per weapon + attack sequence) feeds every melee reachable decision; kill switch, default ON
            else if (a_key == "bCombatMoveProbe")   setB(g_combatMoveProbe);  // dev probe: a bash every 6 s in melee reach (Harbinger ch.31), INI-only, default OFF
            else if (a_key == "bPowerAttackEngineRoad") setB(g_powerAttackEngineRoad);   // act.power_attack: Harbinger ch.31 (ABI 44) vs MFO's own animation event; INI-only, default ON
            else if (a_key == "bIausBashRoad")      setB(g_iausBashRoad);     // IAUS Bash family through Harbinger ch.31, INI-only, default OFF
            else if (a_key == "bIausGroundRoad")    setB(g_iausGroundRoad);   // IAUS GiveGround family through Harbinger ch.24 on a point, INI-only, default OFF
            else if (a_key == "bIausSpellRange")    setB(g_iausSpellRange);   // batch I item 1 (H4): the spell-range ch.24 close, INI-only, default ON
            else if (a_key == "bIausHideRoad")      setB(g_iausHideRoad);     // card G3: the hide run (Concealment.cpp + apmf/Disengage.cpp), INI-only, default OFF
            else if (a_key == "bIausRunOrderRoad")  setB(g_runOrderRoad);     // M2: the runs as strict move orders (apmf/Disengage.cpp), INI-only, default Config.h kRunOrderRoadDefault
            else if (a_key == "bSpellShapeCensus")  setB(g_spellShapeCensus); // [shape-census] load-time spell shape counts, INI-only, default ON
            else if (a_key == "iProgProbeKey")      setI(g_progProbeKey, 0, 255);
            else if (a_key == "bProgCatalogDump")   setB(g_progCatalogDump);  // catalog census dump, dev-only
            else if (a_key == "bProgHarness")       setB(g_progHarness);      // allocator dev harness, dev-only
            else if (a_key == "iProgHarnessKey")    setI(g_progHarnessKey, 0, 255);
            else if (a_key == "bWeaponStyleControl") setB(g_weaponStyleControl); // default ON, debug kill-switch
            else if (a_key == "bCstyReassert")      setB(g_cstyReassert);      // default ON, CSTY re-assert A/B proof toggle
            else if (a_key == "iCstyReassertKey")   setI(g_cstyReassertKey, 0, 255);
            else if (a_key == "bUsePackages")       setB(g_usePackages);
            else if (a_key == "bForceCastOnMiss")   setB(g_forceCastOnMiss);
            else if (a_key == "bApmfCast")          setB(g_apmfCast);          // APMF cast assist, inert without APMF
            else if (a_key == "bApmfSpellAllowList") setB(g_apmfSpellAllowList); // APMF cast-SELECT candidate refusal (gate-only ch.8 claim + allow-list), inert without APMF v4+
            else if (a_key == "bLegacyCastHybrid")  setB(g_legacyCastHybrid);  // ON = old AI-first+force hybrid; default OFF = APMF owned model
            else if (a_key == "bApmfLootTravel")    setB(g_apmfLootTravel);   // APMF package-offer loot-travel, inert without APMF
            else if (a_key == "bLootTravelViaApmfTravel") setB(g_lootTravelViaApmfTravel); // A/B: route loot travel through APMF ch.19 kIntent_Travel, inert without APMF v10+
            else if (a_key == "bApmfRetreat")       setB(g_apmfRetreat);      // APMF package-offer retreat, inert without APMF
            else if (a_key == "bApmfEquipAuthority") setB(g_apmfEquipAuthority); // APMF equip authority (declared worn set), inert without APMF v7+
            else if (a_key == "bTaunt")             setB(g_taunt);            // taunt master switch, INI-only, default OFF (86e3pyjk2)
            else if (a_key == "bTauntProbe")        setB(g_tauntProbe);       // taunt S0 passive probes, INI-only, default OFF
            else if (a_key == "bStanceProbe")       setB(g_stanceProbe);      // ch.3 stance probe, passive, INI-only, default OFF
            else if (a_key == "bStealthProbe")      setB(g_stealthProbe);     // G2 stealth probe P1-P3, passive, INI-only, default OFF
            else if (a_key == "bWeighWeapons")      setB(g_weighWeapons);     // EXPERIMENTAL weapon weighting (ch.26 + ch.17 placements), INI-only, default OFF (batch D)
            // The key chain is split in two here: MSVC stops at ~128 nested else-ifs (C1061). Keys are unique, so a
            // second chain behaves exactly like one long chain (a key matches one branch, unknown keys still fall through).
            if (a_key == "bWarnNoApmf")        setB(g_warnNoApmf);       // corner-toast reminder when APMF is absent, default ON
            else if (a_key == "bHealAnimPackage")   setB(g_healAnimPackage);  // animated heals in combat (the ComposedCast claim road), default ON, KILL SWITCH; inert without Harbinger (key name frozen)
            else if (a_key == "bCasterHook")        setB(g_casterHook);
            else if (a_key == "iCasterMode")        setI(g_casterMode, 0, 1);
            else if (a_key == "iCastControl")       setI(g_castControl, 0, 4);
            else if (a_key == "bFriendlyFireHold")  setB(g_friendlyFireHold);
            else if (a_key == "bQuashAllyCombat")    setB(g_quashAllyCombat);   // #63 default ON
            else if (a_key == "iOverlayX")          setI(g_overlayX, 0, 2560);
            else if (a_key == "iOverlayY")          setI(g_overlayY, 0, 1440);
            else if (a_key == "bDollsMode")         setB(g_dollsMode);
            else if (a_key == "bCommandCast")       setB(g_commandCast);
            else if (a_key == "bCommandTarget")     setB(g_commandTarget);
            else if (a_key == "iFocusKey")          setI(g_focusKey, 0, 255);
            else if (a_key == "iBoardKey")          setI(g_boardKey, -1, 255);
            else if (a_key == "iHudKey")            setI(g_hudKey, -1, 255);
            else if (a_key == "fTwoHandedDebounce") setF(g_twoHandedDebounce, 0.0f, 60.0f);
            else if (a_key == "fSharedCombatGrace") setF(g_sharedCombatGrace, 0.0f, 300.0f);
            else if (a_key == "bLogistics")         setB(g_logistics);
            else if (a_key == "fFirstDibsDelay")    setF(g_firstDibsDelay,   0.0f, 600.0f);
            else if (a_key == "fQuickLootWaiver")   setF(g_quickLootWaiver,  0.0f, 600.0f);
            // Claim-and-Release loot priority
            else if (a_key == "fChanceRadius")      setF(g_chanceRadius,    64.0f, 8192.0f);
            else if (a_key == "fFairChance")        setF(g_fairChance,       0.0f, 120.0f);
            else if (a_key == "fAbandonDelay")      setF(g_abandonDelay,     0.0f, 600.0f);
            else if (a_key == "fDepartRadius")      setF(g_departRadius,    64.0f, 8192.0f);
            else if (a_key == "fPlayerBubble")      setF(g_playerBubble,     0.0f, 4096.0f);
            else if (a_key == "fValuablesRatio")    setF(g_valuablesRatio,   0.0f, 1000.0f);
            else if (a_key == "fLootRadius")        setF(g_lootRadius,     64.0f, 4096.0f);
            else if (a_key == "bLootTravel")        setB(g_lootTravel);
            else if (a_key == "bLootInPlayerHomes") setB(g_lootInPlayerHomes);
            else if (a_key == "bLootSpecialItems")  setB(g_lootSpecialItems);  // default ON: loot artifacts + sell socketed gear
            else if (a_key == "bLootLOTD")          setB(g_lootLOTD);          // default OFF: LOTD awareness (inert without LOTD)
            else if (a_key == "bEconomy")           setB(g_economy);
            else if (a_key == "bEconomyBuyGear")    setB(g_economyBuyGear);
            else if (a_key == "bEconomyBuyTomes")   setB(g_economyBuyTomes);
            else if (a_key == "bHmsRedistribute")   setB(g_hmsRedistribute);
            else if (a_key == "bHmsCapToPlayerTotal") setB(g_hmsCapToPlayerTotal);
            else if (a_key == "fHmsSkewMax") {
                // §HMS: the MCM slider stores a PERCENT (0-100); the atomic holds
                // the FRACTION. Parse + clamp + scale /100 here (not setF, which
                // would store the raw percent). A bad value keeps the default.
                try {
                    float pct = std::stof(a_val);
                    pct = std::clamp(pct, 0.0f, 100.0f);
                    g_hmsSkewMaxFrac.store(pct / 100.0f);
                } catch (...) {
                    spdlog::warn("[config] {}: unparseable value for {} ('{}') -- keeping default",
                                 a_src, a_key, a_val);
                }
            }
            else if (a_key == "bSpeechPricing")     setB(g_speechPricing);
            else if (a_key == "bMerchantPerkBypass") setB(g_merchantPerkBypass);
            else if (a_key == "xMerchantPerkID")    setU(g_merchantPerkID);
            else if (a_key == "bMageWearRobes")     setB(g_mageWearRobes);
            else if (a_key == "bWearHelmets")       setB(g_wearHelmets);
            else if (a_key == "bMageApparelStrictSchool") setB(g_mageApparelStrictSchool);
            else if (a_key == "bMeoAwareGems")      setB(g_meoAwareGems);
            else if (a_key == "bAutoRetreat")       setB(g_autoRetreat);
            else if (a_key == "bEngageOnSight")     setB(g_engageOnSight);          // default OFF
            else if (a_key == "bJoinPartyFights")   setB(g_joinPartyFights);          // default ON
            else if (a_key == "bEngageOnSightSneaking") setB(g_engageOnSightSneaking);   // default OFF
            else if (a_key == "fEngageOnSightRange") setF(g_engageOnSightRange, 500.0f, 4000.0f);   // match the MCM slider
            else if (a_key == "sEngageOnSightSkip") {
                std::lock_guard lk(g_engageOnSightSkipMx);
                g_engageOnSightSkip = a_val;
            }
            else if (a_key == "bMagicLoadout")      setB(g_magicLoadout);
            else if (a_key == "bMageDaggersOnly")   setB(g_mageDaggersOnly);
            else if (a_key == "bBeastHeadFix")       setB(g_beastHeadFix);   // #62 default ON, debug kill-switch
            else if (a_key == "bRapportToasts")     setB(g_rapportToasts);
            else if (a_key == "bRapportBias")         setB(g_rapportBias);                              // RapportBias.cpp, MCM, default ON
            else if (a_key == "fRapportBiasStrength") setF(g_rapportBiasStrength, 0.0f, 2.0f);          // RapportBias.cpp, MCM, default 1.0
            else if (a_key == "iMinPotionMag")      setI(g_minPotionMag, 0, 500);   // 0 = auto floor
            else if (a_key == "fTravelRadius")       setF(g_travelRadius,   64.0f, 8192.0f);   // match the MCM slider max
            else if (a_key == "fLooseAcquireDist")   setF(g_looseAcquireDist, 64.0f, 2048.0f);   // loose gold/ammo pickup reach
            else if (a_key == "fBatchLinger")        setF(g_batchLinger,     0.0f, 15.0f);
            else if (a_key == "fExcursionMax")       setF(g_excursionMax,    5.0f, 300.0f);
            else if (a_key == "fNavmeshGate")        setF(g_navmeshGate,     0.0f, 2048.0f);
            else if (a_key == "iTravelGait") {
                // The STORED value is the MCM option (0=Walk 1=Jog 2=Run, speed
                // order, 2026-09-29) and g_travelGait is the ENGINE byte, so this
                // is the one place the two meet -- see GaitEngineFromSetting.
                if (!ParseInt(a_val, i))
                    spdlog::warn("[config] {}: unparseable value for {} ('{}') -- keeping default",
                                 a_src, a_key, a_val);
                else
                    g_travelGait.store(GaitEngineFromSetting(std::clamp(i, 0, 3)));
            }
            else if (a_key == "iErrandGait") {   // mfo-273: the town-errand walk gait, same scale + mapping as iTravelGait
                if (!ParseInt(a_val, i))
                    spdlog::warn("[config] {}: unparseable value for {} ('{}') -- keeping default",
                                 a_src, a_key, a_val);
                else
                    g_errandGait.store(GaitEngineFromSetting(std::clamp(i, 0, 3)));
            }
            else if (a_key == "fLeashMin")          setF(g_leashMin,       64.0f, 8192.0f);
            else if (a_key == "fLeashMax")          setF(g_leashMax,       64.0f, 8192.0f);
            else if (a_key == "fHealApproachRadius") setF(g_healApproachRadius, 64.0f, 2048.0f);
            else if (a_key == "fTauntDuration")     setF(g_tauntDuration,  5.0f, 60.0f);    // taunt S2: MCM slider 5-60 s, default 15
            else if (a_key == "fTauntRadius")       setF(g_tauntRadius,    256.0f, 2048.0f); // taunt S2: INI-only
            else if (a_key == "iTauntMaxFoes")      setI(g_tauntMaxFoes,   1, 6);            // taunt S2: INI-only, total foes per taunt
            else if (a_key == "fChaseMin")          setF(g_chaseMin,       64.0f, 8192.0f);
            else if (a_key == "fChaseMax")          setF(g_chaseMax,       64.0f, 8192.0f);
            else if (a_key == "fMeleeReach")        setF(g_meleeReach,     32.0f, 1024.0f);
            else if (a_key == "fBlockHoldSeconds")  setF(g_blockHoldSeconds, 0.25f, 10.0f);   // act.block: the guard's window (Harbinger ch.31, ABI 43); INI-only
            // Unknown keys are ignored in silence: MCM Helper writes keys we
            // may not know yet, and warning on them would cry wolf every load.
        }

        void ReadFile(const char* a_path) {
            std::ifstream in(a_path, std::ios::binary);
            if (!in) return;   // absent is normal, not an error

            std::string line;
            bool first = true;
            int applied = 0;
            while (std::getline(in, line)) {
                if (first) {
                    first = false;
                    // MCM Helper writes a UTF-8 BOM. Left in place it corrupts
                    // the first key name, silently (INVARIANTS #38).
                    if (line.size() >= 3 &&
                        static_cast<unsigned char>(line[0]) == 0xEF &&
                        static_cast<unsigned char>(line[1]) == 0xBB &&
                        static_cast<unsigned char>(line[2]) == 0xBF) {
                        line = line.substr(3);
                    }
                }
                line = Trim(line);
                if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
                const auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                // Strip an INLINE comment from the value ("512.0  ; note" -> "512.0").
                // The seed SKSE/Plugins/MFO.ini annotates its values this way, and
                // ParseFloat/ParseInt reject any trailing non-space, so without this
                // every annotated key warned and silently fell back to its default.
                std::string val = Trim(line.substr(eq + 1));
                if (const auto c = val.find_first_of(";#"); c != std::string::npos)
                    val = Trim(val.substr(0, c));
                Apply(Trim(line.substr(0, eq)), val, a_path);
                ++applied;
            }
            spdlog::info("[config] read {} ({} key(s))", a_path, applied);
        }

        void ResetToDefaults() {
#ifdef MFO_DEV_SELFTEST
            { std::lock_guard lk(g_devClassEquipMx); g_devClassEquip.clear(); }   // card C5c
#endif
            g_allowSummons      = false;
            g_rapportRate       = 2.0f;   // default doubled (marth)
            g_rapportKill       = 1.0f;
            g_rapportBossMult   = 5.0f;
            g_rapportDragonMult = 10.0f;
            g_sharedRadius      = 3000.0f;
            g_bossLevelDelta    = 5;
            g_rank2 = 250;  g_rank3 = 1000;  g_rank4 = 2500;  g_rank5 = 5000;
            g_enableLogging  = true;
            g_showHud        = false;
            g_menuStyle      = 0;
            g_seedTestData   = false;
            g_seedEvaluatorRules = false;
            g_debugUnlockSlots   = false;
            g_profileEvaluator   = false;
            g_suppressWindow     = 1.5f;
            g_casterHook         = true;
            g_casterMode         = 1;
            g_usePackages        = true;    // v1.0.27: the forced-cast delivery route
            g_forceCastOnMiss    = true;
            g_legacyCastHybrid   = false;   // default = APMF owned cast model (animated)
            g_apmfSpellAllowList = true;    // default = gate the AI to the gambit spells (ch.8 allow-list), inert without APMF v4+
            g_apmfLootTravel     = true;    // default = APMF package-offer loot-travel, inert without APMF
            g_lootTravelViaApmfTravel = true;   // default ON (marth 2026-09-23: ship 1): loot walks on APMF ch.19 when APMF v10+ is present, else MFO's own road
            g_apmfRetreat        = true;    // default = APMF package-offer retreat, inert without APMF
            g_apmfEquipAuthority = true;    // default = declare the worn set to APMF (equip authority), inert without APMF v7+
            g_taunt              = false;   // Taunt gambits skipped this release (86e3pyjk2, INI-only)
            g_tauntProbe         = false;   // taunt S0 passive probes -- OFF by default (INI-only)
            g_stanceProbe        = false;   // ch.3 stance probe -- OFF by default (INI-only)
            g_stealthProbe       = false;   // G2 stealth probe P1-P3 -- OFF by default (INI-only)
            g_weighWeapons       = false;   // default OFF: MFO equips weapons directly (weighting is parked, batch D)
            g_warnNoApmf         = true;    // default = warn (corner toast) when APMF is absent
            g_healAnimPackage    = true;    // default ON (animheal phase 2): with Harbinger present and a combat controller a heal is cast ANIMATED by the follower's own AI (the ch.8b claim road); OFF = the kill switch, heals take the direct road (unanimated)
            g_followerSpellCostParity = true;   // default ON (marth 2026-11-09); only charges where the player's curve is the costlier one
            g_substrateCasts     = true;    // default ON (2026-10-26, marth: "once it works, its certainly on"; the field run proved fired casts). OFF = the kill switch, OOC casts take the direct road
            g_substrateBlockedInTowns = false;   // default OFF since 2.8.1 (Harbinger ABI 32 fixes the town panic; opt-in hold)
            g_castSource         = 3;
            g_equipToCast        = true;
            g_aiCastGrace        = 3.0f;
            g_magickaReserve     = 0.0f;
            g_castCooldown       = 4.0f;
            g_dotRecastBurstRatio = 1.0f;
            g_beneficialRecastFrac   = 0.85f;   // fix #3/#6: recast a light/buff at ~85% of its life
            g_beneficialRecastJitter = 0.20f;   //           +/-20% jitter so the beat is not robotic
            g_driveCaster        = false;
            g_probeCastStyle     = false;   // P1 probe -- OFF everywhere by default
            g_castSelf           = false;   // forced self-cast route -- OFF (gated) until deck-confirmed
            g_progProbe          = false;   // progression sinker probe -- OFF everywhere by default
            g_attackObserve      = false;   // [atk-obs] passive attack-event probe -- OFF everywhere by default (Deck INI arms it)
            g_probeTraversal     = kProbesDefaultOn;   // N0 probes: ON in a dev (MFO_DEV_SELFTEST) DLL only
            g_probeDrop          = kProbesDefaultOn;
            g_probeRayCost       = kProbesDefaultOn;
            g_probeTrust         = kProbesDefaultOn;
            g_probePoint         = kProbesDefaultOn;
            g_probeLinesPerMin   = 60;
            g_crimeGoldProbe     = false;   // [crime-probe] passive bounty probe -- OFF everywhere by default
            g_perkEntryProbe     = false;   // [perk-probe] passive perk-entry probe -- OFF everywhere by default
            g_spellShapeCensus   = true;    // [shape-census] load-time log-only census -- ON
            g_inheritPerkCensus  = true;    // [inherit-census] hidden-perk census -- ON (log only, changes nothing)
            g_iausAvailable      = true;    // global IAUS gate -- ON (the per-follower switch is what defaults OFF)
            g_areaSummonsBlock   = false;   // party summons and the player's horse are not area bystanders -- OFF (marth 2026-11-24)
            g_iausLoot           = true;    // IAUS looting (Sentient AI followers) -- ON
            g_iausThiefNeedSteal = true;    // a Thief-class follower steals a NEEDED item inside IAUS looting -- ON
            g_iausTown           = true;    // IAUS town (every managed follower, Sentient AI not read) -- ON
            g_iausExplain        = false;   // [iaus-why] breakdown lines -- OFF everywhere by default
            g_iausFillProbe      = false;   // [iaus-fill] probe lines -- OFF everywhere by default (the Deck INI arms it)
            g_iausFillArmor      = true;    // default ON (marth 11-17b: without it no spell has a measured size and every choice ties); INI key = kill switch
            g_iausFillHit        = true;    // default ON (11-17b review: without it Dps / ThreatOn / the time-to-live are all unknown)
            g_iausFillLoss       = true;    // default ON (11-17b)
            g_iausFillSwing      = true;    // default ON (11-17b review)
            g_iausFillCasting    = false;
            g_iausFillSpells     = true;    // default ON (11-17b)
            g_iausFillMortal     = false;
            g_iausReachLearn     = true;    // marth 2026-11-17: the learned reach (per weapon + attack sequence) is ON; the key is a kill switch
            g_combatMoveProbe    = false;   // the dev bash probe -- OFF everywhere by default
            g_powerAttackEngineRoad = true;   // act.power_attack on Harbinger's real power attack when it serves ABI 44
            g_iausBashRoad       = false;   // the IAUS bash road -- OFF until the field proves Harbinger's combat move
            g_iausGroundRoad     = false;   // the IAUS give-ground road -- OFF until the field proves ch.24 on a point
            g_iausSpellRange     = true;    // batch I item 1 (H4): the spell-range close -- ON (ch.24 on a foe is field-proven)
            g_iausHideRoad       = false;   // card G3: the hide run -- OFF until the field proves the disengage drive
            g_runOrderRoad       = kRunOrderRoadDefault;   // M2: the runs as strict move orders
            g_heartbeat          = true;    // [hb] 5 s liveness line -- ON (1 line / 5 s; names the stopped thread on a freeze)
            g_progProbeKey       = 0x27;    // DIK semicolon, unbound in vanilla
            g_progCatalogDump    = false;   // progression catalog dump -- OFF everywhere by default
            g_progHarness        = false;   // allocator dev harness -- OFF everywhere by default
            g_progHarnessKey     = 0x28;    // DIK apostrophe, unbound in vanilla
            g_weaponStyleControl = true;    // v1.0.33: standard feature -- ON by default
            g_cstyReassert       = true;    // CSTY re-assert A/B proof toggle -- ON = today's behavior
            g_cstyReassertKey    = 0x47;    // DIK Numpad 7, unbound in vanilla
            g_castControl        = 2;       // mage update: cast-control slider -- center (ignore heals)
            g_friendlyFireHold   = true;    // v1.0.35: hold offensive casts that would hit a teammate
            g_overlayX           = 12;      // #56 combat-overlay margins (px from top-right)
            g_overlayY           = 12;
            g_dollsMode          = false;   // #61 fashionrim -- OFF by default
            g_commandCast        = false;
            g_commandTarget      = true;
            g_focusKey           = 0x2B;
            g_boardKey           = -1;
            g_hudKey             = -1;
            g_twoHandedDebounce  = 6.0f;
            g_sharedCombatGrace  = 15.0f;
            g_logistics          = true;
            g_firstDibsDelay     = 4.0f;
            g_quickLootWaiver    = 4.0f;
            g_chanceRadius       = 512.0f;
            g_fairChance         = 6.0f;
            g_abandonDelay       = 45.0f;
            g_departRadius       = 700.0f;
            g_playerBubble       = 150.0f;
            g_valuablesRatio     = 20.0f;
            g_lootRadius         = 3000.0f;
            g_lootTravel         = true;
            g_lootInPlayerHomes  = false;
            g_lootSpecialItems   = true;    // default ON -- loot artifacts + sell socketed gear
            g_lootLOTD           = false;   // default OFF -- LOTD awareness
            g_economy            = true;
            g_economyBuyGear     = true;    // #21 gear-buy sub-toggle -- ON, gated under bEconomy
            g_economyBuyTomes    = true;    // #21 tome-buy sub-toggle -- ON, gated under bEconomy
            g_townErrands        = true;    // R1a town errands -- ON (features ship on)
            g_followerCatchUp    = true;    // left-behind followers are moved to the player after a world transition -- ON
            g_proximityTrading   = false;   // the pre-town proximity trade -- OFF (marth 2026-10-26), INI-only
            g_townToasts         = false;   // errand HUD toasts -- OFF by default (marth 2026-10-19)
            g_classTree          = true;    // class add-on tree -- ON (marth 2026-10-27); inert without MFO_Classes.esl
            g_classStrict        = true;    // strict adherence to the class -- ON with the tree (marth 2026-10-27)
            g_classXpRate        = 1.0f;    // class XP multiplier (card C4)
            g_classInfo          = true;    // class-info combat-GUI toggle (card C11)
            g_priestSunPerSec    = 2.0f;    // Priest sun damage /s (marth 2026-11-10 /s ruling)
            g_saintHealPerSec    = 30.0f;   // Saint aura heal /s to allies
            g_saintUndeadPerSec  = 30.0f;   // Saint aura damage /s to undead
            g_aimBudget          = true;    // card H5 ch.29 miss budgets -- ON (inert without the ESL / Harbinger >= 0.19.0)
            g_aimBudgetArcher    = 5;       //   Archer: detection + correction, no fixed guarantee (marth 2026-11-10)
            g_aimBudgetScout     = 4;
            g_aimBudgetWitchhunter = 4;
            g_aimBudgetRanger    = 3;       //   marth 2026-11-10: at most 3 misses in 10
            g_classAversion      = true;    // card H2 ch.32 aversion (inert without the ESL / Harbinger ABI >= 41)
            g_aversionConjurer   = 0.25f;    //   Conjurer: "a low chance of being targeted" (marth; the number is a default, question 93)
            g_aversionHealer     = 0.25f;    //   Healer: same shape as Conjurer (marth)
            g_classStyles        = true;    // card C8 per-class CSTY (inert without the ESL / tier 1)
            g_classAttackMix     = true;    // card C8 ch.18 class power share (inert without the ESL / Harbinger >= ABI 34)
            g_classLeashMult     = 0.5f;    // card C8 ch.23 factor for the short-leash / near-player classes
            g_attackMixProbe     = false;
            g_aimBudgetJaqspur   = 1;       //   marth 2026-11-10: at most 1 in 10 (never-miss accepted: set 0)
            g_aimProbe           = false;   // [aim] passive state probe -- OFF everywhere by default
            g_sneakInCombat      = false;   // card G1: act.sneak's in-combat road -- OFF until a field run proves it
            g_classCoSaveSelfTest = false;  // class update C3 debug: MCLS round-trip self-test at load -- OFF
            g_errandMinSellGold  = kErrandMinSellGoldDefault;
            g_errandMinPurse     = kErrandMinPurseDefault;
            g_errandSettleSec    = 10.0f;
            g_errandCooldownSec  = 120.0f;
            g_errandMaxGameMin   = 120.0f;
            g_errandTradeGameMin = 10;
            g_errandTradeRealSec = 8.0f;
            g_errandSmith        = true;    // R8 smithing / tempering errands -- ON (features ship on)
            g_smithWorkGameMin   = 20;
            g_smithWorkRealSec   = 60.0f;
            g_errandSmithFurniture = true;
            g_offClassStorage    = true;    // off-class storage (86e3t212u) -- ON (features ship on)
            g_errandInn          = true;    // R7 inn + temple errands -- ON (features ship on)
            g_innMeals           = 1;
            g_innFoodStock       = 3;
            g_templeGameMin      = 10;
            g_templeRealSec      = 12.0f;
            g_hmsRedistribute    = true;    // §HMS class-redistribution master switch -- ON
            g_hmsSkewMaxFrac     = 0.20f;   // §HMS off-class skew ceiling -- 20% (INI stores percent)
            g_hmsCapToPlayerTotal = true;   // §HMS follower H/M/S total capped at the player's -- ON (features ship on)
            g_speechPricing      = true;    // #21 sell price follows the speech-scaled vanilla barter curve
            g_merchantPerkBypass = true;    // #21 merchant-perk holder sells outside the vendor filter
            g_merchantPerkID     = 0x00058F7A;  // vanilla Merchant / Ordinator Salesman (Skyrim.esm)
            g_fencePerkID        = 0x00058F79;  // R6: vanilla "fence" perk (Skyrim.esm)
            g_mageWearRobes      = true;    // #21 mage clothing/jewelry dress-up -- ON (loot + buy)
            g_wearHelmets        = true;    // 86e3phy41 "Wear helmets" -- ON (per-follower board override wins)
            g_mageApparelStrictSchool = false;  // #21 strict top-2-school apparel filter -- OFF (value-driven default)
            g_meoAwareGems       = true;    // effect-aware gem optimization -- ON (features ship on; conservation always runs)
            g_autoRetreat        = false;   // OFF while retreat is reworked (marth 2026-10-06; ClickUp 86e3m5feu)
            g_engageOnSight      = false;   // hidden OOC gambit "nearest visible enemy" -- OFF by default
            g_joinPartyFights    = true;    // join a fight the party is in (not the on-sight road) -- ON
            g_engageOnSightSneaking = false;   // ...and not while the player sneaks, unless asked
            g_engageOnSightRange = 2000.0f;   // reaction distance from the follower
            g_magicLoadout       = true;
            g_mageDaggersOnly    = true;
            g_rapportToasts      = true;
            g_rapportBias        = true;
            g_rapportBiasStrength = 1.0f;
            g_minPotionMag       = 0;
            g_travelRadius       = 4096.0f;
            g_looseAcquireDist   = 300.0f;
            g_batchLinger        = 1.5f;
            g_excursionMax       = 60.0f;
            g_navmeshGate        = 300.0f;
            g_travelGait         = GaitEngineFromSetting(2);   // MCM "Run" = engine Jog (1), see GaitEngineFromSetting
            g_errandGait         = GaitEngineFromSetting(2);   // mfo-273: the town-errand walk gait, same default as the loot walk
            g_leashMin           = 512.0f;
            g_leashMax           = 4000.0f;
            g_healApproachRadius = 384.0f;
            g_tauntDuration      = 15.0f;
            g_tauntRadius        = 1024.0f;
            g_tauntMaxFoes       = 4;
            g_chaseMin           = 600.0f;
            g_chaseMax           = 3000.0f;
            g_meleeReach         = 200.0f;
            g_blockHoldSeconds   = 2.5f;
        }

    }

    // MCM MIGRATION SELF-HEAL (see Config.h). MCM Helper's live store is the MO2
    // overwrite copy of Data/MCM/Settings/MFO.ini; on an EXISTING save it lacks
    // any toggle added since -- the control reads -1 / won't bind, and a DOWNLOADED
    // update can't be hand-seeded. Ensure every MCM ModSetting key exists here
    // before MCM Helper reads, appending any missing one with its default. All MFO
    // ModSettings live under [General], so appending at EOF keeps them in-section.
    // Runs at kInputLoaded (before MCM Helper reads) and again, idempotently, at
    // kDataLoaded. If the store is absent (fresh install) MCM Helper creates it
    // complete, so there is nothing to do. Degrades to prior behavior on ANY I/O
    // error -- never worse than today.
    //
    // KEEP kMcmDefaults IN SYNC with out/MCM/Settings/MFO.ini. A new toggle is wired
    // in SEVEN places, the list in tools/audit_mcm.py: config.json, settings.ini,
    // MFO.ini, this table, the ReadFile parse line, the ResetToDefaults line and the
    // atomic in Config.h. The gate checks the first five.
    void EnsureMcmDefaults() {
        static constexpr std::pair<const char*, const char*> kMcmDefaults[] = {
            { "fRapportRate", "2.000000" },   { "fRapportKill", "1.000000" },
            { "fRapportBossMult", "5.000000" }, { "fRapportDragonMult", "10.000000" },
            { "iBossLevelDelta", "5" },        { "fSharedRadius", "3000.000000" },
            { "bEquipToCast", "1" },           { "bIausAvailable", "1" },   { "bAreaSummonsBlock", "0" },
            { "bCasterHook", "1" },            { "bCommandTarget", "1" },
            { "iCastControl", "2" },
            { "bWarnNoApmf", "1" },
            { "bApmfEquipAuthority", "1" },
            { "bCstyReassert", "1" },
            { "bHealAnimPackage", "1" },
            { "bHealAnimMigrated", "1" },   // the one-shot marker of the migration below (NOT a control)
            { "iOverlayX", "12" },             { "iOverlayY", "12" },
            { "bDollsMode", "0" },
            { "fCastCooldown", "4.000000" },   { "fAiCastGrace", "3.000000" },
            { "fDotRecastBurstRatio", "1.000000" },
            { "fBeneficialRecastFrac", "0.850000" },
            { "fBeneficialRecastJitter", "0.200000" },
            { "fMagickaReserve", "0.000000" }, { "bLogistics", "1" },
            { "fFirstDibsDelay", "4.000000" }, { "fQuickLootWaiver", "4.000000" },
            { "fChanceRadius", "512.000000" }, { "fFairChance", "6.000000" },
            { "fAbandonDelay", "45.000000" },  { "fDepartRadius", "700.000000" },
            { "fPlayerBubble", "150.000000" }, { "fValuablesRatio", "20.000000" },
            { "fLootRadius", "3000.000000" },
            { "bLootTravel", "1" },            { "bLootInPlayerHomes", "0" },
            { "bLootSpecialItems", "1" },      { "bLootLOTD", "0" },
            { "bEconomy", "1" },               { "bAutoRetreat", "0" },
            { "bEngageOnSight", "0" },         { "bEngageOnSightSneaking", "0" },
            { "bJoinPartyFights", "1" },
            { "fEngageOnSightRange", "2000.000000" },
            { "bEconomyBuyGear", "1" },        { "bEconomyBuyTomes", "1" },
            { "bTownErrands", "1" },           { "bTownToasts", "0" },
            { "bIausThiefNeedSteal", "1" },
            { "iErrandMinSellGold", "100" },
            { "iErrandMinPurse", "200" },      { "fErrandSettleSec", "10.000000" },
            { "fErrandCooldownSec", "120.000000" }, { "fErrandMaxGameMin", "120.000000" },
            { "bHmsRedistribute", "1" },       { "fHmsSkewMax", "20.000000" },
            { "bMageWearRobes", "1" },         { "bMageApparelStrictSchool", "0" },
            { "bWearHelmets", "1" },
            { "bMeoAwareGems", "1" },
            { "bMagicLoadout", "1" },          { "bMageDaggersOnly", "1" },
            { "bBeastHeadFix", "1" },
            { "bRapportToasts", "1" },         { "bRapportBias", "1" },   { "fRapportBiasStrength", "1.000000" },
            { "iTravelGait", "2" },    { "iErrandGait", "2" },
            { "iMinPotionMag", "0" },
            { "fTravelRadius", "4096.000000" },{ "fBatchLinger", "1.500000" },
            { "fLooseAcquireDist", "300.000000" },
            { "fExcursionMax", "60.000000" },  { "fNavmeshGate", "300.000000" },
            { "fLeashMin", "512.000000" },     { "fLeashMax", "4000.000000" },
            { "fHealApproachRadius", "384.000000" },
            { "fTauntDuration", "15.000000" },
            { "fMeleeReach", "200.000000" },
            { "iMenuStyle", "0" },             { "bShowHud", "0" },
            { "iBoardKey", "-1" },             { "iHudKey", "-1" },
            { "bHotkeyUnbindMigrated", "1" },   // the one-shot marker of the hotkey migration (NOT a control)
            { "bDebugUnlockSlots", "0" },
        };

        std::ifstream in(kMCMPath, std::ios::binary);
        if (!in) return;   // no store yet -> MCM Helper will create it complete
        std::stringstream ss;
        ss << in.rdbuf();
        in.close();
        std::string text = ss.str();
        const bool hadBom = text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
                            static_cast<unsigned char>(text[1]) == 0xBB &&
                            static_cast<unsigned char>(text[2]) == 0xBF;
        if (hadBom)
            text.erase(0, 3);   // strip MCM Helper's UTF-8 BOM before scanning

        // PRESENT = some line begins (after leading ws) with the exact key token
        // followed by ws/'='. Line-by-line so "bLoot..." never matches a prefix.
        auto present = [&text](const char* a_key) {
            const std::string key = a_key;
            std::stringstream ls(text);
            std::string line;
            while (std::getline(ls, line)) {
                const auto b = line.find_first_not_of(" \t\r");
                if (b == std::string::npos) continue;
                if (line.compare(b, key.size(), key) == 0) {
                    auto a = b + key.size();
                    while (a < line.size() && (line[a] == ' ' || line[a] == '\t')) ++a;
                    if (a < line.size() && line[a] == '=') return true;
                }
            }
            return false;
        };

        // GAIT OPTION MIGRATION (2026-09-29). The walk-to-loot gait enum lost its
        // fourth option ("Fast walk", stored 3), and an MCM enum value with no
        // option behind it is not valid. A stored 3 becomes 1 ("Jog"), which is the
        // SAME engine gait (FastWalk, see GaitEngineFromSetting), so nothing the
        // follower does changes. Runs before MCM Helper reads the store (the first
        // call is at kInputLoaded).
        // IN-PLACE ONE-BYTE PATCH, never a rewrite: `iTravelGait = 3` -> `= 1` is the
        // same length, so the file is opened in|out WITHOUT truncation and only the
        // digit's byte is overwritten. Nothing else in the store is touched, and no
        // failure can empty or shorten it. Matched only under [General] (where MCM
        // Helper keeps every MFO ModSetting), only the exact key, only a bare `3`
        // (optionally followed by whitespace, CR or an inline comment). Offsets count
        // the UTF-8 BOM. Each byte is read back as '3' before it is written. On ANY
        // failure the error is logged loudly and the store keeps its `3` (a byte
        // written before the failure is a valid `1`), which the native parse
        // already maps to the same engine gait.
        {
            const std::size_t        bomOff = hadBom ? 3 : 0;
            std::vector<std::size_t> digits;   // FILE offsets of each stored '3'
            bool                     inGeneral = false;
            std::size_t              pos = 0;
            while (pos < text.size()) {
                auto eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                const std::string_view lv(text.data() + pos, eol - pos);
                const auto             b = lv.find_first_not_of(" \t\r");
                if (b != std::string_view::npos) {
                    if (lv[b] == '[') {
                        const auto close = lv.find(']', b);
                        std::string name;
                        if (close != std::string_view::npos)
                            name = Trim(std::string(lv.substr(b + 1, close - b - 1)));
                        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        inGeneral = name == "general";
                    } else if (inGeneral && lv.substr(b, 11) == "iTravelGait") {
                        auto i = b + 11;
                        while (i < lv.size() && (lv[i] == ' ' || lv[i] == '\t')) ++i;
                        if (i < lv.size() && lv[i] == '=') {
                            ++i;
                            while (i < lv.size() && (lv[i] == ' ' || lv[i] == '\t')) ++i;
                            if (i < lv.size() && lv[i] == '3') {
                                auto r = i + 1;
                                while (r < lv.size() && (lv[r] == ' ' || lv[r] == '\t' || lv[r] == '\r')) ++r;
                                if (r == lv.size() || lv[r] == ';' || lv[r] == '#')
                                    digits.push_back(bomOff + pos + i);
                            }
                        }
                    }
                }
                pos = eol + 1;
            }
            if (!digits.empty()) {
                std::fstream f(kMCMPath, std::ios::in | std::ios::out | std::ios::binary);   // no trunc
                bool         ok      = static_cast<bool>(f);
                std::size_t  patched = 0;
                for (const auto off : digits) {
                    if (!ok) break;
                    f.seekg(static_cast<std::streamoff>(off));
                    const auto cur = f.get();
                    if (!f.good() || cur != '3') { ok = false; break; }   // file moved under us
                    f.seekp(static_cast<std::streamoff>(off));
                    f.put('1');
                    f.flush();
                    if (!f.good()) { ok = false; break; }
                    text[off - bomOff] = '1';
                    ++patched;
                }
                f.close();
                if (f.fail()) ok = false;
                if (ok)
                    spdlog::info("[config] MCM self-heal: iTravelGait 3 (the retired 'Fast walk') -> 1 "
                                 "('Jog', the same engine gait), patched in place");
                else
                    spdlog::error("[config] MCM self-heal FAILED: could not patch iTravelGait 3 -> 1 in {} "
                                  "({} of {} byte(s) written, the rest still read 3). The store was not "
                                  "truncated or rewritten; the native parse maps 3 to the same gait, but "
                                  "MCM Helper will show no option for it",
                                  kMCMPath, patched, digits.size());
            }
        }

        // ANIMATED-HEAL MIGRATION (animheal phase 2, 2026-09-30; marth: "YES, a one-time
        // migration ... to ON"). bHealAnimPackage's default moved 0 -> 1 (the heal road's
        // kill switch), but every existing store was seeded with the OLD shipped 0 and
        // this self-heal only ever appends MISSING keys, so upgraders would keep the
        // unanimated road. ONCE per store: a store without the marker key
        // `bHealAnimMigrated` has its `bHealAnimPackage = 0` flipped to 1, and the marker
        // is then appended below (it is in kMcmDefaults, so the ordinary append writes
        // it). A store that already carries the marker -- migrated before, or created
        // fresh by MCM Helper from the shipped defaults, which carry `bHealAnimMigrated =
        // 1` -- is never touched again, so a player who turns the toggle OFF afterwards
        // keeps it off. Only the OLD default is flipped: a bare `0` (optionally followed
        // by whitespace, CR or an inline comment), exact key, under [General] -- the SAME
        // in-place one-byte method as the gait migration above (in|out|binary, no
        // truncation, each byte read back as '0' before '1' is written, flush + good()
        // + close checks). On ANY failure: logged loudly, the store keeps its 0, and the
        // marker is NOT appended, so the next launch tries again. The marker is not an
        // MCM control: MCM Helper registers it from settings.ini like any ModSetting and
        // nothing reads it (tools/audit_mcm.py STORE_ALLOWLIST).
        bool healMarkerHold = false;   // a failed migration must not write its marker
        if (!present("bHealAnimMigrated")) {
            const std::size_t        bomOff = hadBom ? 3 : 0;
            constexpr std::string_view kKey = "bHealAnimPackage";
            std::vector<std::size_t> digits;   // FILE offsets of each stored '0'
            bool                     inGeneral = false;
            std::size_t              pos = 0;
            while (pos < text.size()) {
                auto eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                const std::string_view lv(text.data() + pos, eol - pos);
                const auto             b = lv.find_first_not_of(" \t\r");
                if (b != std::string_view::npos) {
                    if (lv[b] == '[') {
                        const auto close = lv.find(']', b);
                        std::string name;
                        if (close != std::string_view::npos)
                            name = Trim(std::string(lv.substr(b + 1, close - b - 1)));
                        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        inGeneral = name == "general";
                    } else if (inGeneral && lv.substr(b, kKey.size()) == kKey) {
                        auto i = b + kKey.size();
                        while (i < lv.size() && (lv[i] == ' ' || lv[i] == '\t')) ++i;
                        if (i < lv.size() && lv[i] == '=') {
                            ++i;
                            while (i < lv.size() && (lv[i] == ' ' || lv[i] == '\t')) ++i;
                            if (i < lv.size() && lv[i] == '0') {
                                auto r = i + 1;
                                while (r < lv.size() && (lv[r] == ' ' || lv[r] == '\t' || lv[r] == '\r')) ++r;
                                if (r == lv.size() || lv[r] == ';' || lv[r] == '#')
                                    digits.push_back(bomOff + pos + i);
                            }
                        }
                    }
                }
                pos = eol + 1;
            }
            if (digits.empty()) {
                spdlog::info("[config] MCM migration: bHealAnimPackage is not the old default 0 in the "
                             "store -- nothing to flip; marking the store migrated");
            } else {
                std::fstream f(kMCMPath, std::ios::in | std::ios::out | std::ios::binary);   // no trunc
                bool         ok      = static_cast<bool>(f);
                std::size_t  patched = 0;
                for (const auto off : digits) {
                    if (!ok) break;
                    f.seekg(static_cast<std::streamoff>(off));
                    const auto cur = f.get();
                    if (!f.good() || cur != '0') { ok = false; break; }   // file moved under us
                    f.seekp(static_cast<std::streamoff>(off));
                    f.put('1');
                    f.flush();
                    if (!f.good()) { ok = false; break; }
                    text[off - bomOff] = '1';
                    ++patched;
                }
                f.close();
                if (f.fail()) ok = false;
                if (ok) {
                    spdlog::warn("[config] MCM migration: bHealAnimPackage 0 -> 1 (animated heals in combat "
                                 "are now ON; the old 0 was the retired default). Patched in place, ONCE -- "
                                 "turn it off in the MCM and it stays off");
                } else {
                    healMarkerHold = true;
                    spdlog::error("[config] MCM migration FAILED: could not patch bHealAnimPackage 0 -> 1 in {} "
                                  "({} of {} byte(s) written). The store was not truncated or rewritten and "
                                  "is NOT marked migrated, so the next launch tries again; until then heals "
                                  "take the direct road (unanimated)",
                                  kMCMPath, patched, digits.size());
                }
            }
        }

        // HOTKEY-UNBIND MIGRATION (2026-09-30; marth: "The hotkeys should default to
        // empty"). iBoardKey / iHudKey defaults moved 0 -> -1, but every existing store
        // was seeded with the OLD shipped 0 (DIK 0 is not a real key, yet the MCM keymap
        // shows it as a bound key). ONCE per store: a store without the marker key
        // `bHotkeyUnbindMigrated` has a stored bare `0` for either key (exact key, under
        // [General], optionally followed by whitespace, CR or an inline comment -- the
        // SAME matching rules as the heal migration above) rewritten to `-1`. `-1` is
        // two bytes, so to stay in place the TWO bytes " 0" (the space right before the
        // 0) become "-1": `iBoardKey = 0` -> `iBoardKey =-1`. Both bytes are read back
        // (' ' then '0') before either is written; flush + good() + close checks; no
        // truncation. A line with no space right before the 0 (`iBoardKey=0`) cannot be
        // patched in place: logged, left alone (it still reads as unbound, since the
        // native clamp maps <= 0 to no key), and the marker is still written so the
        // launch does not retry forever. On an I/O FAILURE: logged loudly and the marker
        // is NOT appended, so the next launch tries again. The marker is not an MCM
        // control (tools/audit_mcm.py STORE_ALLOWLIST). The native parse (Trim +
        // std::stoi) accepts `=-1` with no space.
        bool hotkeyMarkerHold = false;
        if (!present("bHotkeyUnbindMigrated")) {
            const std::size_t          bomOff = hadBom ? 3 : 0;
            constexpr std::string_view kKeys[] = { "iBoardKey", "iHudKey" };
            std::vector<std::size_t>   digits;     // FILE offsets of each patchable '0' (preceded by ' ')
            std::size_t                stuck = 0;  // stored 0s with no space before them
            bool                       inGeneral = false;
            std::size_t                pos = 0;
            while (pos < text.size()) {
                auto eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                const std::string_view lv(text.data() + pos, eol - pos);
                const auto             b = lv.find_first_not_of(" \t\r");
                if (b != std::string_view::npos) {
                    if (lv[b] == '[') {
                        const auto close = lv.find(']', b);
                        std::string name;
                        if (close != std::string_view::npos)
                            name = Trim(std::string(lv.substr(b + 1, close - b - 1)));
                        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        inGeneral = name == "general";
                    } else if (inGeneral) {
                        for (const auto kKey : kKeys) {
                            if (lv.substr(b, kKey.size()) != kKey) continue;
                            auto i = b + kKey.size();
                            while (i < lv.size() && (lv[i] == ' ' || lv[i] == '\t')) ++i;
                            if (i < lv.size() && lv[i] == '=') {
                                ++i;
                                while (i < lv.size() && (lv[i] == ' ' || lv[i] == '\t')) ++i;
                                if (i < lv.size() && lv[i] == '0') {
                                    auto r = i + 1;
                                    while (r < lv.size() && (lv[r] == ' ' || lv[r] == '\t' || lv[r] == '\r')) ++r;
                                    if (r == lv.size() || lv[r] == ';' || lv[r] == '#') {
                                        if (i > 0 && lv[i - 1] == ' ') digits.push_back(bomOff + pos + i);
                                        else ++stuck;
                                    }
                                }
                            }
                            break;
                        }
                    }
                }
                pos = eol + 1;
            }
            if (stuck > 0)
                spdlog::warn("[config] MCM migration: {} hotkey line(s) store a bare 0 with no space before it "
                             "(`iBoardKey=0` style) and cannot be rewritten in place; left as is (0 still "
                             "reads as unbound, only the MCM keymap shows a key). Marking the store migrated",
                             stuck);
            if (digits.empty()) {
                spdlog::info("[config] MCM migration: iBoardKey / iHudKey are not the old default 0 in the "
                             "store -- nothing to clear; marking the store migrated");
            } else {
                std::fstream f(kMCMPath, std::ios::in | std::ios::out | std::ios::binary);   // no trunc
                bool         ok      = static_cast<bool>(f);
                std::size_t  patched = 0;
                for (const auto off : digits) {
                    if (!ok) break;
                    f.seekg(static_cast<std::streamoff>(off - 1));
                    const auto sp = f.get();
                    const auto zr = f.get();
                    if (!f.good() || sp != ' ' || zr != '0') { ok = false; break; }   // file moved under us
                    f.seekp(static_cast<std::streamoff>(off - 1));
                    f.put('-');
                    f.put('1');
                    f.flush();
                    if (!f.good()) { ok = false; break; }
                    text[off - 1 - bomOff] = '-';
                    text[off - bomOff]     = '1';
                    ++patched;
                }
                f.close();
                if (f.fail()) ok = false;
                if (ok) {
                    spdlog::warn("[config] MCM migration: {} hotkey value(s) 0 -> -1 (the board and HUD "
                                 "hotkeys now start empty; the old 0 was the retired default). Patched in "
                                 "place, ONCE -- pick a key in the MCM and it stays", patched);
                } else {
                    hotkeyMarkerHold = true;
                    spdlog::error("[config] MCM migration FAILED: could not patch iBoardKey / iHudKey 0 -> -1 "
                                  "in {} ({} of {} value(s) written). The store was not truncated or "
                                  "rewritten and is NOT marked migrated, so the next launch tries again; "
                                  "until then a stored 0 still reads as unbound",
                                  kMCMPath, patched, digits.size());
                }
            }
        }

        std::string add;
        int n = 0;
        for (const auto& [k, v] : kMcmDefaults) {
            if (healMarkerHold && std::string_view(k) == "bHealAnimMigrated") continue;
            if (hotkeyMarkerHold && std::string_view(k) == "bHotkeyUnbindMigrated") continue;
            if (!present(k)) { add += k; add += " = "; add += v; add += "\n"; ++n; }
        }
        if (add.empty()) return;

        std::ofstream out(kMCMPath, std::ios::binary | std::ios::app);
        if (!out) {
            // Loud: a missing marker (bHealAnimMigrated) makes the next launch run the
            // heal migration again -- harmless while the store holds 1, but it must be seen.
            spdlog::error("[config] MCM self-heal FAILED: could not open {} to append {} missing "
                          "setting(s); the store is unchanged by this step", kMCMPath, n);
            return;
        }
        if (!text.empty() && text.back() != '\n') out << "\n";   // don't glue onto the last line
        out << add;
        out.close();
        if (out.fail()) {
            spdlog::error("[config] MCM self-heal FAILED: appending {} missing setting(s) to {} did not "
                          "complete (the one-shot heal-migration marker may be missing)", n, kMCMPath);
            return;
        }
        spdlog::info("[config] MCM self-heal: seeded {} missing setting(s) into the store", n);
    }

    void Read() {
        // RESET first, always. Without this an absent key keeps its last
        // in-memory value instead of reverting to default -- MAO §27.
        ResetToDefaults();
        ReadFile(kSeedPath);
        ReadFile(kMCMPath);    // MCM Helper's store wins
        ReadFile(kClassesMCMPath);   // the class add-on's own MCM store (absent without the add-on's MCM; ReadFile tolerates that)

        spdlog::set_level(g_enableLogging ? spdlog::level::info : spdlog::level::warn);
        spdlog::info("[config] bProximityTrading = {} (the pre-town proximity trade: a follower trading with a vendor he merely stands near; town errands are unaffected)",
                     g_proximityTrading.load() ? 1 : 0);

        // Config -> engine-record derived state, refreshed by EVERY read so the
        // MCM-close re-read (Diagnostics' MenuSink) applies it live without each
        // caller remembering to (the g_showHud note above is the pattern this
        // avoids repeating). No-ops before Forms::Resolve; kDataLoaded calls it
        // again after. A single u8 store on MFO's own PACK record -- safe from
        // the task-queue thread Read() runs on at MCM close.
        Gait::Apply();
    }

}
