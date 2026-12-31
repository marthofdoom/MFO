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
    Row("bIausHideRoad", "fight", sim="hideRoad", target=ON, needs="F2b"),            # hide run, flee, back-off, step
    Row("bSneakInCombat", "fight", sim="sneakInCombat"),                             # card G1: the stance held through a fight
    Row("bIausBashRoad", "fight", sim="bashRoad", requires=("bIausFillCasting",)),   # the bash's main input is "the foe is casting"
    Row("bIausGroundRoad", "fight", sim="groundRoad"),
    Row("bIausSpellRange", "fight", sim="spellRange"),
    Row("bIausFillSwing", "fight", sim="fillSwing"),
    Row("bIausFillCasting", "fight", sim="fillCasting"),                             # inert while the bash road is OFF
    Row("bIausFillArmor", "fight", sim="fillArmor"),
    Row("bIausFillHit", "fight", sim="fillHit"),
    Row("bIausFillLoss", "fight", sim="fillLoss"),
    Row("bIausFillSpells", "fight", sim="fillSpells"),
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
    # numbers the simulator holds itself (Data.h); a change in the game fails the check until the table is written again
    Row("fChaseMin", "fight", sim="chaseMin"),
    Row("fChaseMax", "fight", sim="chaseMax"),
    Row("fLeashMin", "fight", sim="leashMin"),
    Row("fLeashMax", "fight", sim="leashMax"),
    Row("fClassLeashMult", "fight", sim="classLeash"),
    Row("fAversionConjurer", "fight", sim="aversionConjurer"),
    Row("fAversionHealer", "fight", sim="aversionHealer"),
    Row("iAimBudgetArcher", "fight", sim="aimArcher"),
    Row("iAimBudgetScout", "fight", sim="aimScout"),
    Row("iAimBudgetWitchhunter", "fight", sim="aimWitchhunter"),
    Row("iAimBudgetRanger", "fight", sim="aimRanger"),
    Row("iAimBudgetJaqspur", "fight", sim="aimJaqspur"),
    Row("fBlockHoldSeconds", "fight", sim="blockHold"),
    Row("fTauntDuration", "fight", sim="tauntDuration"),
    Row("fSuppressWindow", "fight", sim="suppressWindow"),
    Row("bHmsRedistribute", "fight", sim="hmsSplit"),                                # EQ-3: his attribute points go by his class (Dress.h SplitHms, progression/HmsRows.h)

    # -- unmodelled: no switch in the simulator (yet) -----------------------------------------------------------------------------
    Row("fMeleeReach", "unmodelled", note="a copy in World.h kReachSeedEdge; the snapshot's own meleeReach default", since=D, lab="200"),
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
    Row("bHmsCapToPlayerTotal", "unmodelled", note="the cap at the player's three pools; from the level a follower joins at (Dress.h kDress) it does not bind, so hmsSplit plays without it", since=D),
    Row("fHmsSkewMax", "unmodelled", note="the pull of a pool he really uses against his class's split: 0 to 3% on the field's [hms] lines, not mirrored by hmsSplit", since=D),
]

# A SWITCH OF THE SIMULATOR WITH NO INI KEY: a rule of the engine the lab had wrong, kept switchable so that legacy stays what it was and the fix can be measured alone.
# sim name -> (the engine's value as the simulator prints it, the number ShippedGame.h holds, why). `--ship game` and `--ship target` both play it.
MODEL = {"costCurve": ("engine", 1, "the engine's skill cost curve (id 26505, cast/CostParity.h Factor) for every caster; lab = the shape before SG-3"),
         "novicePerk": ("on", 1, "the novice cost perk of a school asks for no skill, so a follower holds it (moves his book too); off = the lab before SG-3"),
         "blockStamina": ("engine", 1, "a hit taken behind the guard costs stamina (1.6.1170 0x1404184d0: base + mult x blocked share x damage before block and armor + mult x stagger); holding it is free; off = the lab before"),
         "blockStaggerTerm": ("0", 0, "MODEL, a label and not a finding: the stagger figure of that formula. A plain swing has none, a power attack's is not modelled until the Deck line prints it"),
         "guardBreak": ("model", 1, "MODEL, the owner's rule (2026-12-22), which Harbinger's held guard shares: a blocked hit that empties stamina drops the guard. His own AI raises none without stamina for one plain blow (model); MFO's held guard asks for none"),
         "ownGuard": ("engine", 1, "a fighter's own AI raises his guard at the engine's chance (1.6.1170 0x1408dce60: fCombatBlockChance* by the style's defence, x WeaponMult without a shield), followers and foes; lab = the lab's roll at a foe's swing. MODEL: how often he asks (ownGuardAsk)"),
         "foeTarget": ("lab", 0, "whom a fighter's own AI fights. engine = the game's selector (FoeAi.h; 1.6.1170 0x84D280: sight, nearness, stickiness, no memory of who hit him); lab = the guess before. TO FLIP: (\"engine\", 1), with the other foe rules in one commit"),
         "foeAttack": ("lab", 0, "when a foe starts a blow and how long it takes, together. engine = the game's chance (FoeAi.h; 1.6.1170 0x8DCC20), asked every 0.25 s and at the end of a blow, with the times of his own animations; lab = the lab's swing and pause. TO FLIP: with foeTarget, in one commit, and only when every list of the round has its <list>.attacks.json of attacksSchema 2 (tools/list_balance/extract_attacks.py): tune_driver.py keys results on that file and stops before the round without it"),
         "foeAttackPick": ("lab", 0, "which blow a foe strikes. engine = the game's draw among his own attacks, else his race's (0x8A28B0); lab = the lab's power roll. TO FLIP: as foeAttack, it reads the same file"),
         "foeGroup": ("off", 0, "engine = each of several foes on the PLAYER attacks less often (0x8DBFD0), read by foeAttack and foeBash; off = he attacks as one alone does"),
         "foeBash": ("lab", 0, "when a foe bashes. engine = the game's chance out of the open (0x8DD080) and from behind his guard (0x8DD020); lab = the lab's roll at a guarding or casting target"),
         "foeRanged": ("lab", 0, "when a foe looses an arrow. engine = the game's chance (FoeAi.h; 1.6.1170 0x8DD860), asked every 0.25 s and at the end of a shot, and its hold of the drawn bow (0x8DD8F0); lab = the lab's draw and pause. TO FLIP: with foeAttack"),
         "foeCast": ("lab", 0, "when a foe casts. engine = the game's chance for a bolt and for a stream (0x81E810), its hold of a charge, a stream of 4 to 10 s and the wait behind it; lab = the lab's pause and 2 s streams. Which spell he takes is the lab's under both. TO FLIP: with foeAttack"),
         "foeFlee": ("lab", 0, "when a foe runs. engine = his side's strength over the other side's against his confidence (0x841DE0, 0x841C90), asked every 5 s; lab = health thresholds by confidence. TO FLIP: with foeAttack"),
         "foeMix": ("off", 0, "each fight draws how its foes behave on three axes: on whom several hold back, whom they pick, how eager they are (FoeMix.h kFoeWays: placeholders). Needs foeTarget, foeAttack and foeGroup at engine, the simulator refuses otherwise. TO FLIP: with those three, for a training round only"),
         "hitRule": ("lab", 0, "when a melee blow lands. engine = the game's own test at the hit frame, for foes, followers and the player alike (HitRule.h; melee-hit-and-aim.md, 1.6.1170 0x6B9460): inside the reach edge to edge, inside the blow's strike angle round a heading that turns at a rate and stands still once the blow is committed, with the lunge as a movement; lab = within 1.2 x the reach, whichever way he looks. MODEL: turn rates, commit shares and the lunge (Move.h kResidue, until F3). TO FLIP: (\"engine\", 1), when every list of the round has its <list>.attacks.json, with the rows F3 measured"),
         "runOrders": ("off", 0, "hide run, flee, back-off, hidden step and regroup are orders the strict executor carries, on every --position-road (RunOrders.h): its picks, its lags, a back pedal while he faces the foe, and the place he had comes back afterwards; off = he runs at full speed at once, and a regroup is 4 s toward the anchor. TO FLIP: (\"on\", 1), with hitRule, once the runs have been seen on the Deck (F2)"),
         "ownGuardHold": ("2.5", 2.5, "MODEL, a label and not a finding: the cap on how long that guard is held (the engine's fCombatBlockTime* under it), fitted to the Deck's blocked share of 2026-12-22"),
         "ownGuardAsk": ("0.75", 0.75, "MODEL, a label and not a finding: he rolls for that guard once per so many seconds of his last blow (the engine's tree idles 0.25 s between two tries), fitted like the cap"),
         "playerFollower": ("on", 1, "the owner (2026-12-23): the player is one more follower: built, dressed, guarded and controlled as a classless follower mate, on a mate's table (matesBase); what stays his is the engine's own (Data.h g_playerFollower). off = the lab's script before"),
         "matesBase": ("on", 1, "the owner (2026-12-23, MFO-B1156): only the measured follower plays the candidate; every other follower and the player play the BASE ARM's table in both arms: its values, weights, curves and T1 rows, what stands before --base-ends (Data.h g_matesBase). off = the lab before: the mates play the run's table, the player the compiled one"),
         "posture": ("all", 2, "a posture meter in every world (owner, 2026-12-22): a list's own Chocolate Poise, else LoreRim's figures (Data.h kPostureDefault), labelled; list = the lab before; off = the vanilla stagger model"),
         "solids": ("on", 1, "every look, shot and blast is cast against the place's real collision shapes and terrain (kernel/KSolids.h, Env.h EnvSolids), as the game's own rays are, and a plain door stands in its doorway; a real place whose file has no solid sections is refused by name. off = the navmesh's borders as walls, the lab before. The hand-made fixtures keep their mesh either way"),
         "gear": ("on", 1, "EQ-3: followers wear pieces of their list and level, picked by the DLL's own gear judge, and foes wear the enchantments of their records (Dress.h; <World>.gear.json). MODEL: how many pieces he was offered (--gear-k, 4). off = the lab's plain kits. The built-in world has no gear data"),
         "gearJudge": ("shipped", 0, "the table the judge reads: shipped = GearTuning{} (native/iaus/kernel/KGear.h), what the DLL picks by today; fitted = --gear-set, until gear.txt exists (EQ-5)"),
         "leash": ("confidence", 1, "the pursuit leash is his confidence between fLeashMin and fLeashMax (Confidence.h LeashRadius), times the class factor; lab = 2256 all fight")}

# ONE SWITCH OF THE SIMULATOR FOR SEVERAL KEYS: sim name -> {the keys' values, in ROWS order: the switch's value}. A combination that is not
# here cannot be played: the check fails for the game's own values, and `--ship game | target` refuses to run. (SG-4 split the stealth roads and the estimates.)
JOINT = {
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

# RULES OF THE GAME WITH NO INI KEY whose numbers the simulator copies: (native file, the text with one group, the number copied, where the simulator has it).
# The check fails when the native number moves or the text is gone: change the simulator THERE, then the number here. TO ADD A COPIED CONSTANT: one row.
_N = r"(-?[0-9.]+)f?"
CONSTS = [
    ("native/Confidence.h", r"kFightMultMax\s*=\s*" + _N, 0.90, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kFightMultMin\s*=\s*" + _N, 0.15, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kFightLoadStep\s*=\s*" + _N, 0.25, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"return " + _N + r" \* hp \+ 0\.25f \* st;", 0.75, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kTrendRing\s*=\s*" + _N, 32, "World.h NoteTrend, ConfidenceOf"),
    ("native/Confidence.h", r"kTrendMinStep\s*=\s*" + _N, 0.25, "World.h NoteTrend"),
    ("native/Confidence.h", r"kTrendMaxGap\s*=\s*" + _N, 10, "World.h NoteTrend"),
    ("native/Confidence.h", r"kTrendWindow\s*=\s*" + _N, 5, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"max\(kTrendWindow, " + _N + r" \* \(nw\.t - nw1\.t\)\)", 2.5, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kTrendMinSpan\s*=\s*" + _N, 1, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kTrendTtdSafe\s*=\s*" + _N, 20, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kTrendFloor\s*=\s*" + _N, 0.30, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kTrendBurstCap\s*=\s*" + _N, 0.25, "World.h ConfidenceOf"),
    ("native/Confidence.h", r"kTrendRateEps\s*=\s*" + _N, 0.002, "World.h ConfidenceOf"),
    ("native/CombatSense.h", r"kFoeWeightMin\s*=\s*" + _N, 0.5, "World.h ConfidenceOf"),
    ("native/CombatSense.h", r"kFoeWeightMax\s*=\s*" + _N, 2, "World.h ConfidenceOf"),
    ("native/iaus/Engine.cpp", r"\(" + _N + r" \+ 0\.24 \* static_cast<double>\(Temperament\(", 0.88, "Setup.h, the commitment window"),
    ("native/apmf/BlockClaims.cpp", r"kMaxRenewals\s*=\s*" + _N, 1, "Policy.h Family::Block"),
    ("native/apmf/BlockClaims.cpp", r"elapsed < r\.holdS \* " + _N, 0.6, "Policy.h Family::Block (0.4 of the hold left)"),
    ("native/logistics/Logistics_internal.h", r"kArmorClassBias\s*=\s*" + _N, 2, "Dress.h kDress.classBias"),
    ("native/logistics/Logistics_internal.h", r"kArmorPerkBias\s*=\s*" + _N, 1.25, "Dress.h kDress.perkBias"),
    ("native/progression/Hms.cpp", r"award\[p\] = \(D > (1e-4)f\) \? budget \* \(deficit\[p\] / D\) : budget \* eprof\[p\];", 1e-4, "Dress.h SplitHms (the converge rule)"),
    ("native/Concealment.cpp", r"kBlowFlightMs\{ (\d+) \}", 1500, "Policy.h ServiceBlow"),
]

OTHER_READERS = {
    "bHealAnimMigrated": "native/Config.cpp (a one-shot migration mark)", "bHotkeyUnbindMigrated": "native/Config.cpp (a one-shot migration mark)",
    "iLevelsPerPerkPoint": "native/progression", "iSkillPointsPerLevel": "native/progression", "iManualSkillPointsPerLevel": "native/progression",
    "iSharedGrowthDivisor": "native/progression", "iRespecRapportCost": "native/progression", "iSkillCap": "native/progression",
    "iLevelsPerCraftPerkPoint": "native/progression", "bCancelEngineAwards": "native/progression", "bSharedGrowth": "native/progression", "bAutoPerks": "native/progression",
}
