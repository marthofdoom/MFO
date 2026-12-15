# Class-agnostic tuning rounds: worth, T1 base, loot, logistics, town (and the stealing seam)

Fable plan, 2026-12-15, against main `88fa88d3`. Ruling 11-24: Fable plans, a fresh Opus codes, another Opus reviews.
marth 2026-12-15: "Id like to get the class agnostic work done for iaus asap" and "but looting also has significant class agnostic
choices, the logistics runs, and town for the most part(stealing will have its own i suppose)".

Earlier plans this stands on: `_agentlogs/mfo/sim-plan-1130.md` (S3 delineated rounds), `Docs/research/2026-11/s5-plan.md`,
`Docs/research/2026-12/train-world-plan.md`, `Docs/research/2026-11/iaus-sim-v4.md` 14, 25, 26. Everything marked VERIFIED was read in
the code at `88fa88d3`. Everything marked ESTIMATE is not measured. Nothing here was run.

## 0. The short version

1. **None of S3 is built.** No live table, no manifests, no `--round`. The driver still gates every value against `[]`, the compiled
   defaults (`tune_driver.py:1977`), while releases ship `out/SKSE/Plugins/MFO_Tuning` (the 11-18 class rows, `worth.ratioCap=4.0`,
   `worth.pressureFull=2.0`) and both test lists run the rejudge table of 12-01 (52 values). So today a round is tuned on a table no
   game runs. That is the one thing every class-agnostic round needs fixed first.
2. **The class-agnostic rounds do not need the scoped joint.** A worth value and a T1 row move every cell, which is today's joint
   (all cells, three configs). A loot value moves no fight (`Tune().loot` is read by `Loot.h` and `Logistics.h` only, VERIFIED), so it
   gates in the loot world alone. The scoped joint is T2 work and leaves the critical path.
3. **Slice CA-1 is Python only** (live table as the anchor, the shared tuning files written from it, manifests, a revalidate round).
   It conflicts with nothing S5-F edits. **The first round is `revalidate` then `worth`, and it starts the hour CA-1 merges.** It does not
   wait for S5-F: every class-agnostic round is road-off, S5-F owes byte-identical road-off baselines, and S1a's verified reuse carries
   results across a binary of equal behaviour.
4. `loot` follows `worth` the same day (CA-2, Python). `t1-base` waits for one C++ slice, CA-3 (the cause-split card reader, S2b), because
   the `ranged` card still gates raw contact and marth ruled "Chosen contact only".
5. **Logistics** is honest only on a new run lab (episodes chained through real places with one bag, CA-4), not on the stops lab, which
   is a hand-made fixture with no held-out places. **Town cannot ship a tuned value yet**: the game has no town table and no town scorer
   (rules, rulings and two INI keys), and the lab's town is a fixture with no vendor extract. The plan builds the town DIAGNOSTIC now and
   leaves the tuning round to the town redo (decision Q2).
6. Desktop time for worth, loot, T1 base and logistics together: about 25 hours in five pieces with the revalidation (section 3), each shipping alone.

## 1. Inventory

| Area | Game values (class-agnostic) | Sim today | Missing | The round's gate (who the delta can move) |
|---|---|---|---|---|
| **Potion worth** | `WorthTable`, `native/iaus/ConsumableWorth.h:25`. File `potions.txt` (`TuningFile.h`). Knob map `tools/iaus_sim/Tune.h:69 kWorthKnobs` | Modelled. `stage_worth` (`tune_driver.py:3324`), 17 knobs `WORTH_KNOBS` (`:3208`), needs `--consumables on`. Under `--followup` the kits are any-class and U is marth's order | Anchor on what ships. A writer for `potions.txt`. Nothing in C++ | Every fight reads it: `judge("beta1")` plus the joint on all 15 cells x 3 configs x 4 worlds. Unchanged rule |
| **T1 base** | The `ClassCurves` rows of melee, ranged, mage and the three tree-OFF cells (melee-off, ranged-off, mage-off: the followers with no class at all). Files `<class>.txt` | Modelled. `stage_classes` searches T1 first (`:1857`), `T1` at `:160` | Anchor. The cause-split card (S2b, not on main: `rejudge/t1t2-1125` holds it). Without it the `ranged` card gates raw `contact%`, which failed the 11-25 joint and which marth replaced | T1 rows are everyone's companions: the joint on all cells, each T1 value left out in turn. Unchanged rule |
| **Shared scalars** | `Tuning` globals, `shared.txt`. `GLOBALS` (`:2144`) | `stage_globals` confirms earlier winners. `stage_consts` | Anchor, a writer for `shared.txt` | All cells. Cheap round after T1 base |
| **Loot (what to take)** | `LootTuning`, `native/iaus/LootNeed.h:117`. File `looting.txt`. One scorer `ScoreLootKind` / `ScoreConsumable` (`LootNeed.h:480`) used by `logistics/LootNeed.cpp` | Modelled in the fight's own place: `Loot.h`, `LootLab.h`, `stage_loot_episodes` (`:3526`), 16 rows `LOOT_KNOBS` (`:3229`) + the batch hold. Gates on train and held-out places (E1 closed P2 and P3) | Anchor, a writer for `looting.txt`. Held-out check on ONE set only (`--loot-places` takes one). The loot-side `WorthTable` rows (`worth.buffTypeWeightShare`, seven `worth.buffRank*`) are searched by nobody (`WORTH_NOT_SEARCHED`, `:3217`) | No fight reads `LootTuning`: the loot gate rows (`LootLab.h kLootBounds`) and the held-out value, paired per seed, on every set. No combat joint |
| **Logistics (the dungeon run)** | The same `LootTuning`, its stock and carry rows (`healthTarget`, `staminaTarget`, `magickaTarget`, `resistTarget`, `fortifyTarget`, `roomKnee`, `saleGoldPerWeight`, `saleWeight`) and the buff weight share | The stops lab (`Logistics.h`, `--logistics`): 8 abstract stops then the town. Its stage (`:3160`) is a 3 second report. Its IAUS arm (`--loot-world stops`) keeps nothing: no held-out places (driver P3), refused on a list | A run through REAL places with one bag (section 4, CA-4). In one episode the bag never fills, so the carry rows have no signal there | The run value on held-out places of every set, the loot gate rows, and the episode loot round's value not worse (a fence). No combat joint |
| **Town** | NOT a table. `Config.h:985-986` (`iErrandMinSellGold` 100, `iErrandMinPurse` 200, user INI), `ErrandTrip.cpp:68` (`kCrowdPenalty` 150), `:254` (carry over 0.8), `:286` (distance / 10). The half-purse caps of `TradeBridge.cpp:324, 360, 391` and `buffTypeBuyBelow` are marth's rulings, never knobs. The town redo (fully IAUS, ClickUp 1dfcuabd3m2) is not designed | `Logistics.h:288 Town()` mirrors today's trigger, buy-first and sell on a hand-made vendor (`kVendorGold` 750, `kSpeech` 15, `kCarryCap` 300, `:112-118`). The oracle may make a sell run | A table and a pure scorer in the game. A vendor extract. A field calibration. See 4.3 | Diagnostic only until the redo. Then: run value on held-out places, the loot gate rows, zero crimes |
| **Stealing (seam only)** | `LootTuning` steal rows, `LootNeed.h:151` (`stealNeedMin`, `stealRiskWeight`, `stealBountyPerGold`, `stealBountyRef`). `ScoreStealNeed` (`:611`). Tier gate for coin and valuables (T3+ thieving classes) | `StealLab.h` compares the witness pre-check with the engine's detection. Loot scenario `thief`. The four rows are in `LOOT_NOT_SEARCHED` (`:3245`): an ordinary episode holds nothing owned | Owned sources and witnesses in the place draw. Its own round, class-bound in part | Hard rows first: crimes 0, detected takes 0. Then the loot value. Section 4.4 |
| Not in any round | `GemTuning` (`iaus/GemWorth.h:57`), `GrantTuning` (`iaus/SkillGrant.h:101`) | No lab reads either | A lab each. Out of scope here, named so nobody assumes they are tuned | |

## 2. S3 against current main

| S3 piece (sim-plan-1130) | State on main | In this plan |
|---|---|---|
| 1. Live table, the anchor of every round | NOT built. `final_curves()` (`:1907`) reads one summary. "shipped" is `[]` | CA-1, by a simpler road than S3 wrote (2.1) |
| 2. Round manifest, `run_round.py --round` | NOT built | CA-1 |
| 3. Scoped joint | NOT built | CA-7. Not needed by any class-agnostic round |
| 4. Ship per round, rollback | NOT built. `gen_class_files.py` writes class files only and lists shared values as "the coordinator's" (`:217`) | CA-1 |
| 5. Revalidate | NOT built | CA-1 (it is the first round) |
| S1a (store, verified reuse, gap rule) | MERGED `e0bd197e` | used |
| S1b (memos, step rate, lean rollouts, flags) | NOT merged, NOT reviewed. `feat/sim-s1b` `50a46592` plus uncommitted memo work in `_tuning/wt-sim-s1b` | section 5 |
| S2b (cause-split card reader on main) | NOT built | CA-3 |
| S5-E1 (driver P2, P3, P4, loot keys) | MERGED | used |
| `--followup` (U in marth's order, any-class kits) | MERGED. The follow-up round itself never ran | every round below runs under it |
| P1 (lab book is not the game's book) | Closed in code: `Data.h:557, 566` call native `Prune::IsWallShape` / `StaticDrop` (`REVIEW-BACKLOG.md:3832`). Not re-run here | CA-3's coder confirms with the caster cells' books before `t1-base` |

### 2.1 The live table as the anchor: one choke point

S3 wrote "`final_curves()` reads live + the round's accepted values" and a rename of every "shipped". There is a smaller correct road.
Every simulator command already runs through one wrapper script (`tune_driver.py:4207-4219`: `exec <bin> <flags> "$@"`), its text is
hashed into every key, and the held-out wrapper already relies on "the LAST of a repeated switch stands". VERIFIED: `--curve` is a vector
applied in order (`sim.cpp:1040`, `RealClasses.cpp:75`), `--set` is concatenated and applied in order (`sim.cpp:1041`, `Tune.h:165`).

So: `--live <table.json>` appends the live table's COMBAT values (`--curve` per class row, one `--set` for `t.* w.* aw.* c.* sw.*` and
the fight-read `worth.*`) to both wrappers. Both arms of every comparison then start from live, a candidate given later on the command
line overrides it, `[]` means "live" at every site without touching the sites, and the live table is in every cache key by construction.
The round's accepted values are a DELTA. The class card's "start table" becomes live, which is what the rule means.

The LOOT-side values (`loot.*` and the loot-side `worth.buff*` rows) are NOT put in the wrapper. They are prepended as their own `--set`
on the four loot command sites only (`sim_cmd` `epi:` and `logi:` branches `:453-457`, `loot_report` `:3428`, `:3457`) and hashed into
the `epi:` key (`key_of` `:388-391`). So shipping a loot value never moves a combat key or a potion-worth stamp.

### 2.2 Round manifests, in order of need

`tools/iaus_sim/rounds/<name>.json`: `name`, `area`, `driver_args`, `needs` (rounds that must be in the live table's history), `ships`
(which files may change), `gate` (one sentence, printed at start), `knobs` (the driver table it searches). `run_round.py --round <name>`
expands it and adds `--live`. Adding or reordering a round is editing a manifest.

| # | Round | `driver_args` (all with `--followup --cells 15`) | Needs | Ships |
|---|---|---|---|---|
| 0 | `revalidate` | `--revalidate --stages prep,joint,summary --worlds builtin,LoreRim,Tuxborn,Vanilla` | the seed (Q1) | nothing. It stamps the seed as gated under today's binary and U, or names the cells that fail |
| 1 | `worth` | `--stages prep,worth,joint,recalib,summary --worlds <all four>` | 0 | `potions.txt` |
| 2 | `loot` | `--stages prep,loot,summary --worlds builtin --loot-places Tuxborn,LoreRim,Vanilla` | 1 | `looting.txt`, the loot-side rows of `potions.txt` |
| 3 | `t1-base` | `--classes melee,ranged,mage,melee-off,ranged-off,mage-off --stages prep,classes,edge,follow,joint,recalib,summary --worlds <all four>` | 1, CA-3 in the binary | six class files |
| 4 | `globals` | `--stages prep,globals,consts,joint,summary --worlds <all four>` | 3 | `shared.txt` |
| 5 | `logistics` | `--stages prep,logistics,summary --worlds builtin --loot-places <three sets> --loot-run 8` | 2, CA-4 in the binary | `looting.txt` |
| 6 | `town-report` | `--stages prep,town,summary`, same places | 5 | nothing (diagnostic) |
| later | `steal`, `town` | section 4.3, 4.4 | | |

`t1-base` keeps `follow` (marth 11-17: "The tuning then follows the Oracle as its guide") and leaves `gap` out: the gap stage is a
diagnostic and was 62 of the last round's 105 hours. `--classes` scopes the search only, the joint still grades all cells (`cells()`, `:1054`).

## 3. Cost

MEASURED, round `t1t2-1125` (`_tuning/t1t2-1125/progress.log`), 15 cells, 4 worlds, the 5800X: prep 4,385 s, worth 7,451 s, joint 2,952 s
(5,378 s when recalib had moved the table), recalib 3,791 s, loot 1,724 s, classes 53,374 s, edge 2,544 s, follow 51,501 s, globals
4,534 s, consts 773 s. MEASURED (iaus-sim-v4 25.4): a follow-up J run costs 0.99 of the old one. MEASURED (14.8): a loot episode is
about 10 ms of one thread on Tuxborn's library.

| Round | Desktop wall | Basis |
|---|---|---|
| `revalidate` | about 2.5 h | prep 1.2 h + one joint 0.8 to 1.5 h. MEASURED parts |
| `worth` | 4 to 5.5 h | worth 2.1 + joint 0.8 + recalib 1.05 + a second joint up to 1.5. Prep is served (same live table). MEASURED parts |
| `loot` | about 1 h | prep for the built-in world only (ESTIMATE 0.3 h, the wrapper moved when worth shipped) + loot 0.5 h MEASURED + two more held-out sets (ESTIMATE 0.2 h) |
| `t1-base` | about 15 h (11 to 20) | ESTIMATE: 6 of 15 cells of classes (5.9 h) and of follow (5.7 h), edge 0.3, prep 1.2, joint and recalib 2.5. The per-cell split of the old round was not read |
| `globals` | about 3 h | globals 1.26 + consts 0.2 + joint 0.8 to 1.5. MEASURED parts |
| `logistics` | under 1 h | ESTIMATE from 10 ms an episode, 8 episodes a run |
| `town-report` | minutes | ESTIMATE |

Each ship of a COMBAT value moves the wrapper, so the next round pays prep again (1.2 h for four worlds). A later cut, not on this road:
key the potion-worth stamp on the behaviour id.

**THE ORACLE GATE'S COST (added in the CA-1 fix round; the table above does NOT include it). ESTIMATE, not measured** (the reviewer's
figures, review of 49baf7d5 F4; the smoke run's 49 min joint cannot separate the gate's share): a gated joint plays 15 cells x 4 worlds x
6 seeds (`follow_seeds`) x 2 tables = 720 gap runs x 5 fights (gap_nat 4 + gap_scen 1) = 3,600 oracle fights. At iaus-sim-v4's measured
per-fight figures with the cuts (about 140 CPU s a caster fight, about 40 for the others; 6 of the 15 cells are casters): about 200k + 86k
CPU s = about 80 CPU h, about 5 h of wall on 16 threads at full use (longer at idle priority or in the VM). The base arm replays from the
store only while the wrapper is unchanged, and every combat ship moves the wrapper; a worth round whose recalib moves the table plays the
gate's b arm again. So, ESTIMATED with the gate:

| Round | Without the gate (above) | With the oracle gate (ESTIMATE) |
|---|---|---|
| `revalidate` | about 2.5 h | about 7 to 8 h |
| `worth` | 4 to 5.5 h | about 9 to 13 h |
| `base-off`, `globals` | as above | plus about 5 h each (one gated joint) |
| `loot` | about 1 h | unchanged (no oracle, no gate) |

Measure it on the first real round (the joint's log line times the `stages.joint.oracle` pass) and replace this estimate.

## 4. Slices

Two build trees, so two agents at most: the driver tree (Python) and the sim tree (C++, S5-F's until it merges). One agent per tree, serial inside it.

| Slice | What | Files | Size (ESTIMATE) | Tier, author, review | Depends on |
|---|---|---|---|---|---|
| **CA-1** | Live table as anchor, shared files written, manifests, `revalidate` | `tools/iaus_sim/live/table.py` (new), `tune_driver.py`, `live/run_round.py`, `live/gen_class_files.py` (one call), `rounds/{revalidate,worth,loot,t1-base,globals}.json` (new), `test_tune_driver.py`, `live/test_live.py`, `live/README.md`, `iaus-sim-v4.md` 27, `MAP.md` | 450 + 250 tests | Sim rule, no C++. Opus codes, Opus full review. Named question: "can a value reach the live table or a file ungated, or gated on another base than the one it ships onto" | main. **Starts now** |
| **CA-2** | Loot round ready: held-out on several sets, the loot-side worth rows searched | `tune_driver.py`, `test_tune_driver.py`, `rounds/loot.json` | 150 + 100 tests | Opus codes, Opus ONE pass | CA-1 |
| **CA-3** | S2b: the cause-split card reader on main | port of `rejudge/t1t2-1125` (`ContactCause.h` to `native/iaus/`, `CauseTally.h`, `World.h`, `sim.cpp`, `Playstyles.h` band rows, `tune_driver.py load_cards`), backlog F3 to F8 of `_agentlogs/mfo/review-s2a.md` | 500 | Pure logic, no DLL caller. Opus codes, Opus full review | S5-F merged (same tree) |
| **CA-4** | The run lab and the town table | `tools/iaus_sim/RunLab.h` (new), `LootCli.h`, `sim.cpp`, `Logistics.h` (numbers into one `TownRules` table, behaviour unchanged) | 450 | Opus codes, Opus full review | CA-3 merged (same tree) |
| **CA-5** | Driver: `logistics` on runs, the `town` report stage, their manifests | `tune_driver.py`, tests, `rounds/{logistics,town-report}.json` | 250 + 100 tests | Opus codes, Opus ONE pass | CA-2, CA-4 |
| **CA-6** | Vendor extract, the town mirror reading it, `calib_town.py` | `tools/list_balance/extract_vendors.py` (new, Sonnet, output outside git), `Logistics.h`, `calib_town.py` (new) | 400 | Sonnet for the extractor, Opus for the lab. Opus review | Q2, CA-4 |
| **CA-7** | The rest of S3: scoped joint, per-cell lock, T2 manifests | `tune_driver.py`, `live/*`, `rounds/t2-*.json` | as S3 | Opus codes, Opus full review | CA-1. Before the first T2 round, not before |

Sequence. Driver tree: CA-1, CA-2, then CA-7 or CA-5 whichever is unblocked. Sim tree: S5-F (running), CA-3, the S1b merge (section 5), CA-4, CA-6.

**First round: `revalidate`, then `worth`. Earliest start: when CA-1 merges.** If CA-1 is dispatched today that is 12-16 (one author
session, one review, one fix round). `worth` ships about 7 desktop hours later, `loot` the same day once CA-2 is in.

No-regret job for today, a chore agent, no code: the follow-up path has never run at size. Run
`live/run_round.py --out _tuning/rounds/preflight-followup -- --followup --smoke --stages prep,worth,joint,recalib,loot,summary --loot-places Tuxborn`
at idle priority and report any refusal. Its numbers are not results.

### 4.1 CA-1 in detail (the coder starts here)

**`live/table.py`** (standard library only).
- File: `<tuning root>/live/table.json`, default `_tuning/live/table.json`. Schema: `version`, `utility` ("team"), `rows` (one per knob,
  the text left of `=`): `knob`, `value`, `file` (`<class>` / `shared` / `potions` / `looting`), `round`, `date`, `evidence` (the round's
  summary sha and out dir), and `history` (one entry per applied round: its name, id, base sha, the rows it replaced with their old values).
- `seed(dir)`: parse an `MFO_Tuning` folder (non-comment lines. The file name gives the kind). `load`, `sha(table)` (of the canonical rows only).
- `combat_args(table)` returns (curves, sets). `loot_sets(table)` returns the string. ONE classifier `is_loot_side(knob)`: prefix `loot.`
  or a name in `LOOT_WORTH` (the eight rows of CA-2). Every caller uses it.
- `apply(table_path, round_id, delta, base_sha, evidence)`: under `flock` on `table.lock`. REFUSES when the file's sha is not `base_sha`
  (another round shipped meanwhile: the values were gated on a base that no longer exists). Writes a temp file and renames.
- `drop(round_id)`: restores the replaced rows from history. Only the newest round may be dropped (an older one is under later gates).
- `write_files(table, dest)`: every class file with a row, `shared.txt`, `potions.txt`, `looting.txt`, `MANIFEST.json`. Each file's
  header is the leading comment block of the same file in `out/SKSE/Plugins/MFO_Tuning`. Read back and compared. A class with no row
  gets a header-only file, as `gen_class_files.py` does today, so an older file never survives.
- CLI: `seed --from <dir>`, `show`, `drop --round`, `write --dest`.

**`tune_driver.py`.**
- `--live <path>`. The round copies it to `<out>/live-base.json` at its first start and reads only the copy afterwards (a round is one
  question). `SUMMARY["live"] = {sha, rows}`. `carry_over` (`:4013`) refuses a summary whose live sha differs.
- The wrapper (`:4207-4219`): append the combat values to `body` and `hbody`. Validate every spec against `^[A-Za-z0-9_.:\-]+=[-0-9.eE]+$`
  before it is written into a shell script. Without `--live` not one byte of either wrapper changes.
- The four loot sites and `key_of` as in 2.1.
- `shared_search` (`:3268`), the ONE place a shared knob's candidates are made: the current value is live's (else the tuple's default),
  the candidates are the tuple's values plus the compiled default, less the current value. The edge test of `stage_worth` (`:3337`) reads the same list.
- `--revalidate`: `final_curves()` and `final_sets()` return the live table's combat values and the wrapper is written WITHOUT live, so
  the joint grades live against the compiled table on all cells with each T1 value left out. Refused with any search stage.
- `ship_state()` (`:1939`) gains `live_base` (the sha). Nothing else in it changes.

**`live/run_round.py`.** `--round <name>` reads the manifest, refuses when a `needs` round is not in the table's history
(`--ignore-needs` to mean it). After the driver ends with 0: the delta is `ship.table` + `ship.sets` (non-empty only on a passing joint)
plus `stages.loot.kept` when `stages.loot_world` has no `rejected` (`:3545-3568`). For a round that searched class rows
`gen_class_files.plan()` runs first and its seven refusals stand. Then `table.apply`, then `table.write_files` to `<tuning root>/live/MFO_Tuning`.
Deploying that folder to the test lists is the existing step of 12-01 (not read for this plan).

**Acceptance of CA-1.**
1. Without `--live`: a `--smoke` round's store keys and `summary.json` are byte-identical to main's (the store-only replay proof train-world S1 used).
2. With an EMPTY live table: the same keys as without it.
3. Tests, each planted and caught: seed, apply, drop round trip. A stale base refused. A loot ship that moves no combat key. A combat
   ship that moves every combat key. A candidate equal to the live value never raced and the compiled default offered. `--revalidate`
   with a search stage refused. A summary of another live sha not carried. A spec with a shell metacharacter refused.
4. One real-binary check: `sim --set worth.ratioCap=4 --set worth.ratioCap=2` plays as `=2`, and the same for a repeated `--curve`
   (print the table with `--print-classes`). If either fails, STOP: the mechanism of 2.1 does not hold.
5. A `--smoke` sequence `revalidate`, `worth`, `loot` in a temp root ends with files the simulator accepts line by line as `--set` / `--curve`.
6. Determinism: the same round twice from one store and one base writes the same delta.

### 4.2 CA-2, CA-3 in brief

**CA-2.** `--loot-places a,b,c`: the search and the train gate on the first set, `loot_gate_check` and `loot_value_check` on the
held-out places of EVERY set, a rejection on any set rejects (the combat rule's "a value that is best on one list only is never
accepted"). `LOOT_WORTH_KNOBS`: `worth.buffTypeWeightShare` and the seven `worth.buffRank*` move out of `WORTH_NOT_SEARCHED` into the loot
search. The test that holds "`WORTH_KNOBS` + not-searched = every `WorthTable` member" gains the third list. A row with no signal in
the liveness screen goes to `LOOT_NOT_SEARCHED` with that reason, it is not forced.

**CA-3.** As sim-plan-1130 S2b reads. `--utility v1` output byte-identical except metric lines appended at the end. The committed
baselines regenerated in the same commit with a diff of added lines only. The coder also prints the mage and conjurer books on Vanilla
and confirms no Wall, Rune or impact-hazard spell is offered (P1).

### 4.3 CA-4 to CA-6: logistics and town

**Why not the stops lab.** Its loot is drawn from hand-set odds (`Logistics.h:142-180`), its vendor is three constants, it has no
places to hold out, and it refuses a list. A value found there says what the fixture says.

**The run lab (`RunLab.h`, `--loot-run K`).** A run is K episodes of `LootLab.h` on K places drawn from the set (train or held-out),
with ONE bag per follower carried through: potions drunk in episode i are gone in i+1, weight accumulates, the carry rule bites. After
the last episode the town errand runs (`Logi::Town`, today's rules, fixed). Value: the episodes' fights plus the end bags, exactly
`LootLab.h Score`, printed with and without the gold term (Q3). Report lines per seed (`RUNSEED`) so the driver pairs them. A loot-test
row proves a run of K=1 equals the episode byte for byte.

**The `logistics` round** searches the stock and carry rows of section 1 on runs. Kept only if the run value holds on the held-out
places of every set, no loot gate row is worse beyond noise, and the EPISODE value of the `loot` round is not worse (so the two rounds
cannot undo each other). `loot` keeps the take rows, `logistics` the stock and carry rows: one `LOOT_ROUND_OF` map in the driver says
which round owns which row, and a test holds that every searched row has one owner.

**Town, honestly.** Three things are missing and CA-4 to CA-6 supply two of them.
1. *A lab that is not a fixture.* CA-4 moves the town's numbers into one `TownRules` table (`--town-rule name=v`) with behaviour unchanged.
   CA-6 adds the vendor extract (per vendor faction: chest stock, gold, the VEND filter, the town) and `calib_town.py`, which compares
   trips per hour, gold sold and bought per trip and unserved needs with the `[trade]` and errand lines of field logs, as `calib_loot.py` does for loot.
2. *An oracle.* CA-5's `town` stage: at each town visit the oracle tries trip or no trip, and each sell and buy line both ways, by
   replaying the rest of the run. Its report names where today's rules lose, classified as the gap stage does: (a) a number, (b) a
   missing input, (c) a missing behaviour (a sell run mid-dungeon is one). That report is the evidence the town redo's design needs.
3. *Something to tune in the game.* Not in this plan. The redo's first slice should be `native/iaus/TownNeed.h`: one `TownTuning` table,
   one pure reader for trip, sell and buy, today's rules as its first rows, and a `town.txt` kind in `TuningFile`. Then `town` is a
   manifest plus the knob list, and the lab compiles the reader in as it does `LootNeed.h`.

### 4.4 The stealing seam

Nothing is built for it now. Three things keep it a manifest later and not a rewrite.
- The place draw of `RunLab.h` and `LootLab.h` takes an `ownedShare` and a witness count, default 0 (today's draws byte for byte).
  The steal round sets them and reuses `StealLab.h`'s scene and `Detect.h`.
- The four steal rows stay out of `loot` and `logistics` through `LOOT_ROUND_OF` (owner `steal`).
- The manifest schema has `hard_rows` (rows that reject on any rise, no noise allowance): `crimes`, `guardSeenTakes`, detected takes.
  The loot stage already rejects on the first two. The steal round's cells are the thieving classes, so it is not class-agnostic and runs after their class rounds.

## 5. S5-F, S1b, merge order, traps

**File conflicts.** S5-F edits `Oracle.h`, `MoveWorld.h`, `sim.cpp` and docs. CA-1 and CA-2 edit Python and docs only: they merge
before or after S5-F in any order, with a union merge of `iaus-sim-v4.md`, `MAP.md` and `STATUS.md`. CA-3 and CA-4 edit `sim.cpp` and
start only after S5-F merges.

**What the rounds need from S5-F.** Nothing to start. One promise: road-off baselines byte-identical, which S5-F already owes. If it
breaks that, the reuse check poisons the pair and the affected round reruns (hours, not days). No class-agnostic round uses the road.

**S1b.** Its memos are exact by its own proof (74 jobs, 0 differences) and 18 Hz was measured NOT equivalent, so the default stays 30.
It is unreviewed and has uncommitted work. Order in the sim tree: S5-F, CA-3, then S1b rebased, its proof battery run again, an Opus
full review, then CA-4. `t1-base` does not wait for S1b. Its speedup on a J run was not read and no cost above assumes it.

**Traps.**
1. *The cache dies with the binary, the store does not.* Four C++ merges are coming (S5-F, CA-3, S1b, CA-4). Each must show equal
   behaviour ids for the road-off combat cells on a recorded smoke round (`--store-only` replay served through reuse), or say which cells moved.
   CA-3 appends metric lines: its coder checks whether the witness battery (`store.norm_output`) sees them, and says so.
2. *A round gated on a stale base.* `table.apply` refuses on a sha mismatch. Never bypass it by hand. Re-gate (the joint is mostly served).
3. *Two rounds side by side.* Allowed to run, only one may ship first. The per-cell lock of S3 is CA-7.
4. *The seed is not gated under today's U.* That is why `revalidate` is round 0 and why nothing ships on top of an unvalidated seed.
   If it fails, the failing cells' rows are dropped from the seed with `table.py` and it runs again (served from the store).
5. *Live in the wrapper moves the potion-worth stamp.* Intended (the table changed), and it is the 1.2 h of section 3.
6. *`loot.gold` and `loot.valuables` are tied* (the Valuables road takes coin). The loot stage notes it. The `logistics` round must not own either.
7. *Gold in the value.* Linear gold rewards carrying everything sellable. Until Q3 is answered a logistics value is kept only if the
   value WITHOUT the gold term is not worse either.
8. *Rulings are not knobs.* `buffTypeReserve`, `buffTypeBuyBelow`, `buffTypeAim`, the half-purse caps, the guard timers, `gateReadmitSec`.
   The not-searched lists and their tests stay as they are.
9. *User INI keys are not tuning output.* `iErrandMinSellGold` and `iErrandMinPurse` are the player's settings. A town round may
   recommend a default. It never writes one.
10. *No game data in git.* The vendor extract, like the loot tables, lives in `~/.cache/mfo-list-balance`.
11. *The file-size rule.* `tune_driver.py` is 4,282 lines, past the 2,500 backstop, relaxed until the next major release. No slice
    here splits it. New mechanisms go in new files (`live/table.py`, `RunLab.h`). A split is its own brief.

**Acceptance for the C++ slices (CA-3, CA-4).** `run.sh` with `SIM_CLITEST=1`: the three baselines compare clean (CA-3: added lines
only), `--env-test`, `--loot-test`, `--spot-test` unchanged in count and result, 1 thread equals 8 threads. The store-only replay of
trap 1. CA-4 adds: a run of K=1 equals the episode, `ownedShare` 0 equals today's draw, the `TownRules` move changes no `--logistics` output.

## 6. Decisions for marth

**Q1. Which table is the starting point every round is gated against?**
- A (recommended): the rejudge table of 12-01 (52 values, what LoreRim and the Deck run now), validated first by round 0 under today's
  binary and your new utility order. Cells that fail validation fall back to the compiled values.
- B: the released 2.11.8 files in the repo (the 11-18 round), validated the same way.
- C: the compiled values only. Clean, but the first rounds are tuned against class rows no install runs.

**Q2. Town has no tunable table in the game yet (rules, your rulings, two INI settings). What does the town round do now?**
- A (recommended): build the town lab, the vendor extract and the town oracle now and run a REPORT round that shows where today's
  rules lose. The tuning round comes with the town redo, whose first slice is one town table and one scorer.
- B: put the four free numbers (sell trigger, carry trigger, crowd penalty, wish purse) in a small table now and tune those, knowing
  the redo replaces them.
- C: no town sim work until the redo is designed.

**Q3. What is gold worth when a logistics or town value is judged?**
- A (recommended): as the loot round does today (gold at the rate it buys the best potion), and a value is kept only if it also does
  not lose with gold left out. No new model.
- B: gold counts up to a purse target (restocking to the stock targets plus the reserve) and is flat beyond it. Stops hoarding by
  construction, needs a purse-target model.
- C: gold never counts, only what is in the bags.

## 7. Not verified

- The contents of the rejudge files against main's compiled defaults, and how the 12-01 deploy step copies files to the lists.
- Whether verified reuse serves `epi:` and potion-worth text runs across binaries or only the `j` and `oracle` levels (`:3997`). If
  not, `loot` reruns after a binary change (an hour).
- That `--print-classes` shows values applied by `--curve` (acceptance 4 of CA-1 settles it).
- S1b's speedup on a J run, and the per-cell split of the last round's classes and follow stages (the T1 estimate).
- P1 by a run. It is closed in the code read.
- The follow-up path at size (the preflight of section 4).

## 8. marth's rulings of 2026-12-15 and CA-1 as built (added by the CA-1 author)

These override the plan above where they differ.

- **Goal:** IAUS for players WITHOUT the classes add-on first (the tree-OFF cells and the shared values), the classes later. The `t1-base`
  manifest is replaced by `base-off` (`--classes melee-off,ranged-off,mage-off`, still blocked on CA-3: ranged-off plays the ranged card).
- **Q1, the gate (verbatim):** "every round is always against oracles unless that thing has no oracle. In the cases with no oracles most
  things will be pass fail. looting for example, or a town run. If there are non pass fail, non oracle rounds being run. Measured against in
  those cases is against their own tweaking, as those passes are to get improved weights. comparing old runs with different parameters nay
  not be valid." marth did NOT pick option A. So the live table is the RECORD of what ships and the base a delta is applied onto, never the
  gate. As built: the live values are only the base arm of each comparison, played in the same round (2.1 unchanged); the combat rounds
  gain an ORACLE GATE in the joint (`--oracle-gate`, `oracle_gate_check`: the oracle gap may not rise on any cell); loot stays pass / fail
  rows + its own base; `carry_over` never carries a summary of another live table; `revalidate` stays but is a record (the seed's tweaks
  against the compiled values, both measured now, oracle gate on), never a baseline later rounds compare with. Which folder seeds the table
  is the coordinator's call (`table.py seed --from <dir>`); the record of what ships is `out/SKSE/Plugins/MFO_Tuning`.
- **Q3, gold:** today's rate plus a fence: a winner must not lose with gold left out. Built for the loot round now (held-out value without
  gold, same report text); the logistics round (CA-5) uses the same rule.
- **Q2, town:** the town redo (`Docs/research/2026-12/town-redo-plan.md` on `feat/town-t1`) supersedes 4.3's town parts. CA-4's `TownRules`
  is not built, CA-5's town becomes a real round later. CA-1 builds no town piece.
- **Tactics:** road-off now; the positioning (spots) stage is a later delta.

Record of the build: `Docs/research/2026-11/iaus-sim-v4.md` section 27.

### 8.1 The CA-1 fix round (review of 49baf7d5)

- **The oracle gate's rule, RULED by marth 2026-12-15, option 1** (verbatim: "Realistically, if this was real software, and we shoudl treat
  it as such, quick rewinds of important decisions with adjusted weights instead of full reruns to find the correct best numbers would
  occur, im tempted to say gap must close, because in theory there is a weight config that equals oracle. But I dont want it taking years to
  do so. SO we can do 1 if you actualkly think the end result will be the human liek target we are shooting for"). As built
  (`tune_driver.oracle_gate_check`):
  - a CELL fails only when its gap rose by at least `ORACLE_GATE_MIN_EFFECT` = `ACCEPT_MIN_J` (0.15 J, the search's own acceptance bar: a
    rise the search could never have accepted as a gain is not a loss; one named constant, the train bar uses it too) AND Holm's step-down
    over the cells tested rejects "no rise" for it at family-wise `ORACLE_GATE_ALPHA` = 0.05 (one-sided normal p of d / se). With 15 cells
    the strictest step is p <= 0.0033 (about 2.7 se), against the old flat 2.5 se per cell (about 9 % false FAIL under a true null);
  - the POOLED gap (the cells weighted equally) fails on any rise beyond noise (d > 2 se and d > 0), no floor;
  - THE RATCHET: every round with an oracle line writes the oracle gap ITSELF (pooled and per cell, of the table after the round and of its
    base) into its history entry in the live table (`oracle_gap`, `run_round.round_record`), so the trend toward the oracle is visible across
    rounds. A record, never a gate against an old run.
  - Still open (reviewer F5 (c)): d compares the gap with the oracle re-planned on each table, so a value that helps the oracle more than
    IAUS raises the gap; `oracle_u_shift` is reported beside it, not used.
- **QUEUED, not built: decision-replay fitting.** marth's "quick rewinds of important decisions with adjusted weights instead of full reruns"
  (the same ruling) is a separate later design: replay the recorded important decisions (the gap fights' decision points, with the oracle's
  pick) under adjusted weights and fit the weights that close the gap, instead of rerunning whole fights. It needs its own plan (which
  decisions are "important", how a replay stays faithful once an earlier decision changes the state, how a fit is confirmed by real
  fights). Nothing in CA-1 depends on it.
- **town.txt** (main ships it since the town redo T1) is its own file kind in `live/table.py` (`FIXED_FILES` town, `side_of` town): its rows
  are in the table as the record, never in the simulator wrapper or on the loot sites, and written back INTO the shipped town.txt line by line
  (byte for byte when unchanged). A test pins the file kinds to `TuningFile.cpp` BuildFileList and seeds main's real shipped folder.
- **Before base-off is unblocked (review F6):** (1) the classes stage now starts a class knob from a live class row and offers the compiled
  value back (`class_knobs` -> `knob_candidates`), (3) the liveness carry context carries the live identity. (2) is NOT fixable in Python and
  is a **PRINCIPLE-13 FIDELITY ITEM for the sim**: a `-off` cell's companions in a gap fight are the T1 rows (`table_slice` own = T1 | {cls};
  the party is the simulator's), but a player without the add-on has only `-off` followers, so base-off would measure in a party that cannot
  exist for its target player. Fix in the sim (a `-off` subject's party of `-off` companions) before base-off ships; write it into the brief
  that unblocks base-off (CA-3 / CA-7).
