# Plan: equipment before training round 1 (one gear judge, gear in the simulator, the "Gear value" round)

Fable plan, 2026-12-22. No code here. A fresh Opus or Sonnet codes each slice, another Opus reviews.
Slice names are EQ-1 to EQ-8. SG-n are the slices of `sim-matches-game-plan.md`, CA-n of `class-agnostic-rounds-plan.md`.
Inputs: `_agentlogs/mfo/review-sim-ship-cost.md` (equipment section), marth's rulings of 12-22 (steep costs stay, a mage pays with
magicka and gear, values are read from the list's own records, the oracle judges, the four world gate stays).
Marks: VERIFIED = read in the source today. ESTIMATE = not measured. MODEL = a number the simulator invents and labels.

## 0. The short version

1. The game has FIVE gear judges that do not know each other: `ArmorScore` (rated armor), `MageApparelBuyKey` (a mage's
   clothing, gold value), `JewelryScore` (rings and amulets, a hand table of unit weights), `ScoreGem` (MEO gems, placeholder rows)
   and the weapon scores. The plan puts the first three behind ONE kernel, `iaus/kernel/KGear.h`, with ONE table, `GearTuning`.
   Gems and weapons keep their code and feed or read the same table (sections 1.5, 1.6).
2. The kernel's DEFAULTS reproduce what ships today, number for number. So the code change moves no follower. Behaviour changes
   only when a tuned `gear.txt` ships, the same road every other tuned value takes.
3. The simulator includes the same header, reads each list's enchanted armor and jewelry from a side file, and dresses a follower
   by calling the kernel. Foes wear what their records say. The mage split 15/80/5 comes in with it. Legacy stays bit for bit:
   the world files are not touched, and two new switches are off in `--ship legacy`.
4. Round 1 does not search the gear weights knob by knob. It MEASURES what each piece is worth in fights (swap one piece, play
   the fights), FITS the unit weights to those measurements, and gates the fitted table the usual way. Potions follow in the same
   round on dressed followers. Gems are checked against the fitted table, not tuned.
5. Minimum before round 1 starts: EQ-1 to EQ-4, landed between SG-4 and SG-5. The game side (EQ-5, EQ-6) must be merged
   before a `gear.txt` ships, not before the round starts.
6. No co-save change, no new engine seat, no new thread road anywhere in this plan. If a coder finds he needs one, that is a STOP.

## 1. The game: one judge

### 1.1 What exists (VERIFIED)

| Judge | Where | Reads | Used by |
|---|---|---|---|
| `ArmorScore` = rating x class bias x perk bias | `logistics/Logistics_internal.h:486`, arithmetic `TradeBridge::ArmorScoreOf` `TradeBridge.h:182`, pref `Gear.cpp` `ArmorPrefFor`, perk factor `PerkEffects::ArmorFactor` `iaus/PerkEffects.h:78` | armor rating and type. No enchantment, no weight | wear (`EquipAuthority.cpp` slate), loot (`LootEquipment.cpp:405-414`), keep (`SwapUp.cpp` `ComputeKeepSet`), buy (`Economy.cpp:341-371`, `TradeBridge.cpp:530`), sell |
| `MageApparelBuyKey` | `logistics/Economy.cpp:1427` | gold value alone (school tier only with `bMageApparelStrictSchool`, ships 0). Refuses rated pieces (`:1433`) | mage slots 0 to 3 and jewelry BUY (`Economy.cpp:446`, `TradeBridge.cpp:561`), loot (`LootEquipment.cpp:227`, `:377`), wear |
| `JewelryScore` | `logistics/EquipAuthority.cpp:726` | enchantment effects x a hand table of unit weights (`:763-787`) x skill standing. Instance enchantment through `InstanceEnchant` `:722` | wear of ring and amulet only. Loot takes jewelry unjudged (`LootTake.cpp:355`), buy ranks it by gold |
| `ScoreGem` and `GemTuning` | `iaus/GemWorth.h:57` | MEO's theme and class bits, perk direction. Rows are labelled placeholders | socket choice (`MEOBridge.cpp:692`) |
| weapon scores | `CombatMeleeScore`, `CombatRangedScore` (`Logistics.h`, defined in `EquipAuthority.cpp`), `PerkEffects::WeaponFactors` | damage, speed, perks | wear, loot, buy |

Holes this leaves, all seen in the review: a robe's magicka and regeneration count for nothing, a hood of magicka loses to a dearer
plain hood, a ring is bought by price and then judged by effect once owned, a school cost ring pays a follower who has no perk that
reads it, an enchanted cuirass is its rating only, and weight is never read.

### 1.2 The kernel (new file `native/iaus/kernel/KGear.h`, pure, standard headers only, like `KWorth.h`)

Three plain structs and three functions. Names are proposals. The coder keeps them or reports why not.

- `PieceFacts`: logical slot (0 head, 1 body, 2 hands, 3 feet, 4 ring, 5 amulet, 6 shield), armor rating, armor type, weight,
  gold value, up to 8 `EffectFact { kind, magnitude, school }`, `gemHost` (an empty piece MEO can socket).
  `kind` is a closed enum, append only: Health, Stamina, Magicka, the three regeneration rates, the three rate multipliers,
  SchoolCost, SchoolPower, SkillFortify (with the skill), ResistFire / Frost / Shock / Magic, ResistPoison, ResistDisease,
  ArmorRating, CarryWeight, Other. A detrimental effect is a fact with a sign, not a skipped row (today it is skipped, `:747`).
- `WearerFacts`: caster yes or no, the 18 base skills / 100 (today's `standing`), `ArmorPref` (the two multipliers that exist),
  his pools, his mean spell price and which schools he casts (from the spell book the IAUS already builds), and one DEAD mask.
- `DEAD mask`: an effect that does nothing for THIS follower scores 0. Cases: a school cost effect when he has no perk that reads
  the school's Modifier value (asked of `PerkEffects`: its table already asks entry point 38 per spell, `PerkEffects.cpp:235`,
  `:252`. The coder adds one yes or no per school to `PerkRead`, computed there), a magicka effect on a non caster, a skill he
  does not use, a school he does not cast. This is the "set or perk condition makes an effect dead" rule in one place.
- `GearTuning` (the one table, in `KGear.h`, carried by `Tuning` like `WorthTable`, file `MFO_Tuning/gear.txt`):
  one unit weight per effect kind, `armorWeight`, `valueWeight`, `weightPenalty`, `clothingByValue`, `emptyHostScore`,
  `swapMargin`. Section 3 has the table.
- `EffectWorth(fact, wearer, tuning)`, `PieceWorth(piece, wearer, tuning)` = armor term + sum of effect worths + value term
  - weight term, and `PickOutfit(candidates per slot, wearer, tuning)` which returns one piece a slot with ties broken as today
  (worn piece first, then the higher id).

Defaults reproduce the shipped judges exactly:
- units = today's `JewelryScore` numbers (0.5 for Health, Stamina, Magicka. 5.0 for the flat rates. 1.0 for rate multipliers,
  skills and the four resists. 0.3 for poison, disease, armor rating and carry weight), detrimental effects 0, `emptyHostScore` 0.05.
- `clothingByValue = 1`: a rating 0 piece in slots 0 to 3 is worth its gold value and nothing else. That is `MageApparelBuyKey`.
- the armor term is `ArmorScoreOf` unchanged, and effects add 0 to a RATED piece while `ratedEffects = 0`.
- `weightPenalty = 0`, `swapMargin = 0`.

### 1.3 The host reader (new file `native/logistics/GearWorth.cpp`, declared in `Logistics_internal.h`)

ONE function turns a form plus the snapshot copy into `PieceFacts`, and one builds `WearerFacts` once a scan. Every consumer
calls these two and the kernel. Nothing else may read an enchantment for a gear decision after EQ-6.
- Enchantment of the INSTANCE for every slot. The road exists: `InvSnap::Copy::ench` is carried by value in the snapshot
  (`EquipAuthority.cpp:667-671`, INVARIANTS #84). Today only ring and amulet use it. No new engine read, no threading change.
  A socketed MEO gem is part of that instance enchantment, so a gemmed piece is valued with its gems for free.
- Effect kind from the effect's archetype, primary actor value and flags, as `JewelryScore` does today, plus
  `EffectBoostSchool` (`logistics/Cast.cpp:369`) for the school kinds. No names, no plugins, no keywords of one list.
- `SchoolMatchScore` and `ApparelFortifiedSchool` (`Economy.cpp:47`, `:1361`) become readers of `PieceFacts` or are deleted.

### 1.4 What it replaces, and the conflicts

- **Wear.** `ComputeOwnedGearSlate` and the jewelry fold (`EquipAuthority.cpp:800-860`) call `PieceWorth`. Rules 1 to 5 of the
  declaration, `Rule5Overlaps`, `DeclaredSetKeeps`, `RelicOffBody` and `playerPieceWins` (`:1697`) are NOT touched. The judge
  ranks candidates, the authority still decides what may be declared.
- **Two notions of slot** (MAP.md, MFO-B63): `ArmorIsBetter` judges per biped bit, the slate per logical slot. The kernel is
  per logical slot. `ArmorIsBetter` keeps its per bit loop and asks the kernel for each score. Do not unify them in this work.
- **Equip authority ping-pong.** A judge that reads live values (pools, spell price) can flip between two near equal pieces every
  build, and each flip is a new declaration. `swapMargin` is an incumbent bonus for the WORN piece, computed from what he wears,
  so it needs no stored state and no co-save. It is 0 at the defaults because today's inputs are base values that do not wobble.
  A fitted table that reads live inputs must ship with a margin above 0. The fit sets it, a harness row guards it.
- **The helmet loop class** (`fix/mfo-cicero-gear`): wear, keep and sell disagreed about one piece. So EQ-6 switches wear, loot,
  keep, buy and sell in ONE commit. A half switched tree is the bug.
- **SOS and other foreign slots.** The kernel knows slots 0 to 6 only. A piece outside them is never a candidate and never
  judged. Rule 5 keeps what he wears there, as today. Ruling 10-20 stands: no slot toggle, priority is the user's.
- **Player given relics.** `PlayerGiven::IsPlayerGiven` and `IsPlayerEquipped` gate BEFORE the judge, as today. One hole,
  VERIFIED: `playerPieceWins` (`EquipAuthority.cpp:1697-1712`) lets a piece the player put on stand unless the challenger is
  strictly better, but only in mage clothing mode, and it returns early for slots 4 and 5 (`:1700`). With a judge that now
  matters for jewelry, EQ-6 extends the same "stands unless strictly better, by `PieceWorth`" rule to rings and amulets.
  This is a behaviour change, named here. Whether it should also hold outside mage mode is left as shipped.
- **Off class storage.** `Storage.cpp` asks `BuildSaleKeepGates` (`Economy.cpp:1470`). It follows the judge with no edit of its
  own. STOR's codec is not touched. Expect pieces to move between pack, chest and sale on the first tick after a new `gear.txt`.
- **A mage: robes against armor.** `UsesMageClothing` (`logistics/Cast.cpp:138`) stays the category gate in this work. Inside
  the category the judge ranks. Making the category itself a judged choice needs the worth of a whole outfit, and the mage armor
  perks are the hard part: the engine answers a perk's conditions for what he wears NOW, so "what would my ward be worth
  without this cuirass" cannot be asked without undressing him. EQ-8 (later) reads the perk entries' own conditions to get a
  yes or no "has an unarmored bonus" and adds an outfit term. Until then the gate decides, as shipped. Departure from
  principle 13, named: a real mage would weigh the cuirass. He does not yet.
- **`bMageApparelStrictSchool`.** The key name is frozen. While `clothingByValue = 1` it works as today. With a fitted table
  it is read as "off school effects count 0 for clothing". The MCM text changes in EQ-6.
- **Buying.** `PlanBuy` runs VM side through `TradeBridge` (`TradeBridge.cpp:510-561`). It already takes scores computed native
  side for armor. Jewelry and clothing get the same shape: the candidate's `PieceWorth` against the best owned in that slot.
  The 10 Papyrus natives and their signatures are frozen. If the worth cannot reach the planner without a signature change, STOP.

### 1.5 Gems

`ScoreGem` keeps its class rows. They are marth's ORDER (rulings 10-12 and 11-30), not a measurement, and MEO's catalog gives a
theme and a class, not always an actor value. Two links to the judge:
- a socketed gem is valued inside its host piece by the kernel (section 1.3), so wear, sell and keep see it.
- where the gem's live effect resolves to an `EffectFact`, EQ-7 prints the kernel's worth beside the row score and counts order
  disagreements. That list goes to marth as a report. `GemTuning` is not searched in round 1 (section 3.4).

### 1.6 Weapons

`CombatMeleeScore` and `CombatRangedScore` stay. A weapon's enchantment is not modelled in the simulator's blow yet, so there
is nothing to fit against. Named as waiting work (EQ-8).

### 1.7 Behaviour change for shipped followers, and how it stays safe

- EQ-5 adds the kernel and the reader and logs a SHADOW line per follower and slot when the kernel's pick differs from the
  shipped judge's pick. At the defaults that count must be 0. A dev gambit self test asserts it (marth only boots and loads).
- EQ-6 switches the consumers at the same defaults. Expected change: none except the jewelry player guard. The self test
  asserts the declared slate is the same before and after on the same save.
- The fitted `gear.txt` is the real change: mages move from the dearest hood to the useful one, rings are bought for effect.
  It conflicts with marth's 10-01 ruling (a mage wears the most expensive clothing a slot). That is question Q1.
- Tier: B for EQ-5 and EQ-6 (logic inside existing mechanisms, no seat, no co-save, no thread change), with a full Opus review
  for EQ-6 because of its width. `EquipAuthority.cpp` is 1,897 lines: no split inside these slices, the new code is new files.

## 2. The simulator

### 2.1 Gear in the world data (EQ-1)

- `tools/list_balance/extract_world.py` `b_armo` (`:343-348`) keeps a yes or no for `EITM`. Add the enchantment's effects:
  effect record, magnitude, and from the effect record its archetype, primary value, second value and flags. Same for `b_weap`
  (exported, not used yet).
- Availability by level comes from the list's own leveled lists, which the extract already holds (`item_ref` kind `l`): a
  piece's level is the lowest level at which any leveled list reaches it. A piece no leveled list reaches is not offered.
- `compile_world.py` writes a SIDE file `<World>.gear.json`: per slot a list of `PieceFacts` rows with a level, pruned to pieces
  no other piece of that slot and level beats on every field. The `*.sim.json` world files are NOT touched, so every key, hash
  and baseline of legacy is the same by construction. The ladders of `:255-262` stay as they are (the unenchanted floor).
- builtin has no records, so its gear file is empty and its fights do not move. Vanilla, Tuxborn and LoreRim carry their own.

### 2.2 Dressing a follower (EQ-3)

In `BuildFollower` (`Load.h:271`), with switch `gear` on:
1. Per slot, draw the pieces he "has had the chance to own": a seeded sample of K pieces at or below his level. K is a MODEL
   constant (start 4), printed in the run header. All pieces at his level would be a perfect shopper. K = 1 would be no choice.
2. Build `WearerFacts` from the build (skills, pools, his spell prices after SG-3, caster or not, the dead mask from the perk
   rows the world already exports for followers).
3. `PickOutfit` from `KGear.h` chooses. The same text the DLL compiles.
4. Apply the chosen effects to the spec: `a.mp`, `a.hp`, `a.sp`, the regeneration fields (`a.mpR` and its multiplier, read at
   `World.h:1865` and below), the armor rating, `skill[]` for skill fortifies, and a per school cost factor beside `perkCost`
   (`Data.h:257`) ONLY when the dead mask says the list's followers carry the reading perk. Resists where the lab has the stat,
   otherwise the effect is listed as `unmodelled` in the run header and scores what the table says but changes no fight.
   That last case is a known bias (trap T4).

Which judge dresses him: switch `gearJudge = shipped | fitted`. `shipped` is `GearTuning`'s defaults, `fitted` is the live
`gear.txt`. `--ship game` binds it to what the DLL ships. So the simulator never models a better dresser than the game.

### 2.3 Foes

Foes do not choose. Their records name an outfit and items, and `compile_world.py` already resolves them (`:141-167`, armor
rating only). EQ-3 adds the enchantment effects of the pieces they wear to their pools, regeneration and rating, under the same
`gear` switch. Without this the follower gains gear and his enemies do not, and every world gets easier for a wrong reason.
Foe cost perks (review F4) are a separate finding and stay with the spell cost work.

### 2.4 The attribute split (EQ-3)

`ship_rows.py:86` lists `bHmsRedistribute` as unmodelled. The rows `kBaseHmsByClass` (`progression/Hms.cpp:32-36`, mage 15/80/5)
move to a small pure header that both compile, and the simulator gets switch `hmsSplit` bound to that key. The coder reads
`Hms.cpp:257-620` first: the game redistributes within a cap (`fHmsSkewMax`, `bHmsCapToPlayerTotal`), it does not just weight
level ups. The simulator mirrors the rule it finds through the shared header, or the row stays `unmodelled` and says why.
The Default cell has no class ordinal: it keeps the record split.

### 2.5 Proving game and simulator equal

- The KERNEL is one text. `tools/iaus_harness` gets rows for it (defaults equal `JewelryScore` and `ArmorScoreOf` on fixed facts).
- The READERS are two. Proof: the DLL's dev build dumps `PieceFacts` for every piece a follower carries (`[gear-facts]`, one
  line a piece, form id and facts). A script compares that dump from the Deck (Tuxborn) with Tuxborn's `gear.json` by form id.
  A mismatch in kind or magnitude fails. This is observed, not argued (principle 5).
- Not modelled, said plainly: dual casting, weapon enchantments, set bonuses that live in scripts, gem sockets as a choice.

## 3. Round 1, "Gear value"

### 3.1 Compute first, fit second, search last

Three kinds of number:

| Kind | Examples | How it gets its value |
|---|---|---|
| COMPUTED, never tuned | the dead mask. Skill standing. Whether he casts a school. A magicka point's relevance = 1 / his mean spell price. A regeneration point's relevance from his pool. Armor's diminishing return from the list's own armor settings | read at runtime in the game, from the world in the simulator. Same kernel code |
| FITTED | the unit weight of each effect kind, `armorWeight`, `valueWeight`, `weightPenalty` | section 3.2 |
| RULING or MODEL | `clothingByValue` (Q1), `emptyHostScore`, `GemTuning`'s order, K | marth, or labelled |

The table (`GearTuning`, defaults = shipped, ranges for the fit):

| Row | Default | Range | Note |
|---|---|---|---|
| `gear.unitHealth`, `unitStamina`, `unitMagicka` | 0.5 | 0 to 4 | per point, times computed relevance |
| `gear.unitRateFlat` x3 (heal, stamina, magicka) | 5.0 | 0 to 40 | |
| `gear.unitRateMult` x3 | 1.0 | 0 to 8 | per percent |
| `gear.unitSchoolCost`, `unitSchoolPower` | 1.0 | 0 to 8 | dead without the perk or the school |
| `gear.unitSkill` | 1.0 | 0 to 8 | times standing |
| `gear.unitResistElement`, `unitResistMagic` | 1.0 | 0 to 8 | |
| `gear.unitResistPoison`, `unitResistDisease` | 0.3 | 0 to 4 | disease: no fight reads it, stays at default (not fitted) |
| `gear.unitArmorRating` (an enchantment's) | 0.3 | 0 to 4 | |
| `gear.unitCarry` | 0.3 | fixed | no fight reads it. Loot round, later |
| `gear.armorWeight` | 1.0 | 0.25 to 4 | scales the `ArmorScoreOf` term against effects |
| `gear.ratedEffects` | 0 | 0 or 1 | effects count on rated pieces. 1 in any fitted table |
| `gear.valueWeight` | 0 (1 inside `clothingByValue`) | 0 to 0.01 | gold as a tie breaker |
| `gear.weightPenalty` | 0 | 0 to 2 | per weight unit, only if stamina or speed reads weight in the lab. Otherwise fixed 0 |
| `gear.swapMargin` | 0 | set by rule | the smallest margin that removes flips in the flip test, not fitted |

About 20 fitted numbers. A knob by knob search of 20 weak knobs on the fight score would cost far more than it finds.

### 3.2 What the search judges on

A direct comparison of outfits, measured in fights, then the normal gate.

1. **Marginal table.** For each cell (4 class cells: default, ranged, melee, mage. 3 level bands. 3 list worlds) take the
   shipped outfit, then for each slot swap in each offered piece, one at a time, and play the fights. Record the change in U
   against the shipped outfit on paired seeds. Rows: cell, `PieceFacts`, `WearerFacts`, dU, its error.
2. **Fit.** The kernel is linear in the unit weights once relevance is computed, so the weights that best ORDER the pieces by
   measured dU come from a ranking fit on the table (pairs inside one cell and slot), offline, seconds. Bounded by the ranges.
   A weight whose pieces never show a dU beyond noise keeps its default and is listed as "no signal".
3. **Outfit oracle and regret.** Per cell, a greedy pass over the table picks the best measured piece a slot, then plays that
   whole outfit (pieces interact: magicka and cost reduction multiply). Regret = U(oracle outfit) - U(the fitted judge's
   outfit). This is the number judged against the oracle, as marth ruled.
4. **Gate.** The fitted table goes through the round's existing gate unchanged: held-out seeds, every cell at three configs,
   cross world on fresh seeds (builtin is a no-op and must stay identical), the oracle gap may not rise on any cell.
5. **Potions.** Then the existing `worth` stage runs on followers dressed by the fitted table, because a pool changes what a
   magicka potion is worth (`worth.magickaWinLine` and friends, `tune_driver.py:3661`). Then joint and recalib as today.

Round manifest (`tools/iaus_sim/rounds/worth.json`): stages become `prep,gear,worth,joint,recalib,summary`, `ships` gains
`gear`. A manifest edit plus the new stage, as CA-1 designed.

### 3.3 Cost and "done"

- ESTIMATE: 36 cells x 6 slots x up to 6 offered pieces = about 1,300 one piece variants, each a paired set of fights, plus
  36 oracle outfits. The `worth` stage raced 17 knobs x 4 values over the cells in 2.1 h (MEASURED, round t1t2-1125). The
  marginal table is about ten times that many arms at a smaller seed count: 6 to 10 h on the processor. A pilot on ONE cell
  (minutes) gives the real number before the round is started. Potions add the measured 4 to 5.5 h.
- Done, by marth's base round rule: stop when a second pass (measure around the fitted outfit, fit again) lowers held-out
  regret by less than its own error. Report regret per cell, the weights with no signal, and the mage's dry rate per world
  before and after (the 21.5% of the review is the number to watch on LoreRim).
- If the fitted table does not beat the shipped one beyond noise, nothing ships and the report says so. The simulator still
  dresses followers with the shipped judge, which already answers part of the magicka problem.

### 3.4 Gems in the round

Not tuned. The lab has no socket choice, and the rows are an order marth gave. EQ-7's report (kernel worth against row order)
is produced by the round's summary from the fitted table. If it shows the order is wrong somewhere, that is a ruling for marth.

### 3.5 What the tuner app shows (`tools/tune_app`)

- The "Gear value" card names three parts with their state: gear weights (fitted, N with no signal), potions, gem check.
- Per world and class: the outfit the judge picks at each level band (piece names from the list for DISPLAY only), regret
  against the oracle outfit, and "can he pay his cheapest spell" before and after.
- Each row of the table marked computed, fitted, ruling or model, with its default and its fitted value.
- `results.py:85` already says "What potions and gear are worth to him changes" for `worth.*`. `gear.*` gets its own line.
- `tuningfiles.py` learns `gear.txt`. `board.py:117` gets the pair (`gear`, `gear`).

## 4. Slices

| Slice | What | Files | Tier, coder | Size | Needs |
|---|---|---|---|---|---|
| EQ-1 | Enchantment effects and levels in the extract, the side file | `tools/list_balance/extract_world.py`, `compile_world.py`, new `<World>.gear.json` beside each world | C to B, Sonnet, Opus one pass | 250 | nothing |
| EQ-2 | The kernel and its table, harness rows | new `native/iaus/kernel/KGear.h`, `iaus/kernel/KTuning.h` (carry the table), `tools/iaus_harness` rows | sim rule: Fable plan (this), Opus codes, Opus reviews | 350 | nothing |
| EQ-3 | Dressing, foes' worn effects, the split, switches `gear`, `gearJudge`, `hmsSplit` in the ship table | `tools/iaus_sim/Load.h`, `Data.h`, `World.h` (apply only), `shipped/ship_rows.py`, new pure `native/progression/HmsRows.h` + `Hms.cpp` include, tests | Opus codes, Opus full review | 450 | EQ-1, EQ-2, SG-3 merged. Lands after SG-4 (posture changes what stamina is worth) and BEFORE SG-5, so SG-5's one re-record covers it |
| EQ-4 | Stage `gear` (marginal table, fit, oracle outfit, gate), manifest, `gear.txt` writer, tuner card | `tune_driver.py`, `rounds/worth.json`, `tune_defaults.py`, `tools/tune_app/mfo_tune/{board,results,tuningfiles,runreader}.py`, tests | Opus codes (driver), Sonnet (app), Opus one pass each | 500 | EQ-3 |
| EQ-5 | Host reader, `gear.txt` loader, shadow line, `[gear-facts]` dump (dev), dead mask in `PerkRead` | new `native/logistics/GearWorth.cpp`, `Logistics_internal.h`, `iaus/TuningFile.cpp`, `iaus/PerkEffects.cpp`, `iaus/Snapshot.h` (append to `PerkRead`, `:166`), `selftest/` | B, Sonnet, Opus one pass. `Snapshot.h` is included by the simulator (`Data.h:10`), and `PerkReadView` (`kernel/KSnap.h:554`) mirrors it for the GPU side: append only, and the reviewer checks no layout the GPU side hashes moved | 400 | EQ-2 |
| EQ-6 | All consumers switch in one commit, the jewelry player guard, MCM text | `logistics/EquipAuthority.cpp`, `Economy.cpp`, `LootEquipment.cpp`, `LootTake.cpp`, `SwapUp.cpp`, `Gear.cpp`, `TradeBridge.cpp`, MAP.md | B by shape, Opus codes, Opus FULL review (width, sell loop history) | 500 | EQ-5 |
| EQ-7 | Gem report, facts comparison script (Deck dump against `gear.json`) | `tools/list_balance/` script, `MEOBridge.cpp` log line | C to B, Sonnet | 150 | EQ-5, EQ-1 |
| EQ-8 | Later: robes against armor as a judged outfit, the unarmored perk read, weapon enchantments, dual cast in the lab | to be planned | A parts possible | | after round 2 |

**MINIMUM before round 1 starts: EQ-1, EQ-2, EQ-3, EQ-4.** EQ-5 and EQ-6 can be coded beside them (other files, one agent a
tree) and must be merged before a fitted `gear.txt` is shipped or `gearJudge = fitted` is bound in `--ship game`.
EQ-7 before the round's summary is read. EQ-8 waits.

### Acceptance checks, each able to fail

**EQ-1**
- sha256 of every `*.sim.json` is the same before and after. Planted: a writer that adds one key to the world file must fail.
- A fixture plugin of three records (a plain ring, a ring with two effects, a detrimental one) gives exactly the expected rows.
- A piece no leveled list reaches is absent. A piece reached at level 12 is not offered to a level 8 build.
- No list, plugin or item name in the code: the review greps the diff for string literals that are not record signatures.

**EQ-2**
- Defaults: on 200 seeded random `PieceFacts`, kernel worth equals a verbatim copy of today's `JewelryScore` arithmetic (ring,
  amulet) and of `ArmorScoreOf` (rated) to the bit. Planted: change one default unit, the row fails.
- Dead mask: a school cost effect scores 0 without the perk bit and above 0 with it. A magicka effect scores 0 for a non caster.
- `PickOutfit` ties: worn first, then higher id. Flip test: two pieces within `swapMargin`, alternate the input wobble 100
  times, the pick changes 0 times. With the margin planted to 0 on live inputs it must change.

**EQ-3**
- `--ship legacy`: every committed baseline byte for byte (`run.sh` pins). `ship_table.py --check` green, with the three new
  rows. Planted: bind `hmsSplit` to the wrong value, the check fails.
- `gear` on, builtin world: identical to `gear` off.
- LoreRim mage, shipped judge: dry rate printed before and after. It must MOVE (not stay 21.5%), and the run header lists the
  outfit per slot. A planted empty gear file must give the before number exactly.
- Foes: a foe record wearing an enchanted piece shows the effect in its built spec. A foe with none is unchanged.
- An effect the lab cannot play is in the `unmodelled` header list, never silently dropped.

**EQ-4**
- Planted truth: a synthetic world where one effect kind is worth exactly nothing and another is strongly good. The fit must
  put the first at "no signal" and rank the second first. A fit that returns defaults fails.
- Regret of the oracle outfit against itself is 0. Regret of a planted worst outfit is above noise.
- The gate refuses a planted table that helps the mage and hurts a melee cell. `gear.txt` round trips through the DLL's loader
  text rules (`tuningfiles.py` and `TuningFile.cpp` agree on a sample file).
- The store key holds the gear file's hash and both switches: a gear file edit serves no old row (one planted old key).

**EQ-5**
- Shadow count 0 on the Deck self test at defaults (Tuxborn save, every follower, every slot). Planted: one default changed
  in a dev build gives a count above 0.
- `[gear-facts]` dump against `Tuxborn.gear.json` by form id: 0 mismatches of kind or magnitude (EQ-7's script).
- A bad `gear.txt` line is refused loudly and the defaults stand (no mask: the log says which line).
- No engine write and no new engine read off the snapshot (INVARIANTS #83, #84): the reviewer's named question.

**EQ-6**
- Same save, DLL before and after, defaults: the declared slate, the keep set and the sell list are identical per follower.
- Planted fitted table (magicka weighted high): a mage with a plain dear hood and a cheap magicka hood wears the magicka one,
  does not sell it, does not buy the dear one again, and 50 ticks later nothing has flipped. This is the helmet loop test.
- A ring the player equipped stays on against an equal scoring one and yields only to a strictly better one. A museum relic is never chosen.
- `git diff --stat` shows no file outside the list above. Local MSVC build green on the final SHA.

## 5. Traps

- **T1. Order with SG-5.** EQ-3 changes what `--ship game` plays. If it lands after SG-5, every baseline and the GPU corpus are
  recorded twice. Land it before, or accept a second re-record knowingly.
- **T2. The better dresser.** Until EQ-6 and a shipped `gear.txt`, `--ship game` must dress with `gearJudge = shipped`. Training
  round 2 on a fitted dresser the DLL does not have would repeat the mistake SG-1 to SG-5 exist to remove.
- **T3. K, the offered sample, is a MODEL.** It decides how much the judge matters. Report regret at K = 2, 4 and 8 once. If
  the fitted weights change sign with K, the fit is not trustworthy and that is the finding.
- **T4. Unmodelled effects bias the fit toward 0.** A resist the lab never tests reads as worthless. Such a weight keeps its
  default, is marked "no signal", and is never written to `gear.txt` as a fitted 0.
- **T5. The cost reduction perk.** It is alive on LoreRim and Tuxborn through a distributed perk and dead on Vanilla. The dead
  mask must come from the follower build's own perk rows in the world, and from `PerkEffects` in the game. Never from a list name.
- **T6. Stored against live values.** `JewelryScore` reads BASE skills. If `WearerFacts` reads live pools that the gear itself
  raises, the judge feeds on its own output. Build `WearerFacts` from values WITHOUT the worn pieces (base plus perks), state it
  in the header comment, test it.
- **T7. Posture.** After SG-4 a blocked hit costs stamina and posture in every world. Stamina gear is worth more than today's
  lab says. Fitting before SG-4 would have to be redone. Hence the order in the table.
- **T8. Buying needs price.** Worth against the owned piece says "better", not "worth the gold". The buy side keeps its purse
  rules. Worth per gold is a town round matter (round 4), not solved here.
- **T9. The kernel headers (`KTuning.h`, and `KSnap.h` if `PerkReadView` grows) are in the GPU fingerprint** (`sim-matches-game-plan.md` section 4). Appending a field changes
  the hash. Do it before GPU-R1 writes the first fingerprint, with EQ-2 and EQ-5 in the same window as SG-4.
- **T10. Scope.** `EquipAuthority.cpp` (1,897) and `Economy.cpp` (1,520) are past the plan-a-split line. No split inside these
  slices. EQ-6 removes more than it adds there. A split is its own brief.

## 6. Questions only marth can decide

1. **A mage's clothing: most expensive, or most useful?** The 10-01 ruling says the dearest piece a slot. The 12-22 ruling says a
   follower properly using enchanted items has the magicka. They cannot both hold for hood, robe, gloves and boots.
   Recommended: most useful (the fitted table), gold only as the tie breaker, and `bMageApparelStrictSchool` keeps its narrower
   meaning. Until answered, `clothingByValue` stays 1 and the round fits rings, amulets and rated armor only.
2. **May round 1 ship a `gear.txt` that changes what shipped followers wear, buy and sell on the next load?** Recommended: yes,
   through a Deck prerelease first, with the 50 tick no-flip self test as the gate. The alternative is a switch that ships off,
   which the "features ship on" rule argues against.
3. **Robes against armor for a mage stays a gate for now (EQ-8 later)?** Recommended: yes. Judging it honestly needs the
   unarmored perk read and an outfit term, and it is not needed to give a mage his magicka. Round 2 trains the mage in clothing.

## 7. Not verified

- Whether the lab's blow reads resists and weight at all (decides which weights can be fitted). The coder of EQ-3 lists them.
- The exact redistribution rule of `Hms.cpp:257-620`. Only the row table and the switches were read.
- Whether `PlanBuy` can take a jewelry worth without a signature change (section 1.4). `TradeBridge.h:95-120` suggests yes.
- The 6 to 10 h cost. The one cell pilot replaces it.
- Leveled list reach as "availability" was not checked against a real list's distribution of enchanted pieces by level.

## HANDOFF

State: plan only, nothing coded, nothing committed. Log: `_agentlogs/mfo/plan-equipment.md`. First brief: EQ-1 and EQ-2 can
start now in two trees. EQ-3 waits for `feat/sim-ship-cost` to merge. Q1 decides whether clothing is in the round's fit.

## Owner's rulings 2026-12-22 (they override the text above where it differs)

1. Mage clothing: "IAUS off its 1 [most useful]. IAUS on its both, 1 first, but a real mage would find a way to enchant the more expensive one. And full IAUS would allow them to choose thier own HMS and skill allocation."
   - IAUS off: most useful for his casting, gold only breaks a tie. This replaces the dearest-piece rule, so the round fits ALL mage clothing slots.
   - IAUS on: the same first, and the dearer piece is also judged by what it could become: unenchanted and enchantable (by him or an enchanter), or with free sockets under MEO. He keeps it, has it enchanted, then wears it. New slice EQ-9 (needs its own plan; not before round 1).
   - Own attribute and skill choice by IAUS comes later and must read the same worth numbers as the gear judge.
2. The fitted gear.txt may change shipped followers: "Yes, aftera deck test considering regular enchantments, and when the user has MEO installed." The Deck test runs both ways, with the no-flip self-test.
3. Robes against armor stays a gate until EQ-8 (coordinator's call, as recommended).
