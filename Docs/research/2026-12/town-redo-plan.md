# Town redo: every town choice through one IAUS table and one scorer

ClickUp 1dfcuabd3m2. Plan only (Fable, 2026-12-15). Read against main `88fa88d3`. Ruling 11-24: a fresh Opus codes each slice, another Opus reviews.
Fits with `Docs/research/2026-12/class-agnostic-rounds-plan.md` (branch `docs/class-agnostic-plan`, `d33d35dd`), which owns the round tooling.
This plan owns the town decision model and its sim mirror, and section 4.4 says which of that plan's town parts it replaces.

## 0. The short version

1. Nothing blocks the redo. Slice **T1 can be dispatched now**. It is about 400 lines, has no co-save, ABI, seat or Harbinger change, and ships real
   behaviour: followers restock in town from their IAUS stock targets with no supply gambit rows and with Sentient AI unchecked, and every town
   number sits in one hot-swapped table (`MFO_Tuning/town.txt`).
2. The town machinery (walks, beats, off-screen simulation, save, inn, temple, smith) is NOT redone. It works and is field-run. The redo replaces
   the DECISIONS that feed it: today they are hand rules in four places (section 1).
3. One table `TownTuning`, one pure scorer, both in a new `native/iaus/TownNeed.h`. It reuses the loot side's readers (`ReadLootInv`,
   `NeedScore`, `RestoreTarget`, `BuffCarryNeed`, `ReadConsumable`) and the potion side's (`CostShare`, `Worth`, the buff type rows). No second reader of anything.
4. Five game slices (T1 to T5) and two sim slices (S-T1, S-T2). No ERND version bump. No new Harbinger ABI.
5. Two decisions for marth (section 7). Neither blocks T1 if the recommended answer of Q1 is taken as the working default.

## 1. What town decides today, and the replacement

### 1.1 Today's code paths (verified on main)

| # | Choice | Today | Where |
|---|---|---|---|
| 1 | Whether to go | Gates (player in a town for `fErrandSettleSec`, no combat, cooldown, one trip per visit), then a trip exists if any stop survives: sell gold >= `iErrandMinSellGold` (100) or carry > 0.8, a supply need with stock evidence, a wish with purse >= `iErrandMinPurse` (200) | `logistics/Errand.cpp:1776 TryStart`, `:1961-1962`, `:2001`. `logistics/ErrandTrip.cpp:254 qualifies`. `Config.h:985-986` |
| 2 | Which shops | Sell rows go to the best payer minus `kCrowdPenalty` 150 per other follower heading there. A need or wish adds the nearest candidate by `dist / 10 + crowd`. At most `kMaxShopStops` 5 | `ErrandTrip.cpp:68`, `:226 pickFor`, `:281 addNearest` (`:286` the score), `Errand_internal.h:174` |
| 3 | Order | Nearest neighbour, stops without a wish first. Smith, temple, inn appended in that order | `ErrandTrip.cpp:346`, `ErrandRest.cpp Rest::Augment` (called `Errand.cpp:2005`) |
| 4 | Sell what | Every inventory row that passes the keep guards (worn, keep set, LotD hold, smith hold, quest, player-given, stolen split), plus obsolete buff potions, plus gems when a sell-gems gambit is on | `logistics/Economy.cpp` sell loop (ends `:1005`), `GemRules.cpp:394 SellGambitActive`, `ErrandShops::ClassifyStolen` |
| 5 | Buy what: supplies | Only the ENABLED supply GAMBIT ROWS (`cond.self_low_*_potion`, `out_of_arrows`, `out_of_bolts`) with the row's N as the target. Default rows give health potions 2 and arrows 10. No row, no buy | `Economy.cpp:1036-1048` |
| 6 | Buy what: which item | The dearest line first until the quota fills | `TradeBridge.cpp:313-318` (`sort ... a.value > b.value`) |
| 7 | Buy what: gear, tomes, materials, food | One best upgrade per slot above the owned baseline, tomes he can learn, temper materials, inn food by `FoodWorth` per gold | `Economy.cpp:304 BuildBuyThresholds`, `TradeBridge.cpp:359-640` |
| 8 | Buy what: buff potions | Nothing. `WorthTable::buffTypeBuyBelow` (10) is read by nobody | `iaus/ConsumableWorth.h:80` |
| 9 | Gold kept | Potions share half the purse, materials half of what is left, food half, a gear or tome buy must leave half | `TradeBridge.cpp:324`, `:360`, `:391`, `:407-410` |
| 10 | Steal or buy | Not connected. Steal follows loot only while he is sneaking, and the buy planner cannot see a steal candidate | `LootNeed.cpp:340-375`, MAP "STEAL FOLLOWS LOOT ... STEAL BEFORE BUY is NOT built" |
| 11 | Inn, temple, smith | Boolean rules: temple when diseased or unblessed today, smith when a worn piece can be tempered, inn last when `bErrandInn` | `ErrandRest.cpp Rest::Augment`, `ErrandSmith.cpp Augment` |

Two facts decide the shape of the redo:
- Rows 5 and 6 are the only places where town reads the gambit table for a decision, and `IausLootOn` (`logistics/LootNeed.cpp:377`) requires
  `a_state.iausCombat` (Sentient AI). The ruling says town is IAUS with Sentient AI unchecked, so town gets its OWN gate that does not read `iausCombat`.
- `Trip::Plan` has five callers (`Errand.cpp:1723`, `:2001`, `ErrandReopen.cpp:374`, `:492`, `:746`). The replacement keeps its signature so all five move together.

### 1.2 The table: `Iaus::TownTuning` (`native/iaus/TownNeed.h`, new, pure, no `RE::` type)

Same contract as `LootNeed.h`: standard headers plus `iaus/LootNeed.h` and `iaus/ConsumableWorth.h`, so `tools/iaus_harness` and `tools/iaus_sim` compile it.
One by-name edit surface `SetTownKnob(TownTuning&, name, value, why)` with a valid range per row, next to the table. File `MFO_Tuning/town.txt`, lines `town.<name>=<v>`.

Scores are in STOP UNITS: 1.0 is what one stop must be worth to be walked to. The first values reproduce today's rules (today's scale was gold: 100 gold = 1 unit).

| Row | First value | Meaning | Searched |
|---|---|---|---|
| `stopThreshold` | 1.0 | a stop is visited when its net score reaches this | yes |
| `sellGoldRef` | 100 | sell gold that scores 1.0 (today `iErrandMinSellGold`). The INI key stays read and seeds this row when the user set it | yes |
| `sellCap` | 4.0 | the most sale gold alone can add to a stop (keeps gold from outvoting a need: the in-game half of the gold fence) | yes |
| `carryKnee` | 0.8 | carry fraction above which carry relief scores (today's 0.8) | yes |
| `carryWeight` | 1.0 | carry relief at a full bag, linear from the knee | yes |
| `needWeight` | 2.5 | a supply need at `NeedScore` 1 (today's 250) | yes |
| `buffNeedWeight` | 1.5 | a buff type under the buy line | yes |
| `wishWeight` | 1.5 | a gear, apparel or tome wish (today's 150) | yes |
| `wishPurseRef` | 200 | purse at which a wish scores in full, linear from 0 (today `iErrandMinPurse`, same INI seeding) | yes |
| `matsWeight` | 2.5 | smithing materials (today "a need in spirit") | yes |
| `walkPer1000` | 1.0 | cost of 1000 units of walk (today `dist / 10` on the gold scale) | yes |
| `crowdPenalty` | 1.5 | per other follower heading to the same chest (today 150) | yes |
| `buyFloor` | 0.2 | a buy line whose worth is below this is not bought (starts equal to `WorthTable::floor`) | yes |
| `stealCover` | 1.0 | how much one known undetectable steal candidate of a kind lowers that kind's buy quota (T4) | yes |
| `innScore`, `templeScore`, `smithScore` | 1.0 each | the rest stops as scored rows (T3). Their triggers stay the world reads of today | no (pass or fail) |
| `maxStops` | 5 | `kMaxShopStops` | no |
| `potionPurseShare`, `matsPurseShare`, `foodPurseShare`, `gearReserveShare` | 0.5 each | RULINGS (marth 10-26 "cap at half"). In the table so there is one place, refused by the search | NEVER |

`buffTypeBuyBelow` 10, `buffTypeReserve` 3, `buffTypeAim` 20 and the `buffRank*` rows stay in `WorthTable` (rulings and the ranked keep already live there). The stock targets
(`healthTarget` 6, `staminaTarget` 4, `magickaTarget` 5, `lockpickTarget`, `soulGemTarget`, `poisonTarget`) stay in `LootTuning`. Town READS them. It never copies them.

TO ADD a town number: a member of `TownTuning` plus its `SetTownKnob` row. TO ADD a thing town buys: one `TownWant` row from the stock reader (below) and, if the
buy planner cannot classify it yet, one `NeedCat` kind appended. TO ADD a stop kind: one `TownStopKind` row with its score function. MAP.md gets these three lines in T1.

### 1.3 The scorer (same header)

Pure inputs, filled by the engine side (`native/logistics/TownPlan.cpp`, new) and by the sim:

```
struct TownWant  { int kind; int have; int target; float need; bool buff; BuffKind bk; int skillAv; };   // one thing he is short of
struct TownShop  { float dist; int crowd; float sellGold; bool stock[kTownKinds]; bool carriesGear, carriesTome, carriesMats; int kind; };
struct TownSelf  { float carryFrac; int purse; std::vector<TownWant> wants; bool wishGear, wishTome, wishMats; };
struct TownStopScore { float sell, carry, need, wish, walk, crowd, net; bool go; };
```

- `TownWants(const LootInv&, const LootTuning&, const WorthTable&)` builds the wants. Restore families: `NeedScore(have, RestoreTarget(...))`. Arrows and bolts:
  `NeedScore(arrows, arrowTarget)` (the target is SwapUp's, already in `LootInv`). Buff types (T2): useful to him (`BuffUseful`), type stock under
  `buffTypeBuyBelow`, room under the weight cap (`BuffAimRoomRanked`). This is the ONE place town derives a need.
- `ScoreStop(shop, self, served, tuning)` = `min(sellGold / sellGoldRef, sellCap)` + carry relief + `needWeight` x the best unserved need he stocks
  + buff + wish x `min(purse / wishPurseRef, 1)` - `walkPer1000` x dist / 1000 - `crowdPenalty` x crowd. `go` = net >= `stopThreshold`.
- `ScoreTrip(shops, self, tuning)` picks stops greedily by net score, re-scoring after each pick with that stop's needs and sell rows marked served, up to
  `maxStops`. A trip exists when at least one stop has `go`. Order: nearest neighbour over the picked stops, wish stops last (kept: PlanBuy's reserve then sees
  what the needs left). T3 adds the inn, temple and smith as rows of the same list.
- `BuyWorth(need, unitPrice, purse, have, restore, WorthTable)` = `Worth(need, CostShare(unitPrice, purse, table, have, restore))`. The item-level judge of T2.
  It is the same worth-the-gold arithmetic the drink side uses, so a potion he would refuse to drink at that price is not bought at that price.

Every verdict prints one `[town]` line with the six terms, as the loot scorer does, so a field log explains a trip without a debugger.

### 1.4 The engine side

- `Town::IausOn(const FollowerState&)` = `g_iausTown && g_iausAvailable && state.mfoEnabled`. It does NOT read `iausCombat`. One definition, in `TownPlan.cpp`.
- Stock comes from `ReadLootInv` (`logistics/LootNeed.cpp:246`, file-local today). T1 exports it through one declaration in `Logistics_internal.h`
  (the cached form, `CachedLootInv`, as `IausStealLootCats` already uses at `:351`). Not a copy.
- `Economy.cpp:1036-1048`: when `Town::IausOn`, the needs vector is `Town::Needs(follower, state)` (wants mapped to `NeedCat` kind and quota = target - have).
  Otherwise the gambit-row loop runs as today. The same switch at the live re-check (`Economy.cpp:1270`, `Errand.cpp:1554 PlanLiveNeeds`), which states it applies "the SAME supply rule".
- `Trip::Plan` keeps its signature and dispatches: IAUS on = the table (T1: today's algorithm reading its numbers from `TownTuning`. T3: `ScoreTrip`), off = today's body untouched.

## 2. Sentient AI off, and the switches

- Town is IAUS for every managed follower, whatever his Sentient AI box says (marth 11-30). Sentient AI still decides combat and the loot rows as today.
  The supply gambit rows keep driving LOOTING when Sentient AI is off. They stop driving town BUYS (see Q1 for the one open point).
- `bIausTown` (`[General]`, INI-only, default ON, `Config::g_iausTown`): OFF = today's hand rules, byte for byte (gambit-row needs, today's `Trip::Plan`, dearest-first buys,
  no buff buying). This is a documented degrade switch for the field cycles, not a fallback: nothing falls back to it on its own. T5 deletes the old path after the field pass.
- Already there and unchanged: `bTownErrands` (master, default ON), `bEconomy`, `bErrandInn`, `bErrandSmith`, `bIausAvailable` (global IAUS gate: OFF also turns IAUS town off),
  `bIausThiefNeedSteal` (gates T4's steal side), `bProximityTrading`.
- A missing or bad `town.txt` leaves the compiled values and logs one line, as the other tuning files do.

## 3. Co-save and Harbinger

**Co-save: no change, ERND stays v2.** The saved errand holds stage, stops and stamps. Orders are never written ("a restored trip has no orders", MAP), so a new way of
choosing stops and lines changes no byte. T3 scores the inn, temple and smith but keeps their existing stop kinds and opcodes. T4's steal is not an errand stop (it is the
existing loot travel), so no opcode is added. If a later slice does want a stop kind, the precedent is an appended string opcode with no version bump (`Serialization.cpp:249 kErrStopKindOps`).
`TownTuning` is session data. The steal ledger of T4 is session data, cleared in `Errand::ClearTransientState`.

**Harbinger: no ask.** T1 to T3 use the claims town already holds (ch.19 travel, ch.12 idle, ch.1 hold, ch.9 offers). T4 as recommended (Q2 option A) steals only while his own sneak
rule already holds the ch.3 stance claim (`apmf/SneakClaims.cpp`), so it adds no engine action. Q2 option B (he goes into sneak on his own for a town steal) would file the same ch.3
claim from a new caller: still no ABI change, but it is a new claim owner and its release paths must be listed in that slice's brief.

## 4. The sim mirror

### 4.1 Minimum honest model (S-T1)

- `tools/iaus_sim` includes `native/iaus/TownNeed.h` and `Logi::Town` (`Logistics.h:288`) calls `TownWants`, `ScoreTrip` and `BuyWorth`. No town rule is retyped in the sim.
  `--town-rule name=v` goes through `SetTownKnob`. Today's fixture stays as `--town v0` for one round so the first report can show old against new on the same seeds.
- The town world is a list of shops, not one vendor: kind (apothecary, smith, general, fletcher, inn), distance, chest gold, stock lines with prices, what it accepts.
  Built-in default: three generic towns (hamlet 1 shop, town 3, city 6) drawn from the sim's own item table, labelled MODEL. No list data.
- The follower enters with the bag the run gave him (CA-4's `RunLab.h` when it lands, the stops lab until then) and leaves with the bag the next fights use.

### 4.2 Vendor data without list data in git (S-T2)

`tools/list_balance/extract_vendors.py` (CA-6, unchanged) reads whatever load order is installed and writes per vendor faction: chest stock with levelled lists resolved to
expected counts, gold, the VEND filter, the town. Output goes OUTSIDE the repo (`/mnt/gaming/modlists/Projects/_simdata/vendors/<list>.json`, path given by `--vendors`).
Git holds the extractor and the schema only. With no `--vendors` the built-in towns run. The game side already resolves everything at run time.

### 4.3 How the round gates (ruling 12-15)

1. **Pass or fail rows, no noise allowance** (town has no oracle for these). A candidate table that breaks one is refused:
   crimes 0. Locked or off-limits door attempts 0. Gems sold 0. Worn, held, LotD-held, smith-held and player-given items sold 0. A buff type bought only while its stock is under 10.
   Potion spend within `potionPurseShare` of the trip purse, and the other three ruling caps. Purse never negative. No trip with no work. A need left unserved only when no shop shows stock.
   Trip inside its game-minute cap. With `--vendors`, the same rows on the real vendors.
2. **Oracle rows, where the oracle exists.** The town oracle (CA-5's `town` stage, now a tuning stage) tries at each visit: trip or no trip, each stop in or out, each sell and buy
   line both ways, by replaying the rest of the run. Unlimited tries, bound to what the follower may do. The searched rows of 1.2 are kept only when they close the gap to the oracle's run value on held-out places.
3. **Gold.** Run value at today's rate (`Logi::GoldJ`: gold at the rate it buys the best potion). Fence: a winner must also not lose with the gold term left out. Both values are printed per seed.
4. **Anything else** is judged against its own baseline inside the round (same binary, same seeds, paired). Never against an older table or an older run.
5. The four ruling caps and the three buff rulings are on the driver's `TOWN_NOT_SEARCHED` list. A test holds that every `TownTuning` row is either searched by exactly one round or on that list.

### 4.4 What changes in the class-agnostic plan

- CA-4: build `RunLab.h` as written. Do NOT build its `TownRules` table in `Logistics.h`: `TownTuning` replaces it (S-T1). If CA-4 is coded before T1 merges, it leaves the town numbers alone.
- CA-5: `rounds/town-report.json` becomes `rounds/town.json`, a tuning round with the gates of 4.3, as soon as S-T1 is in. The report mode stays as its first stage.
- CA-6: unchanged (extract, `calib_town.py`), except the mirror reads vendors through the S-T1 shop list.
- That plan's Q2 is settled by this one: the town table exists after T1, so there is no "tune four loose numbers now" option to weigh.

## 5. Slices

Authors and reviewers per the 11-24 ruling: a fresh Opus codes, another Opus reviews. Every slice: new mechanism files as named, no split of an existing file
(`Errand.cpp` is 3025 lines: nothing new goes into it beyond the call-site lines listed), disk log under `_agentlogs/mfo/`, local MSVC build green on the final SHA, MAP.md updated in the slice.

| Slice | What ships | Files | Size | Tier, review | Depends on |
|---|---|---|---|---|---|
| **T1** | The table, `town.txt`, the IAUS town gate, needs from stock. Town buys restores and ammo to the IAUS targets with no gambit rows and with Sentient AI off. `Trip::Plan`'s five numbers read from the table | NEW `iaus/TownNeed.h` (table, knobs, `TownWants`), NEW `logistics/TownPlan.cpp` (`IausOn`, `Needs`). Edits: `Economy.cpp:1036-1048` and `:1270`, `ErrandTrip.cpp` (five constants to table reads), `Logistics_internal.h` (two declarations), `iaus/TuningFile.cpp` (one kind), `Config.h/.cpp` (`bIausTown`), `out/SKSE/Plugins/MFO_Tuning/town.txt`, harness rows, 2 self-tests, MAP, INI-REFERENCE | ~400 | New mechanism: Opus codes, Opus full review | none |
| **T2** | Buying by worth. Supply lines ranked by `BuyWorth`, a line under `buyFloor` skipped. Buff potions bought (useful type, under 10, ranked, weight cap) | `TradeBridge.h` (`NeedCat::kPotBuff` APPENDED, the order carries value copies of the three tables and his `LootInv`), `TradeBridge.cpp` (`ClassifyBuy`, the supply pass), `TownNeed.h` (`BuyWorth`, buff wants), `TownPlan.cpp`, `ErrandTrip.cpp` (`StockNow` for the new kind), 2 self-tests | ~450 | Tier A (a second thread reads tuning data): Opus codes, Opus full review | T1 |
| **T3** | One trip scorer. `ScoreTrip` replaces the hand partition (go or no go, membership, crowd, walk, order). Inn, temple, smith as scored rows. Gems leave the sell rows under IAUS town (ruling 11-30) | `TownNeed.h` (`ScoreStop`, `ScoreTrip`), NEW `logistics/TownTrip.cpp` (fills `TownShop` from `Cand` and `ErrandPlanned`, builds the stops), `ErrandTrip.cpp` (dispatch only), `ErrandRest.cpp` and `ErrandSmith.cpp` (their Augment asks the scorer), `Economy.cpp` (gem rows), 2 self-tests | ~550 | New mechanism: Opus codes, Opus full review | T1. S-T1 report first if it is ready (not a blocker) |
| **T4** | Steal before buy. A session ledger of steal candidates whose crime check said Take, per follower and kind. A kind's buy quota drops by `stealCover` per candidate. Thief line only, tier gate as loot | NEW `logistics/StealLedger.cpp/.h`, `LootScan.cpp` (one write where `IausNeedStealWants` accepts), `TownPlan.cpp` (one read), 2 self-tests | ~350 | New mechanism, crime-adjacent: Opus codes, Opus full review | T2, Q2 |
| **T5** | Remove the old path after the field pass: the gambit-row needs loop, the old `Trip::Plan` body, `bIausTown`. Drain the town rows of REVIEW-BACKLOG that the redo made moot (list them, do not silently drop) | `Economy.cpp`, `ErrandTrip.cpp`, `Config.*`, docs | ~-300 | B: Opus codes, Opus one pass | T1 to T3 field-passed |
| **S-T1** | Sim mirror on the shared header, shop list, built-in towns, pass or fail rows, `--town-rule`, `--town v0` | `tools/iaus_sim/Logistics.h`, NEW `tools/iaus_sim/TownLab.h`, `sim.cpp`, cli tests | ~450 | Sim: Opus codes, Opus full review | T1 merged. One agent in the sim tree at a time (S5-F, CA-3, CA-4 queue there) |
| **S-T2** | `--vendors` extract reader, the town oracle as a tuning stage, `rounds/town.json`, `TOWN_NOT_SEARCHED` | `TownLab.h`, `tune_driver.py`, tests, `tools/list_balance/extract_vendors.py` (Sonnet) | ~500 | Opus codes, Opus full review | S-T1, CA-5, CA-6 |

Order: T1 now. Then T2 and S-T1 side by side (different trees). Then T3, T4, S-T2. The release needs a completed town round (S-T2) per the tuning-round ruling. T1 to T3 reach the Deck as soon as each is merged.

### 5.1 T1 in detail (the coder starts here)

1. `native/iaus/TownNeed.h`: `TownTuning` (all rows of 1.2, including the ones later slices read, so the file format is stable from day one), `DefaultTownTuning()`,
   `SetTownKnob`, `TownWant`, `TownWants` for the restore families and ammo. Pure. Static asserts as `LootNeed.h` has.
2. `iaus/TuningFile.cpp`: a `Kind::Town` file `town` beside `looting` (`:283`, `:370`), prefix `town.`. Lines for other files are refused with the existing "belongs in" message (`:178`).
   The table instance lives where `DefaultLootTuning`'s live copy does. Worker is its only reader in T1.
3. `logistics/TownPlan.cpp`: `Town::IausOn`, `Town::Needs` (stock through the exported cached `ReadLootInv`, targets through `RestoreTarget` and `LootInv::arrowTarget/boltTarget`,
   quota = target - have, one `[town] <id> wants: ...` line per plan). Verify before use that `ReadLootInv` and `SpellBook::GateFor(fid, false)` give a sound answer for a follower
   whose `iausCombat` is false (they are called today only under `IausLootOn`). If either depends on IAUS combat state, STOP and report.
4. `Economy.cpp`: the switch at the needs block and at the live re-check. `ErrandTrip.cpp`: `kCrowdPenalty`, the 0.8, the `/ 10.0f`, `kMaxShopStops` uses and the two `Inputs`
   thresholds read `TownTuning` when IAUS town is on (`needWeight` and `wishWeight` are not read yet: today's Plan has no such terms). The INI values seed `sellGoldRef` and `wishPurseRef`
   only when the user changed them from the defaults.
5. `bIausTown` in `Config.h/.cpp`, `Docs/INI-REFERENCE.md`, shipped `MFO.ini`. Shipped `town.txt` with the header format of `looting.txt`.
6. Harness (`tools/iaus_harness`): `TownWants` rows (short, at target, over target, a non-caster wants no magicka, a follower with no bow wants no arrows), every knob name round-trips through `SetTownKnob`, out-of-range refused.

**Acceptance of T1.** (a) `bIausTown=0`: `[errand]` TRIP PLAN lines and `[econ] plan needs` lines identical to main on a replayed plan (the coder shows this with the DEV seam below on both builds).
(b) IAUS on, a follower with NO supply rows and Sentient AI off, 0 health potions: the plan names a health need of `healthTarget`. (c) Editing `town.txt` changes the next plan with no restart.
(d) No file outside the list touched. `git diff --stat` matches the row above. (e) Harness green, local build green.

### 5.2 Self-tests (Docs/SELFTEST.md 8.1)

Exclusive mode returns from `ServiceFollower` before errands, and no test may need a town, a vendor or a named follower. So town tests judge the DECISION through a dev seam and never walk:
`Errand::DevPlanTown(follower, const std::vector<DevShop>&, DevPlanOut&)` (inside `#ifdef MFO_DEV_SELFTEST`, `TownPlan.cpp`). It runs the real needs reader on his real
inventory and the real planner over SYNTHETIC shops the test supplies, and returns the plan. All are `Register(Peaceful({ ... }))`, say "out of combat" in `needs`, timeout 60 s,
read only form data and his inventory on the worker, and give `onTimeout` a meaning (FAIL only when the seam ran and returned no verdict).

| Slice | Test | Fixture (all self-supplied) | PASS |
|---|---|---|---|
| T1 | `town.needs_from_stock` | the seam takes a stock override for the test (health potions read as 0), his inventory and his supply rows untouched | the wants name health with target = the table's, with `iausCombat` false |
| T1 | `town.table_hot_values` | none | every `TownTuning` row reads back the shipped `town.txt` value (proves the file loaded on this install) |
| T2 | `town.buy_by_worth` | a synthetic shop with a cheap and an overpriced health potion (Skyrim.esm forms, prices set in the fixture, never read from the list) | the cheap line is planned, the overpriced one is skipped under `buyFloor` |
| T2 | `town.buff_under_ten` | given 4 then 10 Potions of Resist Fire (the form `buffpotion.*` already uses), a synthetic shop that stocks it | a buy quota at 4, none at 10. BLOCKED when the kind is not useful to his class |
| T3 | `town.trip_go_no_go` | synthetic shops: one worth 0.5 units, then one worth 2 | no trip, then a one-stop trip. The six terms in the verdict add up |
| T3 | `town.no_gem_sale` | one loose gem lent to him | no sell row names it |
| T4 | `town.steal_covers_buy` | a ledger entry injected through the dev seam for health potions | the health buy quota drops by the cover. With `bIausThiefNeedSteal=0` it does not |
| T4 | `town.steal_never_locked` | a synthetic candidate behind a locked door flag | never enters the ledger |

The walk, the beats and the real trade are already field-run and keep their manual line (`t2.manual_theft_field` style). No new manual step is asked of marth: he boots and loads.

## 6. Traps, conflicts, acceptance

1. **The tables are worker-owned** (`TuningFile.h`: the pump worker is the only reader, the swap is in place with no lock). `PlanBuy` runs on the Papyrus VM thread. T2 must put VALUE COPIES of
   `TownTuning`, `WorthTable`, `LootTuning` and his `LootInv` into the order on the worker. Any direct table read from `TradeBridge.cpp` is a data race. This is why T2 is tier A.
2. **`ReadConsumable` on the VM thread** (T2 classifies vendor potions). Verify `ReadConsumableImpl` (`LootNeed.cpp:128`) and what it calls (`PotionRestores`, `ConsumableBuffs`, the catalog)
   touch only immutable form data and no worker cache. If not, classify on the worker is impossible (the stock is only known on the VM side), so STOP and report.
3. **Two readers.** Never copy a stock target or a buff rule into `TownTuning`. Never count potions in `TownPlan.cpp` with `CountPotions` when IAUS town is on: the stock is `LootInv`'s.
   The one exception is the old path under `bIausTown=0`, which is deleted in T5.
4. **Targets jump.** Default rows asked for 2 health potions. The table asks for 6, plus stamina and magicka. First trips after T1 spend more. The half-purse cap bounds it and
   the `[trade] potion cap` line shows it. Say so in the release notes. See Q1.
5. **TradeBridge is script-compat.** The 10 natives and `MFO_Trade.psc` do not change. `NeedCat` is append-only (`kPotBuff` goes after `kSmithMaterial`). `kindLines` pools kinds above bolts in slot 5:
   `StockNow` must not index past it for the new kind.
6. **Off-screen errands** replay the order built at plan time (`ErrandSim.cpp`). The order must be complete when the follower unloads: the table copies of trap 1 make that true.
   A restored trip has no orders and drops its later stops, as today. Nothing in the redo may plan from the load callback.
7. **Dismissed, told to wait, combat, player leaves town.** All handled in `Errand::Sweep` and untouched. T4's ledger must be dropped on the same exits (`ClearTransientState`, dismissal),
   or a stale candidate keeps suppressing a buy. A ledger entry also expires (size the expiry from the loot scan's real cadence, principle 9) and is re-checked with `Steal::Check` before it counts.
8. **Crimes.** T4 never weakens a gate: sneaking, `Steal::LooseBarred`, `Steal::Check` at arrival, `Steal::CheckNow` at the write, `TheftGate::PickupCrime` stay as they are. The ledger only
   records what those gates already passed. A `Pending` verdict is not a candidate. Coin, valuables and jewellery stay T3+ (`kStealMinTier`). A failed steal never becomes a retry loop:
   the buy quota returns on the next plan.
9. **Locked doors.** `ErrandRest.cpp DoorLocked` and `TownWalkBarredByLock` already bar locked and off-limits doors for walks. `ScoreTrip` (T3) must take its shops only from `BuildCatalog`'s
   output, which applied those bars and the open-hours gate. A shop the scorer invents or re-admits is the 11-02 bounty again.
10. **Fence and stolen split.** `ErrandShops::FenceGate` and `ClassifyStolen` stay the readers. The scorer sees a fence's sell gold only for all-stolen rows, as today.
11. **Crowd and walking budget.** `kMaxWalking` 4 and the per-chest in-flight guard stay. `crowdPenalty` only steers.
12. **Reopen and missed-buy watch** (`ErrandReopen.cpp`) call `Trip::Plan` three times and read `needKinds`. They move with the dispatcher. Its `minUnit` fallbacks read `g_errandMinPurse` (`:669`, `Errand.cpp:1601`): switch them to the table in T3, not T1.
13. **Open backlog on this code.** Read before editing: MFO-B316 to B319, B349 to B358, B360 to B363 (`Docs/REVIEW-BACKLOG.md`), cross-referenced from MAP's errand entries.
14. **Scope.** The gem pouch (1dfcuabfn5h), pickpocketing and a mid-dungeon sell run are NOT in this redo. T3 only stops listing gems for sale.

**Acceptance of the redo as a whole.** The eight self-tests PASS on the Deck build. One town visit in a field log shows `[town]` verdict lines for every follower, a buff buy under 10,
zero bounty, zero BLOCKED walks at locked doors. The town round (S-T2) passes every pass or fail row and its oracle and gold gates. `bIausTown` and the old path are gone (T5).

## 7. Decisions for marth

**Q1. With Sentient AI off, a user's supply rows ("keep N health potions") no longer set what town buys. What happens to the N he typed?**
- A (recommended): town ignores the rows. Everyone restocks to the IAUS targets (6 health, 4 stamina, 5 magicka for casters, his ammo target). One rule, the one the sim tunes. The rows still drive looting when Sentient AI is off.
- B: with Sentient AI off, an enabled supply row's N replaces the table target for that kind. Town is still IAUS scored, the user keeps a dial. Costs a second source for a target.
- C: A, plus one MCM slider "town restock" (percent of the targets) for people who want fewer buys.

**Q2. Steal before buy in town: when does a thief actually steal there?**
- A (recommended): only while his own sneak rule already has him sneaking. A needed item he can take unseen lowers what he buys. No new engine action. In practice town steals are rare until the stealth work.
- B: on a town trip a thief-line follower goes into sneak on his own at a stop when a known safe candidate of a needed kind is in that cell, takes it, stands up, then buys the rest. More stealing, a new sneak claim owner in town, more field risk.
- C: leave steal before buy out of the redo and do it with pickpocketing in the stealing round.

## 8. Not verified

- That `ReadLootInv` and `SpellBook::GateFor(fid, false)` are sound for a follower with `iausCombat` false (T1 step 3 checks, STOP if not).
- The thread-safety of `ReadConsumableImpl`'s callees on the VM thread (trap 2).
- Where the live `LootTuning` instance sits in `TuningFile.cpp` beyond the two lines read (`:283`, `:370`). The coder places `TownTuning` beside it.
- Line numbers drift: every `file:line` above was read on `88fa88d3`.
