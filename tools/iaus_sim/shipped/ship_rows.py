"""tools/iaus_sim/shipped/ship_rows.py -- THE TABLE of the game's INI keys, as the fight simulator sees them. HOST-ONLY, the one place a person edits.
Plan: Docs/research/2026-12/sim-matches-game-plan.md section 2. Generator and check: ship_table.py (same folder). Reader in the simulator: ../Ship.h.

EVERY key native/Config.cpp reads has exactly one entry here, or the check fails (a new switch of the game cannot be forgotten):
  fight       a fight decision, or its outcome, reads it AND the simulator has a switch for it. `sim` = that switch's name in Ship.h kSwitches.
  unmodelled  a fight reads it and the simulator has no switch for it. A note and a date are required; the list is printed in every round's summary.
              lab=<v>: the value the simulator plays anyway (a constant, a missing road). The check fails when the game's value leaves it.
  MODEL       (below ROWS) a switch of the simulator with no key: a rule of the engine, not a setting of the game.
  OTHER       no fight decision of the tables reads it (loot, town, UI, probes, progression, the gambit path): names only.
  OTHER_READERS  a key of a shipped INI that Config.cpp does not read, with the file that does.

TO ADD A SWITCH: one row below (and, for a `fight` row, its line in Ship.h kSwitches), then `ship_table.py --write`, then rebuild the simulator.
A game VALUE is never typed here: it is parsed from native/Config.cpp and out/**.ini.
"""
from collections import namedtuple

_Row = namedtuple("_Row", "key kind sim target needs requires note since lab")


def Row(key, kind, sim=None, target=None, needs="", requires=(), note="", since="", lab=None):
    """target: the value `--ship target` plays when it is not the shipped one (needs = what must happen before the game ships it).
    requires: keys that must be ON whenever this one is ON (check 7)."""
    return _Row(key, kind, sim, target, needs, tuple(requires), note, since, lab)


ON, OFF = "on", "off"
D = "2026-12-22"

ROWS = [
    # -- fight: bound to a switch of the simulator --------------------------------------------------------------------------------
    Row("bIausHideRoad", "fight", sim="stealth", target=ON, needs="F2b"),            # hide run, flee, back-off, step
    Row("bSneakInCombat", "fight", sim="stealth"),                                   # card G1: the stance held through a fight
    Row("bIausBashRoad", "fight", sim="bashRoad", requires=("bIausFillCasting",)),   # the bash's main input is "the foe is casting"
    Row("bIausGroundRoad", "fight", sim="groundRoad"),
    Row("bIausSpellRange", "fight", sim="spellRange"),
    Row("bIausFillSwing", "fight", sim="fillSwing"),
    Row("bIausFillArmor", "fight", sim="estimates"),
    Row("bIausFillHit", "fight", sim="estimates"),
    Row("bIausFillLoss", "fight", sim="estimates"),
    Row("bIausFillSpells", "fight", sim="estimates"),
    Row("bIausFillMortal", "fight", sim="fillMortal"),
    Row("bIausReachLearn", "fight", sim="reachLearn"),
    Row("bTaunt", "fight", sim="taunt"),                                             # OFF: the engine refuses the idle; ON with the shield bash (diag-taunt.md S-T2)
    Row("fTauntRadius", "fight", sim="tauntReach"),
    Row("iTauntMaxFoes", "fight", sim="tauntMaxFoes"),
    Row("bFriendlyFireHold", "fight", sim="lineOfFire"),
    Row("bFollowerSpellCostParity", "fight", sim="costParity"),
    Row("fMagickaReserve", "fight", sim="reserve"),
    Row("bEngageOnSight", "fight", sim="engageOnSight"),
    Row("bClassAversion", "fight", sim="aversion"),
    Row("bAimBudget", "fight", sim="aimBudget"),
    Row("bClassStyles", "fight", sim="classStyles"),
    Row("bClassAttackMix", "fight", sim="classStyles"),

    # -- unmodelled: no switch in the simulator (yet) -----------------------------------------------------------------------------
    Row("bIausFillCasting", "unmodelled", note="the lab always fills it (Policy.h MakeSnapshot); inert while the bash road is OFF; its switch is slice SG-4", since=D),
    Row("fLeashMin", "unmodelled", note="the lab's leash is a constant 2256 (Setup.h kLeashBase), this number is its floor; slice SG-4", since=D, lab="512"),
    Row("fLeashMax", "unmodelled", note="the lab's leash is a constant 2256, the middle of the game's range; slice SG-4", since=D, lab="4000"),
    Row("fClassLeashMult", "unmodelled", note="a copy in Setup.h kClassLeashMult; slice SG-4", since=D, lab="0.5"),
    Row("fChaseMin", "unmodelled", note="a copy in World.h ChaseCap; slice SG-4", since=D, lab="600"),
    Row("fChaseMax", "unmodelled", note="a copy in World.h ChaseCap; slice SG-4", since=D, lab="3000"),
    Row("fAversionConjurer", "unmodelled", note="a copy in RealClasses.cpp; slice SG-4", since=D, lab="0.25"),
    Row("fAversionHealer", "unmodelled", note="a copy in RealClasses.cpp; slice SG-4", since=D, lab="0.25"),
    Row("iAimBudgetArcher", "unmodelled", note="a copy in RealClasses.cpp; slice SG-4", since=D, lab="5"),
    Row("iAimBudgetScout", "unmodelled", note="a copy in RealClasses.cpp; slice SG-4", since=D, lab="4"),
    Row("iAimBudgetWitchhunter", "unmodelled", note="a copy in RealClasses.cpp; slice SG-4", since=D, lab="4"),
    Row("iAimBudgetRanger", "unmodelled", note="a copy in RealClasses.cpp; slice SG-4", since=D, lab="3"),
    Row("iAimBudgetJaqspur", "unmodelled", note="a copy in RealClasses.cpp; slice SG-4", since=D, lab="1"),
    Row("fBlockHoldSeconds", "unmodelled", note="a copy in Policy.h (Family::Block); slice SG-4", since=D, lab="2.5"),
    Row("fTauntDuration", "unmodelled", note="a copy in World.h TM::tauntDur; slice SG-4", since=D, lab="15"),
    Row("fMeleeReach", "unmodelled", note="a copy in World.h kReachSeedEdge; the snapshot's own meleeReach default", since=D, lab="200"),
    Row("fSuppressWindow", "unmodelled", note="the IAUS commitment window (iaus/Engine.cpp MakeTick); a copy in Setup.h (c.window); slice SG-4", since=D, lab="1.5"),
    Row("fHealApproachRadius", "unmodelled", note="the heal walk's radius (CombatApproach.cpp); the lab's World / Policy / Setup / Data have no such number", since=D, lab="384"),
    Row("bIausRunOrderRoad", "unmodelled", note="M2: a run played as a strict move order; the lab plays its runs the plain way (K2 owns the model)", since=D, lab=OFF),
    Row("bPowerAttackEngineRoad", "unmodelled", note="the engine's real power attack; the lab's power attack is always the real one", since=D, lab=ON),
    Row("bIausAvailable", "unmodelled", note="the lab always plays IAUS", since=D, lab=ON),
    Row("bJoinPartyFights", "unmodelled", note="the lab's followers always join", since=D, lab=ON),
    Row("bClassTree", "unmodelled", note="ON = the class cells; OFF = the three *-off cells", since=D, lab=ON),
    Row("bClassStrict", "unmodelled", note="the lab's class cells hold only their class's actions", since=D, lab=ON),
    Row("bAreaSummonsBlock", "unmodelled", note="the lab fills no bystander picture at all: inert, not a match", since=D, lab=OFF),
    Row("bRapportBias", "unmodelled", note="raises the engine's Confidence and Assistance (RapportBias.cpp); the lab has no engine-flee model", since=D),
    Row("fRapportBiasStrength", "unmodelled", note="as bRapportBias", since=D),
    Row("fPriestSunPerSec", "unmodelled", note="class passive (classes/Auras.cpp); not compared with the lab's parked T3+ rows", since=D),
    Row("fSaintHealPerSec", "unmodelled", note="as fPriestSunPerSec", since=D),
    Row("fSaintUndeadPerSec", "unmodelled", note="as fPriestSunPerSec", since=D),
    Row("bHmsRedistribute", "unmodelled", note="how a follower's pools are built in the game; not compared with the lab's builds", since=D),
    Row("bHmsCapToPlayerTotal", "unmodelled", note="as bHmsRedistribute", since=D),
    Row("fHmsSkewMax", "unmodelled", note="as bHmsRedistribute", since=D),
]

# A SWITCH OF THE SIMULATOR WITH NO INI KEY: a rule of the engine the lab had wrong, kept switchable so that legacy stays what it was and the fix can be measured alone.
# sim name -> (the engine's value as the simulator prints it, the number ShippedGame.h holds, why). `--ship game` and `--ship target` both play it.
MODEL = {"costCurve": ("engine", 1, "the engine's skill cost curve (id 26505, cast/CostParity.h Factor) for every caster; lab = the shape before SG-3"),
         "novicePerk": ("on", 1, "the novice cost perk of a school asks for no skill, so a follower holds it (moves his book too); off = the lab before SG-3")}

# ONE SWITCH OF THE SIMULATOR FOR SEVERAL KEYS: sim name -> {the keys' values, in ROWS order: the switch's value}. A combination that is not
# here cannot be played: the check fails for the game's own values, and `--ship game | target` refuses to run. Slice SG-4 splits all of them.
JOINT = {
    "stealth": {(OFF, OFF): "0", (OFF, ON): "2", (ON, ON): "3"},                      # (bIausHideRoad, bSneakInCombat) -> World.h g_stealth. Hide road ON with sneak OFF: SG-4
    "estimates": {(ON,) * 4: ON, (OFF,) * 4: OFF},                                     # Policy.h F.estimates fills all four or none
    "classStyles": {(ON, ON): ON, (OFF, OFF): OFF},                                    # Data.h T2::c8 is the class style and the power share in one
}

# The simulator's words for a value, where they are not the key's own (sim name -> {key value: switch value}).
MAP = {"reachLearn": {ON: "2", OFF: "0"}}                                              # World.h g_learnReach: 2 = warm, 0 = off

OTHER = """
bLegacyCastHybrid bForceCastOnMiss sDevClassEquip fClassXpRate bClassInfo
bProbeTraversal bProbeDrop bProbeRayCost bProbeTrust bProbePoint iProbeLinesPerMin
bTownErrands bProximityTrading bFollowerCatchUp bTownToasts bAttackMixProbe bAimProbe bClassCoSaveSelfTest
iErrandMinSellGold iErrandMinPurse iFencePerkID fErrandSettleSec fErrandCooldownSec fErrandMaxGameMin iErrandTradeGameMin fErrandTradeRealSec
bErrandSmith iSmithWorkGameMin fSmithWorkRealSec bErrandSmithFurniture bOffClassStorage bErrandInn iInnMeals iInnFoodStock iTempleGameMin fTempleRealSec
bSubstrateBlockedInTowns bSubstrateCasts bAllowSummons
fRapportRate fRapportKill fRapportBossMult fRapportDragonMult fSharedRadius iBossLevelDelta iRapportRank2 iRapportRank3 iRapportRank4 iRapportRank5
bEnableLogging iMenuStyle bShowHud bSeedTestData bSeedEvaluatorRules bDebugUnlockSlots bProfileEvaluator
iCastSource bEquipToCast fAiCastGrace fCastCooldown fDotRecastBurstRatio fBeneficialRecastFrac fBeneficialRecastJitter bDriveCaster
bProbeCastStyle bCastSelf bProgProbe bAttackObserve bCrimeGoldProbe bPerkEntryProbe bInheritPerkCensus bHeartbeat
bIausLoot bIausThiefNeedSteal bIausTown bIausExplain bIausFillProbe bCombatMoveProbe bSpellShapeCensus
iProgProbeKey bProgCatalogDump bProgHarness iProgHarnessKey bWeaponStyleControl bCstyReassert iCstyReassertKey
bUsePackages bApmfCast bApmfSpellAllowList bApmfLootTravel bLootTravelViaApmfTravel bApmfRetreat bApmfEquipAuthority
bTauntProbe bStanceProbe bStealthProbe bWeighWeapons bWarnNoApmf bHealAnimPackage bCasterHook iCasterMode iCastControl bQuashAllyCombat
iOverlayX iOverlayY bDollsMode bCommandCast bCommandTarget iFocusKey iBoardKey iHudKey fTwoHandedDebounce fSharedCombatGrace
bLogistics fFirstDibsDelay fQuickLootWaiver fChanceRadius fFairChance fAbandonDelay fDepartRadius fPlayerBubble fValuablesRatio fLootRadius
bLootTravel bLootInPlayerHomes bLootSpecialItems bLootLOTD bEconomy bEconomyBuyGear bEconomyBuyTomes
bSpeechPricing bMerchantPerkBypass xMerchantPerkID bMageWearRobes bWearHelmets bMageApparelStrictSchool bMeoAwareGems
bAutoRetreat bEngageOnSightSneaking fEngageOnSightRange sEngageOnSightSkip bMagicLoadout bMageDaggersOnly bBeastHeadFix
bRapportToasts iMinPotionMag fTravelRadius fLooseAcquireDist fBatchLinger fExcursionMax fNavmeshGate iTravelGait iErrandGait
""".split()

OTHER_READERS = {
    "bHealAnimMigrated": "native/Config.cpp (a one-shot migration mark)", "bHotkeyUnbindMigrated": "native/Config.cpp (a one-shot migration mark)",
    "iLevelsPerPerkPoint": "native/progression", "iSkillPointsPerLevel": "native/progression", "iManualSkillPointsPerLevel": "native/progression",
    "iSharedGrowthDivisor": "native/progression", "iRespecRapportCost": "native/progression", "iSkillCap": "native/progression",
    "iLevelsPerCraftPerkPoint": "native/progression", "bCancelEngineAwards": "native/progression", "bSharedGrowth": "native/progression", "bAutoPerks": "native/progression",
}
