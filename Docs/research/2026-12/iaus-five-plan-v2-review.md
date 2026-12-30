# Review of iaus-five-plan-v2.md (Opus, 2026-12-28), read at main 3a20914d

Verdict: CHANGE FIRST for F5-K, S1, S2, S3, G1, G1b, G5. BUILD as written (after F5-K) for G2, G3, S4. F5-P0 is merged. HW stays conditional on the Deck.
No SEV-1. Everything here is from reading; nothing was built, run or fought. "P:n" = plan line n.

## SEV-2

A1 `Candidates::Build` every 2 s out of combat spins the Thief's stealth-entry counter, which is SAVED (P:56-61; F5-G1).
  On each party-out-of-combat lap past the debounce CombatScan.cpp:820 calls IausCombatEnded -> Candidates::CombatEnded, which erases g_fights (Candidates.cpp:701-704).
  The next Build then finds no clock: newFight = true (Candidates.cpp:240-253) -> Classes::StealthEntryLive(id, true) (called at the "batch I item 2" block)
  -> SetStealthFights + an info line (classes/StealthEntry.cpp:55-68). So one "fight" is counted per service lap into the MCLS record, for a Thief or
  Master Thief who knows a light spell OR stands in a party where somebody wears a light of ours (that is the plan's own early-out test).
  It also opens a clock just before a real fight: if the last lap ran Build, the real fight is not "new" (gap 10 s, :72), so it is not counted and combatSec starts early.
  Fix: Build / Gather gets an explicit "not a fight" argument that skips the fight clock, ClearBuffLockState, StealthEntryLive and NoteHealerThreat; or the
  service uses a slim gather. Acceptance row: a Thief beside a light mage, 60 s quiet: the counter does not move.

A2 After a decast the light does not come back (P:66 "No recast while the effect is up", P:74-76, P:275; F5-G1b).
  The substrate road paces per (follower, spell, recipient): once the pair FIRED it answers Skipped until 0.9 x the spell's duration, up to 300 s
  (SubstrateRoad.cpp LongPaceSecs, and gate 5 `age < pace.longSecs && SubstrateFiredSince`), whether or not the effect is still there.
  Player crouches for 3 s, his Candlelight goes out, he stands up and stays dark for most of a minute (minutes with long-lasting lights).
  Fix: the decast erases that pace entry (one function in SubstrateRoad.cpp, add the file to G1b) and the logistics row's g_logiCastUntil window.
  Acceptance `light.decast` adds: he stands up again, lit again within lightDarkHoldSec + a few laps.

A3 `bIausLightRoad` is bound to the wrong simulator switch (P:209).
  g_v4.light is not "followers cast light". It is the place's whole light layer and the detection input (World.h:628; Env.h:90; MoveWorld.h:77, 91-92, 100, 122;
  Policy.h:201-206 also fills sneaking / invisible / sneakClass). A `fight` row with the key OFF makes `--ship game` play every place at one light level,
  so sneaking and hiding are trained in a wrong world. The engine's light exists whatever MFO's key says.
  Fix: `light` stays a MODEL entry (engine rule, on). A NEW switch (light spells offered: Policy.h:216, World.h:1655) carries the key.
  Also JOINT (ship_rows.py) maps SEVERAL KEYS to ONE simulator switch, not one key to two switches: one Ship.h switch must set both flags.

A4 "Light is ordered, not trained" holds for the training, not for the game (P:225-231).
  In the game a light is a CastBuff candidate: its score carries aw.cast_buff (searched, tune_driver.py:3481, 3504), BuffEarly and actFloor. Decide's caps put it under heals and
  wards, and under offense only for a damageClass caster (KDecide.h, "BUFF BELOW OFFENSE"). So round 2 moves, through armor spells, (a) whether a mage
  lights friends instead of attacking in a dark fight, a cost the simulator never saw (scored books hold no light), (b) whether the quiet-time light clears the floor at all.
  Fix, kernel text in F5-K behind the same switch: a light's score uses a frozen weight of its own, and in a fight every light is capped under the best viable
  offense for everybody; or lights are offered only by the out-of-combat service. Plant: aw.cast_buff x 2 must not change a light's place.

A5 `armWayDps` cannot see the foes that stand at the weapon (P:151-154).
  Estimate::SegmentDist returns +max when the point projects outside the segment (KEstimate.h:136-150). A foe one step behind the sword, or standing on
  it with t just over 1, is not counted, and neither is one a step behind the follower. That is the usual case (a body among foes, a sword at the fight's centre).
  Fix: distance to the segment WITH its end caps (min with both end distances) in KArm.h; S3 gets a "sword at their feet" start and that plant.

A6 The fetch run does not run (P:160-161, P:238, F5-G5).
  A strict GoTo keeps the engine's aim on the foe: 60 to 193 units a second away from it, about 150 across it (movement-plan.md:45, 145; StrictWorld.h:7, 127-133; Move.h:70, 95).
  Turning and running (H-M3) is still refused by Harbinger (origin/main d4deb1f, native/core/MoveOrderLogic.h:662). And a run is an order only while
  bIausRunOrderRoad is on, which ships OFF (Config.h:626, apmf/Disengage.cpp OrderRoadOpen); else it goes on the plain claim. The plan names neither.
  So `armPathSec` is far too short in the game, and he backs towards the sword. If S3 plays a full run, the round teaches fetches the game cannot make.
  Fix: `requires=("bIausRunOrderRoad",)` on the bIausArmRoad row; armPathSec and S3 use the strict road's speeds by direction to the foe; `arm.pickup` prints the measured
  speed (an unarmed man may keep no aim: UNKNOWN); H-M3 is named as what makes long fetches worth it. Add apmf/Disengage.cpp and APMFBridge.h to G5's files.

A7 `areaLive` counts the wrong people for a helping circle (P:94-96).
  Share = party AND foes inside. Four friends in a healing circle, six archers outside: 0.4, so the falling curve asks for a second circle under the first.
  Fix: areaHelps -> the share of the PARTY (weighted by who is hurt, for a heal) inside; a harmful area -> the share of the foes inside.
  S1 acceptance adds: foes shoot from outside, everybody stands inside, no recast.

A8 The needs are a second reader of something the kernel already has (P:111-118).
  kernel/KSpellWorth.h already holds FightSec (:271, "the kept foes' health over the party's damage per second"), the armor a buff adds against the PHYSICAL
  damage coming at THAT recipient within the engine's cap (:298-304), ResistPrevented per recipient and element (:131), and buffSec. NEW KNeed.h would be a
  second fight-left reader and a second armor reader. The proposed resist reader is also wrong for a friend: ElementShare (KGenerate.h:777) weighs foes by whether they
  target the CASTER, and takes a BuffKind, not a recipient. And neither notices a knight already at the armor cap.
  Fix: NeedArmor / NeedResist = those terms divided by what is coming in on the recipient; fight left = FightSec (its -1 = unknown = not applicable). KNeed.h is one adapter or is dropped.

## SEV-3

B1 The known-level rule accepts a level that was never written (P:67-70). TestsLight.cpp:203 takes the age against the PLAYER's stamp; the plan names no clock.
   After a load or a new high process both stamps and levels may be 0 (INFERRED): age 0, level 0 = "known and pitch dark". Rule: stamp <= 0 or negative age = unknown, the player included.
B2 (P:259-262) G1 does not list the facts its readers need: sneaking, hideRun, invisible, sneakClass, darkAgoSec, inPlayerView (KLight.h:22-37). Only level, age and lights are named (P:275-279).
   Without sneakClass the "never on a stealth character" ruling is silently off; without inPlayerView every companion is rank 2.
B3 The service does not say whether a follower on gambit tables (IAUS off) gets it (P:56). IausCombatEnded and the Minds exist only for IAUS followers.
   It also does not say whether a filed light ends the lap (logistics runs right after it).
B4 No place rule (P:50-52): indoors includes inns, shops and homes. At a level of 40 to 60 a mage raises a combat stance every minute in a tavern. A person lights a dungeon, a cave
   or a night road. Use the location test errands already have (LocationTypes) or a lower threshold in settlements.
B5 (P:74-76) The light on a friend is Harbinger's 0xFF proxy, not Candlelight (SpellBook.cpp:445, apmf/Substrate.cpp:343). "Dispel by spell and caster" must use the form seen ON the wearer, resolved on
   main at the write. `light.decast` must light the PLAYER through the road, not the follower himself.
B6 G5's offers name the theft gate and the class rule only (P:148-150). Loot's quest / catalog bar (LooseSpecialItemBlocked, Gear.cpp:762) and the creature-weapon bar
   (LooseEquipmentQualifies) are needed too: a quest weapon on a pedestal is unowned.
B7 HW1's "no deny is built" (P:339) rests on `arm.follower`, which as merged tests a stand-in farm hand; SELFTEST.md 16.4 says itself it cannot tell what one of his followers does.
   `setOff=1` is enough to build HW1; `setOff=-1` is not enough to skip it: G5's own rows must log a pick-up MFO did not order as a FAIL.
   The seat exists, but only as a bracket round act() (H: CombatApproach.cpp:943-); a deny there must say what the node returns, or use the kParamDeny leaves.
B8 S1 and G2 disagree on a dead caster: AreaStep drops a fixed area when its owner dies (World.h AreaStep, `!o->alive`), G2 keeps it (P:288). Pick one, label it, or let `area.live` measure it.
B9 `armState` NothingUsable flips with magicka: "no castable offense" at 0 magicka, castable again after two seconds of regeneration. Say that a started run is finished, or use the spellsHold latch (KGenerate.h Postures).
B10 act.exploit (84f35a36) edits CombatScan.cpp and IausSource.cpp: it merges before G1 and G1b, not only before G5. G1, G1b, G2, G3 and G5 all edit Candidates.cpp: one after the other, as the order implies; write it down.

SEV-4: F5-K adds the five keys to Config.cpp, so P:263 leaves nothing for G1 to edit there: drop it from G1's files. P:255: the merged test uses a stand-in, not a follower of his; P0's text is out of date. Service.cpp is 2,620 lines now.

## 1. The 22 findings
Resolved: S2-1, S2-3, S2-5, S2-6, S2-8, S2-10 (see B7), S2-11, S3-1, S3-3 (B9), S3-4, S3-5, S3-6, S3-7, S4-1, S4-2, S5-1.
Partly: S2-2 (A4), S2-4 (A3), S2-7 (A5), S2-9 (A6), S2-12 (B1), S3-2 (A8).
S2-4 refutation RIGHT: ship_config.py ROLES game trains `shipped`, `target` is a gate; sim-matches-game-plan.md:190, 326.
S2-9 refutation RIGHT on both: Service.cpp is past the 2,500 backstop, and PickupCrime (TheftGate.h:150) keeps the crime rule in one place; a Run's Send takes over from any client
(MoveOrderRules.h SendRefused), so a run row is the extension point. The composition misses Harbinger's speed and the order-road key (A6).

## 2. Least certain spots
Build out of combat: safe with no foes (raw list empty, Concealment not asked), NOT side-effect free (A1). Cost: not measured. +0x3B0: right field on 1.6.1170 and 1.5.97 by the
writer (SELFTEST 16.1), rule incomplete (B1), 1.7.104 unread. armWayDps: worse than corners (A5). Disarm event: the sink exists and logs newContainer 0 as "world/destroyed" (Sinks.cpp:163), so
the same event also means "destroyed": check for a live reference. Schedule: the real risk; every game slice waits for K1 + F5-K + a Deck session.

## 3. Claims sampled and right
CombatScan.cpp:791, 931; IausSource.cpp:526, 710-716; Candidates.cpp:215, 274-287, 464; Direct.cpp:212, 578; BuffRoad.cpp:592; KGenerate.h:1322-1328, 1362; KLight.h:22-37;
KDecide.h:301-325; Family::Decast == 25; ship_rows.py MODEL; TuningFile.cpp index-only; World.h:1535, 1596, 1629; Data.h:685; Service.cpp:1120-1136; LootScan.cpp:126; KEstimate.h:53.
Wrong: JOINT's direction (A3); SegmentDist as a distance to the walk (A5); KNeed's "NEW reader" (A8).

## 4. Simulator against game
Simulator teaches what the game cannot do: the fetch at a run (A6), one light level for stealth (A3), a circle that ends with its caster (B8).
Game does what the simulator never saw: lighting friends in a fight (A4).

## Not verified
Nothing was run. Whether an unarmed follower keeps his aim on a GoTo. Default values of the light stamp after a load. Light levels in inns. The extracted circle rows. The Deck log (none of these probes has run).
