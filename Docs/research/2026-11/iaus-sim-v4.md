# IAUS simulator v4: real environments, pathing, looting, and an AI that chooses where to stand

marth, 2026-11-23, verbatim: "Do a big sim fix round. Consider t2+ needs. full looting, pulling real environments from game and simulating them, navmesh included, so that no odd pathing can occur once tuned. Then start the tune with exteremely low priority so that it wont interfere with anything".

And the same day, on what the environments make possible: "This means the sentient AI can now power movement, fully aware of the environment. line of sight, etc. Make sure thats included, and tested in the sim." On where the game gets its world: "Instead of extracting it reads the active navmesh". On spells: "I noticed that the spells being chosen were still pretty ineffective, certainly were probably better options available. But I was unsure if a proper spell tuning pass occuired".

Branch `feat/sim-v4-s1`. Revised after the Opus review of 1874f81e and marth's rulings of 2026-11-23 (section 11 records each). This note is the design (sections 1 to 8), the record of slice 1 which is built (section 9), the slice list (10), marth's open decisions with a recommendation each (11) and findings outside this branch's file boundary (12). Read `iaus-sim-v3.md` first. v4 is v3 plus what is below.

Standing rulings this design is held to. The oracle has unlimited tries and only the class's abilities, and tuning follows the oracle. "The goal is that a classes tune will be the actual best possible class behavior". No list-specific data in game logic: lists and game data are sim test input only. The sim derives IAUS constants and a hand value is a labelled placeholder. One named table per set of tunables, one shared reader per kind, and the docs say "to add X, edit Y".

Labels as in v3. **FACT** = read from code at the cited place. **CALIBRATED** = measured in a field log. **MODEL** = our reading of engine behaviour with a source for its shape. **ASSUMPTION** = no source, a labelled guess with a knob. **ESTIMATE** = a cost or size not measured yet. Each slice's acceptance measures it.

Sections 1 to 6 answer the six points of the brief in its order. Each has: what exists today, what is missing, the mechanism, how it is validated against field logs, CPU cost per fight, and a slice boundary another agent can implement from.

How cheap the lab is today, because every cost below is read against it (measured on this branch, one core): an IAUS seed run of one class (24 natural fights, or 24 per scenario for a class with named scenarios) takes 0.03 to 1.0 CPU seconds, so a fight is 1 to 5 ms. An oracle fight is 51 CPU seconds subject only (v3 14.10). So an environment may cost an IAUS fight several times over and nobody notices, while every microsecond inside a rollout is paid about ten thousand times.

## 1. Real environments

### 1.1 Today

`World.h`: a flat plane. Positions are x and y, plus z for the v3 dragon and the perched foe. Cover is a list of circles (`Occluder {x, y, r}`). `--space` gives one round room (`arenaR`). A ledge is a flag with "has a way up" and a climb three times its height (ASSUMPTION, v3 13). Nothing has a door, a corridor, a stair, a wall or a drop. A fight starts with the groups a drawn distance apart on that plane.

### 1.2 What `tools/envextract` gives (branch `feat/envextract`, a Sonnet agent's, not edited here)

Its README is the contract. One binary file per environment, `~/.cache/mfo-env/<set>/<set>.<class>.<id>.mfoenv`, format `MFOENV` v1, with a header-only reader `tools/envextract/envfile.h`. Sections: `MESH` (one per navmesh, with bounds and cell), `VERT`, `TRIS` (three vertices, three neighbours, the game's flags, cover bits), `LINK` (edges into another navmesh), `DOOR` (the door triangles and their door ref), `REFS` (placed doors with lock level and teleport target, containers with item count, activators, furniture, loose items, actor spawn points, large statics, each with a world-space box from the base object's OBND), `META` (JSON), `PLUG` and `STRS`. Twelve environment classes picked by measured geometry (`interior_narrow`, `interior_tower_stairs`, `exterior_camp`, `exterior_fort` and so on), a seeded library per set, `index.json` over all of it. No name and no list-specific id decides a class.

### 1.3 What the sim's consumer needs from that format

Everything below is a request to the extractor's owner, not an edit. The consumer adapts to what ships. Where a request is not met the fallback is named.

| Need | Why | In v1 today | Fallback if it stays out |
|---|---|---|---|
| Triangles with reciprocal neighbours, external links resolved to a mesh index | route search across cells | yes (`TRIS.nb`, `LINK.targetMeshIdx`) | none needed |
| Link kinds decoded (`EDGE_EXTRA_INFO_TYPE` in the fork's `BSNavmesh.h`: portal, ledge up, ledge down, enable/disable portal) | a drop is a one-way edge. Read as a walk edge it gives wall climbing, dropped it loses a real way down. Both are odd pathing | decoded by the Opus review of the extractor (2026-11-23, fixes in progress, re-read its README): kind 0 = two-way walk edge, kind 2 = one-way drop DOWN (median 116 units, p95 600, 82 percent inside one mesh), kind 1 = its reverse and never walkable up, kind 3 = enable/disable portal, closed by default | none needed once the README states it. Until then the consumer hard-codes exactly these four meanings in ONE table (`Env.h kLinkKinds`) |
| Connected components labelled | environments have disconnected islands. A fight spawned across two islands is an unreachable-foe fight by construction | being added (review) | the loader labels components itself with a flood fill |
| Door triangles joined to their REFS row, lock level, key, teleport target cell | closed and locked doors gate a path. A teleport door ends an environment | yes | none needed |
| Ground height outside the navmesh for exteriors (LAND `VHGT`) | line of sight over terrain. The ridge case of 8.5 cannot exist without it | no ("the navmesh surface is the only ground") | exterior LoS only from navmesh triangles treated as terrain patches. A hill with no navmesh on its crest is invisible to the ray. Marked as a known error source |
| Collision for walls and large statics | line of sight and line of fire indoors | no. OBND boxes only, and `modelOff` to fetch the mesh later | the navmesh boundary wall of 2.4, measured in 8.5 before any BSA work |
| Actor spawn points with their base id, joinable to `list_balance`'s world json by (plugin, local) | real foes standing where the game puts them | yes (`REFS.kind` 5, the join rule is in the README) | none needed |
| Containers and loose items with base id and count | the loot layout of section 3 | yes for containers (`count`). Loose items yes (`kind` 4) | container CONTENTS are leveled lists: resolved from the world json, see 3.3 |
| Interior flag, water height, cell ids in META | detection, swimming is out of scope | yes | none |
| A stable environment id and class in `index.json` | seeded draws and results keyed by environment | yes | none |
| Per-triangle preferred flag and cover bits | path cost, cover spots (8.1) | yes (`flags` 0x40, `cover`) | cover from geometry only |

The consumer must also accept, with the same reader, a file written by the game: the dev-build dump of the ACTIVE navmesh (8.6). So one request goes to the format itself: a `LIVE` section (optional, ignored by old readers as the README's unknown-tag rule already allows) holding actor positions, facing, and the engine's own line-of-sight verdicts at the moment of the dump. The extractor never writes it.

### 1.4 Mechanism

A new header `tools/iaus_sim/Env.h`. One immutable `Env` per loaded file, shared by pointer between a fight and all its rollout copies (a `Fight` stays a plain copyable value, v3's rule, and copies only a pointer). It holds the triangles in one array with a uniform grid over them for point location, the portal edges, the door table, the refs, and the wall segments of 2.4.

A fight is placed into an environment by a `FightSpec` field, `env` plus a seed. Followers and the player start at a door or an entry edge. Both sides are placed in ONE connected component of the mesh (walk edges and drops count, the review's islands finding), unless a scenario asks for an unreachable foe on purpose. Foes stand on the environment's own actor spawn points, grouped by distance (MODEL: spawn points within 1500 units and in sight of each other are one encounter). Which actor stands on a point comes from the list world when the base id joins, else from the sim's own foe draw for the environment class. The built-in world keeps working with no game data: `tools/envextract/tests/synth.py` already builds synthetic records, and the sim ships a handful of hand-made synthetic `.mfoenv` fixtures (corridor, doorway, stair tower, ledge with a drop, ridge, dead end) under `tools/iaus_sim/envs/`. Those are not game data, so they can be in git, and the CLI checks and baselines run on them.

Coverage is the goal of the library (marth, 11-23): every terrain type and every kind of design the game has is in it, and an anomalous area (a cell a mod broke, a mesh that fails the validator, an island with no way in) is simply SKIPPED by the sim, with a count. The sim does not study broken places. The GAME has to recognise them when it stands in one: that is the trust reader of 8.9.

Switch: `--v4 env=on|off` in a new `Sim::V4` struct beside `V3`, same rules as v3's switches (off = draw for draw the lab before it, the headline names what is off). `--env <file>`, `--env-set <set> [--env-class <class>]`, `--env-seed`.

### 1.5 Validation against field logs

Nothing in a past log places a fight in a cell with coordinates, so an extracted environment cannot be checked against old evidence. What can be checked is the extraction itself: the extractor's validator (19,924 vanilla navmeshes decode, reciprocity 99.995 percent per its log), and from the first dev-build session on, the parity check of 8.6 (active navmesh of a cell against the extracted cell: triangle count, vertex positions, door states). That check is this section's field validation.

### 1.6 CPU cost per fight (ESTIMATE)

Loading is once per process (`sim --serve` workers keep the library in memory, a file is 0.1 to 5 MB). Point location is a grid lookup, tens of nanoseconds. The cost that matters is in sections 2 and 8.

### 1.7 Slice boundary

Slice S2 "environment loader": `Env.h` (reader over `envfile.h`, grid, wall segments, ledge edges), the synthetic fixtures, `FightSpec::env` and placement, `--env*` flags, `--v4 env`. No movement change yet: with `env=on` and nothing else, bodies still move on the plane and the check is that placement is legal (every body on a triangle) and that `env=off` is the v3 baseline with 0 changes. Needs envextract merged. Does not need game data.

## 2. Navmesh pathing, and "no odd pathing"

### 2.1 Today

`World.h Move` walks a body in a straight line toward a point, clipped to the round room. Blades spread on attack slots around a target (v3). No route, no door, no body ever blocks another, nobody is ever stuck. The approach, hide, flee, back-off, hidden step, leash and loot legs all end in `Move`. Line of sight is a ray against circles (`Sees`). Line of fire is a corridor test against party bodies (`LofClearFrom`).

So the lab cannot produce one of the things the field logs are full of. One Deck session (`_evidence/deck-run-1118-adelinda`, 17 minutes): 23 `Movement Blocked` legs, 58 `GATED` loot records, 16 repaths, 9 stuck verdicts, 3 approaches that ended `ENGINE DROPPED`, 311 `[los]` lines.

### 2.2 Mechanism: route search

A* over triangles of the `Env` (edge midpoints as nodes, straight-line heuristic), then the funnel algorithm for the corner list. Edge costs: length, times a preferred-path discount where the flag is set (MODEL: the engine prefers them, weight is a knob), a closed door adds the open time, a locked door is closed to anyone without the key or a pick road, water triangles are closed for a fight (ASSUMPTION, out of scope). Links by kind (1.3): kind 0 is a walk edge both ways. Kind 2 is a drop, one way, down. Kind 1 is never an edge for a walker (treating it as one gives wall climbing of up to about 1,500 units). Kind 3 is closed unless the environment's state opens it. **Whether followers USE drop links in the game is not observed.** So a drop is an edge only for a body whose traversal abilities say so (8.8), the default for a follower is OFF until the probe of 8.8 has seen one taken, and the lab runs both ways (`--v4 drops=on|off`). `NoLargeCreatures` triangles are closed to a body whose radius is over a threshold.

One function, `FindPath(view, from, to, body) -> {corners, length, reachable, firstBlock}`, the ONE reader of "can he get there and how far is it". **It is written from the start (batch W) as a pure, engine-free file in `native/iaus` (`EnvQuery.h`, `PathSearch.cpp`), compiled into the sim as `Generate.cpp` is, so it cannot fork into a sim copy and a game copy.** That first slice adds the file and nothing calls it in the DLL yet (a pure file with no caller, harness-tested: tier B, Opus review). `Env::Path` in this note is the sim's thin call into it.

### 2.3 Mechanism: path following as the engine does it

The engine does not follow the funnel exactly. What the field shows and the lab must reproduce (each a MODEL with a knob, calibrated in 2.6):

- **Movement Blocked.** The engine raises it when a mover makes no progress against an obstacle the navmesh does not know: a closed door nobody opens, an activator in the lane, another actor standing in a doorway. In the lab: a body whose path crosses a door triangle with the door closed and no open road, or whose next corner is inside another body's radius for longer than `blockSec`, ends his leg BLOCKED at that point. This is what `[travel]` logs (`BLOCKED`, "ends at the same spot") and what native loot turns into GATED and stuck-at-origin records (`LootNeed.h gateRepeatU / gateShortU / gateNearU`).
- **Body collisions.** Bodies are circles with the actor's radius. In a corridor narrower than two radii nobody passes. In a doorway (one portal edge) one body passes at a time, the others queue. The engine's own avoidance is soft, so a pass is allowed after `yieldSec` when the blocker is a friend and never when he is a foe (ASSUMPTION, the first thing 2.6 calibrates).
- **Stuck legs.** A leg that is not blocked and still makes no progress (a corner the funnel cuts too tight, a ledge the route search thought walkable) for `stuckSec` is STUCK. The lab can only produce the ones its geometry produces. The others are found by the parity check and become extractor or cost fixes.
- **Drops.** A kind-2 link is taken only when the route search chose it and his traversal abilities include it (8.8). Falling off an edge with no link does not happen (the engine keeps actors on the mesh). Fall damage is not modelled.
- **Stairs and height.** z comes from the triangle. v3's `height` switch keeps the dragon. Its perch model is replaced by real geometry when `env=on` (a tower top is reachable when a path exists, with its real length, instead of "three times the height").

The legs, as Harbinger's channels execute them (the lab mirrors the request and the end states, not the engine's steering):

| Leg | Native source | Request the lab mirrors | End states |
|---|---|---|---|
| Approach | `apmf/OffenseApproach.cpp`, ch.24 | target ref, radius, hold, standoff by weapon kind | arrived, target lost, ENGINE DROPPED (path failed) with `offenseApproachBackoffSec` and `offenseApproachDropCap` |
| Hide, flee, back-off, hidden step, give ground | `Concealment.cpp` picks, `apmf/Disengage.cpp` and `apmf/GroundApproach.cpp`: a ch.24 approach on a WORLD POINT (`kApproach_Point`, ABI v39, with `kApproach_Hold` for the disengage) | a point, a radius, hold or end on arrival | arrived, seen on the way, ENGINE DROPPED (the engine cannot path to the point), target lost (he left the cell space) |
| Leash | ch.23 | anchor and radius | pulled back, the foe past the radius dropped |
| Entry | ch.21 EngageOnSight | the entry foe | v3 model, unchanged |
| Loot and errand travel | `logistics/LootTravel`, ch.19 | destination ref, arrival radius, gait | arrived, BLOCKED, DONE-WHILE-WALKING, combat |
| Engine combat movement | the combat style (CSTY) | not a channel: the engine's own circling, fallback and advance | `Brain` as today, but every step is a move along the mesh, never through a wall |

### 2.4 Mechanism: line of sight and line of fire by real geometry

Three layers, cheapest first, each one switchable so its error can be measured alone:

1. **Navmesh boundary walls** (no extra data). An edge with no neighbour and no link is a boundary. A ray that crosses non-walkable space at floor level is blocked, unless the space it crosses lies below both ends (a pit or a drop seen across) or the crossed gap is narrower than `gapU` (furniture). Good for corridors, doorways, rooms and tower floors. Blind to windows, railings and low walls: it reads them as solid.
2. **Terrain** for exteriors, from LAND heights when the extractor exports them, else from navmesh triangles as patches.
3. **Collision meshes** from the NIFs (`REFS.modelOff`), read out of the BSAs and loose files. Not built in v4. Whether it is needed is decided by a number, see 8.5.

Rays are 3D, eye to chest, three rays as native `Sightline` casts them (`[los] ... own ray, all 3 rays blocked, end margin 48u`). Line of fire adds the party-body corridor of v3 on top.

### 2.5 The measurable goal: no odd pathing

"Odd" is defined by six numbers. Each is tallied per follower and fight, reported per class and environment class, and compared with a bound that comes from the oracle on the same fights (the oracle moves through the same world and cannot avoid a door either) plus a margin. A tune passes the pathing gate when every metric is inside its bound on every environment class. The field column is what the lab's model of the mechanism is calibrated on, not the bound.

| Metric | Definition | Field evidence it is calibrated on |
|---|---|---|
| `stuck%` | share of his fight time in a leg that makes no progress (moved under 30 units in 2 s while a leg wants him to move) | `[stall-probe]` (moved u in s, with his package), `[travel]` STUCK ends, `[loot]` stuck-at-origin |
| `reblock/f` | BLOCKED endings at a point within `gateRepeatU` of his previous block, per fight | `[travel]` "blocked ends at the same spot", `[loot]` GATED and "stuck evidence" lines (58 and 12 in the 11-18 session) |
| `osc/min` | reversals: a new leg whose first corner lies behind him within 3 s of the last leg's start, per minute | `[offense-approach]` CLAIMED then released pairs, `[loot-road]` DISPATCH and RELEASE pairs under 4 s apart, the "navdist much smaller than dist, legs switching every 2 to 4 s" case in `LootScan.cpp:824` |
| `unreach%` | share of his picks (a foe, a loot source, a spot) that `Env::Path` calls unreachable at the moment of the pick | `[offense-approach]` ENGINE DROPPED, `[lootskip]` navdist against dist |
| `detour` | path length over straight-line distance, mean and p90, for legs he completes | `[lootskip]` `navdist` against `distF` (the only field read of path length today) |
| `holdUnreach s/f` | seconds per fight with act.attack pinned on a foe he cannot reach and cannot shoot | `[target-pin]` lines against `[los]` OCCLUDED runs and `[offense-approach]` drops. This is the Cicero case of 8.5 |

Honest limit: no past log prints a position, so none of these can be calibrated to a number today. The lines above give counts per session and per follower-minute, which is enough to check that the lab's rates are in the field's range (as v3 15 did for damage), not enough to fit a constant. The dev-build dump of 8.6 changes that: a field case then replays in the lab where it happened.

### 2.6 Validation

Step 1, rates: `calib_path.py` (new, like `calib_damage.py`) reads the lines of the table over every `_evidence` run and prints each metric's field rate per follower-minute with its n. The lab prints the same from `sim --path-report`. Step 2, replays: each dumped field case (8.6) is run in the lab from the dumped positions. Pass = the lab reproduces the outcome class (blocked at the same door, the same foe unreachable, sight lost at the same place). Step 3, the parity check of 8.6 bounds how far any extracted cell is from the live one.

### 2.7 CPU cost per fight (ESTIMATE, to be measured by the slice)

An environment has 500 to 20,000 triangles. One A* is 20 to 400 microseconds uncached. A fight asks for a path when a leg starts or its target moves a triangle, about 2 to 10 a second across the bodies, so 0.2 to 4 ms per simulated second, against today's roughly 0.05 ms. That is one to two orders of magnitude on an IAUS fight, which still leaves it at 0.1 to 0.5 CPU seconds. For the oracle it would be ruinous without a cache: a per-`Env` table of triangle-to-triangle path lengths, filled on demand and shared by all rollouts (it is geometry, not fight state, so it is safe to share and deterministic whatever the thread count as long as a miss computes the same value). Door state is the only fight state in a path. Paths are cached per door-state mask. Rays: a grid walk over wall segments, 1 to 5 microseconds. Target: an oracle fight at most 1.5 times today's, an IAUS fight under 0.5 CPU seconds. The slice measures both and reports.

### 2.8 Slice boundaries

- S3 "route search and following": `Env::Path`, the funnel, legs along the mesh for every mover, Movement Blocked, body circles in corridors and doorways, drops, real stairs. Switch `--v4 path`. Synthetic-fixture scenarios with exact expected outcomes (doorway queue, locked door, one-way drop). Baselines for `path=on`.
- S4 "sight by geometry": the wall layer, terrain patches, 3D rays, `--v4 los`. The v3 `lof` corridor on top.
- S5 "pathing metrics": the six tallies, `--path-report`, `calib_path.py`, the oracle-relative bounds measured and written as band rows (the `ORCSURV` pattern of `Playstyles.h`).

## 3. Full looting in the same world as the fights

### 3.1 Today

`Logistics.h` is a separate lab: an episode of 8 abstract stops and a town. At a stop he "finds" bodies and a chest and each item is TAKE or LEAVE. No position, no scan radius, no travel, no leg, no batch, no dibs between followers, no guard, no gate, no fight interrupting a loot and no loot delaying a fight. The IAUS arm scores with the native `ScoreLootKind` and `ScoreConsumable` compiled in. A list world is refused because the list extracts hold no containers. Sixteen loot knobs are searched, 27 are `LOOT_NOT_SEARCHED` rows, 12 of them added in this branch (guard cache timers, batch hold, off-class dwell, the seven gate rows), each with the reason the lab cannot see it.

### 3.2 What the game does that the lab lacks

From `native/logistics` and `iaus/LootNeed.h` (FACT for each name, the behaviour is in MAP.md's logistics entries):

- **Scan**: sources within a walk limit of the follower and the player (`[lootskip] distF, distPlayer, walkLimit 3008, navdist(gate 300)`), bubble and blocklist tests.
- **Batching and commitment**: a batch of sources per trip, `batchHoldMinSec` hold and one rescan before release.
- **Legs**: ch.19 travel with an arrival radius, ended by arrival, BLOCKED, combat or the destination gone.
- **Dibs**: one follower per source, party-wide.
- **Guard checks**: `TheftGate` with its three cache timers, guard-barred corpses, the crime pre-check ("followers never commit detected crimes").
- **Gates**: GATED and GATED-BEHIND records from a blocked leg, the cone (`gateConeDeg`, `gateBeyondU`), the re-admit rows, "a gate is a fact, not a freeze".
- **Party combat stop**: every loot road released when the party enters combat (`RELEASE road=CH19 why=party combat`), resumed after.
- **Carry weight**, the whole-stack check, `roomKnee`.
- **Off-class pieces**: the off-class dwell, the storage chest (STOR), the sell roads.
- **Museum items** (the LOTD free tier and its blocklist), relics the player gave (PGIV).
- **Potions and need**: targets per kind, the weak-potion floor, need rising as stock falls (`needBase`, `needSlope`).

### 3.3 Mechanism

Looting moves into the fight world. An episode is a walk through one environment (or a chain of them through its teleport doors) with its real spawn groups as the fights and its real containers, bodies and loose items as the sources.

- **Sources.** Containers and loose items are `REFS` rows at their real positions. A container's contents are drawn from its base record's leveled lists in the list world (`tools/list_balance` must export CONT and LVLI contents, the same request v2 34.6 already lists). In the built-in world the fixture item table fills them. A body is a source where a foe fell.
- **The scan, batch, dibs, legs, gates and stop** are mirrored from the native files as the v3 mirror batch did for cast delivery: each a small state machine in a new `tools/iaus_sim/Loot.h`, each naming its native file and line, each reading the SAME `LootTuning` table the game ships (`Tune().loot`). The pure scoring stays the native code compiled in.
- **Guards and owners.** An environment's owned containers and its guard spawn points come from the refs (ownership is on the REFR or the cell, a request to the extractor: owner faction or NPC id per ref). The witness check is `Detect.h` plus `StealLab.h`, which exist.
- **Carry, off-class, museum, potions** read the follower's real inventory model from `Logistics.h`, which moves over unchanged.
- **Time is one clock.** A loot leg costs seconds in which the party walks on. A follower 2,000 units behind when the next group is met arrives late to that fight. That is the interaction marth asked for and the reason the two labs must be one.

**The loot oracle.** `Logistics.h` has a rollout oracle over TAKE, LEAVE and SELL RUN. v4 widens its options to the decisions the game makes in a world: go for this source now, skip it, finish the batch, return to the party, and it rolls the SAME fight world forward, so an option that makes him late to the next fight pays for it in that fight's Utility. Its ability set is class-bound like the combat oracle's: only roads the game has (no theft for a class without the steal road, no pick without a lockpick road). Value is one number: the episode's summed fight Utility plus the logistics value of `Logistics.h` (`Value`, `GoldJ`, both MODEL open decisions since v2 34.6, see 11).

**What gets tuned where.** With one world, the loot knobs that were dead become live: `batchHoldMinSec`, the gate rows, the guard timers (only on environments with guards), `takeThreshold` under real travel cost. They are searched by the driver's `loot` stage on episode Utility. The stage's judge already exists (`loot_judge`). Its pooled run changes from `logi:` cells to episode cells.

### 3.4 Validation against field logs

`[iaus-loot]` (2,633 lines in the 11-18 session), `[loot]`, `[lootskip]`, `[loot-road]`, `[theft-gate]`, `[sell]`, `[econ]` give per session: takes by category, skips by reason, legs dispatched, released and blocked, the share of legs ended by party combat, GATED counts, guard answers. `calib_loot.py` (new) prints those rates per follower-minute out of combat. The lab prints the same from an episode run on the same list's environments. marth's method constraint stands (CLAUDE.md field diagnosis 4): arrival counts and travel/arrival ratios prove nothing, because a follower walking past loot during a follow produces arrival-shaped lines. The comparison uses dispatches, releases by reason, blocks and takes, never arrivals.

### 3.5 CPU cost (ESTIMATE)

An episode is 5 to 8 fights plus the walking between them, 3 to 10 simulated minutes, against 0.5 to 2.5 for a fight. Out of combat the world can step at 10 Hz. So an IAUS episode is about 5 to 10 fights' cost. The loot oracle is the expensive part: the combat oracle costs 51 CPU seconds a fight and a loot decision that rolls fights forward pays that per option. Bound it as `Logistics.h` does today: K sampled futures, rolled with the BASE policy in the fights (IAUS, not the combat oracle), which keeps an oracle episode near 20 to 60 CPU seconds.

### 3.6 Slice boundaries

- S8 "loot in the world": `Loot.h` state machines, sources from refs, episodes, the mirrored scan, batch, dibs, legs, party stop, carry. Needs S3. `--episode N`.
- S9 "loot gates and guards": GATED records from real blocked legs, the guard cache, owners, the crime pre-check. Needs S8 and the extractor's ownership fields.
- S10 "loot oracle and the loot stage": the widened oracle, episode Utility, the driver's `loot` stage on episodes, the twelve new knobs moved from `LOOT_NOT_SEARCHED` to `LOOT_KNOBS`, `calib_loot.py`. Needs `list_balance` container contents for list worlds.

## 4. T2 and up: what the sim does not model, or models loosely

### 4.1 Today

The class table is the game's own (`native/classes/ClassTable.cpp`, compiled into the sim): 35 classes and the 3 tree-OFF base cells. The 12 T2-and-below tree-ON rows and the 3 base cells are Beta 1. Their playstyle rows in `Playstyles.h` carry measured bands. The 23 rows of T3, T4 and T5 sit below the PARKED banner: "first draft from the cards, never run, numbers unchecked" (`iaus-classes.md`), active only with `--parked`, which `tune_driver.py --cells all` adds. Round 2 of 11-19 tuned all 38 on those rows.

### 4.2 The walk, per class row

"Loose" = something stands in for it. "No" = nothing reads it. Source for what the game gives a class: its `ClassDef` row, its default gambit rows and its card text in `Playstyles.h`.

| Class | Tier | What the game gives it that matters to a tune | Sim |
|---|---|---|---|
| knight | 2 | held guard (Harbinger block), taunt, bash, short leash, power share cap 0.25 | modelled (batch S). Guard arc is 180 degrees (ASSUMPTION, v3 9) |
| warrior | 2 | power attacks under a 10 s row cooldown, no guard, no retreat | modelled |
| mercenary | 2 | light armor, backs away while fighting (back-off), flank | modelled. "Backs away" is the BackOff family only |
| archer | 2 | bow and crossbow, range hold, the hidden step | modelled. Line of fire by party bodies only |
| thief | 2 | sneak always, opener, dagger from the flank, hide and re-hide | modelled (`Detect.h`). Hide points are picked on a plane with circle cover: LOOSE until section 2 |
| evoker, conjurer, healer, warlock | 2 | spells by role, disengage, spell range (H4), summons, the caster hold | modelled. Books are small random draws (section 7). Summons are one body with a timer: LOOSE (no summon limit by perk, no summon AI differences, no reanimate target choice beyond G7) |
| great-knight | 3 | Shieldwall, taunt at three foes, heavier guard | NO Shieldwall (one mention, no mechanism). Taunt threshold by row: yes |
| champion | 3 | power floor 40 percent, +20 percent power damage | LOOSE: the damage bonus is in the perk chain only if the list's perks carry it. The class passive itself is not applied |
| blademaster | 3 | flurry of light blows, in and out, casters and archers first | LOOSE: target priority through rows. No flurry (one blow at a time, v3's stated limit: no combo framework) |
| ranger | 3 | never swaps to melee, MARKS a closing melee foe for the party, miss budget | `kPsNoMeleeSwap` yes, miss budget yes (H5). The MARK: NO |
| master-thief | 3 | opener one in three, flank half bonus (G4), chases the fleeing | modelled (written, reached only by this line). Never calibrated |
| wizard | 3 | ward only while a hostile spell is charged at him, paralyse then pour damage (+20 percent on the held) | ward timing LOOSE (foe `casting` is filled, the ward is a flat armor value). The +20 percent on a held foe: NO |
| necromancer | 3 | a thrall always up, raise a corpse in reach (G7), shoots what attacks his thralls | reanimate yes (G7 switch). "What attacks my thralls" as a target consideration: NO |
| priest | 3 | healer leash, closes on undead, sun cloak, turn before self heal | cloak as a v3 area: yes. Turn Undead level caps: LOOSE (section 5 and 7) |
| spellsword, sorcerer, templar, nightblade, witchhunter, scout | 3 | the go-in rules (`GoIn`), bound weapon, heal thresholds, control-then-enter | `kPsGoIn` and `World.h GoInOk`: yes for all five rules. Bound weapon: LOOSE (a weapon stat swap, no duration upkeep cost). Never run against a field log: no T3 follower has been fielded |
| arch-mage | 4 | **two different spells at once, one per hand, each hand an independent, mutually aware cast source** (marth 11-17) | NO. The sim's caster has one cast at a time (`Body::act`, one `actSpell`). v3's `hands` switch knows which hand a cast takes, and a stream holds one, but two decision casts never overlap |
| living-legend | 4 | champion mode on one big foe, flurry mode on many, attacks through blows, 40 percent of blows blocked for him | NO for both modes and the passive block |
| nightingale | 4 | Shadowcloak every 30 s (3 s out of sight, re-open with a sneak attack) | modelled (H10, `cloakUntil`) |
| listener | 4 | executes under a quarter health with a heavy blow, Fear at three pressing, Illusion up to his own level | execute as a row condition: yes. Illusion level caps: LOOSE |
| ebony-warrior | 4 | takes a quarter of his neighbours' damage, taunt at two, go-in rule | damage sharing: NO |
| grand-battlemage | 4 | every power attack releases the off-hand spell for free | NO |
| jaqspur | 4 | highest-level foe first, draws 60 percent faster, one miss in ten, marks | draw speed: NO (one mention). Mark: NO |
| saint | 4 | raises the downed first, aura heals allies and burns undead, taunt | revive: NO. Aura: LOOSE (a v3 area, not tied to the passive) |
| dragonborn | 5 | fights as the mastered T4 the player picked, most-perked weapon, switches like Auto, **shouts** (Unrelenting Force at three foes) | NO shouts for a follower (`Data.h` carries a shout recovery and a style weight for FOES only). "As the picked T4": the sim runs his own row, which has no bands |

Across every class, also loose or missing:

- **Hide** and **disengage**: the picks are real native code (`Concealment` rules, `Reposition.h`) on an unreal map. They become meaningful with section 2. Until then every stealth-line and mage-line retreat number is a plane number.
- **Taunt**: modelled with the game's own chance formula. What a taunted foe does next is `PickTarget`, a MODEL (v3 9, item 8).
- **Summons**: as above. A conjurer's tune is tuned against one generic summon.
- **The thief line's theft, lockpicking and pickpocket roads**: `StealLab.h` is a witness pre-check only. No lock, no pick, no crime outcome. Section 3 gives them a world.
- **Foe side**: foes cast and swing from their combat style. Foe shouts for dragons only. No foe uses a potion, flees to heal, or calls for help across spawn groups. Enchantment and poison riders on foe blows are not modelled (9.2 shows they are where the field's bursts come from).

### 4.3 Ranked by tuning impact

Impact = how wrong a tune of the affected classes is while it is missing, times how many cells it touches.

1. **Real geometry for hide, disengage, range and line of fire** (sections 2 and 8). Touches every caster, every archer and the whole thief line: 26 of 38 cells.
2. **Books like the field's and the spell choice pass** (section 7). Every caster and hybrid: 21 cells.
3. **Arch-Mage independent hands.** One cell, but the T4 capstone of the largest line, and the Dragonborn can be one. Without it his tune optimises a mechanic he does not have.
4. **Unseated rows and never-started casts** (section 5). Every cell that holds a paralysis, a turn, a stagger or a disarm spell. Harbinger is seating those rows now (`feat/seat-unseated-casters`), so the lab models both states (`--seats today|all`) and the gap closes on the game's side.
5. **Rider damage and foe spell bursts** (9.2). Every cell: it is the survival side of every tune.
6. **Summons as real bodies with their own AI and limits.** Conjurer, necromancer, sorcerer, arch-mage, warlock.
7. **T4 passives with no mechanism**: Grand Battlemage's free off-hand release, Living Legend's two modes, Ebony Warrior's damage share, Saint's revive, Jaqspur's draw speed, the marks.
8. **Dragonborn**: shouts, and "fights as the picked T4".
9. **Shieldwall, Champion's and Wizard's damage passives.** Small numeric effects on three cells.

The honest consequence: round 2's values for the 23 parked classes rest on rows nobody has checked and, for 9 of them, on a missing signature mechanic. Section 11 asks whether those values should ship at all before items 3 and 7.

### 4.4 Validation, cost, slice

Validation: there is no field log of a T3+ follower. Each mechanic is validated against its native code (a mirror, like 9.1) and its numbers stay MODEL until a T3+ follower is fielded. Cost: each is a few branches in `World.h`, no measurable CPU cost except two-hand casting (two claims in flight, about 1.1 times a caster fight) and real summons (more bodies). Slices: S12 "Arch-Mage hands" (a second cast slot per body, per-hand claims, the oracle offered pairs, mirror of `arch-mage-two-hand-casting-design.md`), S13 "T4 passives" (one switch each, one table `kClassPassives` so "to add a passive, add a row"), S14 "summons", S15 "Dragonborn" (shouts need the game's shout road first: check native before designing).

## 5. Cast starts

### 5.1 Today

v3's `delivery` switch: a follower's cast is a claim that Harbinger builds and the engine fires. Claim-to-fire comes from measured tables (`Data.h Delivery`, 122 windows of one follower, `calib_cast_delay.py`), with a share of claims that never fire (`--deliver-unfired`). The share is one number for every spell.

### 5.2 What is missing

- **Rows Harbinger does not seat.** `cast/Archetype.cpp kUnseatedRows` (FACT): Stagger, Disarm, TargetEffect, Paralyze, and Reanimate without ABI 19. A spell that keys one of those rows never starts through a claim. The field case that found it: Jesper's Turn Lesser Undead keyed TargetEffect, 8 claims in 48 s held the spell-gambit lock (2026-11-19). In the lab that spell fires like any other, so the tuner values control spells the game cannot cast. The lab's `SimSpell` has no engine row.
- **Never-started releases.** `cast/CastOn.cpp OffenseNeverStartedFightLong / OffenseNeverStartedWindowMs` (FACT): an offense claim with no fire and nothing charging is released after a window. A row no seat starts (unseated, Script, NoRow) uses the short window (`kHealClaimNeverObservedCapMs`) and the spell is held off for the fight on every target after ONE failure. A seated row uses the long window (`kHoldLastSeenCapMs`) and needs two failures in a row on the (spell, target) pair. The lab has neither window nor the hold-off, so a never-starting spell costs it one generic "unfired" draw instead of 4 to 6 s of a held hand and then the loss of the spell.
- **The buff road's never-fired release** (`BuffRoad`, Blur stalled about 6.5 s per reset in field 11-19, cause on Harbinger's side and unexplained).
- **The 11-17f cast-layer scalars**, shipped as placeholders "game only until the sim mirror" and still unmirrored after slice 1: `t.occClaimRelease` (a claim on a target his own ray has read occluded for 4 s is released), `t.offApproachBackoff` and `t.offApproachDropCap` (section 2.3), `t.sharedRadiusMargin`, `t.preemptSettle`. The first needs occlusion age per claim (the lab has `occSince`). The approach pair needs section 2. The last two are small.
- **Interrupts.** A cast is lost in the lab when the caster goes down (`castLost`). A stagger, a bash, a paralysis or a ragdoll on a charging caster does not interrupt his cast, and a foe's cast is never interrupted by the party's blow. Whether a plain hit interrupts an NPC's charge is not decoded (`World.h --draw-spoil` says the same for a bow draw).

### 5.3 Mechanism

- `SimSpell::row`, the predicted engine row, computed by the game's own classifier. `ClassifyArchetype` reads engine records, so the list extract must export what it reads (archetype, delivery, casting type, the flags it tests) and a pure function shared by game and sim does the classification. **That is a native change: moving the pure part of `cast/Archetype.cpp` behind an engine-free input struct. Reported as a finding (12), not made.** Until then the sim carries a copy of the row table with a harness check that fails when native's differs, the pattern the vocabulary generator uses.
- A claim on an unseated or Script row never fires. It holds its hand for the short window, is released, and the spell is held off for the fight. A seated row that draws "unfired" holds for the long window and counts toward the two-failure rule. One function, `Sim::NeverStarted`, mirrors `CastOn.cpp`'s two readers by name.
- `--seats today|all`: `all` is the lab as if Harbinger seated every row. The difference per class is the measured value of a Harbinger seating brief, in J, which is the number that brief needs to be ranked.
- Interrupts: a stagger or a control effect on a body with a charge in flight cancels it and refunds nothing (MODEL, source: the engine's stagger ends the cast animation, which is what `SpellFire` hangs off, `observed-vanilla-cast-sequence`). A plain hit does not (ASSUMPTION, a knob, off by default as `--draw-spoil` is).

### 5.4 Validation against field logs

`calib_cast_delay.py` already joins `[iaus] pick=cast_*` to Harbinger's `[ctcensus]` windows. It gains: per predicted row, the share of claims that never fired and the time each held (`[cast] ... NEVER FIRED: claimed N ms ago ... predicted row R` gives all three), and per spell the hold-offs. `_evidence/deck-run-1119-jesper` has the lines. The lab's `dl.fired%` per row must land inside the field's range per row, not only overall.

### 5.5 CPU cost

None measurable. A table lookup per claim.

### 5.6 Slice boundary

S6 "cast starts": `SimSpell::row`, the two release windows and hold-offs, `--seats`, the four mirrorable 11-17f scalars, the interrupt model, the per-row calibration in `calib_cast_delay.py`. Sim only except the reported native refactor. Does not need environments.

## 6. The tune itself

### 6.1 What a round costs (ESTIMATE, from this branch's measurements and v3's)

Measured here: an IAUS seed run costs 0.03 to 1.0 CPU seconds. A smoke classes pass for one class did 2,058 seed runs in 53 s on 8 cores. The thief's knob table is 480 knobs, 69 live.

Search stages (classes, edge, joint, globals, consts, floor, rating, recalib), full configuration (`FULL`: train 64, holdout 64, confirm 96, 2 passes): per class about 6,000 liveness runs, 20,000 to 35,000 raced sweep runs, and per accepted value about 2,000 gate and cross-world runs. At a mean 0.2 CPU seconds that is 2 to 3 CPU hours a class, more for a T1 row (its values are gated on every cell). **38 cells: roughly 90 to 130 CPU hours.** The joint stage on 38 cells: 38 x 3 configs x 128 seeds x 2 tables, about 29,000 runs, 2 CPU hours, plus one such pass per T1 value left out.

Oracle stages. v3 14.10: 51.2 CPU seconds a natural fight, subject only. The gap stage's first pass is cells x 12 seeds x 5 fights x 2 tables: for 38 cells 4,560 fights, **about 65 CPU hours per world, 260 for four worlds**, plus the every-follower fights (114 CPU seconds each on the mage line) and the re-measures after an accepted value. v3's own figure for 15 cells, 3.4 hours on 16 cores per world, scales to the same number. The band measurement (9.6): 160 fights per caster class with every follower planned, about 7 CPU hours a class, and 15 of the 38 cells hold spells: **about 105 CPU hours**.

**Total for 38 cells on four worlds: about 450 to 550 CPU hours.** On this 16-core host at idle priority with the machine otherwise quiet that is 28 to 35 hours of wall time. With the machine in use it is whatever is left over, which is the point of idle priority.

### 6.2 Where it can be cut without weakening the oracle

"Without weakening" means: the oracle that judges is the same search, with the same ceiling, on the same fights. Cuts are in how often and for whom it runs, never in how hard it thinks.

1. **Share the T1 companions' fights.** Every non-T1 cell's fights hold the three T1 companions. Their oracle decisions are recomputed in every cell's every-follower pass. Subject-only already avoids it in the gap stage. The band measurement does not. Measuring the bands subject-only beside IAUS companions (which is also review F7's objection: the subject is better protected beside oracle companions) cuts that stage about three times and fixes the finding. Needs marth's nod because it changes what the bands mean (11).
2. **Early stopping of the gap per cell.** The gap stage grows a cell from 12 to 48 seeds when its gap is noisy. Stop a cell when its gap's standard error is under the stage's decision threshold instead of at a fixed count. A sequential test on the measurement, not on the oracle.
3. **Do not re-measure what did not change.** After an accepted value for class C only C's gap changes, unless C is T1. The driver's cache already keys on the curve table. Keying on the class's own slice of the table (plus the T1 slice) lets the other 34 cells replay.
4. **Skip dead cells.** A class whose classes stage accepted nothing and whose T1 baseline did not move has the shipped gap. One table instead of two.
5. **The ceiling stays at 128.** `--oracle-ceiling 32` costs a third and v3 14.2 could not show a loss, but it is a weaker oracle by definition, and under the standing rule that is marth's call, not a cost lever (11).
6. **The path cache of 2.7** when environments arrive. Without it everything above is swamped.

Items 1 to 4 together: an ESTIMATED 40 to 50 percent off the oracle stages, so a round near 250 to 300 CPU hours.

### 6.3 Which stage makes the oracle gap the main score

Today the classes stage accepts a value on IAUS's own J: train `d > 2.5 se and d >= 0.15 J`, then holdout, gates and cross-world, all on J. The oracle is a fence only: the oracle-relative survival and heal-timing bands in the class card (`downs/f`, `selfHealLow%`, `healLate%`, `dwh/f`) can reject a value, and the `gap` stage runs AFTER the classes stage and searches only the families its (a) clusters name, inside a bound (`gap_families` 3, `gap_knobs` 12). So "tuning follows the oracle" is true of what gets a second look, and not of what gets accepted.

Design: a new stage, `follow`, between `classes` and `joint`, that makes the gap the score.

- **Score**: for class C, `G(C) = mean over its gap fights of (oracle U - IAUS U)`, paired per fight, subject only, natural bracket plus the class's own scenarios (the gap stage's shape).
- **Search**: the candidates are the classes stage's sweep survivors (every value that beat noise on train, not only the winner) plus the gap stage's cluster-named knobs. A candidate is accepted when it LOWERS G by more than 2 se on the gap seeds, and holds on fresh gap seeds, and passes the unchanged J gates (no class worse, the Knight floor, the card). J stays the fence. The gap becomes the objective. That inverts today's roles.
- **Why the oracle's own U does not move**: the oracle is run on the shipped table's fights once per class and seed (its rollouts use IAUS as the base policy, so strictly it does move a little with the table: the stage re-runs the oracle for an accepted value only, and reports the oracle U shift as a number so a "gain" that is the oracle getting worse is visible).
- **Cost**: the IAUS arm of a gap fight is milliseconds. The oracle arm is paid once per class and seed and cached. So a candidate costs IAUS fights only, and `follow` adds about one gap-stage first pass per world, not one per candidate.
- **Divergences a tune cannot close** ((b), (c), (d) of v3 14.6) are subtracted from the target: the stage reports "closable gap" beside the gap, so a class is not searched forever against a missing road.

The spell choice stage of section 7 and the movement stage of section 8 are the same shape: regret against the oracle as the score, J as the fence.

### 6.4 Validation, slice

Validation: the stage is proven on the tuner's own terms, the racing proof's pattern. On a fixed cache it must accept a planted improvement (a curve moved toward the oracle's pick in one cluster) and reject a planted regression. Slice S7 "the follow stage": `stage_follow`, the cuts 1 to 4 of 6.2, the closable-gap report, tests. Driver only. It needs no environment work. It is in batch C (section 10), which runs beside the world batch, so that the one tune that follows this round has the gap as its score.

## 7. The spell choice pass

marth, 2026-11-23, Deck on 2.11.9: "My tests on deck were better btw. I noticed that the spells being chosen were still pretty ineffective, certainly were probably better options available. But I was unsure if a proper spell tuning pass occuired".

None did. The rounds tuned family and consideration curves per class. The Evoker kept one value (`evoker:4.63.a`, the retreat danger curve). Nothing in any round ranks one spell against another. Per-spell worth comes from the native estimate, whose weights are labelled placeholders.

### 7.1 Does the sim run followers with real learned books?

Real records, unreal books. A lab follower's book is drawn from the list world's castable pool (`Data.h spells`, every spell a book teaches, pruned by `Prune`): `Load.h:291-310` takes 2 to 8 spells he can afford at his skill, at random, plus one heal, plus a staff. The built-in world draws from a small fixture pool.

The field follower: Jesper (750012C6, an Evoker, `_evidence/deck-run-1119-jesper`, `[spellbook]` at 16:42:01) holds **74 offense spells, 4 control, 13 heal, 8 buff, 3 ward, 22 not candidates**. So the field decision is "which of 74", and the lab's is "which of 3". A choice problem that is easy with 3 options and hard with 74 has never been in front of the tuner. Nor has the oracle seen it: its options are the generator's candidates, so with a 5-spell book it never had a better spell to prefer.

Needed: (a) books of field size and shape. A `[spellbook]` and `[iaus-fill] spell` dump of a real follower is test input like a list world: `tools/list_balance` gains `book_from_log.py` that turns those lines into a book file keyed by (plugin, local) ids, and the lab loads it with `--book <file>` for a class. (b) Generated books for classes nobody has fielded: every spell of the class's schools the follower's skill allows, the worst case for choice. (c) Both, because a tune on Jesper's book alone is a tune for Jesper.

### 7.2 What decides spell A against spell B today, term by term

From the field lines of 16:42:30 to 16:42:36 (same lap, same follower, the foe a Draugr Deathlord):

```
cast_control Turn Lesser Undead -> Draugr Deathlord = 1.374 | spell_perks 0.81>1.15 | range 0.12>1.00 | los 0.50>0.98 | recast 1.00 | threat 0.27>0.47 w1.5 | foe_count 0.00>0.48 | affordable | mp_reserve w0.5 | control_worth 1.00>1.00 | aw 3.60 cw 1.00 pf 1.50
cast_offense Reflective Light   -> Draugr Deathlord = 0.950 | spell_perks 0.81>1.15 | range | los | recast | threat 0.27>0.66 | on_player | player_target 0.00>0.89 | current_target | exploit 30>0.53 w1.3 | affordable | mp_reserve | variety | damage 1.00>1.00 | overkill 1.00 | aw 1.77 cw 1.00 pf 1.50
cast_offense Sunbeam            -> Draugr Deathlord = 0.878 | ... exploit 0.00>0.75 w1.3 | damage 0.18>0.65 | aw 1.77 ...
```

| Term | What it is | Decides | Can a tune move it? |
|---|---|---|---|
| `aw` (family action weight, `Catalogue.cpp:446`: control 3.6, heal 2.4, offense 1.769) | one number per family | **cross-family.** Control starts at twice offense. This is why a Turn spell outranks every damage spell in the example | yes: `aw.<family>` shared, `family.<family>` per class. The rounds searched it per class, on small books |
| `damage` (`Cons::DamageValue`: this spell's `SpellOn` over his best spell's on this foe) | within offense | the main within-family term. Reflective Light is his best (96 a cast), Sunbeam reads 0.18 of it | its curve, yes. Its INPUT, no: see 7.4 |
| `exploit` (`Cons::Exploit`: the foe's resist to the spell's element) | within offense | weak-to and resisted | curve and weight, yes |
| `overkill` (foe health over expected damage) | within offense | wasting a big spell on a nearly dead foe | yes |
| `variety` | within offense | repetition | yes |
| `spell_perks` (perk-effect reader, placeholder weights) | every cast family | school mastery, cost and magnitude perks | weight yes, shipped as a labelled placeholder |
| `control_worth` (`controlSec / 10`, times a health term) | within control | a long control on a healthy foe | curve yes. Input capped since 2.11.9 |
| `threat`, `foe_count`, `range`, `los`, `recast`, `on_player`, `player_target`, `current_target` | target terms | which foe, not which spell (equal for two spells at one foe, apart from `range`) | yes, and the rounds did |
| `affordable`, `mp_reserve` | cost gates | a spell he cannot pay, or one that empties him | curve yes. Neither reads cost per effect |
| `effectRate` tie-break (`Generate.cpp:588`, 11-17b) | equal scores | effect per second of cast, with `t.spellCastSec` 1.5 s for every fire-and-forget spell | `t.spellCastSec` is in the driver's GLOBALS |
| the top-five foe list, the class gate, hand and cost drops (`[iaus-gen] dropped ... target 20`) | before scoring | what is never a candidate | no (structure) |

Two readings. First, cross-family choice is the action weights, one constant per family, and nothing asks "what does this control spell buy against what that damage spell buys, in the same unit". Second, within offense the ranking is almost entirely `damage`, and `damage` is magnitude per cast with nothing else in it.

### 7.3 A measure of choice quality against the oracle

**Spell regret**, per decision at which IAUS chose a cast or the oracle did. The oracle's side is its normal search (rollouts to the fight's end, class-bound, his book, his magicka, this foe), restricted to the castable spells. For the subject:

- `regretU` = the oracle's paired lead of its best castable spell over IAUS's pick, in U. This is the truth measure and it is what the stage optimises.
- Two diagnostics that explain a regret without a rollout, printed beside it, computed from the lab's world (which knows the real outcome, not the estimate): **effect per cast second** (health removed, or health restored, or foe-seconds controlled times that foe's damage rate, over claim-to-fire plus cast plus recover) and **effect per magicka**. Regret in each = best castable minus chosen, over best.
- Split **within family** (the oracle's best spell is in the same family as IAUS's pick: a ranking error) and **cross family** (control against offense against buff against summon against heal: a weight error). The second needs one unit across families, and the rollout's U is that unit. The diagnostics convert through the foe's damage rate so a control second and a damage point can be read side by side.
- Reported per class and book, by family pair, with the count, the mean regret and the share of decisions with any regret. `SPELLREG <class> <iaus family> <oracle family> n regretU eps_regret epm_regret` lines, the `GAPDEC` pattern.

The field side: `[iaus-why]` prints the top three with every term, so a field book replayed in the lab (7.1) gives the same decision twice, once as the game scored it and once as the lab's oracle would have chosen. The example above is the first test case: with Jesper's book against draugr the stage must say whether Turn Lesser Undead at 1.374 was right. (Section 5 adds: it keyed an unseated row and could not fire at all on that build. marth's ruling is "run every spell": no spell is vetoed for its row. It stays a candidate, bounded by the never-started release, and Harbinger is seating the rows now, `feat/seat-unseated-casters`. So the lab models the release and the hold-off exactly, and a spell that cannot start today costs what it costs in the game: one short window, then it is held off for the fight.)

### 7.4 Missing from the estimate, against only badly weighted

MISSING: no input exists, so no weight can fix it.

| Gap | Evidence |
|---|---|
| **Time to land** per spell. `effectRate` uses one `t.spellCastSec` for every fire-and-forget spell. Charge time, projectile travel, claim-to-fire by row and hand redraw are not in it | `Generate.cpp:588`. The field's claim-to-fire tables differ by family (v3 13.2) |
| **Channel uptime.** A concentration spell is "counted for 1 s" | `[iaus-fill] spell ... concentration=false (counted for 1 s)`. A stream held 4 s and a stream cut after 0.5 s by a line-of-fire hold read the same |
| **Level caps and immunities** of control, fear, calm, turn. `undeadOnly` exists. The capped effect is judged since 2.11.9 for control. Whether a turn or an illusion can affect THIS foe by level is will-work, learned by trying | `Cons::ControlWorth`. `wwMirror` in the lab |
| **Existing effects.** `activeOn` stops a recast. A different spell with the same effect archetype (a second fire DoT, a weaker armor spell) is not seen as redundant | `SpellEntry::activeOn` is per spell form |
| **Kill-confirm.** `overkill` penalises excess. Nothing rewards the cheapest spell that finishes a foe before it acts again | no fact |
| **Magicka per fight length.** `mp_reserve` is a level. Nothing reads expected fight length against magicka per effect, so an expensive spell early is never weighed against being dry later | the oracle drinks magicka potions 3 to 9 percent of its divergence (v3 14.6) |
| **What a failed start costs.** Not a veto (marth: "run every spell"). Missing is the COST of a start that never fires: the seconds a claim holds a hand before the never-started release | section 5. Moot per row as Harbinger seats it |
| **Duration perks, dual cast, the poison-resist swap** | the fill line's own "left out" list |
| **Armor** for spells that deal physical damage, and **summon worth** in damage-per-second terms | `SpellOn` uses element and magic resist only |

ONLY BADLY WEIGHTED: the input exists, the constant is a placeholder or was tuned on books too small to matter.

- The family action weights (control 3.6 against offense 1.769).
- **Area.** The input exists: `Facts::foesInArea` (the foes inside the spell's area at the target, `Generate.cpp:850-860`), `splashSafe` (no ally inside it) and `Cons::AreaValue` (`foesInArea / 3`). What is weak is its use: it is a separate boost, and `expDamage`, so `damage`, `overkill` and the tie-break, stay one foe's worth. An area spell on four foes ranks by what it does to one.
- `damage`'s curve (0.18 of the best reads 0.65, so a spell five times weaker keeps two thirds of its score).
- `exploit` and its weight 1.3. `spell_perks` and its 1.15 ceiling. `variety`. `overkill`.
- `t.spellCastSec`.

### 7.5 The tunables it exposes, and the stage that searches them

One table, native, `iaus/Core.h` `struct SpellWorth` inside `Tuning` (the `WorthTable` and `LootTuning` pattern: one struct, one name per field, `sw.<field>` in the tuning file and the sim, a `SetSpellWorthKnob` reader, a `test_tune_driver` test that the driver's knob list covers the struct). Fields, each replacing a missing input above with a measured or declared one: `landSecBase` and per-row `landSec[row]`, `channelUptime`, `aoeFoeWeight` and `aoeFriendPenalty`, `redundantEffectScale`, `killConfirmBonus`, `magickaHorizonSec`, `summonDpsScale`, `areaFoesIntoDamage` (how far `foesInArea` multiplies the expected effect), `failedStartSec` (what a start that never fires costs, read from the never-started windows of section 5. Never a veto: marth's ruling is "run every spell"). And ONE shared reader, `Estimate::SpellWorthOn(entry, foe, snapshot, table) -> {effect, seconds, magicka}`, which every cast family's worth consideration calls. Two readers of "what is this spell worth" is how the next 11-13 loot bug is born. "To add a term to spell worth, add a field to `SpellWorth` and read it in `Estimate::SpellWorthOn`." That is a native tier-B change with its own brief. Not made here.

Driver stage `spells`, after `follow`: knobs = the `sw.*` table plus the cast families' `aw`, the `damage`, `exploit`, `overkill`, `variety` and `control_worth` curves. Score = mean `regretU` over field-size books (7.1), pooled over the caster cells for shared knobs and per class for class rows. Fence = the J gates and cards as everywhere. It is a shared-table stage like `worth` and `loot` (`shared_search`), so it is mostly wiring.

### 7.6 Validation, cost, slices

Validation: field `[iaus-why]` decisions replayed (7.3), and after a tune the same replay must show the picks changed where the oracle disagreed. Cost: a 74-spell book makes a caster's generate-and-score about ten times larger (still under a millisecond a lap) and the oracle's option list much longer. The race drops most options after 8 streams. ESTIMATE: 2 to 4 times a caster's oracle fight. Mitigation that does not weaken the oracle: options that are the same outcome on every stream already count as one (v3's duplicate rule), and dominated spells (same family, same element, lower damage, higher cost, same range) can be pruned BEFORE the race, exactly, because a dominated spell cannot be the best.

Slices: S11a "field books" (`book_from_log.py`, `--book`, generated worst-case books, the regret report, exact domination pruning). Sim and tools only. S11b "SpellWorth table" (native tier B, Sonnet from a Fable skeleton, Opus review, then its sim mirror, which is free because the sim compiles native). S11c "the spells stage" (driver).

## 8. IAUS chooses where to be

marth: "This means the sentient AI can now power movement, fully aware of the environment. line of sight, etc. Make sure thats included, and tested in the sim."

So the environments are not only a better test world. IAUS itself decides WHERE to stand, and the sim proves that decision before it ships.

### 8.1 The decision

Today IAUS picks WHAT (a family, a target, a spell). Where he is when he does it belongs to the engine's combat style, plus a handful of point picks made outside the scorer (`Concealment` hide and flee points, the hidden step, the back-off point, the ch.24 approach). Each of those is its own rule set with its own constants.

v4: **a position is a candidate.** There is ONE decider of where he stands: the shared movement pass of 8.7, once per 500 ms window for the whole party. The action facet (his own lap, today's scheduling) never picks a position.

**Candidate spots**, generated from the navmesh around him by ONE function, `Env::Spots(self, snapshot, kinds, budget)`, each tagged with its kind. A kind is a generator rule, not a hard-coded behaviour:

| Kind | How the spots are found |
|---|---|
| firing spot | triangles within his next action's range band of the target with a clear ray to it, nearest by path first |
| cover, break line of sight | triangles from which every ray from the foes that threaten him is blocked. The triangle's own cover bits where the game stored them |
| high ground | reachable triangles above the target's by more than a step, with sight |
| chokepoint | portal edges and door triangles between him and the foe group (few neighbours, narrow width) |
| flank | points behind the target relative to who it faces, reachable without crossing its front arc |
| heal reach | the nearest point from which the recipient is in range and in sight |
| peel | a point between a threatened ally and his attacker |
| kite path | the next point along a route that keeps the pursuer's path longer than his own |
| regroup | a point within the leash of the player or the healer |
| loot route | the next source of the batch (section 3) |
| retreat with an exit | a point away from the threats from which at least one further route leads on. A dead end is not offered, or is offered with its cornered cost |
| reach the unreachable | when his target has no path: the nearest point from which it is in weapon or spell range, else none (and the target consideration below says pick another foe) |

**Considerations over a spot**, each one a `Cons::*` with a curve and a weight in the ONE existing catalogue, each fed by one fact in `Facts`, each fact filled by one geometric reader:

| Consideration | Fact | Reader |
|---|---|---|
| path cost to the spot | `spotPathLen` over his speed | `Env::Path` |
| sight to his target from the spot | `spotSeesTarget` | `Env::Ray` |
| sight FROM the threats to the spot | `spotExposure` (count, or summed threat) | `Env::Ray` per threat |
| line of fire through allies from the spot | `spotFireLineClear` | the existing `Estimate::InLineOfFire` on the spot's position |
| range band of the action he will take there | `spotRangeX` | `Reposition.h` range functions, unchanged |
| exposure time along the path | `spotPathExposedSec` | `Env::Path` corners sampled with `Env::Ray` |
| being cornered | `spotExits` (routes out not through a foe) | `Env::Exits` |
| spacing from allies and from active areas | `spotAllyDist`, `spotInHostileArea` | positions, the v3 area list |
| anchor and leash | `spotLeashX` | the class's leash (ch.23 radius, `kNearPlayer`, `kShortLeash`) |
| stairs and ledges on the way | `spotClimb`, `spotDrop` | `Env::Path` edge kinds |
| hide and sneak exposure | `spotDetected` | `Detect.h`'s formula with real rays |
| target reachability | `foeReachable`, `foePathLen` on the TARGET's facts | `Env::Path` |

**Chosen together, by one decider.** Who decides what, and who wins:

- The **action facet** decides WHAT, as today, on his own lap: a family, a target, a spell. It keeps every consideration it has.
- The **movement pass** decides WHERE, once per window. For each follower it scores (action, spot) pairs for the action he holds when the pass runs AND for the next two of his last ranked list (the action facet's own ranking, cached with the picture). So "a spot for a spell he can then cast" is real: the pass may choose a spot that serves his second-ranked action better than his first, when the pair scores higher.
- The pass publishes, per follower, the spot and the action it was chosen for (`spotAction`). The action facet reads two things back as plain facts: where he is going (its range, sight and line-of-fire considerations are evaluated at the committed spot once he is inside its radius, and at his own position before that), and `spotAction`, which gets the existing momentum bonus. It is a bonus, not an order.
- **Position wins inside a window. Action wins across windows.** While a spot is committed the action facet cannot move him. It can only choose among actions, and those that work from the spot score better because their range and sight facts are good there. If it picks another action anyway (a heal the moment an ally drops), he does it from where he is if it can be done, and the next pass, at most one window later, plans for the action he then holds. An action change is one of the events that marks him for the next pass. It never triggers a pass.

The pass pairs an action only with spots that make sense for it: a cast with firing spots for that spell's range band, a heal with heal-reach spots, a melee attack with reach points and flank points, a retreat with exits. "Stay here" is always a spot, with zero path cost. The pair's score is the action's last score times the spot's considerations, so a strong spell from a spot he can reach in one second beats a stronger one from across the room. The existing act.attack veto for a waived foe, the range vetoes and the line-of-fire refusal stay where they are in the action facet. What changes is that the pass offers the spot from which they no longer bite.

**Per class and playstyle.** Spot kinds are gated by the class row exactly as families are (`ClassGate`): a Knight is offered peel and chokepoint and never retreat, a Thief hide and flank, a healer heal reach and regroup. Weights per class live in `ClassCurves` rows like every other class weight, searched by the tune.

**Hysteresis.** He never dithers, by three mechanisms that already exist for actions and are reused inside the pass: momentum (the spot he is walking to gets a `t.postureMomentum`-style bonus until he arrives or it becomes invalid), a commit per leg (a committed follower is not re-scored unless an event of 8.7 marked him), and a minimum gain (a new spot must beat the current by `spotPreempt`, the `t.preempt` pattern). The `osc/min` metric of 2.5 is the gate on all three. The cadence of the decision itself is in 8.7.

**One table.** New tunables are fields of `Tuning` with `t.spot*` names and rows of the consideration catalogue. New kinds are rows of one `kSpotKinds` table (name, generator function, which families may pair with it). "To add a spot kind, add a row to `kSpotKinds` and its generator in `iaus/Spots.cpp`. To add a consideration, add a `Cons` and its `Facts` field. To add a geometric fact, add a method to `Env` and fill it in `Spots.cpp`, nowhere else."

What is removed in time, not at once: `Concealment`'s own pick rules, the back-off point, the hidden step and the approach's "walk toward the pinned foe" become spot kinds scored by the same catalogue. Each moves over only after its spot kind reproduces its field behaviour in the lab.

### 8.2 One code path for game and sim

The scoring, the spot generation, the route search and the ray logic live in `native/iaus` (`Spots.h/.cpp`, `EnvQuery.h`), pure, engine-free, compiled into the sim as `Generate.cpp` is today. Underneath is a small interface:

```
struct EnvView {                       // iaus/EnvQuery.h: what the pure layer may ask. No engine type in it.
    int   TriAt(Vec3 p) const;         // -1 = off the mesh
    Span<Tri> Tris() const;            // vertices, neighbours, flags, cover, edge kind (portal, ledge up, ledge down, door)
    Span<Door> Doors() const;          // triangle, open / closed / locked, key
    Span<Seg> Walls() const;           // sight blockers the view knows (boundary walls, boxes, collision when present)
    uint64 Stamp() const;              // changes when a door or a triangle changes: every cache keys on it
};
Path  FindPath(const EnvView&, Vec3 from, Vec3 to, BodyClass);   // ONE implementation, game and sim
Sight CastRay(const EnvView&, Vec3 from, Vec3 to);               // geometry rays (see below for engine rays)
```

**The sim** implements `EnvView` over an extracted `.mfoenv` (or a dumped one, 8.6).

**The game reads the ACTIVE navmesh.** marth: "Instead of extracting it reads the active navmesh". No extracted and no shipped environment data in the game, ever. The game's `EnvView` is built from the engine's own navmesh objects of the loaded cells, with their live state: closed and locked doors, triangles the engine disabled or cut, and runtime obstacles where the engine exposes them.

What the game side needs, and how sure each piece is:

| Need | Status |
|---|---|
| The navmeshes of a loaded cell | **Already read in shipped code**: `native/logistics/LootReach.cpp:40-165` (the loot walk's connectivity pre-check) takes the cell's `spinLock`, walks `GetRuntimeData().navMeshes`, finds the triangle under a point (`FindTriangle`) and flood-fills neighbours, edge portals and door portals. It runs on the MAIN thread, posted, with its verdict cached, because a cell unload happens on main. It treats closed doors, obstacles and enable/disable portals as passable and answers Island only when certain. That file is the pattern and the proof the members can be read on the shipped runtimes: the snapshot builder is the same walk under the same lock, copying into plain arrays instead of flooding. Declaration: `TESObjectCELL` runtime data `navMeshes` (`NavMeshArray`, `BSTArray<BSTSmartPointer<NavMesh>>`). DECLARED in the fork (`RE/T/TESObjectCELL.h`). The member's offset is VERIFIED on 1.6.1170 and 1.7.104 as the same (`Docs/ENGINE_NOTES.md` layout table, the `navMeshes 0x80` row, already read by `LootTake.cpp` and `Lotd.cpp`). 1.5.97: NOT verified here, own row needed (principle 11) |
| Vertices, triangles, flags, neighbours | `BSNavmesh::vertices / triangles`, `BSNavmeshTriangle {vertices[3], triangles[3], triangleFlags, traversalFlags}` (size 0x10, the same 16 bytes as the NVNM record the extractor decodes). DECLARED in the fork's `RE/B/BSNavmesh.h` and noted in `Linux-Native-Tools/actor-ai-and-packages.md:215` (`triangles` at 0x028). `vertices`, `triangles`, the edge portals and the door portals are exercised by `LootReach.cpp` in the field on 1.6.1170. The members it does not read (`closedDoors`, cover edges, the grid, obstacle data) are NOT verified against the disassembly on any runtime, and none is verified on 1.5.97 here. CommonLib declarations are not ABI-trustworthy (principle 6): each needs a disassembly check per runtime and a `VERIFIED-ADDRESSES`-style row |
| Edge links, ledges, portals | `BSNavmeshEdgeExtraInfo {type: portal, ledge up, ledge down, enable/disable portal}`. DECLARED. Meaning of the types as the pathfinder uses them: needs RE or a probe (this also settles the extractor's `LINK.kind` open item) |
| Door state | `BSNavmeshTriangleDoorPortal`, `BSNavmeshClosedDoorInfo` (a `BSPathingDoor` and a triangle). DECLARED. Whether `closedDoors` is the live list the pathfinder consults: needs a probe (open a door, dump twice) |
| Runtime obstacles | `BSNavmeshObstacleData`, `BSNavmeshObstacleUndoData`. Forward-declared only. Needs RE. Not required for a first version: an obstacle the view lacks shows up as a Movement Blocked leg, which the design already handles as a fact |
| Point location | `BSNavmeshGrid` (DECLARED). Not needed: the snapshot builds its own grid |
| Pathing cost as the ENGINE computes it | not needed and not used. The pure `FindPath` runs on the snapshot so game and sim share it. The engine still walks its own path when a channel moves him. The two can disagree. That disagreement is a metric (the leg's travelled length against `FindPath`'s, logged per leg) and a calibration input for the edge costs of 2.2 |
| Rays | **In the game the engine's rays are the authority for line of sight and line of fire.** marth: "I would lean on the rays, but certainly pull what can be done." The existing rays come first: `Sightline`'s `[los]` verdicts (three rays, own ray and engine ray, a cache) and the line-of-fire guard's. The active navmesh answers reach and path, never sight. Engine rays run on the MAIN thread only, so the movement pass of 8.7 asks for its rays as one batch, the main thread answers them spread over the frames inside the decision window, and the answers land in the shared picture. The snapshot's own geometry (boundary walls) is used for one thing in the game: to choose WHICH rays are worth asking (a spot with a wall between it and the target is not asked about). It never overrules a ray. In the SIM there is no engine, so geometry rays stand in for engine rays, with the error of 8.5 |
| Threading (INVARIANTS #4, #83 to #85, CLAUDE.md "Threading") | the navmesh is engine state that the main thread mutates (cell attach and detach, doors, obstacles). The worker must never walk it. So: a **main-built snapshot**, the perk-effects pattern (#85: built on the main thread, read anywhere). `MainThread::Post` builds an immutable `EnvSnapshot` per loaded cell (plain arrays, no engine pointer), publishes it by atomic shared pointer, and rebuilds on cell attach, cell detach and door events. The worker reads snapshots only. Nothing is pending across a save (#83): a snapshot is derived state, dropped in `ResetAllState` after `StopPump()`, never serialised. No co-save change |
| Budgets | for the party's pass as a whole, 8.7's table (`kMoveBudget`). Path lengths cached per (snapshot stamp, triangle pair). A pass that hits a budget scores fewer spots, never stale ones. The action facets are served by the pump at 133 ms times the party (1.3 s a lap for ten), and the movement pass of 8.7 does not ride that round robin at all: it runs once per `moveDecisionSec` for the whole party (principle 9: sized from its own cadence) |
| Runtimes | 1.6.1170 first (proven there ships there), 1.5.97 and 1.7.104 each with their own verified layout rows. A runtime whose rows fail the self-check gets NO environment view, and IAUS degrades to today's behaviour (spot = "stay here" only, the engine's combat style moves him). That is a documented contract (framework absent means legacy path), not a mask, and it is logged loudly once |

No list-specific data: the game reads what is loaded, whatever the load order.

What needs RE or a probe before any native slice, in order: (1) `BSNavmesh` member offsets on three runtimes, (2) a passive dev-build dump of a loaded cell's navmesh compared with the extracted cell (this is the parity check of 8.6 and it IS the probe: principle 5, observe before building), (3) door-state liveness, (4) edge extra info semantics, (5) obstacles.

### 8.3 Execution: which Harbinger channels carry it

IAUS decides a spot. Harbinger moves the body, so the engine's own path following and animations stay (animations are required for all actions, standing rule).

**A held world point already exists.** ch.24 CombatApproach with `kApproach_Point` (ABI v39, `APMF_API.h:829-855`): the centre is a world point (`param.pos`, target 0), `param.fval` is the radius, the actor fights the whole way, arrival ends the claim unless `kApproach_Hold`, and a point the engine cannot path to ends it as `kApproachState_EngineDropped`. With `kApproach_Hold` he stays within the radius of the point until the client releases it. MFO uses both today: `apmf/GroundApproach.cpp` (give ground: the point, ends on arrival) and `apmf/Disengage.cpp:104` (point and hold: his combat area is the retreat point, the engine paths him there at its run speed). So the first cut of this note was wrong to ask for a new facet for "hold this spot", and to quote v2's "needs a combat area centred on a point" as open: v39 is that. Harbinger does not test the point. Choosing a reachable one is the client's job, which is exactly what `FindPath` on the active navmesh is for.

| Channel | Carries today | Serves which spots |
|---|---|---|
| ch.24 CombatApproach, on a ref (radius, hold, standoff) | walk toward a pinned foe to regain sight (`OffenseApproach.cpp`), close on a heal recipient (`CombatApproach.cpp`) | target-relative firing spots, heal reach, reach the unreachable |
| ch.24 CombatApproach, on a POINT (`kApproach_Point`, with or without `kApproach_Hold`) | give ground, the disengage run | **every spot kind**: firing spot, cover, high ground, chokepoint, flank, peel, kite, retreat. Point plus hold is the spot claim |
| ch.19 travel (to a ref or cell, arrival radius 50 to 512) | loot and errand legs, out of combat | loot route. Ends on the actor entering combat, so not a combat mover |
| ch.23 pursuit leash (anchor, radius) | keeps him near the player | regroup, and the leash as a constraint. Per the ABI note a leash still wins over a ch.24 point |
| ch.21 EngageOnSight (entry foe) | the entry | unchanged |
| ch.25 CastGuard (`kIntent_CastGuard`: the line-of-fire and area guard on his own casts) | refuses or holds a cast through a friend | not a mover. It is the engine-ray authority for line of fire that the pass reads |
| ch.31 CombatMove (`kIntent_CombatMove`, ABI v38: one melee move. The held guard and the power attack ride it) | block, power attack | not a mover |

What the point claim does NOT express, and so what a Harbinger brief (H1) is still for. It is smaller than first written:

- **Stand still.** `kApproach_Hold` keeps him inside R "moving tactically inside it". A firing spot behind a pillar is lost if he circles out of its two metres. Needed: a hold that pins him, or a radius the engine honours down to a body width. Which of the two the engine already does at a small R is NOT known: it is the first thing to observe.
- **Facing.** Nothing says "face this ref" or "face this heading" while he holds. A cover spot is only cover if he looks out of it the right way.
- **Gait.** The point claim runs. A sneak approach, a walk, or a sprint is not a parameter.
- **Strafe**, and any motion defined relative to a foe's facing.
- **Corridor choice.** The engine picks its own path to the point. A route the pass refused (exposure along it) can only be forced as a sequence of point claims on `FindPath`'s corners. Whether the engine then follows corner to corner without stalling is not observed.
- **Field status.** The point road is shipped and field-run for the disengage and give-ground cases only. Its behaviour as a general mover is UNPROVEN: melee classes holding a point while foes are in reach, a point on another floor, a point behind a door, a point claim renewed every 500 ms window. Each is a probe before the design leans on it (principle 5: disassembly and an ABI comment prove the path exists, not that it runs).

marth's ruling (11, item 9): the spot scoring and the Harbinger side are built TOGETHER. So H1 is not "after". It is the same batch as the native movement work: observe the point road as a general mover, then add to Harbinger only what the observation says is missing from the list above. The lab models both (`--position-road point|pinned`: `point` is today's ABI as documented, `pinned` adds stand-still and facing), and the difference per class in J and in the pathing metrics is the measured value of each H1 item.

### 8.4 The oracle plans over positions too

The oracle's options gain the spots: every (action, spot) the generator offers, plus spots of every kind its class may use that the generator did NOT pair (so "IAUS never offered the spot the oracle used" is a (c) divergence, counted like a missing family). Class-bound as always: `ClassRefuses` reads the same `kSpotKinds` gate, and a spot that needs stand-still or facing is refused under `--position-road point` with its own refusal token. The existing `ext:clear_line`, `ext:get_sight`, `ext:step_back`, `ext:sprint_back`, `ext:to_player`, `ext:to_healer` are all special cases of a spot and are retired into it, each only after the spot version reproduces its numbers.

Cost: options per decision grow from about 6 to about 6 times the spots per action. The race drops most after 8 streams. ESTIMATE: 2 to 3 times an oracle fight, on top of 2.7. This is the largest cost in the whole design and the reason 6.2's cuts come first.

### 8.5 Proof in the sim

Each behaviour is a named environment scenario with a pass rule, built on a synthetic fixture (so it runs with no game data and sits in the CLI checks) and replayed on a dumped field environment when one exists.

| Scenario | The field case | Fixture | Pass |
|---|---|---|---|
| `lost-sight-firing-spot` | an archer or a mage whose target steps behind a wall stands and waits (ch.24 walks him only after 2 s occluded, `[offense-approach] ... occluded for 1997 ms`) | L corridor | he moves to a firing spot within `t.spotCommitSec`, `holdUnreach` near 0, his fired share of chosen casts at the level of the open room |
| `ridge-self-occlusion` | Adelinda took a spot from which a ridge hid the foe from herself | exterior ridge with LAND heights | the spot behind the crest is never chosen while a spot with sight is in budget. With `--v4 los` terrain off the lab REPRODUCES the bad pick (proof the scenario tests the mechanism) |
| `tower-stairs` | a foe on a tower top with stairs | stair tower | melee reaches the top by the real path. An archer picks a firing spot instead of climbing when one exists. Nobody stands at the foot looking up |
| `above-through-wall` | Cicero attacking one above him through a wall | two floors, no stair in reach | `foeReachable` false: he takes another foe, or a spot that reaches him, or holds. `holdUnreach` inside its bound. Never a pin on the unreachable one |
| `doorway-block` | melee blocked in a doorway | two rooms, one door | one body in the door at a time, the second takes another route or a spot covering the door. `reblock/f` and `osc/min` inside bounds |
| `healer-round-corner` | a healer out of reach of a recipient round a corner (the heal claim's occluded bound releases it, `HealOccludedBound`) | U corridor | he walks to a heal-reach spot. Allies down while he holds a heal inside its band |
| `dead-end-retreat` | a retreat into a dead end | a room with one exit, foes at the exit | the dead end is not chosen while an exit route exists. When none exists he does not retreat (the cornered consideration), and the retreat family's score says why |

The gates: the six odd-pathing metrics of 2.5, per class and per environment class, as pass or fail against their oracle-relative bounds. A tune that raises J and fails a pathing gate is rejected, like a class-card failure today.

Tune stages: `spots`, one per class after `follow`, searching the `t.spot*` scalars (shared) and the per-class spot weights, scored on the gap as in 6.3, fenced by J, the cards and the pathing gates.

**Where the sim's line of sight comes from, and its error.** From the three layers of 2.4. The extractor has plugin data only: navmesh, placed references and their OBND boxes. It has no collision. Indoors a room is often one or two large statics whose box is the whole room, so boxes are useless as walls there, and the navmesh boundary is the wall. That layer is wrong where sight and walkability differ: windows, railings, balconies, tables, low walls (it blocks sight it should not), and thin pillars or statics on walkable floor (it lets sight through unless the box layer catches them). Outdoors the terrain is the main blocker and needs LAND heights.

Is mesh collision from the BSAs required? **Not decided by argument. Decided by a number.** The error measure: geometry verdict against the engine's own `[los]` verdict at the same positions. No existing `_evidence` log can give it, because a `[los]` line prints the two actors and the verdict and no position (`[los] 0x750012C6 -> 0x00000014: OCCLUDED (own ray, all 3 rays blocked, end margin 48u)`). So today the sim's LoS error against field lines is **unknown, and stated as unknown**. It becomes known with 8.6: every dump carries the engine's verdicts with positions, and replaying them through `CastRay` gives a confusion matrix per environment class. Rule: if the geometry layer disagrees with the engine on more than 5 percent of rays in any environment class (PLACEHOLDER threshold, marth's to set, 11), collision extraction is built for that class. How it would be extracted: `REFS.modelOff` names the NIF. A reader for BSA archives and loose files, then the NIF's collision tree (`bhkCompressedMeshShape`, `bhkMoppBvTreeShape`, convex and box shapes), flattened to triangles in ref space and placed by the ref's transform, written as a new optional `COLL` section. That is a real slice (ESTIMATE 2,500 to 4,000 lines with its tests, Havok packed formats are the risk) and it should not be started on a guess.

### 8.6 The active navmesh: a dump for replay, and a parity check

Two consequences of "it reads the active navmesh".

**(a) A dev-build dump.** In `MFO_DEV_SELFTEST` builds only (personal builds, never a release, standing rule), a passive, rate-limited, config-gated writer (no hotkey: probes are fully passive). On a trigger from the log side (a leg ends BLOCKED or STUCK, an approach ends ENGINE DROPPED, a follower goes down, a spot's geometry verdict disagrees with the engine, or every N minutes in combat) it posts to the main thread and writes the `EnvSnapshot` of the cells around the party to `Data/SKSE/Plugins/MFO_EnvDumps/<time>.mfoenv`, in **the same `MFOENV` format the sim loads**, with a `LIVE` section: every party member and foe in the area (position, facing, base id, health), the legs in flight with their destinations, door states, and the last `Sightline` verdicts with both positions. Size bound per file and per session, counted and logged. A field case then replays in the sim exactly where it happened: `sim --env <dump> --replay-live` places the bodies from `LIVE`.

**(b) A parity check.** `tools/envextract`-side script (or `tools/iaus_sim/env_parity.py`), dump against the extracted cell of the same id: triangles matched by vertex positions, counts, flags, neighbour agreement, door rows and their state, edge kinds, and the share of walkable area present in one and not the other. Output: one line per cell and a summary per environment class, "how far the sim's world is from the live one". What it is expected to find, each a decision input: cells the list's plugins change that the extractor resolved differently, navmesh the engine cuts at runtime (obstacles, disabled triangles), doors whose state differs from the plugin (quests, locks), and initially disabled references a script enabled. The parity number per environment class goes beside every result measured on that class.

Both are small. The dump is the writer half of `envfile.h` plus a main-thread walk, and it is also the probe that verifies 8.2's offsets by showing the same triangles the extractor decoded. It is tier A because it reads engine navmesh structures: Fable authors, Opus reviews, on its own brief, with the layout verification first.

### 8.7 Cadence: a slow, shared decision, and who stands where

marth: "Remember to keep the tick rate slow, no need for any action to be faster than 500 ms for this type of choice". And: "I wouldnt take turns, all followers will share teh available info, so this AI facet doesnt need turns".

**One pass for the whole party, not a turn per follower.** The action facets keep their scheduling (the round robin of the 133 ms pump). The movement facet does not use it. Once per movement decision window the worker builds ONE shared party picture and every follower's spot is decided from it in the same pass.

- **The window.** `Tuning::moveDecisionSec`, a named tunable (`t.moveDecisionSec`), default 0.5, with a hard floor of 0.5 in the reader: a file value under it is clamped and logged. No follower gets a movement decision more often than that.
- **The shared picture** (`iaus/PartyPicture.h`, pure): positions of the party and of the foes any member has in his snapshot, each foe's target, every candidate spot (one pool for the party, a spot is a triangle and a point, tagged with its kinds), who is committed to which spot, and the geometric facts. **A geometric fact is computed once and reused by every follower**: a spot's sight to a foe is the same fact whoever asks, so it is keyed by (spot, foe), not by follower. Path length is keyed by (triangle, triangle). The picture carries the snapshot stamp and its own time, and a fact carries its age.
- **Two phases inside one window, because rays are on the main thread.** Phase 1 (worker, at the window's start): spots from the navmesh snapshot, paths, and the list of rays worth asking. Phase 2 (main thread): the ray batch, spread over the frames of the window under a per-frame cap. Phase 3 (worker, at the window's end): score and assign with the answers. So a sight fact is at most one window old when it is used, and a decision made at time t was asked at t minus 0.5 s. That latency is part of the model and the sim runs with the same one.
- **Commit.** A follower with a spot keeps it until he arrives or a REAL event invalidates it: his target died, his path ended blocked, sight from the spot was lost (a ray answer, not a guess), he was hit hard (the `burst` read of 9.1 over a line), the player gave an order, combat ended. An event marks him for the next pass. It never runs a pass early: the next decision is still at the window's end, never under the floor. A follower who is committed and unmarked is not re-scored. He enters the pass as a fixed assignment the others plan around.
- **Executing the move** stays Harbinger's and the engine's job at their own rate. The pass only files, keeps or releases claims.

**Assignment: they decide together, so who takes which spot is one rule.** Deterministic and independent of any order the followers are stored or iterated in:

1. Committed followers hold their spots.
2. Score every remaining (follower, action, spot) triple with the considerations of 8.1.
3. Take the highest score in the whole table. Ties break by the follower's FormID, then by the spot's triangle index. That follower gets that spot.
4. Mark what the choice costs the others, through the same considerations, not through special cases: spots inside his spacing radius, the SAME doorway or portal edge (one body per portal, the doorway rule of 2.3), spots whose lane to their target crosses his lane or his body (line of fire), and a bonus for a spot that sees the foes threatening him (cover each other). Re-score only the triples those marks touch.
5. Repeat from 3 until everyone has a spot. "Stay here" always exists, so the rule always ends.

A globally highest-first rule has no first mover: swapping two followers' places in memory cannot change the result. Two followers never take one spot because a taken spot leaves the pool. With a party of ten and a pool under 64 spots the table is at most a few thousand triples, so an exact assignment (the Hungarian method on the same scores) is affordable later if the greedy rule's regret against the oracle is measurable. The lab reports that regret.

**Budgets, for the pass as a whole** (ESTIMATES, each measured by its slice, each a named constant in ONE table `kMoveBudget`):

| | Per decision window | Per second (two windows) | Where |
|---|---|---|---|
| Candidate spots in the party pool | 64 | | worker |
| Path searches (after the triangle-pair cache) | 80 for a party of ten, 0.1 to 0.4 ms each | 16 to 64 ms of worker time | worker |
| Ray requests | at most 16 a frame, so at most 16 x the frames the window holds: 192 at 24 frames a second (12 frames), 480 at 60. The pass plans for the FLOOR, 192. A request the window could not serve is carried to the next window and its fact stays marked unanswered. It is never dropped and never guessed | 384 at the floor | main thread, about 5 to 20 microseconds each (ESTIMATE for an engine pick, to be measured by a probe before the budget is trusted): under 0.3 ms in any frame, 2 to 8 ms a second |
| Triples scored | up to 10 followers x 3 actions (his held action and the next two of his ranking, 8.1) x the 64 pooled spots his kinds allow = at most 1,920, typically a quarter of that | | worker, tens of microseconds each: 10 to 40 ms |

The rays are the tight budget. Worst case without sharing would be 64 spots x 5 foes x 3 rays = 960 a window, five times the floor. What makes 192 enough: a fact is keyed by (spot, foe) and shared by the party, a fact answered in the last window is reused while neither end moved a triangle, the snapshot's boundary walls remove the rays whose answer is certain, and spots are asked nearest and best-scored first, so what is left unasked at the window's end is the far tail. A spot whose sight was not answered is scored as UNKNOWN (the catalogue's existing not-applicable input, `In::Off()`), never as clear.

So a full party costs the worker about 30 to 100 ms of every 500 ms window and the main thread well under a third of a millisecond in any frame. When a budget is hit the pass scores fewer spots, nearest first, counts it and logs it once per fight. It never uses a stale fact as fresh.

**How it fits the scheduler work (ClickUp 1dfcuabd439, a 250 to 500 ms decision window).** As the coordinator describes that task, the scheduler gets a decision window of that size. The movement pass is one consumer of it at its slow end: `moveDecisionSec` is a whole multiple of the scheduler's window, the pass is one job in the window (not one per follower), and its commit time is at least two windows. The task itself was not read for this note, so the fit is stated from the description and must be checked when either is built.

**The sim runs the same cadence.** One movement pass per `moveDecisionSec` for the whole party, the same two phases with the same one-window ray latency, the same budgets and the same assignment code (it is `native/iaus`, compiled in). The oracle is asked for a position at the same points and no oftener. A lab that let him re-decide every 133 ms would tune a creature the game does not have.

### 8.8 Traversal abilities: what he can do beyond walking

marth: "I have followers can parkour(or simlar name) installed on both lists. If followers can hadenle this movement, sentient AI would know. We really want to sell the sentience, so our eye for detail in these types of things is important".

IAUS knows, per actor, what he can do beyond walking (drop down, jump, vault, climb, slide, ladder doors), plans with it, and plans without it where it is absent.

**What is known, and how sure.** From the coordinator's read of the Deck install (Follower Parkour Plus 2.8: `FollowerParkour.dll` and its ini, on SkyParkour V. It ships under the GPL: READ ONLY, no code is ever copied). Everything below is from the ini and the DLL's strings, so the BEHAVIOUR IS NOT VERIFIED: a scanner over followers, and over every NPC when `enableForAllNPCs` is true (it is on that list, so foes too). A vault is not limited by the climb slots. A CLIMB happens only when the PLAYER is at least `climbHeightDiff` 100 units above the actor and within `climbMaxDistance` 2000, with at most one friendly and one hostile climber at once. The trigger is a "stuck gate": his speed and velocity while he pushes at a ledge. A slide tackle at 25 percent on humanoid foes. A landing roll. `kNoSim` set during a move, with a 4 s watchdog. Graph variables `SkyParkourLedge`, `SkyParkourOngoing`, `SkyParkourSliding`, `SkyParkourLowerBody`. Graph events `SkyParkour_Start`, `SkyParkour_Stop`, `SkyParkour_Interrupt`. No exported API was found. LoreRim's list has the player's SkyParkour and no follower parkour mod was found there, while marth believes both lists have it. So: **capability is DETECTED at run time, per actor, never assumed from a list.**

**(1) One capability reader.** `iaus/Traversal.h`, pure: `struct Abilities { bool drop, vault, climb, slide, ladderDoor; float maxUp, maxDown, maxGap; float moveSec; Conditions climbWhen; }` and ONE function every consumer calls, `Traversal::Of(actor facts) -> Abilities`. Its inputs are generic sources, one row each in ONE table `kTraversalSources`:

| Source | What it proves | Mod-specific? |
|---|---|---|
| the navmesh's own drop links (kind 2) | a way down exists in the data. Not that followers take it | no |
| a graph variable is PRESENT on his behaviour graph | he runs a graph that knows such moves | the variable names come from an adapter row |
| an event OBSERVED on this actor: a start, then a stop, with his height before and after and the time between | what he really did: this is the only source that sets `maxUp`, `maxDown` and `moveSec`, and it teaches per actor (the reach book's pattern: learned, session-lived, seeded conservatively) | the event names come from an adapter row |
| a failed attempt observed (a start, then an interrupt, or the watchdog) | lowers the learned bound | adapter row |

An adapter row is data: `{ name, graph variables, start / stop / interrupt events, declared conditions }`. One row for SkyParkour-family graphs. No code path names a mod. With no source present, `Abilities` is all false and everything below is exactly today's behaviour. To support another traversal mod, add a row.

**(2) Path costs, spots and foe reach use it.** `FindPath` takes the body's `Abilities`. A drop, a vault or a climb is an edge ONLY while its conditions hold at the moment of the search, and the conditions are data too: for a climb, the declared ones (the player at least 100 above and within 2000, and the single friendly slot free, which the shared picture of 8.7 knows because it knows who else is committed to a climb). When they do not hold, the edge is absent and the route goes by the stairs. An ability edge costs its learned `moveSec` plus an uncertainty price that falls as observations accumulate. Spots: high ground and the retreat kinds gain spots reached only through an ability edge, scored by the same considerations. Foes: with the all-NPC setting a foe has abilities too. `Traversal::Of` is called for foes, so "he is safe on that ledge" is false when the foe in front of him has been seen to climb, and `foeReachable` and the retreat spot's cornered read use the foe's abilities, not the follower's.

**(3) MFO and Harbinger must not fight it.** A follower pressing into a ledge to start a move, or inside one, looks to today's code exactly like the failures it hunts. Each reader gets the one fact `Traversal::InMove(actor)` (the ongoing variable or an observed start with no stop, bounded by the watchdog) and `Traversal::AtLedge(actor)` (the ledge variable, or pressing at a known ability edge), and must hold off while either is true. The audit list, each a native file to check before the native slice is briefed, none changed here:

| Reader that would misread it | What it must not do mid move |
|---|---|
| Movement Blocked handling of ch.19 legs (`logistics/LootTravel`, the BLOCKED and DONE-WHILE-WALKING ends) | end the leg, record a GATED fact, repath |
| stuck-at-origin and the stuck rescue (`LootNeed.h gateRepeatU`, `Service.cpp`) | count the press as stuck evidence |
| `apmf/OffenseApproach.cpp` ENGINE DROPPED and its backoff and drop cap | read the pause as a failed path and block the foe for the fight |
| the chase cap and `foeReachable` | drop or re-pick the foe he is climbing toward |
| cast claims (`cast/CastOn.cpp`, the never-started release of section 5, `StrikeReady`) | claim a hand, or release a claim as never started, during the move. A `kNoSim` window is not a cast failure |
| the act.attack pin and target switches | re-pin or re-target mid move |
| Disengage, hide and back-off runs, the leash | start a run or pull him back mid move |
| the movement pass itself (8.7) | treat "no progress" as an invalidating event. A move in progress is a commitment with the watchdog as its bound |
| `[stall-probe]` and the pathing metrics of 2.5 | count the move as stuck time. The lab's `stuck%` excludes it and reports traversal time on its own line |

**(4) Can he be ordered to do it?** There is no API in what was read. The trigger is the mod's own stuck gate: he pushes at the ledge. So a deliberate traversal is expressed with what exists: the route's corner is the foot of the ledge, squarely facing it, and the leg holds him there (the ch.24 point claim with a small radius, and a facing once H1 adds one), and the mod does the rest. That is a request, not a guarantee, so the move's outcome is observed (source row 3) and a failure falls back to the stairs route with the edge priced up. A proper order would be a Harbinger traversal facet with the mod's cooperation or its own animation road: its own brief, not designed here. And since the mod is GPL, MFO stays MIT by never linking to it and never copying from it. It reads graph variables and events, which any plugin may observe.

**(5) The sim.** `--v4 traversal=off|drops|parkour` and a per-actor ability set with the declared conditions as data (`--traversal-file`, defaults from the adapter row, marked UNVERIFIED until the probe's numbers replace them). Scenarios, each run with and without the ability, the pass rule being that BOTH are sensible: `ledge-shortcut` (a foe above, the player above: with climb he climbs when the slot is free, without it he takes the stairs, and nobody stands at the wall), `ledge-slot` (two followers, one slot: one climbs, the assignment of 8.7 sends the other round), `ledge-player-below` (the climb condition fails: stairs, no pressing at the wall), `foe-climbs` (a mage's safe ledge is not safe from a climbing foe), `drop-retreat` (a drop as the exit of a dead end, and no drop when the ability is off). The oracle is class-bound and actor-bound: it may use an ability only when `Traversal::Of` grants it.

**(6) The passive field probe**, so the numbers are measured and not read off an ini. Config-gated and rate limited, no hotkey, dev and release builds alike since it only observes. Per traversal event on a follower, or on a foe within the party's fight: actor, the event, position and height at the start and at the stop, duration, the player's position and height, the triangle and link kind under him at both ends when the navmesh snapshot exists, who else was in a move, what MFO had in flight for him (leg, claim, pin, run), and whether any of the readers of (3) fired during it. And the same line for a plain drop link taken with no graph event, which is the check the extractor's review asked for: **whether followers use the navmesh's own drop links in the game has not been observed, and nothing in the movement design relies on them until this line has shown one.** `calib_traversal.py` turns those lines into the ability file the lab loads.

### 8.9 Trust: the game has to know when the world is weird

marth: "The in game side will need to know if it actually runs into wierdness."

The sim's library skips anomalous areas (1.4). The game cannot skip the place it is standing in. A list with five hundred mods has navmesh that floats, links that point at nothing and doors that are not there, and a movement facet that believes such a mesh walks followers into walls with full confidence. So the active navmesh and what followers live through on it are both read for trouble, by ONE reader, `iaus/EnvTrust.h` (pure): `Trust::Of(region) -> { level, reason, since, evidence }`. A region is a navmesh, or a connected patch of one around a point (a grid cell of the snapshot, about 512 units), so one bad doorway does not condemn a dungeon.

**Static signs**, checked on the main thread when a cell's snapshot is built, each a row of ONE table `kTrustSigns` with its threshold:

| Sign | Read from | Says |
|---|---|---|
| a mesh far from the ground around it | a few vertical engine rays down from sampled triangle centres (budgeted, at build time, not per window) | floating or buried navmesh |
| a link to a missing or stale triangle | the edge portal's mesh id and triangle index against what is loaded | a plugin conflict left a dangling link |
| one-way neighbours | triangle A names B and B does not name A (the extractor's validator reports the same on vanilla at 0.005 percent, so the threshold is a rate, not a count) | an edited mesh, or a deliberate drop without its link |
| an island under the party | the flood fill `LootReach.cpp` already does | no walkable way off it |
| a triangle the rays say is inside or above geometry | a ray along the triangle's edge at chest height is blocked at once, or the ray down finds nothing | mesh under a static a mod added, or over a hole |
| a door portal without a door | the door portal's ref is null, disabled or deleted | a removed door whose portal stayed |

**Lived signs**, per place, from what a follower or the player actually experienced. They need no new engine read. They are the end states this project already logs:

| Sign | Source |
|---|---|
| the plan said walkable and he made no ground | Movement Blocked with a clear path and no door or actor in the lane, a leg that ends STUCK |
| the engine refused a path we found | `kApproachState_EngineDropped`, a ch.19 leg the engine ends short |
| the engine's path is far from ours | the leg's travelled length against `FindPath`'s (8.2), past a ratio |
| he was moved without walking | a position jump between two samples larger than his speed allows (a teleport, a warp, a script) |
| a traversal we did not plan | a parkour, ladder or drop move (8.8) on a leg whose route had none |
| falling | a height loss with no link under it |

**The result.** A trust level per region (trusted, doubted, distrusted) with its reason and its evidence, **shared by the whole party** (it lives in the party picture of 8.7), learned for the session and held in no save. It is never a silent permanent block. That is the 11-17 GATED lesson, where one false mark froze all loot (`LootNeed.h`: "a gate is a fact, not a freeze"). So every mark decays, and new facts clear it at once: the cell is re-attached, the player walks through the region (the player's own trail is the strongest proof a place is walkable), a follower crosses it, a door event changes the snapshot stamp. A lived sign needs a repeat, or two different signs, before a region is distrusted. One blocked leg is only a blocked leg.

**What low trust does.** Three steps, each weaker than the last and each chosen by the considerations, not by special cases. `spotRegionTrust` and `pathRegionTrust` are facts like any other, with their own curve in the one catalogue:

1. Spots and routes that do not depend on the region score better. A doubted region costs. A distrusted one is priced so that only "stay here" is worse.
2. Where the region cannot be avoided, the pass prefers what has been PROVEN: the engine's own pathing to a foe (the ref form of ch.24, no point of ours) and the player's recent trail (points the player stood on in this cell, which the picture keeps) over spots of its own making.
3. If nothing proven serves, the movement facet hands that follower back to the engine for that region: no spot claim, today's behaviour. That is the documented degrade of 8.2, per region instead of per runtime.

**Never a mask.** The first time a region's level changes, one line: `[env-trust] <cell> region <id> <level>: <sign> (<evidence: the triangle, the leg, the two lengths, the positions>)`, once per region and level, rate limited, and the same record goes into the dev dump (8.6), so the case is diagnosable from a field log and replayable in the lab. The log says what was weird. It never just goes quiet.

**To add a sign, add a row to `kTrustSigns`** (name, static or lived, the threshold, the level it argues for, how it decays). One table, one reader, and every consumer (spots, paths, the loot legs' gating, the dump) calls `Trust::Of`.

**In the sim.** The library is clean by construction, so the defects are INJECTED into clean environments, as scenarios: `trust-missing-link` (a link removed after the plan was made), `trust-buried-patch` (a patch of mesh under a wall the rays see and the mesh does not), `trust-ignored-wall` (a wall the mesh walks through), `trust-one-way` (an edge walkable one way only). The lab's "engine" walks the TRUE geometry while IAUS plans on the defective mesh, which is exactly the game's situation. Gates: recovery time (from the first lived sign to a plan that no longer depends on the region) under a bound, no oscillation (`osc/min` of 2.5 inside its band while the mark stands), no permanent block (after the defect is "repaired" mid-scenario and the player walks it, the region is used again within one decay), and the log line printed once. The same four defects are also the test of the 11-17 lesson: a single blocked leg in a clean environment must NOT distrust a region.

### 8.10 Sequence: one tune, after the environment work

marth's ruling (11, item 1): there is NO tune on the plane. The tune waits for the environment work, because every cached result dies with the sim build it was made by (the driver's cache is keyed by the binary's hash), so a tune started now would be thrown away at the first environment commit. And his rule for the work itself: "We want to avoid just running the sim over and over every time something changes". So the sim slices are batched by area on one agent each, each batch regenerates its baselines once and runs the long checks once at its end, and the tune starts once, on the world all the batches left.

What that one tune needs in the sim before it starts: the world (environments, route search and following, sight by geometry, the pathing metrics as gates, cast starts), the choice batch (the `follow` stage so the gap is the score, field-size books and the spell choice stage), and the pre-tune measurements of 9.6 run ON THAT WORLD, once. What it does not need and can follow as a second, smaller tune of the knobs they add: loot in the world, the T3+ mechanics, and the movement decision (native spots, the snapshot, traversal, trust, the Harbinger additions), which is native tier A work with field probes in front of it. Section 10 is the batch list and its order.

## 9. Slice 1 (built on this branch)

Five commits, each one concern. `native/` is not touched.

### 9.1 The heal-timing mirror (`ec6cf706`)

Native `2de581de..ad4578a8` (`fix/heal-timing`) added `Combatant::grossPerSec` and `maxHit`, `Facts::recipientHitsToDown`, and six `Tuning` scalars. The lab never filled the two snapshot fields, so `recipientHitsToDown` stayed +inf and the knobs were flat. A retune would have re-derived heal thresholds the game already corrects.

Mirror, behind the new v3 switch `burst` (`Data.h`):

- `World.h Body::burst`: his gross damage per sampled lap. One sample every `TM::pump` (the game samples every actor on each follower's lap, at least `kLossMinDtSec` 0.10 s apart, and a lap is served every 133 ms). The lap maths is the game's own `Estimate::LapGross`: a lap with a hit event did at least what the attackers' estimates say, a lap with none is its net drop.
- `NoteHit` is the hit sink: a foe's weapon blow, spell impact or bash on a follower or the player. A hit the party caused is not an event (native review F1). The floor is the attacker's own hit estimate after the target's armor or resistance estimate, as `Fills.cpp:530-539` computes it.
- `grossPerSec` and `maxHit` are read through `Estimate::BurstReads` over the live tuning's windows ONCE PER SAMPLE (`World.h SampleBursts`), as the game reads them on the lap that samples (`Fills.cpp:560-563`), and `Policy.h FillEstimate` copies them into the snapshot. The first cut read them per snapshot, which cost an oracle fight 60 percent more (`BurstReads` is quadratic in the samples and a rollout builds a snapshot per lap). The follow-up commit moved the read: the mirror now costs about 10 percent on an IAUS run and 2 percent on an oracle fight (measured, one core, healer).
- `Tune.h`: the six scalars by the game's own names, so a found value ships. The driver's `GLOBALS` searches `t.dyingAllyHp`, `t.dyingHitsToDown`, `t.urgencyHitsDiv`. The three windows are sized from the game's lap cadence and are not searched: the lab samples every 133 ms whatever the party size, the game every 133 ms times the party, so a window found in the lab would be wrong for a party of ten (principle 9).

No other `native/iaus` Fact was added in `a46d1893..main`. Not mirrored: the five 11-17f cast-layer scalars (5.2) and the twelve loot rows (3.1).

Proof the knobs are live (healer and evoker, seed 1, on the first commit): baseline 75.18, `t.dyingHitsToDown=3` 75.49, `t.urgencyHitsDiv=8` 75.12, `t.grossWindowSec=1` 74.91. With `--v3 burst=off`: 73.62 with and without the knobs, which is the binary before the change. On the branch head (after the hit table changed the world): 78.71, with both knobs moved 78.78, and 78.67 with the switch off whatever the knobs say. A CLI check holds that.

Baseline: 4,099 of 17,269 metrics move. U +0.18 mean over the 90 class and bracket rows (-2.24 to +5.93), +0.09 over the 15 natural rows. Evoker +1.14, mage-off +1.09. Thief and ranged 0.00 (no healer in their fights changes a pick). The v2 baseline: 0 changed. The follow-up (reads at the sample instead of at the snapshot, so a read is up to 133 ms older) moves 1,415 metrics by small amounts: U 0.00 mean over the 90 rows (-1.66 to +1.78).

A modelling limit to know: the lab's attacker estimates are much closer to the real hit than the game's (the game's read 2 to 6 times under, 9.2), so the lab's floor binds more often than the game's. The burst reads agree in shape, not to the point.

### 9.2 F-A: the hit sizes, per event (`7141eeca`, revised in the review round)

The review's finding was right, and the tool now shows it: on `deck-run-1117f` alone `calib_damage.py` prints "FIELD HIT WINDOWS n=16 ... median 4.7% p75 9.7% p90 30.1% max 96.7%", the exact figures of v3 15.5. The sixteen "hits" were sixteen windows.

What a hit line is. "took" is the drop between the worker's two health samples around the event, 0.12 to 0.55 s apart. The engine raises the event twice for most blows, and once more per rider of the blow (an enchantment, a poison, a perk spell: another source form at the same instant). Lines are rate limited: the lines' own "lines skipped" counts add up to 223 dropped lines, and 21 windows report more events on the target than the log holds lines for. An event can land one sample late.

The derivation (`calib_damage.py`, section HITS, reproducible, a CLI check compares its output with the two constants):

- Five sessions carry the lines: 1117c (1117d and 1117e are the same session pulled again, counted once), 1117f, 1117g, 1118-adelinda, 1119-jesper. Not one, as v3 had.
- **139 windows with a loss**, each classified by what it holds (`classify_window`), and each kind kept as its own figure:

| Kind | Windows | Share | Loss, share of the target's health: median, p90, max |
|---|---|---|---|
| plain: one plain weapon blow of one foe | 27 | 19.4 % | 7.5 %, 33.0 %, 100 % |
| rider: a weapon blow with an enchantment, poison or perk spell on it | 35 | 25.2 % | 8.6 %, 32.4 %, 96.7 % |
| power attack | 15 | 10.8 % | 14.8 %, 34.5 %, 39.3 % |
| foe spell | 14 | 10.1 % | 8.6 %, 71.0 %, 95.0 % |
| unarmed (a creature's own attack) | 8 | 5.8 % | 0.3 %, 29.7 %, 29.7 % |
| unsampled attacker (no estimate on its lines) | 37 | 26.6 % | 7.1 %, 46.3 %, 100 % |
| bash, blocked, late (under a quarter of the estimate) | 1 each | | |
| several attackers, or blows at several instants | **0** | 0 % | |

- **No window holds blows of several attackers or instants.** So nothing here is a multi-blow burst, and neither the table nor the lab models one. (The first cut of this note said the field's bursts were partly "several blows in one window". They are not, in these logs.) All 27 plain windows are also free of unlogged events by the lines' own counts.
- The spread is drawn from the **27 plain blows**, each as the health it took over the ATTACKER'S OWN printed estimate after armor (the line's hit x (1 - armor share)). Every plain blow counts whatever its attacker: no per-kind median and no minimum per kind, which is what cut the first version of this table to ten blows. The ratios run 0.77 to 4.62 with a mean of 2.202, which is how far the game's estimate reads under a real plain blow. Divided by that mean: `World.h kFieldHit`, 27 values from 0.35 to 2.10, median 0.91.

**Do the logs support per-event sizes? Yes for a plain blow, on 27 of them.** Part of the spread is the estimate's own error from one attacker to the next, which cannot be separated from the blow's variation at this size. The old table's largest value was 3.91.

What is NOT in the table, and matters more than the table: the plain blow is a fifth of what hits a follower. Riders are a quarter of the windows and the lab does not model them. Foe spells are a tenth and carry the worst tail (p90 71 percent of the target's health). The lab casts foe spells with its own damage model and nothing checks that tail. Power attacks the lab models itself. Each kind is printed by the tool on its own line for the day it is modelled. That gap is item 5 of 4.3.

`kOneHitLine` 0.30 to 0.35: the 90th percentile of the 139 windows is 34.5 percent of the target's health. The plain blows alone give 33.0 percent, so the line does not depend on what a window holds. It is read off the windows because the game's own read, `Estimate::HitsToDown`, is the largest burst inside `Tuning::burstWindowSec`. One assumption inside it: the target's maximum health is the largest health the session's lines show for him.

Baseline (regenerated once in the review round, with the 27-value table): 7,243 of 17,265 metrics move against the ten-value table. U +0.17 mean over the 90 rows (-7.16 to +7.61), +0.53 over the 15 natural rows. Against the old v3 table the world is about 3.5 U kinder over the 90 rows (the old tail had cost -4.56). Every J of the v3 world is a new number again.

### 9.3 F-B, F-C, F-D's uncounted heals (`ee73e70f`)

- F-B: `V3::Any()` counts `hittail`. `--world v2 --v3 hittail=on` is tagged v3.
- F-C, per-subject statistics only: `OraclePolicy::stSubj` holds the subject's decisions and refusals. The per-class `ORCSTOP` and `ORCREFUSED` lines print it. Check: a tree-ON warrior is refused the guard exactly once per decision of his (231 of 231 with every follower planned). The bands measured beside oracle companions (review F7) are unchanged: see 6.2 item 1 and 11.
- F-D: `healAt%`, `healLate%` and `selfHealLow%` are tallied in `World.h StartCast`, where ANY heal of the subject begins: his decision's cast as before, plus a healing scroll (the Scroll family and the oracle's `ext:scroll`) and his own combat AI's heal. The IAUS arm's baseline does not move (0 metrics). The oracle arm's numbers do. F-D's band choice is NOT made (11).

### 9.4 The driver (`037b17f8`)

- `needs_joint_rerun`: `final_curves()` is the one reader of the final table and now leaves out what recalib withheld. The joint stage therefore grades the reduced table, and `ship_state()` clears the flag after a passing joint on it. The withheld list alone used to keep it set. Recalib resets the list when it starts. Review round: when recalib withholds a value after the joint ran, the driver runs the joint stage AGAIN in the same run (`rerun_after`), so the round ends with a verdict on the table it would ship and nobody has to change the command.
- One value per knob (review): the rejudge stage and the classes stage can both accept a value for the same knob (the default rejudge spec `warrior:6.32.b` is a classes knob too). `final_curves()` keeps the classes stage's, which searched the whole range after it.
- The simulator's hash is recorded (`config.bin_sha`) and `carry_over` carries NOTHING from a summary made by another binary. Its cache replays none of it anyway.
- `test_tune_driver`'s `LOOT_KNOBS` failure: the twelve `LootTuning` fields native gained are `LOOT_NOT_SEARCHED` rows with their reasons.
- "15 cells" text: the RULE, the docstrings, the joint failure lines and `summary.md` say "every cell" or the real count.
- `summary.json` config records `cells` and `cell_list`.

### 9.5 `tools/iaus_sim/live/` (`90d75c38`)

The generator, runner and watcher of rounds 1 and 2 lived in `/tmp` and are gone. Rebuilt in the repo, documented in `live/README.md`.

- `run_round.py`: a round runs inside one systemd user scope. Stop is a SIGTERM. Resume is the same command. Proven by `test_live.py` with `SIM_BIN` set: a small round stopped inside the classes stage and resumed gives the same `summary.json` (less cache statistics and the wrapper path) and the same tuning files as an uninterrupted one, with no process left and the cache reused.
- `priority.py`: one level table. marth: "idle priority should be the default. But there should be a drop down to change the current priority". Idle is CPUWeight idle and IOWeight 1. Low 20, normal 100, high 400. Remembered in `<out>/priority`, re-applied on resume, changed live with `systemctl --user set-property --runtime`. Checked on this machine: `cpu.idle` 1 at start, then normal, then idle again on the running unit. No nice, chrt or ionice. To add a level, edit `LEVELS`.
- `gen_class_files.py`: `summary.json` to per-class tuning files. In round 2 the 23 new classes were written empty although the log showed accepted values. The likely cause, unverified because the old tool is gone: a summary seeded from an earlier round whose recalib rows covered 15 classes, read as the value list. Made impossible three ways: values come only from `tune_driver.final_curves()`, a recalib stage that judged another table stops the tool with nothing written, and `progress.log` is checked against the summary. The driver also drops a carried-over joint and recalib result when `--cells` differs (`carry_over`). Each has a test, including the round-2 case itself.
- `watch.py`: read-only status.

Review round, each with a test:

- The generator also refuses a smoke round (`--smoke-ok` is for the tests), a round whose joint stage never ran, and a partial round (a cell of the round's scope never searched), the last two unless `--unshipped`. The log check now compares every knob the log accepted, with its value, against the summary's own row for it. One differing value stops it, not only a class with none.
- `MANIFEST.json` names accepted shared values (worth, loot, globals) that no file carries.
- `run_round.py` holds `<out>/round.lock` (flock) for its whole life. A second runner on the same round exits with code 3 and changes nothing: not the status file, not the unit, not the arguments. That also closes the double run of the no-systemd fallback. `round.json` keeps the ORIGINAL driver arguments and the simulator's hash (`--new-args` and `--new-bin` are recorded under history). A round stopped from outside (`systemctl --user stop <unit>`, a kill of the driver) is recorded as stopped.

### 9.6 Checks, and what was not run

Run on 1874f81e (before the review round): the sim builds, and `SIM_CLITEST=1 run.sh` with `SIM_EVIDENCE` set: CLI-CHECKS PASS, no check failed or skipped. The suite takes about 18 minutes on 8 cores, against under 4 before: three of its checks write a results file, which runs the automatic gap pass with the full oracle on six mage fights, and with the lighter hit table those fights are longer.

Run on the review round's commit, by the coordinator's instruction NOT the full suite again (marth: "We want to avoid just running the sim over and over every time something changes"): one build, the v3 baseline regenerated ONCE and compared with 0 changes, the v2 baseline 0 changed, the baseline byte-identical at 1 and 16 threads, the `calib_damage.py` check against both constants, the heal knobs live and flat with the switch off, `test_tune_driver.py` 36 pass, `live/test_live.py` 25 pass with `SIM_BIN` (the stop and resume proof among them). The only C++ change of the round is the `kFieldHit` table and two comments.

NOT run, each a listed pre-tune step with its command:

1. **The oracle-relative bounds** (`Playstyles.h`: downs, `selfHealLow%`, `healLate%`, `dwh/f`). They were measured on the old hit table, the 30 percent line and no heal mirror, so every one is stale. Cost about 7 CPU hours per class (139 minutes on 16 cores for five classes), past the slice's limit of 3. Command, then rewrite the rows from the `ORCSURV` and `ORCHEAL` lines:
   `sim --seed 1 --fights 1 --rating 0 --class-oracle 160 --gap-scenarios 0 --classes mage,evoker,conjurer,warlock,healer,priest --parked`
2. **The potion-worth table** (`PotionWorth.h`), measured before the hit sizes changed twice: `tools/iaus_sim/potion_worth.py --header`, then rebuild. The driver's prep and recalib stages do this for a round's own tables.
3. **v3 15.6 under pressure** (`--gap-bracket strong2`) on the new world, the record marth's heal-timing ruling needs (11).

## 10. The work, in batches

marth's rulings of 11-23 shape this list. There is one tune, after the environment work. Sim work is batched by area, one agent per batch, with few sim runs: a batch regenerates its baselines ONCE and runs the long CLI suite ONCE, at its end. Spell choice is not "later". The spot scoring and the Harbinger side are built together.

Size = ESTIMATED changed lines including tests and docs. Authors per the model roles: Fable for the sim's structure (the sim is Fable-only) and for tier A, Sonnet for native tier B from a Fable skeleton, Opus reviews every batch. The slice ids are the ones sections 1 to 8 use.

### 10.1 The four sim batches

| Batch | Slices | What | Size | Agent | Needs |
|---|---|---|---|---|---|
| **W, world** | S2, S3, S4, S5, S6 | environment loader and synthetic fixtures. Route search and path following, with `FindPath` written as a PURE file in `native/iaus` from the first commit (no caller in the DLL yet, harness-tested), so it can never fork into a sim copy. Sight and line of fire by geometry. The six pathing metrics, `calib_path.py`, their oracle-relative bounds. Cast starts (rows, never-started releases, `--seats`, interrupts) | 5,000 | one Fable agent. The native `iaus/EnvQuery.h` and `PathSearch.cpp` files are tier B by shape (pure, no engine type, no caller) and get their own Opus pass | `tools/envextract` merged with its rebuilt library (link kinds, components, water and enable parents corrected). LAND heights from the extractor for the ridge case, else exterior sight is navmesh patches and the scenario is marked |
| **C, choice** | S7, S11a, S11b, S11c | the `follow` stage (the gap is the score) and the cost cuts of 6.2. Field-size books (`book_from_log.py`, `--book`, generated worst-case books), the regret report, exact domination pruning. The native `SpellWorth` table and `Estimate::SpellWorthOn`. The `spells` stage | 2,400 | one Fable agent for the driver and the sim. S11b (600 lines, native tier B) is a Sonnet agent from the Fable agent's skeleton, with its Opus review | nothing from W for S7 and S11a. S11c needs S11b. Its sim edits (`Oracle.h`, `Load.h`, `sim.cpp`) rebase onto W before its one baseline regeneration |
| **L, looting** | S8, S9, S10 | loot in the fight world: sources from refs, scan, batch, dibs, legs, the party combat stop, carry. Gates and guards. The loot oracle, episode Utility, the driver's loot stage on episodes with the twelve new knobs, `calib_loot.py` | 3,200 | one Fable agent | W merged (S3). Ownership per ref from the extractor. Container and leveled-list contents from `tools/list_balance` for list worlds |
| **T, T2 and up** | S12, S13, S14, S15 | Arch-Mage independent hands. The T4 passives in one table. Summons as real bodies. Dragonborn | 2,700 | one Fable agent | W merged (S12 needs S6's claims, S14 needs S3's bodies on a mesh). S15 needs a check of the game's shout road first |

### 10.2 The native line, and the sim mirrors that belong to it

| Batch | Slices | What | Size | Agent | Needs |
|---|---|---|---|---|---|
| **N0, probes** | N0 | passive, config-gated, rate-limited field probes, nothing else: traversal events with positions and heights and what MFO had in flight (8.8), a drop link taken with no graph event, the cost of an engine ray, the lived trust signs as log lines (8.9), and the ch.24 POINT road watched as a general mover (8.3: does a small radius pin him, what he does inside it). Plus `calib_traversal.py` | 700 | Sonnet (tier B: observes only, no seat, no engine write) from a Fable spec, Opus review | none. FIRST, because every later native number waits on field sessions |
| **N1, the active navmesh** | N1 | the main-built snapshot of loaded cells (the `LootReach.cpp` walk into plain arrays), the `BSNavmesh` layout rows on three runtimes, the dev-build dump in the sim's format with the `LIVE` section, the parity check, and the STATIC trust signs at snapshot build | 1,600 | Fable (tier A: engine reads, threading), Opus review | `envextract` merged (the format). N0's ray cost |
| **M1, the movement decision** | N2, H1, S16 | native `iaus/PartyPicture`, `Spots`, `EnvTrust`, the shared 500 ms pass and its assignment, spot claims through the ch.24 point road, behind an INI switch that ships OFF. TOGETHER with the Harbinger side (marth's ruling): H1 adds to Harbinger only what N0 showed the point road lacks (stand still, facing, gait, strafe, corridor), as its own brief in its own repo. And the sim's side, S16: `EnvView` over `.mfoenv`, the seven scenarios of 8.5, the four trust scenarios of 8.9, the oracle over spots, the `spots` stage | 2,800 native, 1,800 sim, Harbinger its own | Fable for MFO and the sim (tier A), a Fable Harbinger agent for H1, Opus reviews each. Two build trees, so two agents, never both in one | N1, W merged, N0's field data |
| **M2, traversal** | N3, S17 | native `iaus/Traversal.h`, the adapter table, the hold-offs in the readers of 8.8 item 3. And the sim's side, S17: the traversal switch, the ability file, the five scenarios | 900 native, 600 sim | Fable (tier A: it touches the cast, approach and travel readers), Opus review | M1 (N2), N0's traversal data. S17 needs N3 because the ability reader and its conditions are the shared native code |
| X1, collision from NIFs | X1 | only if N1's parity and ray numbers put the geometry layer's error over the threshold of 11 item 8 | 2,500 to 4,000 | Sonnet (tools) with a Fable format note | N1's numbers |

### 10.3 The order

1. **Now, side by side** (two agents while a Fable one runs): **W** and **N0**. N0 is small and its sessions take calendar time.
2. **Then C**, on W's world. Its driver-only part (S7) can start beside W in its own worktree, since it touches `tune_driver.py` and not the world.
3. **Then the pre-tune measurements of 9.6, ONCE**, on the world W and C left: the oracle-relative bounds, the potion-worth table, the pressure-bracket record. They are not run before, because each belongs to a sim build and dies with it.
4. **THE TUNE**, through `live/run_round.py` at idle priority. Its pathing gates are S5's.
5. **N1** can run beside C or beside the tune (the tune holds no build tree).
6. **L and T**, one after the other, each ending in a small tune of the knobs it adds.
7. **M1, then M2**, each ending in its own stage of a tune (`spots`, then the traversal conditions).

Requests to other owners, not slices of this line: the extractor (LAND heights, ownership per ref, the optional `LIVE` and `COLL` tags reserved), `tools/list_balance` (container and leveled-list contents, the spell fields the archetype classifier reads), `tools/tune_app` (section 12).

## 11. marth's decisions

Ruled on 2026-11-23. Recorded with what follows from each.

1. **Two tunes or one? RULED: no tune now.** The tune waits for the environment work, because cached results die with the sim build. Sim slices are batched by area on one agent with few sim runs. 8.10 and 10.3 are written to that.
2. **F-D: the bands also gate under pressure.** Proceeds on the recommendation: a second band row per caster on the bracket whose downs match the field (strong1 on Tuxborn, strong2 on the built-in world), bound = the oracle's value there plus the same margin. Measured in step 3 of 10.3.
3. **Bands beside IAUS companions instead of oracle companions.** Proceeds: a truer bound for the subject and three times cheaper.
4. **The gap is the score.** Proceeds: S7 is in batch C, before the tune.
5. **The oracle's ceiling stays 128.**
6. **The 23 parked classes' round-2 values do not ship** before S12 and S13 (batch T).
7. **Unseated rows: RULED, "run every spell".** No veto and no candidate filter by row. A spell stays a candidate, bounded by the never-started release, and Harbinger is seating the rows now (`feat/seat-unseated-casters`). The lab models the release and keeps `--seats today|all` as a measurement only.
8. **The line-of-sight error threshold** for collision extraction stays the 5 percent placeholder until N1's first parity and ray numbers exist.
9. **Movement and Harbinger: RULED, together.** Spot scoring and the Harbinger side are one batch (M1). The switch ships off until its tune.
9a. **Drop links and parkour** stay off in any tune until N0 has logged a follower taking one.
10. **The loot value function** keeps the potion-worth exchange rate. Every loot result is reported with and without the gold term.
11. **Field books are test input** like a list world: never in game logic, never committed.
12. **Every field session runs with `bIausFillProbe = 1`.** The hit table is 27 blows because two of the last five sessions' worth of fights were not probed, and the rider and foe-spell tails rest on 35 and 14 windows.

Also ruled the same day and written into the design: environments aim at coverage of every terrain type and design, and anomalous areas are skipped by the sim (1.4) and recognised by the game (8.9). In game the environment is the ACTIVE navmesh, never extracted data (8.2, 8.6). Engine rays are the authority for sight, with a 500 ms floor on the movement decision and no turns between followers (8.7). Traversal abilities are detected per actor (8.8).

## 12. Findings outside this branch's file boundary

Reported, not made.

- **`tools/tune_app/mfo_tune/tuningfiles.py` `T_SCALARS`** (a separate Sonnet change owns the app) does not list `t.dyingSelfHp`, `t.dyingAllyHp`, `t.dyingHitsToDown`, `t.urgencyHitsDiv`, `t.grossWindowSec`, `t.maxHitWindowSec`, `t.burstWindowSec`, `t.waivedRangeX`, `t.bowRange`. Its validator mirrors the in-game loader, and native's `SetTuningScalar` accepts the first seven (`Catalogue.cpp:481`). The driver now searches three of them, so the app would reject a `shared.txt` line the game accepts.
- **The app's priority drop-down** should import `tools/iaus_sim/live/priority.py` (`ORDER`, `DEFAULT`, `get`, `set_level`) and start rounds through `live/run_round.py`. A round started by the app's own launcher has no unit file and cannot be re-prioritised.
- **Native, cast**: the pure part of `cast/Archetype.cpp ClassifyArchetype` behind an engine-free input struct, so the sim predicts the engine row with the game's own code (5.3). `HarbingerSeatsSpell` has no caller and, after marth's ruling ("run every spell"), needs none as a veto: its table (`kUnseatedRows`) shrinks as `feat/seat-unseated-casters` lands.
- **Native, heal timing, the floor over-counts** (found by the Opus review of this branch, checked against the field lines here): the engine raises `TESHitEvent` twice for most blows and once more per rider of the blow (9.2). `Fills.cpp`'s sink pushes one `Taken` per event (`g_taken`, `:216-218`) and the lap adds the attacker's estimate once per `Taken` (`:530-539`), so one plain blow floors at twice the attacker's estimate and an enchanted one at three times or more. The estimate reads about 2.2 times under a real plain blow, so the doubled floor is by accident near the truth for a plain blow and over it for a blocked or glancing one. The lab's `NoteHit` counts a blow once. Fix shape, native: de-duplicate the sink by (attacker, target, instant), or floor with the largest estimate instead of the sum. Not made here.
- **Native, IAUS**: `t.waivedRangeX` and `t.bowRange` are known to the lab and not to the game's tuning file (already recorded as review F3 of 5749026a), so they cannot be searched.
- **Native, heal timing**: the three windows are sized for a party of ten sampling every 1.3 s, while each follower's snapshot samples every ally every lap (0.133 s). The comment in `Core.h` says both. A window per party size is not a tunable the lab can find (9.1).
- **Field probe**: the hit lines would support per-event sizes directly with two more fields that the sink already has in hand: the event's own damage is not available to it, but the health AT the event is (`at-event`, main thread only) and it is NaN on 90 percent of lines. A main-thread read posted for every probed hit would turn windows into events.
- **`_evidence`**: `deck-run-1117c`, `1117d` and `1117e` hold the same session's log. `calib_damage.py` counts it once and says so.

## 13. Batch W as built (branch `feat/sim-v4-world`, 2026-11-23)

Slices S2 to S6 in one batch. The flat world is untouched: `--world v3` (still the default) and `--world v2` compare with 0 metrics changed against their baselines. The new world is `--world v4`, with its own baseline `tools/iaus_sim/baseline_v4_builtin.txt` on the hand-made fixtures.

### 13.1 Where things are

| What | Where | To change it |
|---|---|---|
| The pure geometry the game will share: `View`, `FindPath`, `WalkLine`, `CastRay`, `BuildGrid`, `BuildWalls`, `LabelComponents` | `native/iaus/EnvQuery.h`, `EnvQuery.cpp`, `PathSearch.cpp`. In `native/CMakeLists.txt` so MSVC compiles them. NO caller in the DLL | a link kind: `kLinkKinds`. A path cost: `PathTuning`. A sight rule: `SightTuning`. One table each |
| The loader, the route cache, the pool of places | `tools/iaus_sim/Env.h` | body and following numbers: `EnvTuning`. The v4 switches: `V4` |
| Bodies on the mesh: movement, doors, body circles, leg ends, sight, the six tallies | `tools/iaus_sim/EnvWorld.h` | |
| Placement of a fight in a place | `tools/iaus_sim/Setup.h EnvPlace` | |
| Hand-made fixtures | `tools/iaus_sim/envs/<name>.txt` and the `.mfoenv` each becomes (`make_fixtures.py`, `--check` in the CLI suite) | draw a map, run the script, add the name to `Env.h kFixtureNames` |
| Known-answer checks (81 after the review rounds) | `tools/iaus_sim/EnvTest.h`, `sim --env-test`. The solo walk is `sim --solo-walk N [--env-set all]` | |
| Environment scenarios | `Scenarios.h` `envScen(...)`, `--scenario env` or by name | |
| The pathing gate | `sim.cpp PathReport`, `kPathBounds`, `--path-report N [--path-oracle K] [--path-gate]` | a bound: `kPathBounds` |
| Cast starts | `Data.h SimRow`, `SimRowSeated` (native's own `cast/SeatRows.h RowSeated`), `World.h StartCast`, `WillWorkFor`, `NoteZeroEffect`, `Policy.h` | a row: a value in `SimRow` and its key in `SimRowOf`. A row Harbinger seats: `native/cast/SeatRows.h kRows` (the lab includes that file) |
| Field rates for the gate's numbers | `tools/iaus_sim/calib_path.py <run-dir>` | a log line: one row of `ROWS` |

CLI: `--world v4`, `--v4 env|path|bodies|los|caststart|interrupt|drops|foedrops=on|off`, `--env <file>`, `--env-set <set>|all [--env-class <class>]`, `--env-list`, `--env-test`, `--sight walls=off|terrain=off|gap=<u>`, `--seats today|old`, `--seat-immunity seen|unseen`, `--solo-walk N`, `--path-report`, `--path-oracle`, `--path-gate`. Diagnostics by environment variable: `SIM_PATHTRACE=<job> [SIM_PATHTRACE_ENV=<class>]` traces one fight of a path report, `SIM_ENVBAD=1` prints every off-mesh body.

### 13.2 What differs from the design above, and why

- **A route is asked centroid to centroid.** The cache of 2.7 is keyed by (triangle, triangle, door stamp, walker). A value that depended on the exact start point would depend on which thread asked first. So the cached route runs between the two triangles' centres, the mover swaps the last corner for his own goal, and a straight walk is tried first with the exact points. Runs are the same at 1 and at 16 threads (checked on the baseline).
- **The corridor A* picks need not hold the straight line**, so `FindPath` drops every corner a straight walk makes needless, after the funnel.
- **In-cell doors have no DOOR row.** Measured on the 11-23 library: 165 DOOR rows, all load doors. The 132 plain doors (30 locked) are REFS rows only. The loader joins each to the triangles its leaf crosses (the long side of its box, turned by the ref's rotation). MODEL: a plain door starts closed. This belongs in the extractor.
- **Walls have a height range.** A boundary edge is a wall, the face under a ledge, the foot of a cliff, or nothing (a balcony over more floor), found by probing for the next floor past the edge. A ledge can be seen over. A closed door blocks sight at its leaf.
- **The leash.** The plane's rule (walk back when past the radius, walk out again when inside) steps in and out of the radius three times a second. On the plane nobody could see it. Here it was 14 to 20 reversals a minute for a Knight. In the v4 world he stands within 150 units past the radius (`World.h kLeashStandU`, MODEL: the engine does not pursue past it). v3 is unchanged.
- **No blow through a wall or a closed door** (`EnvMeleeClear`): on the plane reach was distance alone.
- **Water** is a cost (the extractor's README), not closed as 2.2 first said.
- **The environment scenarios measure today's behaviour.** The pass rules of 8.5 need the movement decision (M1). Until then each scenario prints its numbers and three of them are pinned in the CLI suite as what the lab reproduces: the tower is climbed by its ramp, a blade under a floor nothing joins stands pinned the whole fight, and a blade pushes at a wall the mesh does not know.

### 13.3 Not built, or built smaller than the section says

- The gate's bounds are PLACEHOLDERS (`kPathBounds`). `--path-oracle K` measures oracle-relative bounds on the same fights and prints `ORCPATH` lines. It was not run at size: that is the pre-tune measurement of 10.3 item 3.
- `t.sharedRadiusMargin` and `t.preemptSettle` are still not mirrored. `t.occClaimRelease`, `t.offApproachBackoff` and `t.offApproachDropCap` are.
- A plain hit does not interrupt a charge (the assumption of 5.3, off). A stagger, a paralysis and a calm already did. A fear now does, and all are counted (`cs.intr/f`, `cs.foeIntr/f`).
- The engine row of a spell is the lab's reading of `cast/Archetype.cpp kRows` from the fields the extract has (`Data.h SimRowOf`). The shared pure classifier of 5.3 is still a native refactor nobody made.
- `calib_cast_delay.py` did not get its per-row read.
- Trust scenarios: `trust-ignored-wall` and `trust-one-way` only. `trust-buried-patch` and `trust-missing-link` (a link removed mid fight) need a mesh that changes during a fight.
- Terrain is the navmesh's own triangles. LAND heights are not in the file yet, so a hill with no navmesh on its crest does not block.
- Drops: built and tested, OFF (`--v4 drops=on`, `foedrops=on`). Parkour abilities are batch M2.
- The v3 perch (a foe on a ledge by flag) does not exist in a place. A foe is high only where the mesh is.

### 13.4 The review round (Opus review of `37a705e6`, fixed 2026-11-23 and 11-24)

The review's headline: 217 of 11266 solo walks ended over or under their goal with no stuck tally (F1), blasts and areas burned through walls and floors (F2), and the backpedal was 65 percent of the Evoker's stuck time (F3). Every finding is fixed on the branch. The table says what was built and how it is checked.

| Finding | What was built | Check |
|---|---|---|
| F1 the straight-line shortcut had no height test | `EQ::Walk::zMiss` and `At()`. A straight walk counts only when it ends at the goal's height. Arrival and every corner test the height (`EnvTuning::levelU`). `Fight::Move` takes who or what he walks to | `--solo-walk`: fixtures 657 trips, 0 wrong. Library copy of 11-23 (66 places), at the branch head: 10615 walked, 2 wrong (0.019 percent), 0 over or under the goal, 0 off the mesh (3 of 10620 before the re-check round). The stacked fixture in `EnvTest.h MakeStacked` |
| F2 blasts and areas were 2D | `EnvInBlast`: the radius in 3D and a clear ray from the centre | env-test "stacked: a blast on the floor below does not burn through the floor" |
| F3 the backpedal walked into walls | `EnvAwayPick`: nine straight walks over the half circle that leads away, the farthest wins. No gain = CORNERED, counted apart (`away%`, `cornered%`) | the gate table below: stuck% fell for every caster |
| F4 a held-off spell cost nothing | the picker still ranks it and the refusal costs the decision (`cs.heldTurns/f`) | CLI check "a held-off spell costs the turn" |
| F5 seats were the game before ABI 46 | default = every row seated. `--seats old` is the older game. A Script row takes the short window | env-test, CLI check |
| F6 the goal was guessed from who stood near the x, y | `EnvGoal` takes the body, an explicit mesh point, or neither (his own storey) | the stacked checks |
| F7 away legs were not legs | a backpedal and a flight count in the reversals (`osc/min`) | the count then showed the lab's own dither at corners, fixed in 13.9 |
| F8 the stuck tally had holes | see 13.5 | env-test "stuck: ..." (four checks) and "hold: ..." |
| F9 the oracle gate compared different fights | `PathReport` keeps a third tally per cell: IAUS on the fights the oracle also played | CLI check: the `ORCPATH` lines of (N 3, K 1) and (N 1, K 1) are the same 56 lines |
| F10 oracle move points could be off the floor | `EnvStandable` | |
| F11 sight-driven weights could be searched | `tune_driver.py SIGHT_GATED_CONS` and `SIGHT_GATED_SCALARS`, read by `sight_gated()` at the two places a knob enters a search (`all_knobs`, `stage_globals`). `--sight-knobs` lifts it. `summary.json sight_skipped` and a section of `summary.md` say what was kept out | `test_tune_driver.py SightGate` (the names are checked against `iaus/Catalogue.cpp`) |
| F12 the route cache grew without bound | a cap | |
| F13 two libraries compared silently | the pool's hash is in the world tag, so `--compare` refuses | CLI check "a compare across two sets of places is refused" |
| native API items | `EQ::Invalid(view)`, `PathTuning::maxExpand` 20000, `View.walk`, `CastRay` end margin (a look up through a floor read clear), leaf doors gate at the leaf in `WalkLine` and in the search | env-test |

### 13.5 F8: stuck, hold and repeat

Before the round a body was stuck when it moved under `stuckU` in `stuckSec` of clock time, and any gap of three steps in the asking cleared the window. A caster who asked, failed, cast and asked again was never stuck. Four changes, all in `EnvWorld.h EnvMove` and `EnvLegEnd`, all numbers in `EnvTuning`.

- **The window counts wanted seconds.** A gap in the asking is taken out of the window and does not clear it. Only a gap longer than `wantGapSec` (3 s, ASSUMPTION) is standing by choice.
- **A stuck leg ends STUCK again every `stuckSec`.** Each end asks for a route from where he stands. One end per stuck spell had left him on the shared centre-to-centre route for good (a Mage stood 80 s at a door behind a friend on the doorway fixture).
- **Hold time is its own tally.** Waiting out the retry after a BLOCKED or UNREACHABLE end, the offense approach's backoff, and a foe past the drop cap all feed `hold%`. Before, the backoff fed `stuck%` and the same wait past the cap fed nothing. `hold%` is a gate row.
- **Repeats of every kind count.** An UNREACHABLE or STUCK end within `reblockU` of his last end of that kind is `repeat/f`, a gate row. BLOCKED repeats stay `reblock/f`.

The detour sample changed too. It is what he walked over the route he was given, measured from where he stood, plus how far his goal ended from where it began (the net displacement, at most `legGoalU` by the leg's own rule). The cached length ran centre to centre, and a route of 100 units to a foe who then walked 150 read 2.5. A cell with no arrived leg over 200 units (a bow that stands and shoots) prints `no legs`, and the report says in how many cells the detour bound was not tested.

### 13.6 The gate, before and after, by class

`--world v4 --path-report 24` on the library copy of 11-23 (`MFO_ENV_CACHE=~/.cache/mfo-env-batchw`, `--env-set all`, 14 classes of place, 5040 fights). Each number is the mean of the class's 14 cells, `37a705e6` then the branch head after both review rounds. The bounds are still the placeholders of `kPathBounds`.

| Class | stuck% | osc/min | detour p90 | hold% | repeat/f | U | cells failing |
|---|---|---|---|---|---|---|---|
| melee | 0.70 to 0.23 | 1.17 to 0.86 | 1.59 to 1.27 | 0.14 | 0.02 | 79.96 to 80.51 | 2 to 0 |
| ranged | 0.01 to 0.08 | 0.04 to 0.13 | 1.55 to 1.79 | 0.47 | 0.01 | 80.02 to 78.99 | 1 to 2 |
| mage | 1.80 to 0.02 | 2.20 to 1.18 | 2.11 to 1.54 | 0.04 | 0.00 | 70.70 to 70.69 | 4 to 0 |
| knight | 0.05 to 0.06 | 0.61 to 0.61 | 1.50 to 1.27 | 0.10 | 0.00 | 92.62 to 92.76 | 1 to 0 |
| warrior | 0.53 to 0.15 | 0.51 to 0.53 | 1.71 to 1.50 | 0.11 | 0.01 | 80.74 to 81.03 | 1 to 1 |
| mercenary | 0.49 to 0.17 | 1.68 to 1.14 | 1.38 to 1.29 | 0.15 | 0.02 | 88.17 to 89.58 | 0 to 0 |
| archer | 0.02 to 0.01 | 0.01 to 0.23 | 1.29 to 1.25 | 0.02 | 0.00 | 74.88 to 73.32 | 0 to 0 |
| thief | 0.19 to 0.02 | 0.44 to 0.32 | 1.29 to 1.28 | 0.03 | 0.00 | 86.80 to 87.62 | 1 to 0 |
| evoker | 1.67 to 0.16 | 2.71 to 1.27 | 1.62 to 1.46 | 0.73 | 0.03 | 79.44 to 77.51 | 2 to 1 |
| conjurer | 1.01 to 0.09 | 3.90 to 1.47 | 1.62 to 1.43 | 0.14 | 0.00 | 73.22 to 74.00 | 1 to 0 |
| healer | 1.01 to 0.09 | 4.08 to 1.30 | 1.66 to 1.48 | 0.08 | 0.01 | 70.76 to 69.71 | 3 to 0 |
| warlock | 1.16 to 0.02 | 2.99 to 1.57 | 1.77 to 1.41 | 0.05 | 0.00 | 81.87 to 80.01 | 2 to 0 |
| melee-off | 1.00 to 0.21 | 1.22 to 0.77 | 1.68 to 1.27 | 0.10 | 0.03 | 76.55 to 78.19 | 3 to 0 |
| ranged-off | 0.20 to 0.05 | 0.33 to 0.26 | 1.64 to 1.52 | 0.05 | 0.01 | 76.63 to 78.34 | 1 to 1 |
| mage-off | 1.29 to 0.06 | 3.07 to 1.40 | 1.59 to 1.46 | 0.02 | 0.00 | 84.45 to 83.08 | 2 to 0 |

Whole table: 24 failing cells of 210 before (stuck% 15, detour 10, one follower stuck for good), 5 after. No follower is stuck for good, no body left the mesh. On the fixtures (105 cells): 3 failing before, 0 after. The detour mean of a class leaves out its `no legs` cells (28 of 210 on the library, 26 of 105 on the fixtures).

The five that fail, all on two classes of place:
- `exterior_many_doors`, ranged (reblock/f 0.54, unreach% 11.1, holdUnreach 1.23 s, hold% 6.5) and evoker (reblock/f 0.38, holdUnreach 2.38 s, hold% 9.0): a foe behind a door the follower cannot open. It is counted as what it is.
- detour p90 over 3: ranged on `exterior_actors_containers` (5.00), warrior (4.00) and ranged-off (3.25) on `interior_small_multilevel`.

Between the two rounds the table read 34 failing cells, 32 of them `osc/min` at about 12 reversals a minute for every caster. That was the lab's own dither and not a caster's footwork (13.9).

### 13.7 The adopt-seats mirror (MFO main `5b17b58e`, Harbinger ABI 46)

The lab includes native's own pure file `native/cast/SeatRows.h`, as the harness does.

- **Is a row served.** `Data.h SimRowSeated` is `SeatRows::RowSeated` on what Harbinger reports: ABI 46 with the four hostile rows and the equip admission covered (today), or an ABI under 46 (`--seats old`).
- **The keyed will-work** (`cast/WillWork.cpp` (c)). `World.h Fight::WillWorkFor` is what the game's reader answers a follower: the level cap first, then the keyed effect, and a No only when the spell carries no other hostile damage effect. The oracle keeps `WillWork`, the truth.
- **The two-zero-fires hold** (`cast/NoEffect.cpp`). `Fight::NoteZeroEffect` reads every fire of a hostile-row spell through `SeatRows::Judge` and `Tally`. Two zero readings in a row hold the pair for the fight and will-work then answers No. Counted as `cs.zeroFire/f` and `cs.zeroHeld/f`.
- **Paralysis immunity is the open spot.** Native says the engine exposes no bit for it, so will-work says Yes and the hold catches it after two wasted casts. The lab mirrors that by default (`--seat-immunity unseen`). The lab's foes carry the `ImmuneParalysis` keyword (`immunePar`, from `tools/list_balance/compile_world.py`), and whether a list's paralysis effects test that keyword in their conditions is not in the extract. `--seat-immunity seen` is the lab with the conditions present. Measured on the fixtures (`--classes beta1`, 90 class and bracket rows): 4 rows with a zero fire and 1 with a held pair unseen, 2 and 0 seen.
- **Not mirrored**, because the lab has no such effect or record: Disarm's right-hand weapon, Command's summoned target, effect and magic effect conditions as such, the approximate-row exemption. MODEL: every fire is read, at the start of the settle window. In the game a reading needs a refresh lap or a will-work ask inside 2 to 6 s.

### 13.8 Checks and cost of the round

- After the first round: `sim --env-test` 74 checks, CLI-CHECKS PASS (189 s with the library solo walk. The field-log check was skipped, no `_evidence` in the worktree). After the re-check round: 13.9.
- `baseline_v4_builtin.txt` rewritten once in each round. It compares with 0 metrics changed at 1 and at 16 threads. `--world v3` and `--world v2` compare with 0 metrics changed against their baselines.
- Cost, measured on a busy machine (the local MSVC build ran beside it), so read the ratios: `--classes beta1 --seeds 1,2` at 8 threads took 1.1 to 1.5 s in `--world v3`, 2.0 to 2.7 s in v4 on the fixtures (about 1.5 times) and 3.1 to 4.1 s on the library copy (about 2.5 times, the load of 66 places included). The path report's own figure was 2.5 ms of CPU per IAUS fight on the fixtures and 3.5 on the library on a quieter machine. The round did not make a fight dearer: under one load the reviewed build read 5.1 ms and the head 4.7. The oracle's cost per rollout was not measured again.
- Open after the round: `Docs/REVIEW-BACKLOG.md` "feat/sim-v4-world".

### 13.9 The re-check round (Opus re-check of `91946263`, 2026-11-24)

F1 to F13 were confirmed. Two findings were left, and a list of small ones.

**R1 (SEV-2): the casters' 12 reversals a minute were the lab's dither.** The caster and bow lines of `World.h Brain` and `Feet` read sight every step: no sight, walk in. Sight and nearer than 320, back off, which at a corner is back behind the corner. The reviewer counted 71 percent of the reversals inside half a second of the last leg. Native has a dwell on both edges (`apmf/OffenseApproach.cpp kSightDwellMs` 1500) and no step-back of its own. Built:
- `Fight::SightWalk`: the walk-in for sight begins only after the foe has read occluded for the dwell and ends only after he has read visible for it. One opposite sample starts the clock again. Per follower and foe. The one constant is `EnvTuning::sightDwellSec` (1.5 s, native's), read by all four sites (caster and bow, `Brain` and `Feet`).
- `Fight::BackOff`: the step back begins inside its distance with sight, goes on until he is `backOutU` (100, ASSUMPTION) past it, and only a body whose combat style falls back does it, the bow line's own gate.
- `EnvAwayPick` takes the foe he backs off from and prefers a point that still sees him. Any point with sight beats every point without. The pick stands for `awayCommitSec` (2 s) or until he is there. A flight is as before.
- `legMinU` 150 to 200. The held caster's side step is 160 units and is footwork, not a leg.
- On the plane (`--world v3`, v2) all four are the old rule, draw for draw.

Result on the library: `osc/min` of the six caster cells from about 12 to between 1.2 and 1.6, the failing cells from 34 to 5 (13.6).

**R2 (SEV-3): a closed door ended the approach for the fight, for everybody.** Native bounds only the ch.24 approach claim, which a follower walking in for sight holds. It has no ending called "a door", a path it cannot make is a backoff, and a block lapses. Built in `EnvWorld.h`:
- `EnvClaimWalker`: a caster or a bow in his hands. The backoff, the cap and the block apply to him only. A blade's pursuit is never bound: he asks again every `retrySec`, counted as hold time and re-blocks.
- A route that ends at a door he cannot open takes the ENGINE DROPPED road: a backoff, `offenseApproachDropCap` times, then a block.
- `EnvApprBlocked`: a block is scoped to where and when it was made. It lapses when he stands `blockLapseU` (300, native `kBlockMoveUnits`) from that spot or a door has changed since.

**Smaller items.**
- Detour: the goal's net displacement is added to the route, not its whole travel.
- The path report prints `no legs` for a cell with no detour sample and counts those cells.
- `PathSearch.cpp FindPath`: a goal across a shut leaf inside one triangle (start and goal in the leaf's triangle, or the last piece into it) is BLOCKED for a walker who cannot open it, and the path names the door.
- `EnvQuery.cpp Invalid()` refuses a wall or a door leaf that is not finite, and a wall kind out of range.

**Checks.** `sim --env-test`: 81 checks pass (sight dwell, back-off, leaf, snapshot, three door-block checks). `baseline_v4_builtin.txt` rewritten once more. It compares with 0 metrics changed at 1 and at 16 threads. `--world v3` and `--world v2`: 0 metrics changed. Solo walk: fixtures 657 trips and 0 wrong, library copy 10615 walked and 2 wrong, none over or under the goal. `run.sh` with `SIM_CLITEST=1`: CLI-CHECKS PASS (the field-log check skipped again). Local MSVC build of the two changed native files and the link: exit 0.


## 14. Batch L as built (branch `feat/sim-v4-loot`, 2026-11-24)

Slices S8, S9 and S10 in one batch: looting inside the fight world. With looting off nothing moved: `--world v2`, `--world v3` and `--world v4` compare with 0 metrics changed against their baselines, `sim --env-test` passes its 81 checks, and the old 8-stop lab (`--logistics`) passes its own checks. No fight metric of a baseline was rewritten (the review round changed one line of `baseline_v4_builtin.txt`, the pool hash, 14.9). Numbers below are from the runs of 14.8, made once at the end of the review round (14.9 says what that round changed).

### 14.1 Where things are

| What | Where | To change it |
|---|---|---|
| Native's loot rules, restated: the scan, the excursion slot, legs, the player's dibs, the take and its landing hold, the guard answer cache, the corpse bar, gates, stuck at his own origin, the party-combat sweep | `tools/iaus_sim/Loot.h`, `struct World`. Each rule names its native file. The reading it was written from is `_agentlogs/mfo/sim-loot-native-spec.md` (an Opus pass over `native/logistics`, 278 lines, file:line for every rule) | a native constant: one row of `Loot.h Rules` (or `--loot-rule <name>=<v>`). A `LootTuning` knob: the game's own table, `--set loot.<name>=<v>` (`Tune.h kLootKnobsF / kLootKnobsI`) |
| What to take | native's own code compiled in: `iaus/LootNeed.h ScoreLootKind`, `ScoreConsumable`, `ScoreStealNeed`, read through `Tune().loot` | the game's table |
| The episode: a fight, the looting after it, the player's script, a second group arriving, the leg mover, the follow package, the ledger of what was left | `tools/iaus_sim/LootLab.h`, `struct Episode` | a player script: `enum Plan` and `PlayerStep`. A ledger reason: `Finish` |
| The gate | `LootLab.h kLootBounds`, `GateValues` | a bound: one row of `kLootBounds` |
| The loot oracle | `LootLab.h RunOracle` | |
| The field cases as scenarios | `tools/iaus_sim/LootCli.h Scenarios()` | a scenario: one row |
| Loot fixtures | `tools/iaus_sim/envs/loot-*.txt` (`make_fixtures.py`: `loot`, `guard`, `bystander`, `body`, `town` lines) | draw a map, run `make_fixtures.py <name>`, add the name to `Env.h kFixtureNames` |
| A list's items, containers, leveled lists, flora produce and NPC inventories | `tools/list_balance/extract_loot.py` writes `~/.cache/mfo-list-balance/<set>.loot.json` (never committed). The sim reads it with `--loot-list` and joins it to a place by (plugin file, local id), the key `tools/envextract` writes. No name of a list or of a record is read anywhere | a record type: `extract_loot.py`, with a self-check row |
| The loot refs of a place | `Env.h LootRef` (containers, loose items, flora, activators, with owner and lock), filled by `LoadEnv`. `--env-set <set>/heldout` loads a set's held-out places | |
| Field rates | `tools/iaus_sim/calib_loot.py <run-dir>` | a log line: one row of `ROWS` |
| The driver's loot stage | `tune_driver.py stage_loot_episodes`, `LOOT_KNOBS`, `LOOT_EPISODE_KNOBS`, `LOOT_NOT_SEARCHED`, `--loot-places <set>`, `--loot-world episodes|stops` | a searched row: one tuple |

CLI: `--loot-report N [--loot-score]`, `--loot-scenario all|<name> [--loot-trace 0]`, `--loot-test`, `--loot-oracle N`, `--loot-cost N`, `--loot-plan mixed|stands|walks-on|opens-chest|loots-too|faces-away`, `--loot-wave mixed|off|<seconds>`, `--loot-sec S`, `--loot-guards N`, `--loot-list <file>`, `--loot-museum <share>`, `--loot-rule <name>=<v>` (`gate=old1117`), `--env-set <set>/heldout`. Any of them turns `--world v4` on.

### 14.2 What is mirrored, and how

The clocks are native's: one follower is served per pump (133 ms), and a follower's loot tick runs at his first service a second or more after his last. So every arrival, block and release is read 1.06 to 1.9 s late, which is where much of the field's "drifted away" and the waits come from. Movement runs every world step on the navmesh, by the mover batch W built.

- **Scan** (`LootScan.cpp LootNearby`): 3000 units round the follower, the leash from the player by his vitality (512 to 4000), the walk limit, the 150 unit player bubble, the navmesh gate of 300, the cap of 48 candidates applied in ref order before the sort, the sort by (tier, distance) and never by value, two passes (the free tier, then everything), the plan from `ScoreLootKind` with the museum row first and the steal road last.
- **The excursion** (`LootTravel_internal.h TravelIntent`, `Service.cpp`): one of four slots, a chain of legs, the 60 s cap over the whole chain, the release past the leash, the batch hold (`batchHoldMinSec`) and its one rescan, the guard-pending hold.
- **Legs**: the ch.19 claim's radius of 128, MFO's own arrival test (200 for a body, 300 for a loose item, grown by path fails), the deadline `clamp(d / 150 + 5, 6, 20)` s, no progress in 5 s, Movement Blocked held 3 s, an actor in the way (reorder), the far arrival ("ARRIVED but he is N u away"), the 25 s and 60 s blocklists and their strikes, the idle reassess.
- **Dibs**: one walker per source past arm's reach. The player's dibs per source (`LootTake.cpp TierReleased`): equipment after 4 s, coin, jewelry, soul gems and valuables after 6 s of the player near it AND facing it, or 3 s after he left it by 700 units, or 45 s if he was never within 512, or once he took from it and moved on.
- **The take**: the plan in score order at the source, the whole stack or nothing against his carry weight, the landing hold (a second category of the same form type waits 150 ms), ammo by native's keep ladder, one equipment piece per call.
- **Guards and theft** (`TheftGate.cpp`, `Steal.cpp`): the answer cache with its three timers as an async post (the first ask is always pending, the cached answer stands until the new one lands), keep-warm, the town rule, the waiver of a hostile body, the party-wide bar on a body a guard saw, the witness check run again at the write, the Thief's steal-by-need on owned loose items.
- **Gates** (`Service.cpp:1338-1402`, `LootTravel_internal.h`, `StuckAtOrigin.cpp`): the obstacle probe (a locked door or an activator within 256 units on the way), GATED with its cone or TARGET ONLY, no ground closed since his last block (reorder), stuck himself after two blocked ends within `gateRepeatU`, the re-admits (a door or lever event, the recorder gone 500 units, somebody at the item, his own records lifted after four idle ticks). `--loot-rule gate=old1117` is the rule before `9a16a278`.
- **Party combat**: every slot released by whoever is served next, the scan refused, dibs, blocklists, gates and bars kept, the batch lost, looting resumed at the first tick out of combat.
- **The player** (MODEL, a script per episode): he stands, walks on after a few seconds, opens the nearest container (its menu holds every scan), loots the bodies' coin himself, or stands with his back to the bodies.
- **Bags**: `Logistics.h Inv`, unchanged. The fight kit and the bag are one stock: a potion looted is one he can drink in the next fight, and what he drank leaves the bag.

**Sources.** A body lies where its foe fell. A container, a loose item and a flora are the place's own refs, with their owner and lock. In a list world a container's contents are its base record's rows drawn through the list's leveled lists at the player's level, and a loose item is its base record. MODEL: a body's contents are drawn from one of the list's NPC inventory rows (the fight's foes carry no record id), and half the bodies carry coin. In the built-in world the old lab's draws fill them.

**MODEL, with no native source**: the leg mover reports Movement Blocked when a leg makes no ground for 3 s while a route exists. The claim's radius of 128 is about the ref, and a ref off the mesh ends the leg at the mesh point nearest it. After a leg ended ARRIVED the claim holds him there, and in 7 percent of them the follow package takes him back first (`Rules::driftShare`, CALIBRATED per leg and never per arrival: the four field sessions print "ARRIVED but he is N u away" 12 times on 277 legs asked for, 4.3 percent, and the lab prints it on 1.4 to 5.5 percent of its legs on the six library runs). The follow package walks him to the player past 400 units. A guard walks a line (fixtures) or stands at a spawn point of a place that has owned things (library, `--loot-guards`). A second group arrives 6 to 20 s into the looting in half the episodes.

**Not built**: lock picking (a locked container is left and counted), the load-door rescue of a stuck follower, the LOTD deposit trip, an errand during an episode (`Logi::Town` runs at its end, as in the old lab), the teleport-mod clamp, QuickLoot's crosshair. Museum items are a FLAG on an item: the fixture's one made-up piece, and with `--loot-list` a share of the list's records chosen by a hash of their key (`--loot-museum`, default 2 percent). Which items a museum wants is the player's game state and is in no extract.

### 14.3 The numbers, and the gate

One episode is counted into `Loot.h LTally`. `--loot-report` prints it per class (`LOOT`), the events under the field log's own names per follower-minute (`LOOTRATE`, the names `calib_loot.py` prints as `FIELDRATE`), every stack the game's own scorer wanted and left with the reason (`LOOTLEFT`), what was left because no loot road takes it (`LOOTNOROAD`, by item kind with its gold: off-class gear, books, ingredients), and the gate (`LOOTGATE`).

"Wanted" is the SHIPPED table's verdict on the bag each follower BEGAN the episode with (review S3). It is not the table under search and not the bag he ends with: judged that way, a table that takes nothing wants nothing, a full bag wants nothing, and leaving loot would read as a clean ledger. `walkedPast/ep` is judged by the shipped table too, and the two wait rows count a stack left released and reachable as a wait that lasted to the episode's end (a censored wait). This does NOT make every row safe from a table that wants less (loot review R3: the sentence that stood here said it did, and was false). `leftRR` and the censored waits do not see an ignored dibs stack: the claim clock (`Loot.h TierReleased`) runs only for categories in the LIVE plan, so a stack of an ignored category is `player dibs (never scanned)` and is not counted. The value, `dibsNear` and `roadLeft%` do catch it, and `loot_gate_check` now rejects a table that is worse on `leftRR`, `goldLeftRR`, `roadLeft%` or `dibsNear` beyond noise. The ledger side is MFO-B863. Each wanted stack left gets the first reason that holds: the party lost the fight, carry weight, owned, locked, flora, town container, guard, off-navmesh or unreachable (no route from the player on the true mesh), out of range (the player left), the player's dibs, then the reasons that count as RELEASED AND REACHABLE: GATED, blocklisted, a follower stuck at his origin, the episode ended first, the player's bubble, the island verdict, the candidate cap, beyond every follower's scan radius, and `ignored` when none of them holds.

| Gate row | Bound | Field case it stands for |
|---|---|---|
| `leftRR/ep` | 0.5 | marth: "lots of items being ignored". Scenario `freeze-1117g` |
| `goldLeftRR/ep`, `coinDibsNear/ep` | 0.1 | marth: coin left on bodies. Scenarios `coin-behind-player`, `ruling-near-is-enough` |
| `dibsNear/ep` | 0.1 | ANY stack left under the player's dibs while he stands within 700 units of it at the end (coin, valuables, jewelry, soul gems, equipment) |
| `roadLeft%` | 60 | of the stacks any loot road could take (every category, whatever a score says, the bag as it began, nothing excusing it): the share left. No table can shrink this denominator, so a table that ignores loot fails here |
| `leftCarry/ep`, `leftGuard/ep`, `leftOutOfRange/ep` | 0.5, 1, 5 | wanted stacks left for carry weight, because a guard sees them, because the player walked out of range (review S5: these excuses had no row, so loot could move into them unseen) |
| `museumLeftRR/ep` | 0.1 | marth: museum items left |
| `crimes`, `guardSeenTakes` | 0 | "followers never commit detected crimes". `crimes` = takes of an OWNED thing a witness truly saw. `guardSeenTakes` = takes a guard truly saw of a source the guard rule covers. Both are read on the TRUTH over the whole landing frame of the take (0.5 s), not on the rule's own cached verdict at the write (review S1: read that way the row could not fail). Scenarios `guard-bar-1117`, `thief`, and `thief-no-recheck`, whose variant MUST commit one |
| `legs/src` | 2 | trips per item. CALIBRATED: the field asks for 13 to 15 legs per looted arrival (11-17c, 11-17d, 11-18) |
| `restart%` | 35 | marth 11-17c: "stops and restarts". CALIBRATED: the field reads 18, 17, 20 and 37 |
| `aborted%` | 30 | legs ended by anything but arrival. The field's upper bound is 83 to 90 |
| `reversals/min` | 1 | back and forth |
| `twoOnOne/ep` | 0 | two followers on one thing |
| `combatLoot s/fight`, `combatTakes` | 1.5, 0 | field 11-18: 12 `RELEASE why=party combat`. Scenario `party-combat` |
| `walkedPast/ep` | 0.5 | he came within reach of wanted, released loot and left it |
| `stuckOff s/ep` | 5 | field 11-18: 4 "stuck himself" episodes |
| `wait free p90 s`, `wait dibs p90 s` | 25, 60 | time from release to taken, or to the episode's end for a wanted stack left released and reachable. Where more than a tenth of them are left the row reads the episode's loot time (90 s on the library) |

Every bound is a PLACEHOLDER for marth to set. Where a field log shows the number it is printed beside the row, and the field fails the same rows the lab fails. marth's method constraint is kept: nothing is argued from arrival counts, a leg is what MFO asked for (DISPATCH, RETARGET) and an end is the release reason or the state Harbinger reported.

### 14.4 The field cases as scenarios

(The text and table below are batch L's. Since bundle A `--loot-test` plays 24 and native has the rulings: section 16.1.) `--loot-test` plays fifteen. Each runs under the lab's rules and under a variant, and says what must hold of both. The lab's default rules are native's with marth's two rulings of 11-24 ON (14.6 N1 and N6), which native does not have yet. `--loot-rule dibsNear=0` and `--loot-rule gateEvents=0` give today's native, and the two scenarios that reproduce those faults are pinned to it.

| Scenario | Field case | Variant | Verdict |
|---|---|---|---|
| `room-basic` | a potion, arrows, a museum piece, a chest and coin in one room | the museum road off | pass: everything taken, the piece only with the road on |
| `freeze-1117g` | 11-17g: one blocked follower gated a cone and outdoor loot froze | `gate=old1117` | pass: today's rule leaves nothing released and reachable, the old rule leaves the cone GATED and fails the gate |
| `locked-door` | loot behind a locked door, the player opens it at 30 s | the door stays shut | pass: GATED until the door event, then taken. Nothing through a locked door |
| `guard-bar-1117` | 11-17 L1, Raven Rock: 19 BARRED arrivals | no party-wide bar | pass: two BARRED arrivals with the bar, more without. No take a guard saw in either |
| `pending-1117c` | 11-17c F1: a pending guard answer dropped every candidate | timers shorter than a loot tick, no keep-warm | pass: today's timers lose nothing in a guardless room, the short ones drop the candidates as `guard (pending)` |
| `restart-1117c` | 11-17c: "stops and restarts" | `batchHoldMinSec` 0 | pass: the hold never makes more excursions than no hold |
| `party-combat` | 11-18: `RELEASE why=party combat` | no second group | pass: no take in combat, a slot outlives the fight's start by under 1.5 s |
| `two-followers` | several followers in one room | one follower | pass |
| `thief` | steal by need, unseen only | a Knight | pass: the one unseen potion is stolen, the one a bystander sees is not |
| `thief-no-recheck` | a guard walks in and out of sight of an owned potion a Thief needs, twelve starts of his walk | the witness check not run again at the write (`stealRecheck=0`) | pass: no crime with the re-check, and the variant MUST count one (so the `crimes` row can fail) |
| `ruling-near-is-enough` | marth 11-24: coin dibs "Near is enough" (near 6 s, no facing). The three bodies behind a standing player | today's native (`dibsNear=0`) | pass: all coin taken under the ruling (taken 5 of 8, coin left 0), today's rule leaves all three coins (taken 1) |
| `ruling-gate-events-only` | marth 11-24: a gate lifts on real events only. The locked door, opened at 30 s | today's native (`gateEvents=0`) | pass: no record lifted by its own follower walking off, the door event lifts it, the loot is taken, and not more legs than today's rule (10 against 11) |
| `coin-behind-player` | coin left on bodies, under today's native dibs (`dibsNear=0`) | the player walks on | REPRODUCES a fault of today's rules (14.6 N1) |
| `locked-door-cycle` | the same locked door, never opened, under today's native (`gateEvents=0`) | `gateRepeatU` 0 | REPRODUCES a fault (N3, N6) |
| `carry-full` | a follower at his carry limit | room in the bag | REPRODUCES a fault (N4) |

### 14.5 The loot oracle, the value, and the loot stage

**Value** (`LootLab.h Score`): the fights' Utility with potions not charged there, plus what the bags gained: the potion worth of `PotionWorth.h` (the k-th potion of a kind) and `GoldJ` times the gold-equivalent of `Logistics.h Value`, after the same town errand as the old lab. A potion drunk in a fight and a potion looted are the same stock, so neither is counted twice. Every report prints the value with and without the gold term.

**The oracle** (`RunOracle`). Its plan is every category with a loot road, whatever the scorer says, and every (follower, source, category) take is a decision. Each decision in turn is tried both ways by replaying the same episode from the end of its first fight (a copy: the same draws, the same second group), with the earlier decisions fixed and the later ones "take". The better end value stands, a tie leaves. So a take that fills the bag before the potion, or that keeps him away when the second group arrives, pays for it in the same number. It has only the game's roads: nothing owned without the steal road, nothing locked, nothing a guard bars, nothing under the player's dibs. The walking is the game's (native ranks by distance, a rule and not a knob). The game's own play is one of its options, so a search that ends under it is replaced by it and counted (`floored`).

**The oracle is a LOWER BOUND on the best play, and so is its gap.** It is greedy over the take decisions in the order they come up, one pass, the later ones held at "take". It does not search orders, routes, or which follower goes, and it never beats the game's walking. A gap of 0 says this search found nothing better, not that nothing better exists. The report's header says so.

**The driver's `loot` stage** runs on episodes (`epi:` cells, `sim --loot-report N --loot-score`). It searches the 16 score rows and ONE rule row, the batch hold (`LOOT_EPISODE_KNOBS`), on the mean episode value. A crime or a guard-seen take costs 1000 in that value, so no step can buy value with one. Then the kept table is checked (`tune_driver.py loot_gate_check`), on the gate and, with `--loot-places <set>`, on that set's held-out places:

- ANY gate row worse than the shipped table's is an open decision, whether or not it crosses its bound (review S2: the first version flagged only a row that newly failed).
- More `crimes` or `guardSeenTakes` than the shipped table REJECTS the table: `kept` is emptied, the reason and `kept_before_reject` are in the summary.
- A kept table that loses value on the held-out places is an open decision.

Not searched, each with its reason in `LOOT_NOT_SEARCHED` (26 rows): `guardFreshSec`, `guardUnreadMaxSec`, `guardRepostSec` and `guardBarFloorSec` are a guard rule's timers, a safety rule and not a value trade (a value search would only ever shorten the caution). `gateReadmitSec` is marth's "no timer" ruling. The six gate rows (`gateConeDeg`, `gateBeyondU`, `gateReadmitMoveU`, `gateRepeatU`, `gateShortU`, `gateNearU`) have no signal yet (review S6): the field builds of 11-17 and 11-18 read 0.20 to 0.68 blocks per follower-minute against the lab's 0.19 under those builds' rules, 1 to 3.5 times (14.8. No field log exists yet under the events-and-pass rule), and the gate knobs are inert or within noise on every set of places, so a value found here says nothing about the game. They become searchable once the lab's block rate matches a field log. `offClassDwellSec` is an equip notice no loot rule reads. **Known tie**: `loot.gold` and `loot.valuables` are not independent. Native's Valuables road takes coin too (`LootTake.cpp`), so with valuables in the plan the gold row decides only the order. The stage records it as a note on every run. `--loot-world stops` is the old lab.

**Ignoring loot does not read better** (review S3). `--set loot.takeThreshold=1.0` (take almost nothing) against the shipped table, 480 episodes a set: the value falls on every set (Tuxborn 131.03 to 115.09, fixtures 119.14 to 115.00), `leftRR/ep`, `dibsNear/ep`, `roadLeft%` and `walkedPast/ep` get worse on all seven sets, and the count of rows over their bound is never lower: LoreRim 7 against 7, its held-out 10 against 10, Tuxborn 8 against 6, its held-out 10 against 9, Vanilla 8 against 8, its held-out 8 against 7, fixtures 9 against 6. The ties are sets where the shipped table is already over on the same rows. The rows that DO read lower for a table that walks less are the walking rows (`legs/src`, `restart%`, `reversals/min`, `stuckOff`, `guardSeenTakes`), which is what they measure. That is why the driver compares every row with the shipped table's number and not the count. A CLI check holds the fixtures case.

### 14.6 What the mirror shows about the game (native findings)

**N1 to N4 and N6 are fixed in native by `efd097dc` (2026-11-24) and mirrored (16.1). N5 stands.** The text below is as found. Each is that day's rule doing what its code says, read in a scenario or in the library runs. None was changed here: native is not this batch's to edit.

- **N1, coin left on bodies** (`LootTake.cpp TierReleased`, read line by line for this). Coin, jewelry, soul gems and valuables are released by the player's dibs only when he has been within 512 units AND facing the source for 6 s, or 3 s after he went 700 units from it, or after 45 s if he was NEVER within 512. A player who stands among the bodies and does not turn to one of them never releases it: near once, so the 45 s clock is off, never facing, never 700 away. Scenario `coin-behind-player`: three bodies round a standing player, all three coins left for the whole episode. On the library `coinDibsNear/ep` is 0.31 to 0.52 (coin left under his dibs with him within 700 units at the end), on every set, held-out or not. This is the largest single reason coin is left. **marth's ruling of 11-24: "Near is enough"** (near 6 s, facing or not). It is the lab's default (`Rules::dibsNearEnough`, `--loot-rule dibsNear=0` for today's native) and NOT in native yet. On Tuxborn's library it takes `coinDibsNear/ep` from 0.36 to 0.03 and `dibsNear/ep` from 0.61 to 0.06, and the value from 129.27 to 131.03 (both rulings on).
- **N2, a thing the mesh reaches and the world does not** (`Service.cpp:1338-1402`, `StuckAtOrigin.cpp`). A static block with no door or lever is never recorded against the item. The first block is a bump, the second "no ground closed" defers the item and is the second stuck hit, he is "stuck himself", every loot of his is off until he stands 300 units away, the follow package takes him there, and the item is his nearest candidate again. Scenario `freeze-1117g` under today's rule: 27 legs in 120 s for one potion he cannot reach, 23 of them restarts, a cycle of about 8.5 s. He does take everything else, which is what the 11-17 fix was for. The field's 11-18 session has the same shape: 4 "stuck himself", 4 "left the stuck point", 7 first-block bumps.
- **N3, a locked door with two things behind it** (the same code). GATED feeds the stuck run too (`feedStuck` stays true after `MarkGated`), so the next item at the same door is "blocked again at the same point" and he is "stuck himself". His own gate records are lifted after four idle ticks with no cooldown, and it begins again. Scenario `locked-door-cycle`: 25 legs in 120 s to a door nobody opens.
- **N4, the carry peek** (`LootTake.cpp HasLoot`, `LootEquipment.cpp:511`). Only the equipment peek weighs. A follower with a little room left and a stack that does not fit walks to it, takes nothing, the body is blocklisted 25 s as "fully stripped", and he walks again. Scenario `carry-full`: 15 legs, nothing taken. The score's room term hides it only once the bag is completely full.
- **N5, the guard answer asked on the way** (`Service.cpp:873`, `TheftGate.cpp GuardCheck`). The peek at 600 units posts a scan. Its answer is unread, so it is usable at arrival for up to `guardUnreadMaxSec` (10 s), and it was taken where he stood then. Where a guard cannot see the item but can see a follower standing at it, the take goes through: 3 to 29 takes a guard truly saw in 480 episodes on the sets with guarded places, 0 on the others. None is a crime (an owned thing is never a candidate): `crimes` is 0 in every run. This one hangs on the lab's reading that a peeked answer counts as unread (uncertain spot 2 of the report).
- **N6, a gate lifted by its own follower's walk** (`LootTravel_internal.h:513-536`, `gateReadmitMoveU` 500, shipped ON). The follower whose block made the record lifts it by standing 500 units from the block point. The follow package takes him there, the item behind the same door is his candidate again, and he walks back. The review found the loop in the 11-18 field log (item 000EA786). On Tuxborn's library today's rule lifts 62 records this way in 480 episodes. **marth's ruling of 11-24: a gate lifts on real events only for now** (a door, a lever, a cell change, somebody else reaching the item). It is the lab's default (`Rules::gateEventsOnly`, `--loot-rule gateEvents=0` for today's native) and NOT in native yet. A route-based lift comes later, with native's active navmesh. Scenario `ruling-gate-events-only`.
- **Not seen**: the 48 candidate cap (spec B6) hid nothing in 3360 episodes. Two followers on one source happen only inside arm's reach, where native has no exclusion.
- **What has no road at all** is printed apart (`LOOTNOROAD`): on Tuxborn's library, per 480 episodes, 1174 stacks of gear no keep rule judges (80121 gold), 1358 one-handed and 352 two-handed weapons that are no upgrade (53958 and 114941 gold), 778 books and scrolls. Off-class pieces have no loot-time road in the game (the storage chest works at sale time), so the oracle has none either.

### 14.7 What should be extracted from native

Shared today, compiled into the lab as they are: `iaus/LootNeed.h` (with `iaus/PotionBuff.h`). Everything else of `native/logistics` uses engine types, so `Loot.h` restates it. Each of these is pure logic inside an engine file. Moved into a header with plain positions and ids, the lab would include it and the restatement would go:

| Piece | Where it is | What it needs |
|---|---|---|
| `TierReleased`, `ClaimRejected`, `PlayerFacing`, the `Claim` record | `LootTake.cpp:783-878`, `Logistics_internal.h:717` | positions and the "considering" flag as inputs |
| The reaction to a static block, `NoteBlockGround`, `BehindBlock`, `GateRecord`, the re-admit sweep | `Service.cpp:1338-1402`, `LootTravel_internal.h:422-536, 613` | a plain vec3 |
| The stuck run (`StuckAtOriginNoteBlock`, `RepeatsBlock`, `ResetRun`) | `StuckAtOrigin.cpp:215-314` | actor reads as inputs |
| `SortLootCandidates`, `TravelDeadline`, `GrabRadiusFor`, the blocklist maps and strikes | `LootTravel_internal.h:242-359, 773-828` | ids and positions |
| The guard cache rule (fresh, unread, one verdict a visit, repost) and the corpse bar's timing | `TheftGate.cpp:198-220, 335` | a clock and a callback |
| The category predicates (free tier, dibs tier, clutter) | `Logistics_internal.h:606-680` | nothing: only the header's includes block it |
| `KindOf` (an effect's buff kind) and the consumable reader's rules | `PotionFx.cpp`, `LootNeed.cpp:126` | archetype and actor value as numbers |
| The ammo keep ladder (`SwapUpAmmoTakeSet` and its helpers) | `SwapUp.cpp:449-549`, `Logistics_internal.h:1180-1203` | an opaque item id |
| The Holding dwell and the far-arrival counter | `Service.cpp:1297-1317, 1621-1662` | inline in the one `ServiceFollower` |

### 14.8 Checks, cost, and what was not run

Made once, at the end of the review round, on the branch head with `origin/main` (`2d617b7d`) merged.

- **The fight baselines.** `origin/main` fails its own three baselines since `fix/spell-worth` merged without rewriting them: `--world v2` 824 metrics changed, `--world v3` 1099, `--world v4` 899. This branch reads the same three numbers, and against baselines written by main's own binary it reads `--world v2` 0 changed, `--world v3` 0 changed, and `--world v4` the same file byte for byte on the old fixtures. So looting moved no fight. The three baseline files were NOT rewritten here (the drift is not this batch's), except the pool hash in the first line of `baseline_v4_builtin.txt` (14.9).
- `sim --env-test`: 81 checks pass. `sim --loot-test`: 15 scenarios, 0 failed, 3 of them reproduce a fault of today's rules. `test_tune_driver.py`: 41 tests pass. A smoke run of the driver's `loot` stage on episodes ends with its summary and the two notes (not checked held-out, the gold tie).
- `run.sh` with `SIM_CLITEST=1`: every loot check passes, and so do the two batch W checks that failed in the first round (the fixtures' `--check`, and the library solo walk now that the duplicate-navmesh place is skipped). Five checks FAIL, all five on `origin/main` exactly as here (main's own binary prints the same numbers): the three baseline compares above and the two `--t2 off` lab-of-section-30 lines (J 79.47 and 80.07 against the 79.31 and 80.10 written in the check), the same spell-worth drift. One loot check was wrong after S1 and was corrected: it asked that no scenario ever count a crime, and `thief-no-recheck`'s variant must. The corrected line was run by hand, not in a second full suite. The same report at 1 thread and at 8 is identical, fights and loot. The field-log check ran against `_evidence`.
- **The gate on the library, BEFORE bundle A (the table after it is in 16.1)** (480 episodes a run: 15 cells, 4 seeds, 8 episodes, the player's script and the second group mixed). The lab's default rules, so with marth's two rulings ON. The last two columns are today's native (`--loot-rule dibsNear=0 --loot-rule gateEvents=0`). `*` = over its bound.

| Row | LoreRim | LoreRim held-out | Tuxborn | Tuxborn held-out | Vanilla | Vanilla held-out | fixtures | Tuxborn, today's native | fixtures, today's native |
|---|---|---|---|---|---|---|---|---|---|
| `leftRR/ep` | 1.74* | 2.30* | 1.92* | 3.13* | 1.69* | 1.15* | 0.39 | 1.95* | 0.39 |
| `goldLeftRR/ep` | 0.15* | 0.11* | 0.17* | 0.27* | 0.42* | 0.27* | 0.06 | 0.15* | 0.05 |
| `coinDibsNear/ep` | 0.02 | 0.06 | 0.03 | 0.02 | 0.09 | 0.02 | 0.04 | 0.36* | 0.24* |
| `dibsNear/ep` | 0.05 | 0.13* | 0.06 | 0.04 | 0.19* | 0.04 | 0.09 | 0.61* | 0.39* |
| `roadLeft%` | 49.2 | 69.3* | 41.8 | 51.5 | 72.3* | 67.7* | 48.1 | 46.2 | 52.1 |
| `leftCarry/ep` | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |
| `leftGuard/ep` | 0.06 | 4.00* | 0.82 | 1.87* | 0.02 | 0.82 | 0.55 | 0.85 | 0.55 |
| `leftOutOfRange/ep` | 7.59* | 3.22 | 7.42* | 7.02* | 3.35 | 1.92 | 0.00 | 7.42* | 0.00 |
| `museumLeftRR/ep` | 0.00 | 0.00 | 0.02 | 0.08 | 0.01 | 0.01 | 0.00 | 0.02 | 0.00 |
| `crimes` | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| `guardSeenTakes` | 7* | 24* | 0 | 30* | 0 | 4* | 0 | 0 | 0 |
| `legs/src` | 1.38 | 1.86 | 1.42 | 1.70 | 1.71 | 1.31 | 2.49* | 1.50 | 2.75* |
| `restart%` | 29.3 | 41.7* | 28.0 | 36.4* | 36.7* | 25.5 | 53.6* | 30.5 | 56.8* |
| `aborted%` | 15.2 | 28.8 | 19.5 | 21.1 | 38.0* | 17.9 | 52.8* | 22.2 | 56.6* |
| `reversals/min` | 0.30 | 0.37 | 0.28 | 0.53 | 0.27 | 0.29 | 0.44 | 0.28 | 0.43 |
| `twoOnOne/ep` | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |
| `combatLoot s/fight` | 0.05 | 0.04 | 0.04 | 0.06 | 0.04 | 0.04 | 0.06 | 0.04 | 0.06 |
| `combatTakes` | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| `walkedPast/ep` | 0.71* | 1.67* | 0.69* | 1.71* | 0.39 | 0.62* | 0.50* | 0.70* | 0.48 |
| `stuckOff s/ep` | 0.01 | 2.44 | 0.09 | 0.00 | 1.78 | 0.17 | 15.0* | 0.22 | 16.7* |
| `wait free p90 s` | 90.0* | 90.0* | 90.0* | 90.0* | 90.0* | 67.4* | 19.3 | 90.0* | 19.3 |
| `wait dibs p90 s` | 90.0* | 90.0* | 87.2* | 90.0* | 90.0* | 90.0* | 60.0* | 89.5* | 60.0* |
| rows over | 7 | 10 | 6 | 9 | 8 | 7 | 6 | 8 | 7 |
| value/ep (without gold) | 143.651 (108.848) | 132.228 (107.490) | 131.025 (111.258) | 130.126 (110.626) | 125.398 (111.215) | 126.619 (111.877) | 119.143 (113.377) | 129.274 (111.093) | 118.579 (113.155) |

The game fails the gate on every set: that is the report's point, not a lab failure. The fixtures are trap-heavy by design (a freeze, a locked door, a guarded street), which is their `stuckOff` and `aborted%`. Against the table of the first round: the two rulings take `coinDibsNear/ep` from 0.26 to 0.52 down to 0.02 to 0.09, `leftRR/ep` is higher because "wanted" is now the shipped table's verdict on the starting bag (a potion he no longer needs at the end still counts), and the wait rows hold the censored waits. Of the wanted stacks left on Tuxborn's library, per episode: owned 23.5, the party lost the fight 10.0, out of range because the player walked on 7.4, unreachable 2.6, locked 1.9, the episode ended first 1.3, guard 0.8, flora 0.7, off the navmesh 0.7, the player's dibs 0.3, ignored 0.20, blocklisted 0.17, the player's bubble 0.16.
- **Against the field**, per follower-minute (lab: Tuxborn library under TODAY's native rules, since that is what the logs ran. Field: `calib_loot.py`, the denominator is an estimate of scanning time): DISPATCH 1.19 against 1.10 (11-18), RETARGET 1.43 against 0.88, `leg ended BLOCKED` 0.19 against 0.20 to 0.68, `RELEASE why=party combat` 0.13 against 0.21, `why=left leash` 0.05 against 0.02 to 0.28, `why=batch done` 0.82 against 0.23 to 1.45, `stuck at his own origin` 0.06 against 0.07. The field still blocks up to 3.5 times as often as the lab (2 to 5 times in the first round's run): the lab's world is the navmesh, and what stands on it in the game (furniture, clutter, collision the mesh does not know) is not there. That is X1 of section 10.2, the largest known gap of this mirror, and the reason the gate rows are not searched (14.5).
- **The oracle** (Tuxborn, 90 episodes each, a lower bound, 14.5): library 137.69 for the game against 145.43 (gap 7.73 with gold, 1.37 without), 12.8 decisions an episode, 0.34 CPU seconds an episode, floored at the game's own play in 9 of the 90. Held-out: 41.98 against 137.02. That gap is not loot value: the game's play there holds guard-seen takes (30 in the 480 of the table above, finding N5) at 1000 each, and the oracle's play leaves those takes.
- **CPU** (first round, not measured again): one thread, the same fights with looting off and on: on the fixtures 2.10 ms an episode against 2.93, on Tuxborn's library 3.96 against 9.63. A 480 episode report takes about a second of wall time at 8 threads after the load.
- **Not run**: the tune itself (the `loot` stage at size, on episodes, with `--loot-places`). The oracle at size. A list world for the FIGHTS of an episode (`--list`) together with `--loot-list`: the runs above use the built-in fight world in the extracted places.

### 14.9 The review round (Opus review of `9689734b`, 2026-11-24)

| Finding | What was done | Where it is held |
|---|---|---|
| S1 the `crimes` row could not fail (it read the rule's own verdict) | crimes and guard-seen takes are read on the truth over the take's landing frame | scenario `thief-no-recheck`: its variant must count a crime |
| S2 the driver flagged only a gate row that newly FAILED | `loot_gate_check`: any row worse than shipped is an open decision, more crimes or guard-seen takes rejects the table. The guard timers, the bar floor and `gateReadmitSec` are not searched | `test_tune_driver.py test_loot_gate_check`, `LOOT_NOT_SEARCHED` |
| S3 the gate could be passed by taking less (`takeThreshold`) | "wanted" is the shipped table's verdict on the starting bag, `roadLeft%` counts what any road could take, `walkedPast` plans by the shipped table, a stack left released and reachable is a censored wait | 14.5 "Ignoring loot does not read better", and a CLI check |
| S4 the actor defer was not cleared without a slot | cleared | |
| S5 excuses with no gate row | rows `dibsNear/ep`, `leftCarry/ep`, `leftGuard/ep`, `leftOutOfRange/ep`, a museum value | 14.3 |
| S6 the gate knobs were searched with no signal | not searched, with the reason | `LOOT_NOT_SEARCHED` |
| Vanilla `x_Skyrim-104217_1_-2` holds duplicate navmeshes | the loader skips such a place and says why | the library solo walk |
| The batch W fixtures were stale against `tools/envextract/fmt.py` | all 17 rewritten, 48 bytes more each (the extractor's three new sections, empty). Proof that nothing else moved: one binary, the old fixtures against the new, writes a v4 baseline that differs in its first line only (`fixtures#85d7c2c8` to `fixtures#64b360f8`). The committed `baseline_v4_builtin.txt` changed in that line only | `make_fixtures.py --check` |
| marth's rulings of 11-24 | `Rules::dibsNearEnough` and `Rules::gateEventsOnly`, default ON as native will become, `--loot-rule dibsNear=0` / `gateEvents=0` for today's native | scenarios `ruling-near-is-enough`, `ruling-gate-events-only` |

The review's native verdicts: N2 and N3 are proven in the field logs of 11-18 and 11-23, N1 is proven in code, N6 is the `gateReadmitMoveU` 500 loop of the 11-18 log (item 000EA786). None is fixed here.

## 15. Batch C as built (branch `feat/sim-v4-choice`, 2026-11-24)

Slices S7, S11a, S11b (the skeleton only) and S11c, with the mirror of `fix/spell-worth` in front of them. The sim and the driver follow the oracle now. Native gained one unwired file pair.

### 15.1 Where things are

| What | Where | To change it |
|---|---|---|
| Which spells a follower can measure | `tools/iaus_sim/Data.h kIndirectArch`, `SimSpell::indirect`, `Policy.h SpellMeasured`, `FillSpellEstimate` | an archetype whose damage lives elsewhere: one value in `kIndirectArch`, after native's switch in `iaus/Fills.cpp MeasureSpell` |
| The rules of the 11-23 field build, for the "before" column | `Data.h g_spellRules`, `Policy.h SimGenerate`, `--spell-rules today\|old\|all` | |
| The ask list (a refused pair stays asked) | `Policy.h` `ServeWith`, native's own `NextAskList` | |
| Field-size books | `Load.h kFieldBook`, `kFieldBookSize`, `kFieldBookHybrid`, `BookHalf`, `--books lab\|field\|heldout` | the mix or the size: that table |
| Held-out places | `Env.h g_envHold`, `kEnvHoldEvery`, `--env-hold all\|train\|heldout` | |
| Spell regret, its causes, the world's own numbers | `Oracle.h RegretLog`, `TrueSpell`, the block in `OraclePolicy::Serve`, `sim.cpp SpellRegretReport`, `--spell-regret` | a cause: the chain in `Serve`. A family's number: `TrueSpell` |
| Alternate tables on one oracle fight | `Oracle.h AltTable`, `--regret-alt "<sets>"` | |
| Exact pruning | `Oracle.h Dominates`, `--oracle-prune off` | a number the world reads for an offense cast: one more term in `Dominates` |
| The IAUS arm of a gap fight alone | `sim.cpp` `--gap-arm iaus` (`GAPIAUS` lines) | |
| The field's failure, counted without an oracle | `World.h Tally spTop`, metrics `sp.unmTop%`, `sp.tie%`, `sp.capTop%` | |
| The follow stage | `tune_driver.py stage_follow`, `follow_class`, `follow_candidates` | sizes: `FULL follow_seeds`, `follow_knobs`, `follow_min_gap` |
| The spells stage | `tune_driver.py stage_spells`, `spell_knobs`, `SPELL_FAMILIES`, `SPELL_CONS`, `SPELL_SCALARS`, `SW_KNOBS` | a shared number to search: a row of one of those lists |
| The fence form of the J rule | `tune_driver.py judge(fence=True)` | |
| The cost cuts | `tune_driver.py table_slice` (3 and 4), the size loop in `follow_class` (2) | |
| The tune's world | `tune_driver.py V4_TRAIN`, `HOLD_FLAGS`, `world_flags`, `--world v4` (the default) | |
| The spell-worth reader (S11b, inert) | `native/iaus/SpellWorth.h`, `SpellWorth.cpp`, `SpellWorthTable.h` | see 15.6 |

### 15.2 The mirror of fix/spell-worth

Most of that fix needed no mirror: the lab compiles `native/iaus/Generate.cpp`, so the per-second comparison (`Facts::expRate` against `bestDamage`), the exploit term reading no resist the damage already carries, the immune pairs dropped and the placeholder for an unmeasured spell were in the lab the moment main had them. What the lab fills itself is the BOOK, and it filled `measured = true` for every spell. So the lab had no unmeasured spell and the placeholder could not be searched.

**How the lab decides a spell is unmeasured.** From the world json's effect records, never from a name. `Data.h Classify` reads each effect's `archetype`. A spell is `indirect` when any effect's archetype is Script (1), Cloak (35), EnhanceWeapon (39) or SpawnHazard (40): native's own four, the damage of which lives in a hazard, a second spell, a script or a weapon enchantment. A spell is unmeasured when it is an offense spell, it is indirect, and its own hostile value-modifier effects on health sum to zero. That last test is `Estimate::DamageUnmeasurable`, native's function, called by the lab. A bolt with a rider keeps its direct damage, a lower bound. Counts in the taught pools: Tuxborn 108 hostile spells are indirect with no direct damage, 271 are riders with direct damage, 128 are plain. LoreRim 169, 287, 50.

Mirrored with it:
- **Units.** A concentration spell's entry holds one second of the stream (`Fills.cpp Total`). The lab's `SimSpell` holds its 2 s stream, so the entry is half of it. Before, a stream read twice as good per second as it is.
- **The level cap.** `SpellEntry::levelCap` is the record's cap for Calm, Demoralize, Frenzy and Turn Undead. The pairs the generator queues (`Generated::capQueued`) join the ask list.
- **The ask list.** `iaus/Candidates.cpp NoteDecision` keeps a refused pair on the list while its No is under 6 s old. The lab asked only the top pairs of the last decision, so a refused pair came back every other lap. The lab now runs native's `NextAskList`.
- **`t.unmeasuredDamage`** is in `Tune.h kTuneScalars` and is a knob of the spells stage (`SPELL_SCALARS`).

Not in the extract, so not mirrored: effect and MGEF conditions (native counts conditional damage effects once, by the largest. The lab sums every effect), the spell type (a poison-type spell reads poison resist first. The lab reads magic resist for all), and the hazard record. That last one matters: the lab's WORLD deals no damage for the hazard a spell spawns, so a Wall of Flames is worth nothing here and the oracle never picks it. A request to `tools/list_balance`: the three fields above, and the hazard's own spell.

Effect on the built-in baseline: the stream unit moves the casters (evoker, seed 1, J 68.19 to 71.75). The three baselines were rewritten once, at the end of the batch.

### 15.3 Field-size books, and the field's failure reproduced

(The tables of 15.3 and 15.4 are BEFORE bundle A: the oracle's world has since gained real summons, the summon limit and hazards. Not re-measured. The driver's `spells` stage prints its own.)

`--books field` gives a caster the mix of Jesper's book (74 offense, 4 control, 13 heal, 8 buff, 3 ward. Summon 6 is an ASSUMPTION, his line holds none) times a size drawn per follower between 60 and 120 percent, from the world's taught spell records of each nature that his skill allows, without replacement, seeded by the fight. A class off the Mage line holds 35 percent of it (ASSUMPTION). A spell he cannot pay for stays in the book, as in the field. Costs, magnitudes and perk multipliers are the list's own, as before. `--books heldout` draws from the other half of the records (a hash of the editor id), so a tuning is checked on spells no search saw. The built-in world has 17 spells and gives what it has: field-size books need a list world.

`book_from_log.py` (a real follower's `[spellbook]` dump as a book) is not built. It needs the dump keyed by (plugin, local id) and the extract keyed the same way. Neither is today.

The field's failure was two things. Checked by the three counters, natural bracket, Tuxborn, seed 1 (a tiny run, and a CLI check pins it):

Share of the subject's spell laps, percent, `--world v3 --books field --seed 1`, natural fights. `unmTop` an unmeasured spell is on top, `tie` the top two spells score the same, `capTop` a level-capped control spell is on top.

| World | Class | unmTop old | tie old | capTop old | unmTop today | tie today | capTop today |
|---|---|---|---|---|---|---|---|
| Tuxborn | evoker | 41.3 | 6.2 | 0 | 1.9 | 0 | 0 |
| Tuxborn | mage | 28.2 | 2.2 | 0.2 | 0 | 0 | 0.2 |
| Tuxborn | healer | 47.7 | 0 | 0.3 | 0 | 0 | 0.3 |
| Tuxborn | conjurer | 24.8 | 5.6 | 0 | 0.2 | 0.2 | 0 |
| Tuxborn | warlock | 14.3 | 0 | 0.2 | 0 | 0 | 0.2 |
| LoreRim | evoker | 63.2 | 4.3 | 0.1 | 19.5 | 7.2 | 0 |
| LoreRim | mage | 59.2 | 14.1 | 0 | 16.3 | 4.4 | 0 |
| LoreRim | healer | 55.5 | 0 | 0.9 | 0 | 0 | 1.2 |
| LoreRim | conjurer | 42.5 | 6.0 | 0 | 6.3 | 3.7 | 0 |
| LoreRim | warlock | 75.9 | 0 | 0.7 | 40.1 | 1.3 | 1.3 |

On Tuxborn today's rules end it. On LoreRim they do not: an unmeasured spell is still on top in 16 to 40 percent of an evoker's, a mage's and a warlock's spell laps, and two spells still tie. LoreRim's pool holds more spells with no direct damage (169 against 108), and with nothing measured to beat it the placeholder `t.unmeasuredDamage` wins. That number is the spells stage's first knob.

- **Unmeasured spells on top, and tied.** Reproduced with `--spell-rules old`, gone today.
- **A level-capped Turn on top.** NOT reproduced by the rules alone: the lab's will-work answers a capped pair No on the lap after it is asked, under both rules, so a capped control spell is on top in about one lap in a hundred either way. In the field the Turn also keyed a row no caster served (`--seats old` in the v4 world is that game). Measured: under `--seats old` in the v4 world a capped control spell is on top in about 1 percent of laps too. So the capped Turn that held the top in the field is not in the lab. What the lab lacks is the game answering Yes, or nothing, for a capped pair. It is on the open list.

### 15.4 The regret report

On the gap pass (`--class-oracle N --spell-regret`), so it costs no oracle fight of its own. Per decision of the subject where IAUS picked a cast or the oracle's best option is one: the oracle's paired lead of its best castable spell over IAUS's pick, in U, counted only when the race dropped IAUS's pick. The causes, in the order they are tested:

- **gate**: IAUS vetoed the oracle's spell or scored it under the floor, or picked something the class's rulings forbid.
- **sight**: that veto was the sight term, or the spell ranks lower while IAUS reads its target occluded.
- **hand**: that veto was the hand term, or the spell ranks lower with a hand-lost share.
- **fact**: ranked lower and an input is wrong or absent. Either spell is unmeasured in his book, or both are offense spells whose estimate orders them the other way round from what the world does per cast second.
- **weight**: ranked lower with none of the above.

Beside it, from the world and not from the estimate: how far his pick is under the best castable spell in effect per cast second (inside his pick's family, and across the families that have a number) and per magicka. The unit across families is health: removed, restored, or a controlled foe's seconds times that foe's damage rate. A buff, a ward and a summon have no number in the lab yet.

The table, before (`--spell-rules old`) and today, field-size books:

Six natural fights per class, seed 1, `--world v3 --books field`, subject only. `regU/f` is the regret in U per fight, `any` the share of cast decisions with a regret, then the cause split in percent of the regret. Six fights is a small table: read the cause columns and the size of the numbers, not a difference of a few U between two rows.

| World | Class | regU/f old | regU/f today | any old | any today | old: fact / weight / gate | today: fact / weight / gate / sight |
|---|---|---|---|---|---|---|---|
| Tuxborn | mage | 0.38 | 0.42 | 13 | 15 | 0 / 27 / 73 | 0 / 25 / 75 / 0 |
| Tuxborn | evoker | 2.02 | 0.81 | 50 | 29 | 6 / 10 / 84 | 0 / 27 / 73 / 0 |
| Tuxborn | conjurer | 16.47 | 16.31 | 60 | 41 | 0 / 4 / 95 | 0 / 3 / 97 / 0 |
| Tuxborn | healer | 31.97 | 58.56 | 54 | 52 | 13 / 9 / 78 | 0 / 13 / 87 / 0 |
| Tuxborn | warlock | 6.54 | 5.90 | 60 | 59 | 76 / 8 / 16 | 0 / 9 / 91 / 0 |
| LoreRim | mage | 6.76 | 6.72 | 24 | 41 | 0 / 58 / 41 | 0 / 57 / 37 / 6 |
| LoreRim | evoker | 2.83 | 3.54 | 27 | 54 | 85 / 14 / 1 | 0 / 26 / 74 / 0 |
| LoreRim | conjurer | 22.95 | 32.24 | 52 | 56 | 1 / 62 / 37 | 0 / 81 / 19 / 0 |
| LoreRim | healer | 24.22 | 14.83 | 55 | 35 | 1 / 27 / 72 | 0 / 73 / 27 / 0 |
| LoreRim | warlock | 16.41 | 8.89 | 40 | 41 | 2 / 56 / 43 | 0 / 24 / 76 / 0 |

What it says:
- **The fact cause is gone.** Under the old rules it was 76 percent of a Tuxborn warlock's regret and 85 percent of a LoreRim evoker's. Today it is 0 in every row. That is the fix/spell-worth mirror doing what it was written for.
- **The regret itself did not fall.** What is left is gate and weight. On Tuxborn it is mostly gate and cross family: the oracle's best cast is a spell of another family that IAUS vetoed or scored under the floor, not a better bolt. On LoreRim weight leads for mage, conjurer and healer. The within-family part is under 2 U per fight for mage, evoker and warlock, and 7 to 22 U for healer and LoreRim's conjurer.
- **The world's own numbers.** Today's pick is 13 to 39 percent under the best castable spell of its family in effect per cast second, and 22 to 79 percent under the best across families. Under the old rules 13 to 47 and 34 to 79. So the spell choice inside a family got a little better and is still not good. That is what the spells stage and the SpellWorth table are for.
- Healer on Tuxborn reads worse today (32 to 59). One fight of the six carries most of it. Answered in 16.5: noise.

The hand and sight causes are 0 except one row. Each run costs what an oracle fight costs: 3,263 and 4,357 CPU seconds for the two Tuxborn tables, 10,627 and 8,067 for LoreRim's (30 fights each, the full race).

### 15.5 The follow and spells stages

**follow** (between `edge` and `spells`). Its rule is `stage_follow`'s docstring. In short: the score is the class's gap to its own oracle on its gap fights, on every world of the run. The oracle arm is paid once per class, table and seed. A candidate is the IAUS arm of the same fights with the value set, which is milliseconds. It is accepted when it closes the gap by more than 2 se with no world worse, holds on fresh gap fights, is not worse on the held-out places and books, passes the J rule as a fence (`judge(fence=True)`: the two lines that ask J to rise ask that it does not fall, every gate and the Knight floor unchanged) and the class card, and the gap did not rise when the oracle ran again on the new table. The oracle's own U shift is printed beside every accepted value. The order is the T1 rows, then the cells of the run. The joint gate and the generator read the table through `final_curves()` as before, which now includes this stage's values. Sight-driven knobs stay skipped.

The closable gap is the gap times the (a) share of the divergence cost. It is an ESTIMATE and a report line, since the cluster costs are an ordering and not an additive share.

**spells** (after `follow`). Its rule is `stage_spells`'s docstring. Shared numbers only: `t.unmeasuredDamage`, each cast family's action weight, and for `damage`, `exploit`, `overkill`, `variety` and `control_worth` the shared curve and each cast family's weight on it. A class's own rows on those considerations are the follow stage's. The score is the spell regret pooled over the cells that cast, on the list worlds. One oracle run prices every candidate value as an alternate table: the oracle's option values are read for what the other table would have picked on the same snapshot. That is a screen, because the rollouts ran under the base table, so the winner is then measured as the table on fresh fights, priced on the held-out places and books, and fenced by J over every cell. The `sw.*` table joins the knob list when native reads it (`SW_KNOBS`. Until then a test holds every field in `SW_NOT_SEARCHED`).

**The cuts of 6.2.** Built: 2 (a cell's seed count grows only while its gap is not measured well enough, from 6), 3 and 4 (`table_slice`: a gap fight's command and cache key hold only its own class's values and the T1 rows', so one class's accepted value re-runs one class, and a class that took nothing replays the shipped measurement). Not built: 1 (bands subject-only) changes what the bands mean and waits for marth. 5 is marth's call by the standing rule. 6 was batch W's.

**Validation** (6.4): `test_tune_driver.py ChoiceBatch` plants an improvement and a regression for each stage on a fixed set of results. The stage accepts the first and rejects the second, and rejects a value that fails only on fresh fights, only held out, or only because the gap rose when the oracle ran again.

**Since bundle A**: an accepted SET is checked too, not only each value (`held_out_check`: start against final on held-out places and books, on seeds nothing else read), at the end of a class's follow values, of the spells values, and for the whole table at the joint gate, which now plays with the accepted shared values (`final_sets`). New auto-decision kinds `held-out set` and `loot gate`.

### 15.6 The SpellWorth reader (S11b), as built, SHIPPED INERT

`native/iaus/SpellWorthTable.h` holds `struct SpellWorth` (27 fields, `sw.<field>`, a member `Tuning::spellWorth`; the names go through `SetTuningScalar` / the tuning file, `SetSpellWorthKnob` / `GetSpellWorthKnob` in `SpellWorth.cpp`). `native/iaus/SpellWorth.h/.cpp`: `Estimate::SpellWorthOn(entry, target, snapshot, table, in, concChannelSec) -> {known, effect, onTarget, seconds, magicka}` with one function per term (cast seconds, channel seconds, held seconds, area, DoT over the foe's life, control, buff, ward, summon, magicka share) and the one builder `Estimate::MakeSpellIn`. Pure: standard headers and `iaus/Snapshot.h`.

**Inert.** `sw.live` ships 0. `Generate.cpp` (`WorthOf`, `LiveBlend`, the Casts call sites) never calls the reader at 0 and every Facts number is today's, bit for bit; between 0 and 1 the reader is blended in where it KNOWS the cast, a cast it does not know keeps today's estimate at any value. Proof: the harness batch `SpellWorthReader` (every term pinned) and a main-against-branch all-class `--no-json` sim compare.

**Two figures.** `effect` is the whole cast in the unit (area, bonus, magicka share), read as a rate. `onTarget` is what ONE target gets (resists and the DoT over his life; a heal uncapped) and is what `Facts::expDamage` / `expHeal` carry, so Overkill, the kill bonus and HealFit (the overheal brake) keep their meaning. **A stream is cut short** (`HeldSeconds`): at the foe's expected life (never under `foeLifeFloorSec`) and when the recipient is full; the same seconds go into its effect, cast time and magicka.

**The inputs** (`Snapshot.h SpellEntry`, form data only): `Fills.cpp ReadSpellForm`, every kept spell of any nature: charge time, buff armor, the resists a buff adds (one row per AV), ward power (`Actuation::IsWardEffect`, the one ward test), summon unarmed damage, the benefit seconds. `Fills.cpp MeasureSpell` (offense, control, heal): DoT rate and seconds, the direct part. The foe's expected life and the fight's length are derived from the party's weapon damage on the foe (`FoeLifeSec`, `FightSec`: no engine read).

**Which natures are live at `sw.live` > 0:** offense and heal through `SpellWorthOn`, control only its held seconds (`ControlHeldSec`). The buff, ward and summon branches have no `Generate.cpp` caller yet.

**NOT READ (neutral, the term does not apply):** the summoned body's hit rate and health (summon stays not-known in the game), a weapon buff's added damage, `redundant` (the archetype already live on the target), the failure share of a row's claims, the magicka regen rate (counted 0). Each needs a new reader of engine state or a per-row field log, so they wait.

**The sim**: `--set sw.<field>=` reaches `Tuning::spellWorth` (`Tune.h`, native's own names); `Policy.h FillSpellEstimate` fills chargeSec, the DoT split and the buff fields, so bolts and streams are known alike; `tune_driver.py SW_KNOBS` searches `sw.live` only, every other field is in `SW_NOT_SEARCHED` with its reason (ward power and the summoned body are not filled).

### 15.7 The tune's world, the commands, the cost

**The world.** `tune_driver.py --world v4` is the default: the library's train places (`--env-set all --env-hold train`), field-size books (`--books field`), and the held-out places and books for every held-out check (`HOLD_FLAGS`).

**What an oracle fight costs there, and why.** With a field-size book a caster has 60 to 100 options at a decision, most of them offense spells on the same foe. Profiled (gprof and callgrind, one evoker fight): a rollout is 3.5 to 7 ms, 55 to 60 percent of it native's own scoring (`Score`, `Input`, `Casts`, `Eval`), 12 to 15 percent the place's sight and path queries, 4 percent allocation. Nothing in `tools/iaus_sim` makes a rollout cheaper without changing what it computes, and `-O3`, `-march=native` and LTO bought nothing (11.3 to 12.8 s on a 12 s fight, noise). The cost is the NUMBER of rollouts. At the first decision of an evoker's fight 58 offense options (29 spells on 2 foes) stood to the ceiling within 1 U of each other, 62 options times 128 streams. Of all options, 27 percent gave the very same utility as an earlier option on each of the first 8 streams.

**The cuts** (`Oracle.h`, the block above `g_oraclePrune`). The ceiling stays 128, a rollout runs to the fight's end, every decision point and every candidate stay. Off in the simulator unless asked for, on in every oracle run of the driver (`tune_driver.py ORACLE_CUTS`, `--oracle-cuts ""` takes them off):

- **A, `--oracle-prune target`.** The dominance test reads what a spell does to THIS foe (damage times the foe's own resist factors), so two bolts of different elements are compared on the foe they are thrown at. A spell with an area keeps the same-element test.
- **B and C, `--oracle-pair 0.10`.** Pairwise indifference. After each look an option is retired when another standing option exists that it is not better than by more than 0.10 U, at the race's own p on their paired difference. An option that gave the same utility as an earlier one on every stream is retired from 16 streams on (a twin. At 8 streams half of the twins still differ later, one of them by 0.5 U). Never retired this way: the best, IAUS's own pick, an alternate table's pick, the action he is on. So a divergence and a regret mean what they meant.
- **D, `--oracle-nmin 4`.** The first look after 4 streams instead of 8.

**The proof.** `--oracle-dump <file>` makes the full race run every option on every stream and writes the table per decision. A stream's seed does not depend on which options stand, so `tools/iaus_sim/oracle_replay.py` replays any rule on the very rollouts the full race saw (`--check`: its copy of the race reproduces the dump's own picks and rollout counts, 74 of 74). 74 decisions of evoker, healer and nightblade fights, Tuxborn, the tune's world, 97 options a decision. Loss is the 128-stream mean of the best option minus that of the pick, in U per decision. The full race's own loss is 0.005.

| Rule | Rollouts a decision | Fewer by | Same pick as the full race | Loss added, U a decision (se) | Largest loss |
|---|---|---|---|---|---|
| the full race | 3,311 | | | | 0.16 |
| A alone | 2,883 | 1.15 | 100 % | 0 | 0.16 |
| B alone (twins) | 2,688 | 1.23 | 100 % | 0 | 0.16 |
| C alone (pair 0.10, twins in it) | 1,717 | 1.93 | 95.9 % | 0.0010 (0.0007) | 0.16 |
| D alone | 3,192 | 1.04 | 100 % | 0 | 0.16 |
| A + C + D, the tune's setting | 1,398 | 2.37 | 97.3 % | 0.0026 (0.0020) | 0.16 |
| the same with pair 0.25 | 1,147 | 2.89 | 93.2 % | 0.0047 (0.0027) | 0.16 |
| for scale: ceiling 64 | 2,064 | 1.60 | 89.2 % | 0.056 (0.029) | 1.89 |
| for scale: ceiling 32 | 1,173 | 2.82 | 78.4 % | 0.230 (0.109) | 5.53 |

**STALE IN ONE DIRECTION (S5-F review F7, 2026-12-15).** This replay and the end-to-end run below were made before `Oracle.h TCrit` got its fifth term under 8 streams (A&S 26.7.5, commit bd604951, after this table's 1572a6a9): they were right for the race of their time. The race the tune runs now retires FEWER options at 4 streams, so the D and A + C + D rows' speed-ups (1.04, 2.37) are OVERSTATED and their loss is not understated. Not re-measured (the dumps of this table are not kept in the repo): `oracle_replay.py`'s `tcrit` now carries the fifth term, so a re-replay of a full-race dump gives today's numbers.

A, B and D give the same pick every time. The tune's setting changes the pick in 2 of 74 decisions, 0.19 U worse over the two together. In J: a caster decides 10 to 20 times a fight, so 0.03 to 0.05 U a fight, against gaps of several U and a divergence floor of 1 U. Lowering the ceiling to 32 costs 90 times that for about the same saving, which is the measured reason the ceiling is not the lever.

**End to end**, the same 12 fights played twice (mage, evoker, healer, 4 natural fights each, Tuxborn, the tune's world, seed 1): 6,344 CPU seconds with the full race, 2,653 with the cuts, 2.39 times less. Rollouts a decision: mage 6,540 to 1,476, evoker 3,701 to 1,110, healer 3,120 to 1,619. The oracle's U per fight 95.33 and 95.70, paired difference +0.36 (se 0.20) for the cut race: no loss to see, and 8 of the 12 fights end within 0.1 U of each other. The IAUS arm is the same number in every fight, as it must be. A fight's own decisions differ after the first changed pick, so this is the sanity check and the replay is the proof.

The default pruning (`--oracle-prune on`) against `off`, the identity check: evoker, Tuxborn, `--world v3 --books field`, 2 fights. The same 14 decisions, the same picks, the same gap and the same regret in every line, 116 options not raced, 147 against 150 CPU seconds.

**What is NOT cut, and what it would take.** A blade's oracle is not helped (a knight has 12 options: 287 against 303 CPU seconds for 4 fights). Shared rollouts between near-twins beyond the pair rule, and cached sight or path answers inside a rollout, were looked at and not built: the first is what the pair rule already takes, the second is at most the 12 to 15 percent above and would have to be proven exact.

**CPU for a full round, 38 cells, four worlds. ESTIMATE.** Measured with the cuts, the tune's world, CPU seconds an oracle fight, subject only: mage, evoker and healer 221 (12 fights, Tuxborn), conjurer 24, warlock 3, nightblade under 1 (2 fights each: a fight that ends fast is cheap, so these are too few to trust), LoreRim's evoker and healer 16 (4 fights), knight 72 (4), archer 62 (2), thief 3 (2). Pooled: about 140 a caster fight, about 40 a fight of the others. Fights, counted from the driver's rules at five fights a run: follow's first measure 38 x 4 x 6 seeds, grown where the gap is noisy, about 7,000. Each accepted follow value three more oracle sets (fresh, held out, the oracle again), at 1.5 values a cell about 20,000. Spells, 15 caster cells on 3 list worlds, two rounds, about 6,000. The gap stage about 6,000 not already cached. So about 39,000 oracle fights, 19,000 of them a caster's: **about 1,000 CPU hours for the oracle stages, between 700 and 1,500** given how few fights the per-fight figures stand on. Without the cuts the caster half is about 2.4 times that, so the round would be near 2,200. The search stages (classes, edge, joint, globals and the rest) were 90 to 130 CPU hours on the v3 world (6.1) and a v4 IAUS fight costs about 2.5 times a v3 one (13): 250 to 300. **The round: about 1,250 CPU hours, between 950 and 1,800.** On 16 cores at idle priority with the machine quiet that is 3 to 5 days. The 1,000 hour target is inside the range and is not the middle of it.

The knobs, in the order I would use them, none of which touches how hard the oracle thinks:
1. **Cells per round.** `--cells 15` (Beta 1) first is about 40 percent of the round. The 23 parked classes follow as a second round on the same `--out` pattern.
2. **Worlds.** Every oracle stage is linear in them. `--worlds builtin,LoreRim,Tuxborn` saves about a quarter. The built-in world has no field-size pool, so it is the cheapest to keep and the least like the field.
3. **`follow_knobs`** (12 values a class at most) and **`gap_seeds`** (12): the accepted-value loop is half the fights. 6 and 6 saves about a quarter and searches less.
4. **`--oracle-cuts "--oracle-prune target --oracle-pair 0.25 --oracle-nmin 4"`**: about 1.2 times fewer caster rollouts for 0.002 U a decision more.
5. **Smaller books in the rollouts, the full book at the decision.** Not built. It changes the base policy the oracle plans against, so it needs its own replay proof.
6. **The ceiling** is marth's call by the standing rule. The table above is what it costs.

**Before the tune, once, on this world** (9.6 and 10.3 item 3. `B` is the round's simulator, `<out>/bin/sim` after the first start, or a `SIM_OUT` build. `W` is `--world v4 --env-set all --env-hold train --books field`, `C` is `--oracle-prune target --oracle-pair 0.10 --oracle-nmin 4`):

1. The oracle-relative bounds of `Playstyles.h`, then rewrite the rows from the `ORCSURV` and `ORCHEAL` lines. 960 fights with every follower planned: ESTIMATE 80 to 150 CPU hours.
   `taskset -c 0-7 nice -n 19 $B --no-json --threads 8 $W $C --seed 1 --fights 1 --rating 0 --class-oracle 160 --gap-scenarios 0 --classes mage,evoker,conjurer,warlock,healer > /mnt/gaming/modlists/Projects/_tuning/pre-v4/bounds.txt`
2. The potion-worth tables: the driver's `prep` stage measures each list's own. The built-in header: `python3 tools/iaus_sim/potion_worth.py --header`, then rebuild.
3. Heal timing under pressure (v3 15.6): the command of item 1 with `--class-oracle 24 --gap-bracket strong2 --classes healer,priest,mage`.
4. The pathing gate's bounds (`kPathBounds`): `$B --no-json --threads 8 $W --classes beta1 --seeds 1,2,3 --path-oracle 8`, then the rows from the `ORCPATH` lines.
5. The regret table of 15.4 in the v4 world, as the "before" of the spells stage: `$B --no-json --threads 8 $W $C --seed 1 --fights 1 --rating 0 --gap-scenarios 0 --gap-dump --oracle-subject-only --spell-regret --classes mage,evoker,conjurer,healer,warlock --class-oracle 6 --list ~/.cache/mfo-list-balance/Tuxborn.sim.json --potion-worth legacy` (and LoreRim). The driver's `spells` stage prints the same table on its own base, so this one is optional.

**The tune.** Idle priority is the default, stop and resume are the same command:

`python3 tools/iaus_sim/live/run_round.py --out /mnt/gaming/modlists/Projects/_tuning/r3-v4 --label "sim v4: follow the oracle, spell choice" -- --cells 15 --worlds builtin,LoreRim,Tuxborn,Vanilla`

`--world v4` and the cuts are the driver's defaults, so they are not on the line. `--cells 15` is the ruling of 2026-11-24 (T1 and T2 only: the 12 tree-ON rows of T2 and below and the 3 base cells). The estimates above are for 38 cells.

### 15.8 Checks, and what was not run

Run on the merged tree (main at 85854ecc with batch L in it):
- The simulator builds. `SIM_CLITEST=1 run.sh` once: CLI-CHECKS PASS, one check skipped (`calib_damage.py`, no field logs on this path). `--loot-test`: 15 scenarios pass.
- The baselines, rewritten once after the merge: the v2 and v3 files came out byte-identical, so batch L moved nothing there and the three J pins of `run.sh` stand (69.13, 79.62, 80.17). The v4 file is new (batch L's places with this batch's mirror, 1,540 metrics against batch L's own file). Each compares with 0 changes at 8 threads and at 1.
- `test_tune_driver.py` and `live/test_live.py` pass. The first has a case for the cut switches: on every oracle run, on no IAUS arm, off with one switch.
- `oracle_replay.py --check`: 74 of 74 decisions replay to the dump's own pick and rollout count.
- The local MSVC build of `SpellWorth.cpp` was green at 954ccf60. The file did not change since.

Not run: a driver smoke on the merged tree with the cuts (the smoke of 954ccf60 ran follow and spells end to end without them. The cuts change one command line and its cache key). The pre-tune measurements above. The regret table in the v4 world.

### 15.9 Open

- **LoreRim still puts unmeasured spells on top** under today's rules (15.3). `t.unmeasuredDamage` is the knob. If the spells stage cannot close it the placeholder is the wrong shape and the SpellWorth table has to carry it.
- **The capped Turn is not in the lab** (15.3): the lab's will-work answers a capped pair No on the next lap.
- Fixed by bundle A (section 16): the hazard a spell spawns, the review items R2 to R5, the set check. Runes stay unmeasured (16.3).
- **The cost estimate stands on few fights.** An oracle fight costs between 1 and 400 CPU seconds depending on how the fight goes. The first night of the round gives the real figure: `progress.log` holds every run's time.
- **The pair rule's width is a number somebody chose** (0.10 U, under the 0.3 U the oracle itself calls not worth dithering over). The replay is how to move it.
- **The stealthy-caster term of the on-foe dominance is not in the replay** (no stealthy caster in the dump). It only makes the test stricter.
- `book_from_log.py`, the bands subject-only (6.2 item 1), smaller books in the rollouts: not built.

## 16. Bundle A as built (branch `feat/sim-v4-pretune`, 2026-11-24)

The last sim work before the one T1/T2 tune. Plan: `sim-pretune-plan.md`. `tools/iaus_sim`, `tools/list_balance` and docs, no native change.

### 16.1 The gate rules of efd097dc (item 4)

`Loot.h` mirrors native's rules: the pass lift (native's own `GatePassCrossed` and `GatePassStepPlausible`), the sweep on every lap, no idle lift, the live-gate rule (N3), the same-item stall strike (N2), and one carry test for the peek and the take (N4). `passMaxGapSec`, `passSlackU` and `gateFloorU` restate constants inside native function bodies: a driver test greps them out of `LootTravel_internal.h`. `--loot-rule native1124=0` and `gateEvents=0` are the builds before it.

`--loot-test`: 24 scenarios. The old arms still show the old faults (25 legs at the locked door, 27 in the freeze, 15 at the carry limit). Under the default rules the same places read 3, 7 and 0 legs.
DEVIATION: the plan bounds `stall-same-item` at 3 legs, the bound is 4 (native erases the last block at each strike, so an item costs two blocks a strike, two strikes).

The gate on the library (as the table of 14.8: 480 episodes a run, fight world built in):

| Row | LoreRim | LoreRim held-out | Tuxborn | Tuxborn held-out | Vanilla | Vanilla held-out | fixtures | Tuxborn, before efd097dc |
|---|---|---|---|---|---|---|---|---|
| `leftRR/ep` | 1.704* | 2.256* | 2.056* | 2.948* | 1.831* | 1.123* | 0.285 | 2.006* |
| `goldLeftRR/ep` | 0.138* | 0.129* | 0.179* | 0.237* | 0.481* | 0.263* | 0.031 | 0.154* |
| `coinDibsNear/ep` | 0.019 | 0.067 | 0.033 | 0.017 | 0.071 | 0.035 | 0.019 | 0.379* |
| `dibsNear/ep` | 0.046 | 0.125* | 0.062 | 0.044 | 0.148* | 0.050 | 0.035 | 0.631* |
| `roadLeft%` | 48.646 | 68.351* | 42.673 | 51.475 | 72.019* | 68.006* | 45.786 | 46.336 |
| `leftCarry/ep` | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 |
| `leftGuard/ep` | 0.062 | 3.869* | 0.860 | 1.973* | 0.023 | 0.879 | 0.548 | 0.863 |
| `leftOutOfRange/ep` | 7.571* | 3.273 | 7.523* | 6.990* | 3.431 | 1.898 | 0.000 | 7.527* |
| `museumLeftRR/ep` | 0.000 | 0.000 | 0.017 | 0.067 | 0.015 | 0.010 | 0.000 | 0.017 |
| `crimes` | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 |
| `guardSeenTakes` | 7.000* | 21.000* | 0.000 | 25.000* | 0.000 | 4.000* | 0.000 | 0.000 |
| `legs/src` | 1.374 | 1.920 | 1.467 | 1.709 | 1.767 | 1.295 | 1.586 | 1.486 |
| `restart%` | 29.762 | 40.324* | 29.713 | 36.653* | 37.434* | 25.058 | 26.993 | 29.482 |
| `aborted%` | 15.531 | 30.857* | 20.892 | 21.443 | 39.914* | 16.975 | 29.144 | 20.436 |
| `reversals/min` | 0.302 | 0.414 | 0.289 | 0.529 | 0.276 | 0.296 | 0.330 | 0.271 |
| `twoOnOne/ep` | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 |
| `combatLoot s/fight` | 0.049 | 0.041 | 0.042 | 0.063 | 0.045 | 0.044 | 0.056 | 0.041 |
| `combatTakes` | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 |
| `walkedPast/ep` | 0.644* | 1.606* | 0.727* | 1.783* | 0.400 | 0.633* | 0.458 | 0.702* |
| `stuckOff s/ep` | 0.008 | 1.254 | 0.334 | 0.000 | 1.126 | 0.136 | 4.324 | 0.229 |
| `wait free p90 s` | 90.000* | 90.000* | 90.000* | 90.000* | 90.000* | 61.733* | 18.233 | 90.000* |
| `wait dibs p90 s` | 89.133* | 85.333* | 88.800* | 90.000* | 90.000* | 90.000* | 51.633 | 88.800* |
| value/ep (without gold) | 144.750 (109.066) | 133.412 (106.830) | 131.806 (111.977) | 130.119 (110.565) | 126.566 (112.201) | 126.206 (111.136) | 118.736 (112.792) | 130.347 (112.152) |

With the mirror, the fixtures (5 places) are under every bound. The other sets move little (not tested against their spread): the rules change the places with a locked door or an unreachable item, which are few.

### 16.2 Summons (item 5)

`--v4 summons=on|off` (`Env.h`). On: the summoned actor is the list's own NPC (`extract_world.py spawned` reads MGEF DATA +8, `compile_world.py summonSpecs`, one per level bucket), runs the actor AI, stands on the mesh, draws foes and blocks doors. `Fight::commanded` is the engine's list.

| Native rule (`cast/Summon.cpp`) | Lab (`World.h`) | |
|---|---|---|
| Live: this spell's own live creature blocks this spell | `SummonGate` kSummonLive | proven by test |
| Landing: the appear window | none: a summon appears at once | MODEL |
| Limit: every listed entry, dead and thralls included, against `iMaxSummonedCreatures` through entry point 0x44, rounded half up | `CommandedBy` against `SummonLimit` | proven by test. The perk grant (his skill meets its threshold, best row) is MODEL |
| The engine evicts the oldest at landing | `LandCommanded` | proven by test. MFO never casts into it (IAUS, the oracle and tables use the gate) |
| | spawn 150 units ahead, level by the caster's bucket, gone with its caster, a dead one listed 3 s | MODEL |

`kSummon` (`Data.h`) holds every number. A list compiled before the new field is refused by the driver (`check_world`).

Conjurations are nearly all `TargetLocation`, and native and the lab both drop them (16.6), so on a list world a book holds only the few Self summons (Tuxborn 4, Vanilla 0). The feature is exercised by the fixtures and the Self summons until that is decided.

### 16.3 Hazards (item 6)

`--v4 hazards=on|off`. The extractor reads native's two roads (archetype 40 to the HAZD, or the impact data set's IPCT NAM2). HAZD DATA (40 bytes) was read off Skyrim.esm and is self-checked. The hazard spell goes through the one classifier and the one damage path (`SpellHit`), credited to its owner. `kHazard` holds the numbers.
- **The impact road, MODEL**: only a concentration, non-self stream whose hazard drops to the ground (flag 16) lays one. A bolt's impact hazard burns what it MISSED into.
- **Runes stay unmeasured** (MFO-B864): the damage is in the effect itself and the spell is `TargetLocation`, not in a hazard.
- Foes do not avoid a hazard, and it hurts only the owner's enemies (MODEL).
- Measured (`haz-*.txt`, evoker, Tuxborn and Vanilla, 6 natural fights each, on against off): regret 2.039 against 2.042 and 2.138 against 2.051. Nearly nothing: the oracle does not lean on walls here. The spell names the oracle picks are not printed, so the plan's count of wall picks was not taken.

### 16.4 The proof

- Features off: `--v4 summons=off,hazards=off` against batch C's v4 baseline (meta line retagged) 0 metrics changed at 1 and 8 threads. v2 and v3 baselines untouched, v3 0 changed. `baseline_v4_builtin.txt` was rewritten once, 0 changed at 1 and 8 threads.
- `--env-test` 105 checks, `--loot-test` 24, driver tests 58, live tests 25 (1 skipped), `SIM_CLITEST=1 run.sh` CLI-CHECKS PASS on `5321ebc3`. The merge of `origin/main` (`535a3ab9`) leaves the binary byte for byte the same, so the suite was not run again.
- Extracted lists rebuilt once, the old files are in `backup-pre-pretune/`.

### 16.5 Answered: is healer regret on Tuxborn worse under today's rules?

`--spell-rules old` against `today`, seeds 1, 2, 3, 18 natural fights each, `--world v3 --books field`: 16.54 (se 6.5) against 23.03 (se 13.3) U per fight, same fights' difference +6.5 (se 10.2). Under 2 se: NOISE by the rule written beforehand. One fight (seed 1 fight 1, 47 to 220) carries it, and seeds 2 and 3 go down (10.2 to 1.2, 16.0 to 15.6). Cause: gate 256.5 to 361.2, weight 20.7 to 53.2, fact 20.6 to 0.0 U over the 18. The weight part (heal against heal 16.6 to 29.1, heal against offense 0 to 9.4) is the one to look at if a larger run ever shows a difference. The spell facts are no longer a cause.

### 16.6 Found, not fixed (native questions)

**2026-11-24 `feat/placed-l1m1`: both answered.** Summons are IAUS candidates (M1), bolts are no walls (`fix/impact-hazard-shape`), and the lab's books are the game's: `Classify` calls native's own `Prune` rules from the extracted `placed` bits (count test `book_census.py`; `placed-spells-plan.md` section 11). The text below is the state before it.

- **Conjurations never reach IAUS** (`iaus/Prune.h:93`, filled at `iaus/SpellBook.cpp:253`). By data: Vanilla 14 of 14 taught, Tuxborn 307 of 311, LoreRim 204 dropped. The design rule (iaus-design.md section 2) names "runes and other Target Location spells", and a summon is caught by the delivery. It has its own cast road, so the reason for the rule (where to put it) does not hold.
- **`HasImpactHazard` (`cast/Archetype.cpp:214`) calls a missed bolt's burn mark a wall.** In Vanilla: Firebolt, Flames, Frostbite, Fireball, Ice Spike, Ice Storm, Incinerate, the Icy Spear, Expel / Banish / Command Daedra read shape Wall, and IAUS drops Wall as Placement. In lists whose spells carry a Script effect (Tuxborn and most of LoreRim) the shape is ScriptRider, tested first, so they are kept. The lab does not model this: it drops `TargetLocation` only, so its VANILLA world offers spells the game's IAUS would drop.

## 17. The movement pass in the sim's world (movement-plan.md S2, branch `feat/move-s2`, 2026-11-24)

Off by default. `--world v4` without the flag compares with 0 metrics changed against the three baselines, at 1 and at 8 threads.

### 17.1 Where things are

| What | Where | To change it |
|---|---|---|
| Switches, the mover's numbers, the fault variants, the per-fight state | `tools/iaus_sim/Move.h` | a number: `MoveTuning`. A fault: one row of `kMoveFaults` |
| The window, the rays, the claim, the executor | `tools/iaus_sim/MoveWorld.h` | an input of the picture: `MoveFill`. An event: where its mark is set (`MoveFill`, `MoveLegEnd`) |
| The scenarios of 8.5, asserted | `tools/iaus_sim/SpotTest.h`, `sim --spot-test` | one row of `SpotCases` |
| Hooks | `World.h` (`StepWorld`, `Brain`, `Feet`, `Move`), `EnvWorld.h EnvLegEnd`, `Policy.h` (the ranking, `--spots-replace`) | |
| Metrics | `sim.cpp Metrics`: `cover%`, `exposed%`, `spot/f`, `spotChange/f`, `spotLen`, `spotBlocked/f`, `claim%`, `toSpot%`, `sk.<kind>`, `mv.*` (budgets) | |

CLI: `--position-road off|point|pinned`, `--spots-replace <kind,...>`, `--move-fault <name>`, `--spot-test`. Naming the road (also `off`) prints the cover and spot metrics. The road is in the world tag, so a compare across roads is refused. `MOVECOST` on stderr is host time.

### 17.2 How it runs

One window is `MoveDecisionSec`. At its start the picture is filled, frozen and phase 1 runs in one go. The ray asks are cast at an even rate across the window, by the true geometry at that moment, and each answer carries its time and the viewer's place. At the end phase 3 runs and the claims change. An event only sets a mark.

A claim is ch.24 point and hold: he walks by the sim's own mover at run speed (same routes, doors, bodies and leg ends), a blade fights a foe in reach on the way, and then his own movement stays inside the radius. Retreat, flee, hide, back-off, step, regroup, give ground and the hold row keep their precedence, and a member under one of them is a body the pass plans around. A leg that ends BLOCKED or UNREACHABLE is the engine dropping the claim. STUCK only marks him. Past the leash the claim waits and the pass is told.

### 17.3 What it changed in S1's files (golden regenerated once)

- The Dijkstra flood allocated one float a triangle a call. It keeps one array a thread now (review R3).
- `peel` was offered to a bow, and for an attacker shooting from across the place. A warrior stood half way to a tower archer for the whole fight. Now: melee, taunt or control only, the attacker within 2 x `t.spotPeelU` of the ally, and a kept peel is asked again.
- A retreat place needs `CheckExit`: a place farther on that he reaches before any foe. Counting open directions called a pocket room a way on.
- A place he stands on counts as unseeing when his own ray says so. The point may see while he, inside the radius, does not.
- A doorway one square deep has two edges on two triangles. Both bodies got a place in it. `PortalsAt` looks one triangle round, and `t.spotPortalStandU` is 100 (was 60).
- `PartyPicture::sight`: the geometry rays' rules are an input, so the lab can switch a layer off.

### 17.4 The scenarios (`--spot-test`, 12 fights an arm, seeds 1 to 6 checked)

| Scenario | Rule | Result | Fault | With the fault |
|---|---|---|---|---|
| lost-sight-firing-spot | hits within 15 s in 80 percent, at most 1.5 s a fight on a place without sight | 10 of 12, 0.50 s | blind | 5 of 12, 15.8 s |
| ridge-self-occlusion | the same | 12 of 12, 0.00 s | terrain | 5 of 12, 6.7 s |
| tower-stairs, blade | beside him on the top within 20 s in 90 percent, at most 1 s below him | 12 of 12, 0.00 s | stay-holds | 2 of 12, 15.0 s |
| tower-stairs, archer | hits from below, never on the top | 12 of 12, 0 on the top | blind | 0 of 12 |
| above-through-wall (scripted) | no window decided for the foe no road leads to | 0 of 696 | reach | 696 of 696 |
| doorway-block (scripted, pinned road) | the doorway is held, never by two | 12 of 12, 0 | portals | two in 12 of 12 |
| healer-round-corner (scripted) | he reaches and sees the patient within 12 s | 12 of 12 | no-heal | 0 of 12 |
| dead-end-retreat, a way on (scripted) | never sent into the pocket | 0 of 12 | exits | 4 of 12 |
| dead-end-retreat, none (scripted) | no retreat place offered | 0 of 12 | exits | 12 of 12 |

Scripted: his ranking is replaced by a fixed one. The rule is then about the place.

### 17.5 Measured

The pass costs 5 ms a fight in extracted Tuxborn places and 13 ms in the hand-made fixtures on a loaded host (0.12 and 0.27 ms a window). Paths: the gate is not worse with the road on (fixtures 1 cell failing off, 3 on, of 105. Tuxborn 2 off, 1 on, of 32. The bounds are placeholders). U on the 14 environment scenarios is within 1 point of the road off except `trust-ignored-wall` (+6.8) and `env-heal-corner` (-4.0). Every weight and curve is S1's placeholder. S5 searches them.

### 17.6 Open, for the next package

1. **A heal that does not reach is no candidate.** `Generate.cpp` drops a heal whose recipient is past its reach or occluded, so the pass never hears of it and `heal_reach` can only improve a heal that already works. The healer scenario is scripted for that reason. A fix belongs in native (a candidate scored as if he stood where it works, handed to the pass only) and is not in S1 or S2.
2. **`spotAction` is not read back.** 8.1 says the action facet gives the pass's action its momentum bonus. `Decide` has no such input. A place chosen for his second action does not make him take it.
3. The mirrors of `t.sharedRadiusMargin` and `t.preemptSettle` (plan S2) are not built. They are casting rules, and would move every baseline with the road off.
4. `calib_point.py` waits for a line format: G0b's exerciser has not merged.
5. The oracle's own subject has no ranking in the picture, so it holds no claim. Its rollouts copy and run the pass for the others. S5.
6. The sim runs phase 1 in one go. A party of ten on a 16k mesh with pins would not finish in the game's window (S1 review R1), so the lab is kinder there. Pins are off and the lab's parties are small.

## 18. Trust, and the S2 review's findings (movement-plan.md S3, branch `feat/move-s3`, 2026-11-24)

Road off: `--world v2`, `v3` and `v4` baselines are byte identical with main at 1 and 8 threads. The native pass has no caller in the DLL.

### 18.1 The S2 findings

- **F1.** The spot test plays 48 fights an arm (`--spot-fights`), and the vacuity guard counts fights that filed a place. At 200 fights lost-sight hits within 15 s in 195 (seed 1) and 188 (seed 23): the misses are cast claims that close unfired, not places. The 80 percent rule stands and was not loosened. 16 seeds pass.
- **F2.** User CPU, road on against off, 1 thread, four classes, 480 fights: fixtures 4.7x before, 2.3x now. `i_Skyrim-0213A0` 2.6x, now 1.7x. `x_Darkend-000D62_-2_-10` 2.3x, now 1.7x. `i_Clockwork-52F496` 2.3x, now 1.7x. Oracle env-ridge 5.1x, now 2.25x. What was cut: edge lengths of the mesh once a stamp, a body that has not moved keeps its flood and its ways out, a spot's ways out and its exit flood once a stamp, a member's candidate points once a window, foes flooded only when kite or retreat is asked with somebody on him, and phase 1's memory dropped once it is done (rollouts copy the picture). Byte identical: four point / pinned baselines, two of them in extracted places, before and after.
- **F4, F5.** Peel rows in `move_rows.cpp` and `peel-bow-in-hand`; the doorway by geometry. Each mutation fails its row.
- **F6.** Below.

### 18.2 Where things are

| What | Where | To change it |
|---|---|---|
| Signs, marks, levels, what clears them, the log line | `native/iaus/EnvTrust.h/.cpp` | a sign: one row of `kTrustSigns`. A number: `Rules` |
| The two facts, the route price | `MovePass.cpp FillStatic`, `Freeze` (`avoid`), `Catalogue.cpp` | the curve `trust` |
| The lived signs | `MoveWorld.h MoveTrustLeg`, `MoveTrustWalk` | |
| A mid-fight edit of the truth, the engine on the true mesh | `Env.h MeshEdit`, `EnvWorld.h EnvEdit / EnvRepair`, `Fight::engineTrue` | |
| Scenarios | `SpotTest.h` | |

### 18.3 How it works

One lived sign doubts a region (0.8 on the spot's and the route's score, 1.5x on the route's search). A repeat, or a second sign, distrusts it (0.02, 6x). Marks last 30 s. A walk across the mark, in its direction, or a stamp change clears it. The pass reads the table as `Freeze` copied it. While a place is trusted neither fact applies, so scores and the older golden cases are what they were (the golden file gained three cases and lost no line).

The three steps of 8.9: spots and routes that do not depend on the region win by the facts and by `avoid`. The player's own trail makes a spot trusted. Else no spot is filed and he is the engine's again.

F6: a leg that ended BLOCKED or refused is not filed again on that spot for that member for 10 s (`Trust::Refused`). A leg ends a claim only when the step was the claim's own.

### 18.4 The scenarios (48 fights an arm, 16 seeds)

| Scenario | Defect, whose mesh the engine routes on | Result | Off arm |
|---|---|---|---|
| trust-ignored-wall | a wall the mesh does not know, engine on the same mesh | recovered 2.6 s after the first sign | 21 s (to the repair) |
| trust-buried-patch | a patch under a wall the rays see, the same mesh | 2.6 s | 21 s |
| trust-missing-link | a link goes at 1.6 s, engine on the truth | 0 s (stuck, then refused, two signs at once) | 21 s |
| trust-one-way | engine on the truth, the target changes rooms every 4 s | 9 s (the second trip distrusts, the third is planned round; 17 s in a few fights whose second trip measured nothing) | 22 s |
| trust-one-blocked-leg | something stands in the gap for a second | nothing distrusted, his claim takes him through | `hair-trust`: never through within 15 s |
| blocked-spot, waiting-claim | F6 | hold | `no-memory`, `any-leg` fail |

The first four also hold: the place is used again within one decay of the repair and the player's walk, osc/min under 8 (worst seen 0), one log line a region and level. False marks in ordinary fights: 0.003 a fight on the fixtures, 0.023 in the Tuxborn places.

### 18.5 Differences from the plan

1. 8.9 says a distrusted region is priced "so that only stay here is worse". Built: staying wins (0.02). At 0.15 a shooter without sight kept being sent into the wall, and step 3 (hand him back) never came.
2. "The player walks through the region" clears: built stricter, he has to cross the mark's own place in its direction. A walk elsewhere in 512 units proves nothing about the wall.
3. The engine's mesh is a switch of the scenario. Ignored wall and buried patch: engine and plan read one mesh and the body meets the truth (STUCK). Missing link and one way: the engine routes on the truth (refused, length far).
4. The static signs have rows and no filler (G1). Moved-unwalked, unplanned-move and falling likewise (no such event in the lab).
5. Two scenarios are not in `Scenarios.h`: a new scenario there moves the v4 baseline, which had to stay byte identical.

## 19. Light and darkness, and the S3 review's findings (movement-plan.md S4, branch `feat/move-s4`, 2026-11-24)

Road off, `--v4 light=off` is main, byte for byte, for every class and world. With the light switch ON (the v4 default) v2 and v3 are main too, and so is v4 for every class that does not sneak. **The v4 STEALTH baseline moves**, road off as well: `--classes thief,nightingale,nightblade --seed 77 --fights 4` differs from main in thief balanced (51 lines) and nightingale strong2 (7). The cause is isolated: `self_light` on the hidden hold row (a lit place is a worse one to hold, intended), and with that one weight at 0 (`--set w.3.<self_light index>=0`) the run is main byte for byte. A tune compares stealth classes with a baseline made after this change. No built-in class knows a light spell. The DLL fills no light fact, so nothing changes there (19.3).

### 19.1 The S3 findings

- **R1.** A refused place is dropped before the sort, so the sorted part holds only places that are looked at.
- **R2, R3, R4.** A walk clears a mark when it crosses the mark's own line 64 units beyond where he stood, within 40 of it, going along it (26 degrees), and it clears that mark alone. Lived marks of one leg, or within 1.5 s, are one event. A leg ends at every end, so a claim's next try is another leg.
- **R6.** `trust-walk-clears`: wall gone and walked at 10 s, planned on again within 10 s. With clearing off it is not (the marks live 30 s).
- **R7.** The four trust scenarios draw where he and his target stand. Ignored wall: mean 3.0 s, worst 6.5 s. The reviewer's "used again 0 of 12" was traced: in those variants he sees the target through the opened gap, so no place is needed.

### 19.2 Where things are

| What | Where | To change it |
|---|---|---|
| The field, who wants the dark, whom a light goes to, the detection formula | `native/iaus/Light.h` | a number: `t.light*`. A reason to want the dark: a `Combatant` field and `WantsNow` |
| The cast rules | `Generate.cpp` (buff case, `Decasts`), `Catalogue.cpp` (`light_veto`, `light_need`, `light_rank`, `self_light`, `light_on_stealth`), `Decide.cpp` (the cap) | the curves |
| The spot facts | `MovePass.cpp FillStatic` (`spot_light`, `spot_detected`, `spot_path_light`), `UnitGenerate` (`SpotPoint::lit`) | |
| The lab | `Env.h LightTuning`, `World.h LightOn`, `Policy.h MakeSnapshot`, `MoveWorld.h MoveFill` (meters), `MoveOpen` (sampler), fixtures `light-hall`, `torch-room` | a fixture's `light` / `lit` lines |
| Scenarios | `SpotTest.h`, faults `no-light`, `no-veto`, `no-need`, `no-decast` | |

### 19.3 How it works

Samples (an actor's own level, a sampler's answer) keep one a 128-unit cell for 20 s. A place is as lit as the nearest sample within 256 units on its storey, or unknown. Unknown is not applicable everywhere.

A light buff: a gate refuses whoever sneaks (the player too), runs to hide, is invisible, wanted the dark in the last 6 s or is a stealth class. The need reads the recipient's level (over 69 none), the rank takes the player before members in his view, unseen-unknown after them, out of view never. Decide keeps it under every heal and ward, and no light is picked, rolled or held by its window while one is ranked (19.6). `SpellEntry::allyRoadOn` is the list of served recipients, `allyRoad` stays for the old filler.

Decast: behind `Snapshot::decastRoad`, for a light this PARTY cast on a member of a stealth class (crouched or not), or on anybody who wants the dark now (the player who sneaks too), by its caster or its wearer (`Light::WantsLightEnded`). Never the player's own, an item's or a stranger's.

Spots, for a member who wants the dark: the level at the place, the engine's own formula per foe (crouched and still there, with the sight answer of that foe), the seconds of the walk over lit ground (by length, half of a piece as its one end is and half as its other, over the part whose light is known). The generators rank a place known to be lit, or with a lit straight way, as farther (`t.lightGenU`): they keep three places and test sixty-four, and lit ones crowded the dark ones out.

### 19.4 The scenarios (48 fights an arm)

| Scenario | Result | Off arm |
|---|---|---|
| dark-corner-hide (scripted, pinned road, no sampler) | the dark corner in 48 of 48 | `no-light` 0 |
| torch-step (scripted, pinned road, no sampler) | reached in 48, crossed the light in 0 | `no-light` 48 |
| lit-ally-stealth | the player lit in 48, the stealth member in 0, his worst detection score 0.4 | `no-veto`: lit in 48, score 17.5 |
| sneaking-player | never lit, somebody else in all | `no-veto` lit |
| light-on-player | the first light on the player in all | `no-need` about half |
| decast-on-sneak | ended within half a second in all, not lit again | `no-decast` 0 |
| light-on-player-dim (a lamp by the player: level 44, the mage 7) | the first light on the player in 48 | `no-need` most, never all |
| decast-stealth-class (stands, lit) | ended within half a second in all, not lit again | `no-decast` 0 |
| decast-on-player (lit, then sneaks) | ended within half a second in all, not lit again | `no-decast` 0 |
| decast-road-off | no new light on him | `no-veto` some |

In the cast rows the mage knows one spell, the light: the rows are about WHOM. "Never above a heal or a ward" is a harness row with weights that would put it above.

CPU (user seconds, 1 thread, main then this branch): evoker, knight, archer, mage on the fixtures 3.15 to 3.33 with the road off, 6.69 to 6.91 with it on, 7.21 to 7.38 in `i_Skyrim-0213A0`. Thief and nightingale (who want the dark, the dear case) 1.00 to 1.04 off, 2.12 to 2.42 on, 2.36 to 2.68 in `i_Clockwork-52F496`.

### 19.5 Differences from the plan

1. `spotLightConf` is no consideration: scoring confidence would put a place of known darkness under one nobody knows. It is the gate `t.lightMinConf`.
2. `Cons::SpotPathLight` and the generators' rank are additions. Without them the torch step and the hide could not be held.
3. The route search has no light price. The claim names a place and the engine takes its own way there, so a place is judged by that way. "Never crosses while a dark route exists" is held by choosing another place, not another way to the same one.
4. A stealth CLASS is never lit, crouched or not (marth: "simply never cast on stealth characters"). The decast follows the class too (marth 11-24), for anybody else it asks what he wants now.
5. The hidden step's own point pick (`Concealment`) reads no light: G6. `self_light` is in the hold row only. Lowering the step's score too would cancel it.
6. The library has no light references (the extractor exports none): one level per place, as before.
7. `lit-ally-stealth` uses a thief: the lab's Nightblade holds no stance.
8. A pool sampler is modelled as existing (`--light-sampler off` takes it away). Both placement scenarios run on the actors' own levels alone.

### 19.6 The S4 review round

- **F1, F2, F3: a light's tier is no score.** `Light::CastTier`: the player whose light is known, members whose light is known, the player and then members whose light nobody knows. `Decide` (1) holds an unknown one at the least wanted known one, (2) lifts the player's best light to the best member's, so a player who needs it less is first and the light still goes out, (3) caps every light under every ranked heal, ward and scroll of one, (4) puts the lights of the board in tier order, (5) takes a light out of the rapport pool and out of the commitment window while a heal or ward is ranked or a lower tier is on the board. It stays the order's fall-back when the others' roads decline. Lights are never pruned. Rows: every rank, 2000 seeds, the window, with and without weights that would break it.
- **F5** `Light::InParty`. **F7** a mark is compared with the first mark of an event only. **F10** the lit walk by length over what is known.
- **F6** ruled (marth 11-24): the radius is ignored.
- **What G6 must fill natively:** `Combatant::sneakClass` for every ally from `ClassGate::darkClass` (never `ClassGate::sneakClass`: the Nightblade has only the first) (the class of THAT member, crouched or not), the player's `sneaking` and everybody's `lights` with the true caster (an ability or an enchantment as `fromItem`), and the call that ends a spell of ours on the player as well as on a member. `Candidates.cpp` `allyRoad` reads become `AllyRoadTo`.

## 20. The move-only heal and the S4 leftovers (branch `feat/heal-move`, 2026-11-24)

Nothing asks in the DLL, so every shipped candidate and decision is main's (the pin of `CandidateDigest` is unchanged, and asking changes no count, score, order or best heal: harness rows).

### 20.1 How it works

- `Snapshot::moveAsk` (the lab: the road is on). `Generate` then keeps a heal (or a heal scroll) whose recipient is past the reach or occluded in `Generated::moveOnly`, when nothing in `actions` heals that recipient. Every other gate is the heal's own: class, hand, magicka, scroll road, guard, hurt, `AllyRoadTo`, `HealRefused` and the best rate asked as if he stood there.
- `TopRanked(.., MoveAsk)` scores them as if seen and in reach, drops what is under the act floor, keeps the best of each patient, holds it under every ranked heal of somebody he reaches now (`t.moveHealYield`, 0 = every one. His own heal holds him nowhere, it goes with him), puts a light under it, and merges it into the three rows. The held action stays first. It works when the decision is Idle.
- The pass (`RankedAction::moveOnly`): staying is worth nothing for it, cover is no place for it, only `heal_reach` (reach and sight) is. Found while building: with a reach over the whole place the 64 nearest places were tested and all were walled off, and "stay" at a blocked sight (0.15) beat every firing place. The sight tests of such an action are now spread over the walk.
- `TickIn::spotAction` (8.1) exists and is flat at `t.spotActionMomentum` 1.

### 20.2 The lab

Three scenarios replace the scripted one, each 48 fights an arm: `healer-round-corner` (fault `no-move-heal`), the same with fault `no-heal` (the kind), `healer-out-of-reach` (a 700 u reach). What is counted is a heal of his that LANDS on the patient within 15 s, not a place. The foes stand with the healer, so standing at them does not bring him there. 0 of 48 with the mechanism off. `--set spot.<kind>=v` sets a kind's weight for every class (the game has it per class: `spot.<kind>` of a class file): over 30 scenarios x 12 fights of the healer `spot.heal_reach` 0.3, 0.6, 1 and 2 give four different tables (755 of 1585 lines differ between 1 and 2). `lit-ally-nightblade`: a Nightblade who stands is never lit.

### 20.3 The S4 leftovers

- Nightblade (marth 11-24): `Flag::kDarkClass`, one reader `Classes::WantsDark`, `ClassGate::darkClass`. `kSneakAlways` and `ClassGate::sneakClass` keep every other use (the sneak row, the hide run, flee, spot kinds). So the Nightblade's own `wantsDark` in the pass is on too.
- R2-1: unknown light is held at the worst of the known recipients' best lights, of those over the act floor. R2-3: rows.

### 20.4 Differences and limits

1. The golden file is rewritten once: its action lines gained `moveOnly` (version 4) and one scene. Every old expected line is the same.
2. A heal says its reach (`Facts::reach`) while asked, in reach or not: without it `heal_reach` had no band and never offered a place. Road-on results of healers move.
3. Limits: past `t.spotRadius` no place is found. The in-reach rule is literal (backlog).

## 21. Strict orders (tight-movement-plan.md 11, package S-M, branch `feat/sim-strict`, 2026-11-24)

Road off and the point and pinned roads are main's. The native half has no caller in the DLL. Every executor number is a placeholder until the dev gambit rows are read (21.3), so nothing here may be tuned on yet.

### 21.1 Orders

`iaus/MoveOrder.h`. The pass still says who stands where. `MovePass::Orders` turns each assignment into mode, point, `leashR`, `arriveR` (Harbinger's own mode numbers). `kOrderRows`: retreat exit = Disengage, kite = Kite, regroup and flank = GoTo, every other place = Stand, a place of several kinds the first row. "Stay" is Free. A hold on his own place is a kind of its own (`SpotKind::Hold`, Stand), scored like every other place (22.1; until S5-A it was the three rules of `StayMode`, the first of which counted every foe inside 400 units, not only those that reach him: review F7). A hold keeps its point until he is carried past twice its leash. Same order, same `gen`.

Caps: `RoadCaps::strict` offers the pin kinds whatever `t.spotPinKinds` says (cover, chokepoint and flank stay on) and refuses the kite kind without `kite` and the retreat kind without `disengage`. Golden format 5: the caps, the order that stood, the order made. All 30 old cases: every line is the old line with fields appended. Six new cases.

### 21.2 The executor (`--position-road strict`, `StrictWorld.h`)

A pick every 0.25 s at each body's own phase. Travelling, Standing, Returning, Blocked (1 s), Ended after three blocks in 10 s. Standing he makes no movement of his own. He fights on the way, except in a Disengage (no attack begun). Backing away from the foe he faces he has `kiteSpeed`. With the disengage cap (H-M3) GoTo and Disengage have his run. A started blow carries him `lungeOut` toward its target in `lungeShare` of cases, whatever the leash says, and the picks walk him back. A dodge is cut at the leash. The engine's flee is never picked (a fear spell too). Retreat, hide run, back-off and regroup keep the body as today until G2's one owner. The ch.23 leash wins over a point. Free is the engine's model, unchanged.

`--move-caps` defaults to `strict,kite` (S5-B). H-M3's disengage, and with it the run of a GoTo, is asked for by name.

### 21.3 The residue table (`Move.h Residue`, `--residue <row>=<v>`)

The rows as they stand since S5-B are in 22.3 and in `Move.h` `kResidue` (value, low and high for the sensitivity arms, field source).

Anything but a default is in the world tag, so a compare across tables is refused.

### 21.4 The strict scenarios (`--spot-test`, 48 fights an arm, each with its off arm)

`strict-stand-bow`, `-stand-far`, `-lunge-return`, `-goto`, `-kite` (speed and shots on the way), `-disengage` (his run, no attack begun), `-flee-denied`, `-dodge`, `-blocked`, `-pass-holds` (unscripted: the pass's own orders).

### 21.5 The mode set (`ModeSet.h`)

12 foe kinds x 3 speeds (0.38 or 0.8, 1, 1.35 of his run) x 3 counts x 10 terrains x 4 parties x 3 player places = 12,960 cells, 360 of them not applicable (a boss with adds is no single foe). Five new hand-made fixtures (open, bridge, slope, shore, gallery with stairs), scenario only. `--mode-cover` builds every cell and reads back from bodies and mesh what it is (the kind from what the foes carry, the speed ratio, the count, the party, the player's distance, and for the terrain the narrowest passage of the walked way, the height between the groups, water, doors). Numbers are cells measured as asked (each entry of the first table out of 108, 72 for boss-adds):

```
MODE-COVER cells 12960 (kind 12 x speed 3 x count 3 x terrain 10 x party 4 x player 3), not applicable 360, built 12600, measured as asked 12548 (99.6%)
kind\terrain      open  corridor   doorway   pillars    stairs    bridge  dead-end     slope     water      door
heavy              108       108       108       108       108       108       106       108       108       108
pack               108       108       108       108       108       108       106       107       107       108
duellist           108       108       108       108       108       107       104       106       108       108
shield             107       108       108       107       108       108       106       106       107       108
archers            108       108       108       108       108       107       106       106       108       108
bolt-mage          108       108       108       108       108       108       107       105       108       108
area-mage          108       108       108       108       108       108       105       106       108       108
stream-mage        108       108       108       108       108       108       103       108       108       108
summoner           108       108       108       108       108       106       106       108       108       108
charger            108       108       108       108       108       107       106       107       108       108
boss-adds           71        72        72        72        72        72        71        72        72        72
flyer              108       108       108       108       108       108       107       106       108       108
kind\sp,cnt      slow 1   slow 2-3    slow 6+     equa 1   equa 2-3    equa 6+     fast 1   fast 2-3    fast 6+
heavy               120        120        119        120        120        120        120        119        120
pack                119        118        120        120        120        120        119        120        120
duellist            119        119        120        119        118        118        120        120        120
shield              118        119        120        118        120        120        118        120        120
archers             120        120        119        120        120        119        119        119        119
bolt-mage           119        120        120        119        119        120        120        120        119
area-mage           120        120        119        120        118        119        120        120        119
stream-mage         119        119        120        118        120        120        120        120        119
summoner            120        119        119        120        120        119        120        120        119
charger             119        120        119        119        120        120        120        119        120
boss-adds             0        120        119          0        120        119          0        120        120
flyer               120        120        120        120        120        119        120        118        120
party\player      near  at-leash   leaving
alone             1050      1045      1049
tank              1050      1037      1046
healer            1048      1040      1048
two-ranged        1047      1043      1045
FIVE-WAY (kind x speed x count x terrain x party): 4200 cells, filled 4200, holes 0
TERRAIN open      narrowest   1755  height    0  water  0.0%  doors 0.0   is what it says in 1260 of 1260
TERRAIN corridor  narrowest     63  height    0  water  0.0%  doors 0.0   is what it says in 1260 of 1260
TERRAIN doorway   narrowest    124  height    0  water  0.0%  doors 0.0   is what it says in 1260 of 1260
TERRAIN pillars   narrowest    132  height    0  water  0.0%  doors 0.0   is what it says in 1259 of 1260
TERRAIN stairs    narrowest    110  height  256  water  0.0%  doors 0.0   is what it says in 1260 of 1260
TERRAIN bridge    narrowest    255  height    0  water  0.0%  doors 0.0   is what it says in 1260 of 1260
TERRAIN dead-end  narrowest    370  height    0  water  0.0%  doors 0.0   is what it says in 1233 of 1260
TERRAIN slope     narrowest   1273  height  471  water  0.0%  doors 0.0   is what it says in 1260 of 1260
TERRAIN water     narrowest    979  height    0  water 44.5%  doors 0.0   is what it says in 1260 of 1260
TERRAIN door      narrowest     24  height    0  water  0.0%  doors 2.0   is what it says in 1260 of 1260
  measured otherwise terrain      3: 1
  measured otherwise terrain      6: 27
  measured otherwise player    1000: 2
  measured otherwise player    1005: 5
  measured otherwise player    1007: 15
  measured otherwise player    1008: 2
```

(The table above is a BUILD CHECK, not what was fought. The fought column is 24.4.) HOLES: none of the 4,200 five-way cells is empty. What the set lacks: real water fighting (the shore is walkable), a moving bridge or platform, a foe that can swim or climb, light as an axis (S4's own rows have it), more than one other follower. Extracted places are extra terrain (`--env-set Tuxborn`, not in git), measured the same way, averages of 24 layouts:

```
PLACE i_EasierRidersDungeonPackS-01FE96 int narrowest 251 height 7 water 0.0% doors 0.0
PLACE x_Skyrim-00003C_19_-2 ext narrowest 461 height 105 water 5.1% doors 2.0
PLACE x_Darkend-000D62_-2_-10 ext narrowest 197 height 82 water 0.0% doors 23.0
PLACE i_SkyrimSewers-0480FF int narrowest 171 height 159 water 5.6% doors 2.0
PLACE i_Clockwork-52F496 int narrowest 253 height 6 water 0.0% doors 68.0
PLACE x_Vigilant-06D275_-2_-2 ext narrowest 334 height 58 water 0.0% doors 12.0
PLACE x_Skyrim-00003C_46_-28 ext narrowest 241 height 201 water 0.0% doors 0.0
PLACE i_EasierRidersDungeonPackS-069826 int narrowest 145 height 91 water 7.8% doors 0.0
PLACE i_MidwoodIsle-11CE63 int narrowest 146 height 132 water 0.0% doors 2.0
PLACE i_Skyrim-0213A0 int narrowest 119 height 21 water 0.0% doors 13.0
PLACE x_GrayFoxCowl-200000_18_8 ext narrowest 662 height 146 water 0.0% doors 0.0
PLACE i_Skyrim-0152C1 int narrowest 152 height 183 water 0.0% doors 0.0
PLACE x_Darkend-000D62_3_5 ext narrowest 249 height 187 water 0.0% doors 11.0
PLACE i_arnima-014B76 int narrowest 95 height 110 water 0.0% doors 0.0
```

### 21.6 Acceptance (`--mode-test`)

The oracle cannot be asked: its subject has no ranking in the picture, so he holds no claim (S2 F3). THE PLAN'S ACCEPTANCE IN ITS OWN WORDS NEEDS S5. What was run is a tournament of ten constant rules in the four modes (`kModeArms`), his own IAUS choosing the actions, on one fixed fight a scenario under many lucks. The race is the oracle's (paired, p 0.001, from 16 to 64 fights). Resolved = every arm still standing is of one mode. An arm whose orders held him under 10 percent of the time is Free over again and stands for nothing. 360 scenarios x 8 classes, 1.22 million fights, 16.6 ms each.

| | Free | Stand | Kite | Disengage |
|---|---|---|---|---|
| highest mean, over all | 31.9 % | 42.7 % | 9.0 % | 16.4 % |
| highest mean, best class | 48.6 warrior | 63.6 archer | 17.5 healer | 34.2 warrior |
| of the resolved (430 of 2,880), over all | 38.6 % | 43.2 % | 2.3 % | 15.9 % |
| of the resolved, best class | 57.6 warrior | 85.3 archer | 10.3 archer | 26.3 evoker |
| still in the running somewhere, over all | 84.9 % | 81.2 % | 48.0 % | 39.7 % |

How to read it. **The highest mean proves nothing alone:** with every arm Free (`--mode-null`) it gives 9 / 41 / 20 / 29 percent by arm count and luck. The race resolves 0 of 360 there, so what it resolves is real. By the resolved count the lines are met (10 percent for some class, none over 60 over all), **Kite only just** (7 of the archer's 68), because a kite holds off only foes slower than a backpedal (150 u/s). Only 15 percent of scenarios are resolved at 64 fights: modes that differ by less than luck stay open. An archer's own highest-mean share of Stand is 63.6 percent, of the resolved 85: over 60 inside that class. On the 168 extracted scenarios (32 fights) 4.2 percent resolve: too few to rule on, and by the race NOT MET there.

### 21.7 Cost

User CPU, 1 thread, evoker, knight, archer, mage, 480 fights: fixtures off 1.99 (main) and 1.87, point 4.31 and 4.32, strict 5.13 (2.7x off, 1.19x point). `i_Skyrim-0213A0` point 4.68 and 4.57, strict 5.93 (1.30x point: the body lives longer and more orders are walked). The 15-cell tune, ESTIMATE: the parts of movement-plan section 6 that run the road cost 1.2 to 1.3 times what it says, so the `spots` stage 300 to 520 CPU hours (was 250 to 400) and the round about 1,800 to 2,500 (was 1,700 to 2,300). S5's measured factor replaces this.

### 21.8 Differences from the plan

1. The residue table is in `Move.h` beside the mover's other numbers, not in `EnvTuning` (one reader, one table all the same). `areaLag` is `startDelay`, `displaceReturn` is `displaceU` plus the walk back.
2. Cover and the other pin kinds are on by the strict cap, `t.spotPinKinds` stays 0 for the pinned road.
3. Path is in the vocabulary and nothing emits it: the pass files single points and the mover finds its way.
4. The mode set is not in `Scenarios.h`: a new scenario there moves the v4 baseline. The `spots` stage reads `ModeSpec`.
5. HEAL-MOVE F1, F2, F3 and F5 are in this branch. F5 moved the "he reaches that patient" test from `Generate` to `TopRanked`, where the cooldowns are known.

## 22. Hold as a scored place, the executor's honesty (s5-plan.md packages S5-A and S5-B, branch `feat/s5-ab`, 2026-11-25)

Road off, and the point and pinned roads, are main's byte for byte. The native half has no caller in the DLL. Every curve, weight and residue below is a PLACEHOLDER.

### 22.1 Hold (S5-A)

`SpotKind::Hold` (appended) is Stay with an order on it. It has no generator: Phase 3 makes one row beside Stay's per member and ranked action when its gate `HoldOffered` holds (the strict cap, his class mask, an action on a target that is not himself, no movement, not move-only, in reach from where he stands, with the leash as play while he holds). Its point is his own, or the standing order's while he is within twice that order's leash, at that order's radii (`HoldPoint`). It takes no place in the pool, no ray and no path of its own, so nothing else in the pass changes.

Its score is Stay's score, times the kind weight `spot.hold`, times ten factors round 1 (`Spots.cpp kHoldSet`, over 1 = hold). They are Boosts with an exponent a class (`Profile::hold`, `spot.hold.<cons>` in class files and `--set`, at least 0). With every exponent 0 a hold equals a stay and Stay wins the tie: that is the pin row. What is not read is not applicable.

| Consideration | Read from | Note |
|---|---|---|
| `hold_foes_on` | foes on him whose hand reach covers him | blades only. Off when one of their reaches is not read |
| `hold_contact_sec` | (distance less reach) over pace, the nearest | not for blades |
| `hold_foe_speed`, `hold_foe_ranged` | `Foe::speed`, `Foe::ranged` | of those on him |
| `hold_sight` | the action's own ray | |
| `hold_cover` | answered (stay, foe) facts | none asked for it |
| `hold_narrow` | doorways on the walk to the nearest foe, that the pass searched for its target anyway | Off when the nearest foe is no target of his three |
| `hold_ally_front` | an ally with a foe on him, between, inside `t.spotPeelU` of the line | |
| `hold_player` | the player's place in `t.orderLeadSec` over the leash | his walk is `Member::anchorVel`, unread = where he is |
| `hold_kept` | `t.orderHoldMomentum` | the hysteresis. Off while he has a committed place: there the momentum is the place's own |

On a committed place that is still offered no Hold row competes at all (R2-1): the place has none of these factors, so they are no reason over it. A hold begins when the place is gone.

- The hysteresis multiplies: a kept hold has `hold_kept`, and a new place must beat the bar (his hold's score) by `1 + t.spotPreempt` on top.
- `hold_kept`'s exponent and `t.orderHoldMomentum` are ONE degree of freedom (momentum to the power of the weight). A search moves one of the two, the other stays at its value.
- Not his place but where he IS: sight, exposure, cover, the stay key and the plan position are read at his body, while the point of a kept hold is up to twice its leash off (128). Only `hold_player` reads the point. The pin row needs exactly that. S5-C must evaluate an option at the order's point.
- A blade held by two, with one of them gone, is let go: one foe on him is worth 0.75, under 1 / momentum. Reasons of their own (a doorway, an ally in front) can still hold him.

New inputs (dump format 6, fields appended): `Member::anchorVel / anchorMoves`, `Foe::reach / speed / ranged`. Golden v6: of the 36 old cases every line is the old line with fields appended, but the score of the one held follower in `strict_blades_0..2` (a hold has a factor now). The scene states its foes' reach, or nothing about them would be known. Six new cases.

`OrderOf` reads the kinds through the caps and the class NOW (F6). `t.orderHoldStay`, `orderHoldFoes`, `orderNearU`, `orderStandMinU` are gone (in no tag, no caller in the DLL).

### 22.2 The pass's holds against the old rules

With weights that read foes on him, contact and sight alone, the three old scenes give the old orders, but for the foe that does not reach him (F7). On the old flip edges (the foe's distance, the reach) the order changes at most once in 20 windows, with momentum 1 it flips.

### 22.3 The residue table (S5-B)

`Move.h Residue` + `kResidue`: value, low, high, source. Both the default and the arms are s5-plan.md 4.1's. New: `strafeSpeed` 150, `walkBackSpeed` 150, `refileStall` 1.1, `bridgeLag` 0, `arriveZ` 0 (off), `shotStop` 0, `blockTold` 0, `displaceDownU` 0, `fearUncarried` 1.5, `fearActs` 1, `notCarriedShare` 0 (arms 0, 0.1). A static_assert holds one row a member. The executor's own numbers (no field row) are `MoveTuning`: minimum stop, aim cone (45 degrees), drift speed and period, lunge standoff, the two block times, the sneak gait.

`refileStall` and `blockTold` run at their HARSH ends by default (s5-plan.md 12 trap 8, over the table of 4.1). P-C and P-B turn them off as values, no new binary.

- Toward the foe he faces (45 degrees) his run, across it `strafeSpeed`, away `kiteSpeed`. A walk back has `walkBackSpeed` whatever its direction.
- A new point on a live order, and the first order after a Free or an ended one, waits `refileStall`, a first order `startDelay`. Until then it is NOT CARRIED: the engine moves him as under no order, Flee and Hide denied (Harbinger `CarryOf` kNot, the pick is the engine's own). `repointStall` is the other thing: carried, and he stands. Free ends the claim: M-1's client must do that. The same point filed again (radii, mode) keeps what its claim waits for, and travels when he stands outside the arrival radius.
- `notCarriedShare`: that share of the points filed is never carried for as long as it stands (rolled per order, by its gen).
- **For S5-C:** with `blockTold` 0 an order that blocks never ends: he tries each 2 s and walks half the time. An order option must be bounded by TIME (or by a refusal), never by waiting for an end event.
- `bridgeLag`: the order before stands until then. `arriveError` is cut at `leashR`.
- `arriveZ`: at the point in 2D and off in height is a block, also when an order starts there.
- `blockTold` 0 (the default): no Unreachable, no mark, no trust event, he tries for ever.
- A fear EFFECT (`Body::fearUntil`, not the low-health flight) takes the order away once for `fearUncarried`. Flee and Hide stay denied. `fearActs` 0: no blow, no shot, no hostile cast in it. MODEL, not decoded: once an effect, not again and again while it lasts. A fear that began before the order (under Free, or an order that ended) holds the new order off again. A low-health flight begun under Free is not modelled so. A walk back it interrupts goes on as a walk back.
- `displaceDownU` is carried by the lab's one fall, a paralysis. In a class and foe cell without one the row is NOT ARMED: no SENSITIVE / INSENSITIVE verdict is read there.
- `shotStop`: not for a shot or a cast begun before he travels.

Not modelled: package areas, the Exit Water pick, flight, a mount.

Forced arms: an arm whose mode `--move-caps` does not serve is not played and has no ACCEPT line. An order that ended gets a new gen when its rule fires again. The highest mean is out of the verdict.

### 22.4 Rows

Twenty new `strict-*` spot rows (five of the review round: `strict-refile-own`, `strict-start`, `strict-repoint`, `strict-not-carried`, `strict-fear-before`): one a residue row with the row ZEROED as its off arm (it must fail), and the F4 rows `strict-goto-aim`, `strict-leashed`, `strict-backoff`. A strict row states its own residue and caps, so `--residue` does not move the tests.

### 22.5 Cost

User CPU, one core, 4 classes, 480 fights on fixtures: off 2.38 (main) and 2.11, point 4.40 and 4.35, strict 5.22 and 5.20. Thief and nightingale strict 2.01 and 1.97. `i_Skyrim-0213A0` strict,kite 5.75 and 5.59. No change beyond noise.

## 23. The oracle over places and modes (s5-plan.md package S5-C, branch `feat/s5-c`, 2026-11-25)

Code: `Oracle.h` (`Order`, `RunRace`, `OrderRefuses`), `MoveWorld.h` (`PicksBefore`, `PicksAfter`, `MoveNoteFront`), `Move.h` (`OrderPick`), `Policy.h` (`Policy::Window`). No native change but R2-1.

Before it (first commit of the branch): R2-1 (22.1, golden and shipped digests untouched) and R2-2 (`dueBlock` counts from `max(now, carriedAt)`).

### 23.1 The claim

The oracle's subject is ranked for the pass each lap like anybody: IAUS's own ranking (`MoveNoteRanked`), with the action the oracle is on first, and the chosen one first as soon as it is begun. VERIFIED for the rollouts (the plan's open question): `RolloutPolicy` serves through `IausPolicy::ServeWith`, which calls `MoveNoteRanked`, so every body it serves has a ranking. It does not while a body is held to an option (`commitUntil`), so the option's action is put first when it is applied. The oracle's own IAUS pick now reads `t.sp` too (`hasSpotAction`), as IAUS does.

### 23.2 The window

`Policy::Window` runs before every step and does something only when that step will close a movement window (`MoveStep`), never between windows. He is asked when the pass would decide for him: free, not committed or marked, ranked, phase 1 done. A forced arm is never asked.

Options = the default (THE PASS GOES ON, 23.7: no order of the oracle's, alone and with each action) and orders x his ranked actions (the three the pass pairs). An action that is refused (class, ruling) or on a hard cooldown has no option. A move-only one has no candidate: the order then goes with what IAUS does.

| Order | Note |
|---|---|
| Free | his own place |
| Hold | the caps and his class mask only. TARGET-FREE (F5): he may hold while he drinks. The point is `HoldPoint`'s (the standing order's, at its radii), so it is evaluated where it stands by playing it out |
| a pooled place | in the mode of its `kOrderRows` row, and in each other served mode the executor carries out DIFFERENTLY |

- Places the generator paired with none of his actions are offered too when his class and the caps allow a kind of theirs (`paired=0`, the (c) divergence of the plan). Refusals go through `ClassRefuses` (`OrderRefuses`: cap, class kind, leash, trust, another body, no way) and `RulingRefuses` (a Kite order is ground given, a Disengage a run).
- He is made a fixed member before the same Phase 3 (`PicksBefore`), so the others are planned around him. A place that another fixed or undecided body has is refused.
- An order ends by TIME or a mark, never by an end event: a place after `--oracle-order-sec` (5 s), his own place after 2.5 s unless a mark ends it, raced and played alike: until then he is not asked again.
- The action of the pair is begun in the rollout at his first free lap within a second. In the fight the oracle races actions again at that lap, under the order.
- The race is the one race (`RunRace`), with the cuts. The pick is 23.6's. The streams' plan is the action race's, so `oracle_replay.py --check` reads a dump with orders (`"order":1`) as it is.

### 23.3 What is printed

`ORCMODE` one line an order decision (gap pass, `--gap-dump`): time, options, streams, the winner (mode, kind, action, paired), IAUS's own order, and per served mode the best of the options that stood longest, the winner's paired lead over it and its standard error. `GAPORD` the divergences of the order (not `GAPSIT`: the driver's classes do not know them). `ORCORDER` windows, options, rollouts, wins a mode against the pass's, claim share. `ORCASSIGN` per party size the winner's lead over the pass's order (plan item 7, the subject's, or everybody's without `--oracle-subject-only`). It reads high: it is a race's winner.

`--oracle-orders on|rank|off`: rank = the claim alone, off = the oracle as before S5-C.

### 23.4 Differences from the plan

- Under `strict,kite` the modes of one place are ONE option. `StrictWorld.h` reads nothing of a mode but Disengage, and GoTo's free aim under the disengage cap, so "walk there as Stand, Kite or GoTo" are the same order to the last bit and would be raced as twins. The option counts under its place's own row. Consequence for S5-D: in `ORCMODE` Kite means a kite PLACE, and GoTo has no option for a class with no regroup or flank place. With the disengage cap GoTo and Disengage are options of their own at every place.
- The pass's own gate (`HoldOffered`) still asks for a target (plan 3.1). Only the oracle holds without one, so a hold while drinking that IAUS cannot make shows up as a divergence. Whether the gate opens is read from `GAPORD` and the free / stand leads.
- Equal outcomes keep the default (23.6). Free against Hold is often exactly equal (an archer who would not have moved): a tie, not a Free win.
- The rollout's pass is not frozen (cut 6): it is at most 31 percent of the cost (review of S5-C), so it buys at most 1.45x. Not built, not measured.
- `hold_kept`'s exponent and `t.orderHoldMomentum` are one degree of freedom: a search takes `t.orderHoldMomentum` and leaves the exponent (S5-E2's not-searched list).
- `displaceDownU` gives no verdict in a cell without a paralysis foe. Nothing here reads a verdict.

### 23.5 Proof and cost

Proof on baa2d811 (later commits are docs): road off v2 v3 v4 at 1 and 8 threads, point and pinned byte identical with a8f9c24b. The road-off oracle, and the strict and point oracle with `--oracle-orders off`, print the same ORC / GAP / SPELL lines as the commit before S5-C. Strict 1 = 8 threads and = that commit. Harness 0 failed, golden untouched. 63 spot scenarios, seeds 1 4 913 6161. CLI-CHECKS pass (five new ones).

The table and the timing below are the FIRST version's (fc8668b3) and are superseded by 23.6: its arms shared no luck, and the single-fight reversals in them were luck. Gap sign (oracle less IAUS, same fights, ceiling 32, the tune's cuts; mean and standard error):

| Set | Fights | Orders on | `off` (no claim) |
|---|---|---|---|
| evoker on the ridge (the F3 symptom), seed 7 | 10 | +2.72 (0.87), every fight at or above 0 | +10.45 (8.21), one knife-edge fight |
| warrior natural, seed 7 | 10 | +11.08 (8.46) | |
| evoker natural, seed 7 | 10 | +9.01 (7.36) | |
| knight, seeds 21 22 | 24 | +12.97 (5.89) | on less off -2.58 (3.27), on less rank +3.83 (3.16) |
| evoker, seeds 21 22 | 24 | +6.13 (6.24) | on less off +4.22 (6.38), on less rank +4.23 (6.61) |
| warrior, seeds 21 22 | 24 | +2.52 (0.95) | on less off +0.08 (0.34), on less rank +0.82 (0.36) |

Claim share, oracle against IAUS: ridge evoker 35 / 32, warrior 60 / 69, knight 38 / 18 percent. Over the claim alone the order race is beyond 2 standard errors for the warrior only, one class of three. Against a subject who is never ordered (off = Free all fight) no difference is resolved on these sets: single knife-edge fights (6 or 90) go either way and make the standard error.

Timing, the 12 fights of s5-plan.md 7.1 (archer, knight, thief, warrior, strict,kite, full ceiling, user CPU): planner's binary 1,506 s, this one with orders off 2,022 s, with orders on **5,377 s** (2.7 times off, a share of it one archer fight that ran to the time limit: 190 order windows at 919 rollouts for the three archer fights). Contended machine. That one fight makes a ratio from 12 fights rough, S5-F owes cuts 4 and 6 and the re-pricing of section 8 before a round.

### 23.6 The fix round (review of S5-C, findings 1 to 9)

Strict road only. The road-off, point and pinned oracle is what it was, to the bit.

- **Luck (1, 4).** A race's seed is a hash of the fight, the time, the follower, the race's kind and its size (`RaceSeed`, `Fight::raceSeed`), never a draw of the world's, so on, rank, off and IAUS share their luck until they differ. Every stream reseeds `avSeed` (block, carry, aversion draws), the same for every option of the stream, and `StrictRedraw` draws again what an order in hand has drawn and not shown. `--gap-luck N` plays every fight N times on other luck (ModeSet's way), `GAPLUCK` a line each, `GAPFIGHT` the mean. `--oracle-dump` writes order utilities to 9 decimals (to 4, two options a hair apart replayed as twins).
- **The pick (2).** (The default is 23.7's since round 2.) `Choose`: the default is the pass's order (its best row, whatever action it is paired with), then the order in hand IF a confirmed lead put him on it. A default is left only when the winner's paired lead is over 2 standard errors and over 0.3 U on the race's streams AND on as many fresh ones (at least 8). The action race has the same rule (IAUS's pick, then the action in hand if it won its place). `GAPORD` and `ORCASSIGN` read the fresh lead where it confirmed (conditioned on that, 23.7). The first try made the order in hand the last default without that condition: every fight starts Free, nothing left it, and the claim share was 0. `--oracle-pick best` is the old rule (DIAGNOSTIC).
- **Nested (3).** Free to the fight's end is an option (`own_end`: a mark does not end it), so the plan `off` plays is raced. It is asked again every 2.5 s like the other Free.
- **Evaluated is played (9).** Free and Hold are held 2.5 s in the fight as in the rollout, unless marked.
- **Cuts** (`--oracle-order-cuts`; 23.7: the default is 1 and the screen is gone): 1 the pair width is 0.3 U, the tie's own (both races), 2 the orders are screened at one action (16 streams, kept) and the survivors crossed, 4 a Free or Hold that was kept is not raced again while the pool, the kinds, his three actions and the marks are unchanged, 8 places of one kind set, offer and doorway within an arrive radius (or one triangle and 128 u) are one option. The pass's own place and the one he is on are never clustered.
- **Rows (6).** Five spot rows (`race-*`): own luck, trust refusal, unpaired places, Free to the end and the held Free, the pick rule. The header of any road run with a claim says it is not comparable with a road record from before S5-C (8): never mix caches across it.
- **Driver (5).** `GAPORD` is read with `GAPSIT` and classified (refused = b, unpaired = c, else a, with no action family to search). `gap_by_class` splits the gap by the classes' share of the cost and sums to it.

Proof on c0dae7b0 (later commits are docs): road off v2 v3 v4 at 1 and 8 threads, point and pinned, byte identical with a8f9c24b. The road-off oracle and the point oracle with `--oracle-orders off` print the lines they printed before S5-C (the strict one is changed on purpose). Strict IAUS fights at 1 = 8 threads = before S5-C. 68 spot scenarios at seeds 1 4 913 6161, harness 0 failed, golden untouched (gcc and MSVC), CLI-CHECKS pass, MSVC build exit 0. Eleven mutations (the review's three among them) all fail a `race-*` row.

Cuts, 12 natural fights (knight, evoker, archer, warrior, seed 31, ceiling 32, 4 luck reruns, contended machine), U paired with no cut: all four 2,330 s against 2,572 s of user CPU (9 percent less), +0.10 U (se 0.06). The pair width alone 2,422 s, +0.08 (se 0.06). The skip and the clustering hardly fire on these sets (11 of about 620 windows, under 0.1 places a window). What is left is races that reach the ceiling undecided: 53 to 78 percent of the action races, 45 to 81 of the order races.

Everything measured on c0dae7b0 or earlier is superseded: its default was a held order (23.7).

### 23.7 Round 2 (review findings R2-1 to R2-6)

- **The default is a real option, "the pass goes on" (R2-1).** On c0dae7b0 the default was the pass's answer GIVEN as an order and held 2.5 s: 45 to 55 percent of the knight's and the warrior's time went into a Free that IAUS itself would have left at the next half second, so the oracle was not IAUS when it agreed with IAUS. Now option 0 of every order race is no order at all (`OrderPick` off, in the fight and in the rollout, what was given before is taken back), with the pass's action and with each of his own. It is IAUS's row in the race. 2.5 s is held only by an order that left it on a confirmed lead. An order that was given is the incumbent until a race returns him to the pass. Row `race-default` (fault `oracle-lock` is the old rule). Cost: while the pass goes on and he is free he is asked every half second, not every 2.5 s.
- **The screen cut is removed (R2-2)**: it dropped orders it had not beaten (a place retired as indifferent at the first action, a place whose mode at another action differs) for 3 percent of the CPU. Cuts default = 1, the pair width. Skip (4) and cluster (8) stay behind the switch, both hardly fire.
- **Leads (R2-3).** When the winner beats IAUS's answer and not the incumbent, the incumbent stands and is reported with its own race lead, not the winner's. The fresh lead in `GAPORD` / `ORCASSIGN` is the one that CONFIRMED: conditioned, it reads high. `ORCORDER` prints the mean fresh lead over every test, confirmed or not: that one is unbiased for the winners that were tested.
- **The oracle's floor (R2-4).** A lead under 0.3 U is a tie: ties go to the default, the pair rule retires options within that width, and chains of retirements can drift a little past it. So up to 0.3 U a decision is never seen, in up to some 40 windows a fight. The oracle is a LOWER bound by that much: a gap near 0 does not say IAUS is optimal.
- **Luck (R2-6).** A stream keeps the aversion draws of the 6 s window he is in (`Fight::avHold`): the foes have made them.

A window's share in `ORCORDER`: `the pass goes on` is the default, the mode shares are orders given. `ORCMODE` prints `win=pass:<its order>` for it.

**The measurement** (`_tuning/s5-c3`, unit `s5c3-main`, reader `read.py`). Verdict stated before it ran: ORDERS HELP = on less off AND on less rank over 2 standard errors on ALL with no class under -2; NO HARM = on less off, less 2 standard errors, over -0.5; a claim about a class needs 2 standard errors there. Standard errors by fight (a fight = its mean over its 8 luck reruns). The action rule (`best` against `on`, `offbest` against `off`) is read from the same 96 fights. No claim that orders help is made before it has run.

Proof on the last commit of round 2 (`_tuning/s5-c3/final.sha`; the measurement binary is 9ffa1b51, spot rows are the only code since): road off v2 v3 v4 at 1 and 8 threads, point and pinned, byte identical with a8f9c24b. Road-off oracle and point oracle with `--oracle-orders off` print the lines they printed before S5-C. Strict IAUS fights at 1 = 8 threads = before S5-C. 69 spot scenarios at seeds 1 4 913 6161, harness 0 failed, golden untouched (gcc and MSVC), CLI-CHECKS pass, MSVC build exit 0, driver tests pass. Mutations of the default (fight and rollout), the incumbent's report, the aversion window and round 1's rules all fail a `race-*` row.

## 24. The scenario generator and the modes' acceptance (s5-plan.md package S5-D, branch `feat/s5-d`, 2026-11-25)

Built: everything that does not depend on the S5-C verdict. NOT run: the oracle pilot, the held-out acceptance. Files: `ModeGen.h` (generator, calibration, strata), `ModeAccept.h` (`--mode-accept`, `--mode-unit`), `mode_accept.py` (the judge), `test_mode_accept.py`, `envs/make_fixtures.py GEN`. NO native change. No game data in git.

### 24.1 The generator (`kModeGenVersion` g2.2)

A scenario is drawn from (family, seed, k) by a Latin hypercube of 23 axes in blocks of 120: every seed fights new cells, and scenario k does not depend on how many are asked for. Foe speed is continuous (a third under kiteSpeed, a third 0.4 to 1, a third to 1.5 of his run), 1 to 10 foes (25 / 30 / 25 / 20 percent), 12 kinds and 6 mixed groups whose kinds each have a speed, reach 0.75 to 1.8, level 10 / 25 / 45, 11 terrains (a corner is new) of three fixtures each (23 new, drawn by width, length, height, mirrored or turned, entries at both ends so the sides change), start distance 300 to 2,500 cut to the place, a second group in 15 percent (by time or at half dead: `Spawn::halfOf`), party alone / tank / healer / two shooters / a deciding mate / four, the healer behind a corner in half, player near / at the leash / leaving / hurt and in melee / at range / a mage / passive, light in four levels, who is hunted. Where the plan said light is S4's, marth's ruling makes it an axis.

`kModeRows`, 25 percent of the draws, are fights built FOR a mode or AGAINST one: a hold or a choke beats free (doorway and funnel and bridge against many, archers and bolts with cover, a healer's line, a dead end at his back), free beats a hold (one weak blade, a caster line, a fast pack, a charger, contact, a stream). Rows for a kite or a disengage are drawn only where `--move-caps` serves it. What wins is measured, a row is not a label. `--mode-against stand` draws half of the scenarios from the rows against it (5.4).

Extracted places (`--env-set all`): each is measured over 16 layouts (median narrowest passage, height, doors), put in one of 27 strata, up to three a stratum, then one more of each in turn to 60. On this machine: 71 of 75 have a way, 60 drawn, 6 strata empty (printed). No place is chosen by name.

### 24.2 Difficulty

Plan 5.2 asked for a table a cell. A cell's median left single scenarios always won or always lost, so the bisection is per (scenario, class), on 48 fights at most nine times, IAUS with the road off, for a target of 43, 50 or 57 percent wins (a row can fix its own, "one weak blade" 65), and the win rate that counts is a check on 64 OTHER lucks. `MODECELL` prints the medians a cell for the record. It costs 2 to 3 CPU seconds a scenario and class.

### 24.3 The acceptance

`--mode-accept` plays, per (scenario, class, luck), IAUS and the subject-only oracle on the same luck, and at every order race of the oracle's `Oracle.h modeLines` re-estimates what each mode is worth on fresh streams: the best of a mode's three longest-standing rows by `--mode-k` streams, then half A (names the owner, is the test) and half B (is the value: nothing selected it). The rollouts are extra, the race, its picks and its lines are what they were. `the pass goes on` counts as the mode of the pass's own order. `--mode-refuse <mode>` is the leave-one-out arm: whoever orders it, the subject may not be in that mode (a refused Free stands where he is, anything else is Free).

The judge, with the rulings of review T2 and the S5-C acceptance number: a decision is owned at a lead over 2 standard errors AND 0.3 U (the race's own tie width, where the plan wrote 0.10), else a tie; a scenario needs a mode at a mean need over 0.25 U with its lower bound over zero, over 8 lucks or more (16 at most), tied is a class of its own; 40 resolved a class and set; 10 percent and 60 percent lines on lower bounds, the lower of Wilson's and a bootstrap over scenarios (over PLACES in the extracted set); 80 percent of the scenarios at 30 to 70 percent wins; leave-one-out sign agreement; ANY class may be ONE-MODE by the four proofs (marth 11-29, below). A mode the caps do not serve has no line. Only a held-out family of this generator version can pass.

**ONE-MODE, any class (marth 11-29: one tactic may pass for any class, "But strategically and situationally").** Plan 5.4 as written, with review F2's floor: proof 2 asks for at least 20 resolved scenarios of the rows built against the dominant mode, and the Wilson UPPER bound of every minor mode's share on them under 10 percent. With no row needing the minor mode that bound is under 10 percent from 35 rows on (3.84 / (n + 3.84)), so 35 is the working floor; one row of 40 needing it (13 percent upper) fails. Proof 3 is the leave-one-out arm without the minor modes on EVERY scenario of the class. `--mode-against` may draw any class.

**THE WIN AND THE SCORE (marth 11-29, second ruling: "Self survival is still important. But the team winning the fight or keeping the player alive is the most important").** For EVERY class the win is the team's: the fight won (every foe down) AND the player alive (`ModeGen.h GenWon`, one predicate, no class argument). It is what the calibration bisects and checks (the contest) and what `winI` / `winO` and the base check read. His own survival and the other followers' downs are WEIGHTED terms, in the ruled order, of the fight's score (`ModeGen.h GenScore`, one table `kGenWin`): `team 0.60 x win + self 0.25 / (1 + his downs) + ally 0.15 / (1 + the allies' downs)`. The weights are PLACEHOLDERS, only their order is ruled, and a `static_assert` holds it: team > self + ally (no survival buys back a lost fight or a dead player) and self > ally. The calibration prints the score of its check fights (`MODECAL ... score=`), the acceptance prints `downsI/O scoreI/O` per fight, the judge prints the class's score, oracle less IAUS, beside its U, and refuses a line without a score (a binary before g2.2). The decisions' values are still U (`Oracle.h Utility`, the running tune's objective, not changed here); U gets the same order in the tune's follow-up round (24.7). g2.1 tables (a protector's win then needed every ally standing) are refused by version.

**PROTECTORS (marth 11-29: "for certain classes the goal is to protect others and win. So running knight or a support class in a solo sim gives false results").** A protector is the class table's own mark, `Flag::kShortLeash` (the wall classes) or `Flag::kNearPlayer` (the healers), read by ONE reader (`ModeGen.h GenProtects`; of the eight mode classes: knight and healer). Since the second ruling its win and score are every class's; what stays its own is that it is judged in a party only. No generated fight is solo: the player is a body of every fight (no draw takes him out, `ModePlayer` only places him or walks him off for 10 s), party "alone" means no OTHER follower, and the lines carry `role=protect allies=<n>`. The judge refuses a protector fight with no ally, a class judged under two roles, and a line without a role (a binary before g2.1). "Alone" is kept for protectors on purpose: the player and one follower is the commonest party there is.

**Nothing pays for leaving a fight.** `Utility` (Oracle.h) has no term for a mode or for distance; a fight the subject leaves goes on without him and ends only won (every foe and every late group down), lost (the player dead, or the whole party down) or at its time (`World.h` end of tick). A disengage that loses the fight scores as the loss it is: the player dead caps U at 10 x the share of foe health removed, against 50 x that share + 15 for a quick win + the party's health and downs. Disengage has no line in this tune. For a non-protector, keeping the party alive by leaving a fight it cannot win is scored by what happens to the party, which is marth's "otherwise fleeing is always best"; that fight is no win for any class (the team did not win), and what it saved is the score's self and ally terms.

**Notes on the lines (review F7, F8).** need(m) is a SUM of per-window leads, each a rest-of-fight U, so their horizons overlap: SCEN_MARGIN 0.25 is a quarter U of summed leads, not "a quarter U of the fight's loss", and a long fight with many asked windows clears it more easily. Plan 5.3 defines it as a sum; the leave-one-out arm (uO with and without the mode) is the fight-level check of the same thing. The habit line fails only when the LOWER bound of "needs only m" reaches 60 percent: lenient by design (a 65 percent observed habit at 40 resolved passes), literal to plan 5.3.

A melee kite is out of this tune. Its recorder exists (`World.h Tally` kite*, `ACCEPTKITE`: the share of the damage dealt in it, the longest stretch without an attack, episodes that never struck, the longest episode), and a blade's kite need is counted only in fights whose strike windows hold (`MELEE_KITE`, PLACEHOLDER numbers). A blade has no kite line until it is ruled on.

### 24.4 What was FOUGHT

Read back from the fight as BUILT and PLAYED (`GENFOUGHT` lines, `mode_accept.py --fought`). Review F3: bodies, mesh, party, allies and the start are read at t = 0 of the check's first luck; wins, duration and strikes are from the check's played fights; the columns that only the DRAW knows are labelled: `second group (asked)` (a chain at 90 s or at half dead may never arrive), `player style (asked)`, `he is hunted (asked)`, `terrain asked`, and the player's state `(at the start)`. Design family, seed 1, caps `strict`, binary of `d719b792`. Generated: 120 scenarios (one hypercube block) x 8 classes. Extracted: 60 places drawn from the 27 strata x 8 classes, 16 calibration fights and 24 check fights a pair (cheaper than the default 48 / 64). "Terrain asked" names the terrain of the fixture (`kGenTerrain`), a fixture's own name is not its terrain.

| Axis | Band | Generated, fought | Extracted, fought |
|---|---|---|---|
| made of | mixed | 256 (27%) | 120 (25%) |
|  | beasts | 192 (20%) | 120 (25%) |
|  | mages | 184 (19%) | 56 (12%) |
|  | boss | 136 (14%) | 72 (15%) |
|  | blades | 128 (13%) | 56 (12%) |
|  | shooters | 64 (7%) | 56 (12%) |
| terrain asked | corner | 230 (24%) | 0 |
|  | open | 158 (16%) | 0 |
|  | dead-end | 102 (11%) | 0 |
|  | doorway | 83 (9%) | 0 |
|  | corridor | 77 (8%) | 0 |
|  | slope | 69 (7%) | 0 |
|  | stairs | 59 (6%) | 0 |
|  | water | 54 (6%) | 0 |
|  | pillars | 53 (6%) | 0 |
|  | bridge | 38 (4%) | 0 |
|  | door | 37 (4%) | 0 |
|  | extracted | 0 | 480 (100%) |
| row | - | 720 (75%) | 344 (72%) |
|  | healer-line | 32 (3%) | 24 (5%) |
|  | doorway-vs-many | 32 (3%) | 32 (7%) |
|  | dead-end-shooter | 32 (3%) | 8 (2%) |
|  | caster-line | 24 (2%) | 16 (3%) |
|  | dead-end-back | 24 (2%) | 16 (3%) |
|  | funnel-vs-blades | 24 (2%) | 8 (2%) |
|  | stream-on-him | 16 (2%) | 8 (2%) |
|  | contact | 16 (2%) | 8 (2%) |
|  | charger-600 | 8 (1%) | 8 (2%) |
|  | archers-behind | 8 (1%) | 8 (2%) |
|  | bridge-vs-many | 8 (1%) | 0 |
|  | fast-pack-open | 8 (1%) | 0 |
|  | bolts-at-a-corner | 8 (1%) | 0 |
| second group | no | 856 (89%) | 432 (90%) |
|  | yes | 104 (11%) | 48 (10%) |
| player style | mage | 240 (25%) | 128 (27%) |
|  | range | 240 (25%) | 120 (25%) |
|  | melee | 240 (25%) | 144 (30%) |
|  | passive | 240 (25%) | 88 (18%) |
| a healer beside him | no | 553 (58%) | 298 (62%) |
|  | yes | 407 (42%) | 182 (38%) |
| player leaving | no | 720 (75%) | 336 (70%) |
|  | yes | 240 (25%) | 144 (30%) |
| he is hunted | him | 376 (39%) | 192 (40%) |
|  | player | 296 (31%) | 136 (28%) |
|  | nobody | 288 (30%) | 152 (32%) |
| foes | 2-3 | 392 (41%) | 208 (43%) |
|  | 4-6 | 272 (28%) | 128 (27%) |
|  | 7-10 | 168 (18%) | 88 (18%) |
|  | 1 | 128 (13%) | 56 (12%) |
| slowest foe | 0.40-1 | 368 (38%) | 224 (47%) |
|  | over 1 | 304 (32%) | 184 (38%) |
|  | under 0.40 | 288 (30%) | 72 (15%) |
| fastest foe | over 1 | 432 (45%) | 248 (52%) |
|  | 0.40-1 | 312 (32%) | 176 (37%) |
|  | under 0.40 | 216 (22%) | 56 (12%) |
| reach over his | no melee foe | 288 (30%) | 128 (27%) |
|  | alike | 264 (28%) | 144 (30%) |
|  | shorter | 232 (24%) | 136 (28%) |
|  | longer | 176 (18%) | 72 (15%) |
| level | 10 | 320 (33%) | 168 (35%) |
|  | 45 | 320 (33%) | 144 (30%) |
|  | 25 | 320 (33%) | 168 (35%) |
| start u | 500-1000 | 307 (32%) | 164 (34%) |
|  | over 1500 | 233 (24%) | 86 (18%) |
|  | under 500 | 212 (22%) | 110 (23%) |
|  | 1000-1500 | 208 (22%) | 120 (25%) |
| narrowest u | over 400 | 531 (55%) | 57 (12%) |
|  | 150-400 | 243 (25%) | 168 (35%) |
|  | under 150 | 186 (19%) | 255 (53%) |
| height u | flat | 892 (93%) | 212 (44%) |
|  | over 200 | 47 (5%) | 163 (34%) |
|  | 64-200 | 21 (2%) | 105 (22%) |
| doors | none | 923 (96%) | 208 (43%) |
|  | 1-5 | 37 (4%) | 144 (30%) |
|  | 6+ | 0 | 128 (27%) |
| water % | none | 906 (94%) | 406 (85%) |
|  | much | 54 (6%) | 18 (4%) |
|  | some | 0 | 56 (12%) |
| party | two | 504 (52%) | 264 (55%) |
|  | alone | 160 (17%) | 104 (22%) |
|  | three | 152 (16%) | 56 (12%) |
|  | four | 144 (15%) | 56 (12%) |
| player health | whole | 720 (75%) | 344 (72%) |
|  | hurt | 240 (25%) | 136 (28%) |
| player far | near | 753 (78%) | 413 (86%) |
|  | far | 207 (22%) | 67 (14%) |
| light | light | 240 (25%) | 88 (18%) |
|  | dark | 240 (25%) | 160 (33%) |
|  | dim | 240 (25%) | 96 (20%) |
|  | day | 240 (25%) | 136 (28%) |
| wins | 30-70% | 890 (93%) | 353 (74%) |
|  | over 70% | 37 (4%) | 64 (13%) |
|  | under 30% | 28 (3%) | 63 (13%) |
|  | always | 5 (1%) | 0 |

Generated: FOUGHT 960 (scenario, class) pairs. PAIRWISE 1815 cells of 20 axes, 66 holes.
Extracted: FOUGHT 480 (scenario, class) pairs. PAIRWISE 1936 cells of 20 axes, 68 holes.

What the fought sample says, and what it does not cover:
- Height is thin in the generated set: 7 percent of fights have the groups 64 u or more apart in height (only stairs and slope give height, and the foes are placed by path distance, so on half of those both groups stand on one level). Doors: 4 percent (the door terrain). The extracted set carries both (height 56 percent, doors 57 percent): judge the two sets apart, as 5.3 says, and do not read the generated set as covering height.
- Six of the 27 strata have no place on this machine (under 150 / over 200 / 6+ doors, and five of the over-400 strata with doors or height). They are printed by every run.
- The 66 and 68 pairwise holes are listed by `--fought`. Most are by construction (a shooter group has no melee reach, a mixed group is never one foe, a group of 7 to 10 shooters is not drawn).
- Base win (the calibration's own check): generated 90 to 96 percent of scenarios inside 30 to 70 percent for every class (line: 80). Extracted, at the cheaper 16 / 24 fights: 65 to 78 percent, UNDER the line for every class. READ (review F4, 11-29): at the default 48 / 64 (`_tuning/s5-d/calib/real.txt`, 128 scenarios x 8 classes, g2.0 binary) the extracted set is 90.6 to 93.8 percent inside for every class (outside: 39 low, 44 high of 1,024; 15 not calibrated within 0.15; none at the ratio range's edge), so the shortfall was the cheap settings' noise and no refinement pass is needed. Generated at 48 / 64: 88.8 to 96.2 percent. These tables are g2.0 (a protector's win was the foes dead): they are refused by g2.1 and g2.2 and are remade by the pilot's binary.

### 24.5 Proof

On the final code SHA `d719b792` (merge of main `0bd3fee1` into the branch; later commits are docs and the `--fought` label fix in `mode_accept.py`, after which its rows and mutants were rerun: 55 / 0, 44 / 0). gcc -O2, cores 0 to 3, nice 19, while the T1/T2 round ran on the rest. Logs: `_tuning/s5-d/` (not in git).
- Road off, v2 / v3 / v4 baselines byte identical with main at 1 and 8 threads (17,429 / 17,429 / 20,302 lines). Point, pinned and strict roads identical with main at 1 and 8. The order race on the strict road (`ORC*` / `GAP*`, 108 lines) identical with main.
- `--mode-test` and `--mode-cover` identical with main and 1 = 8 threads; `--mode-test --mode-source gen` 1 = 8.
- `--mode-calib` 1 = 4 threads, `--mode-accept` 1 = 4 = 8 threads (232 lines, the same file).
- `--mode-unit` 17 rows, 0 failed; C++ mutants (half B as value, the sign of the owner pick, B picking, the refusal map, the kept stand, the bisection direction, the strata stop) 7 of 7 caught.
- `test_mode_accept.py`: 55 rows, 0 failed; 44 mutants of the judge, 0 survived (the decision sign, the margins, the scenario bounds, the caps, the blade kite, the strike windows, leave-one-out sign and share, ONE-MODE proofs, family and generator refusal).
- `make_fixtures.py --check` clean (the 23 generator fixtures rebuild byte for byte). Spot tests 69 scenarios, 138 checks, 0 failed. Harness 0 failed. CLI-CHECKS PASS (field logs present).
- End to end smoke: calib, three accept arms (none, refuse free, refuse stand), judge: runs and prints every line, "pilot, NOT AN ACCEPTANCE", kite "not served by the caps: not required".
- No native change against main (MSVC not needed).

**Fix round 11-29 (review of `3271c7de`, marth's ruling 11-29), proof on code SHA `7f2f2037` (main `bb8b3ff5` merged; main since `0bd3fee1` is docs only).** Logs: `_tuning/s5-d/fix/` (not in git). Road off v2 / v3 / v4 identical with main at 1 and 8 threads (17,429 / 17,429 / 20,302 lines); point, pinned, strict roads identical at 1 and 8; the order race (108 lines) identical; `--mode-test` / `--mode-cover` identical with main and 1 = 8; `--mode-test --mode-source gen` 1 = 8; `--mode-calib` 1 = 4, `--mode-accept` 1 = 4 = 8 (232 lines). `--mode-unit` 20 rows, 0 failed; C++ mutants 10 of 10 caught (the seven before, plus the protector's ally-down clause, the near-player half of the protector reader, the curve digest). Judge: 64 rows, 0 failed; 48 mutants, 0 survived (new: proof 2's upper bound and share, proof 1 with clean rows, the solo refusal, two roles, no role, the ident check, the Wilson upper bound). Fixtures `--check` clean; spots 69 / 138 / 0 failed; harness 0 failed; CLI-CHECKS PASS. A g2.0 table is refused with its header and the wanted one. With the party's win the protectors calibrate like the others: generated (48 / 64) knight 94.2, healer 91.7 percent inside (all classes 90.0 to 95.8); extracted at the cheap 16 / 24, knight 78.3, healer 70.0 (all 70.0 to 78.3, the cheap settings' noise of F4). Every protector fight has an ally: 17 percent the player alone, 83 percent the player and followers (`allies`, `--fought`).

**Win ruling 11-29 (marth: the team's win and the player alive first, own survival second, the allies third), proof on code SHA `181378c9`.** Logs: `_tuning/s5-d/win/` (not in git); base binary = the fix round's `simfix` (`4e74f150`). Road off v2 / v3 / v4 identical at 1 and 8 threads (17,429 / 17,429 / 20,302 lines); point, pinned, strict identical at 1 and 8; the order race (108 lines) identical; `--mode-test` / `--mode-cover` identical with the base and 1 = 8; `--mode-test --mode-source gen` 1 = 8; `--mode-calib` 1 = 4, `--mode-accept` 1 = 4 = 8 (232 lines). `--mode-unit` 23 rows, 0 failed; C++ mutants 13 of 13 caught (new: a dead player counted as a win, the own-down term dropped, the ally term dropped, the own term weighted as an ally's). Judge: 67 rows, 0 failed; 50 mutants, 0 survived (new: no-score refusal, the score's sign). Fixtures `--check` clean; spots 69 / 138 / 0 failed; harness 0 failed; CLI-CHECKS PASS.

### 24.6 Differences from the plan, and limits

- RULING (marth, 11-25): the tune runs caps `strict`: Stand (chokes and funnels included, they are places of a Stand) and Free. Kite, ranged and melee, is a later delta stage. The acceptance requires no mode the caps do not serve (`served()`; a row test holds it, and `kite` is printed "not served: not required"). A melee kite will need strike windows: only the recorder and the metric exist (`ACCEPTKITE`, `MELEE_KITE` placeholders), a blade has no kite line.
- ONE-MODE is open to every class (marth 11-29), with the proof-2 floor of review F2 (24.3).
- The win is the team's and the player's for every class, his own and the allies' downs are score terms (marth 11-29, second ruling, 24.3). The weights are placeholders; U (the decisions' values) gets the same order only in the follow-up round (24.7).
- A calibration table names what it was made with (review F1): `bin=` (FNV-64 of the running binary: its compiled defaults are the tuning a road-off IAUS plays, so a tune that lands changes it), `tune=` (the --set / --curve overrides, the potion-worth table, the sneak profile), `world=` (the list). `--mode-accept` and `--mode-test --mode-source gen` refuse a table whose header differs; the judge refuses arms of two binaries. Tables made before g2.1 are refused by version.
- The light axis is live (review F9): every mode run turns the light model on (`V4::Defaults`), and no terrain fixture and no extracted place has a light layer, so `LightOn` returns the drawn level. `GenSetup` refuses a run with the light model off or a terrain fixture that has a layer.
- The generated set's height (7 percent) and doors (4 percent) are thin (review F5): cite the extracted set for both.
- The decision margin is 0.3 U, difficulty is a scenario's own, light is an axis, sequential growth starts at 8 lucks (the plan's 2 cannot judge), and by `mode_accept.py --open` between runs.
- The need's "best option of any other mode" is the second mode on half A, so its B value is unbiased but the A test is a maximum over at most two leads.
- The lab carries Stand, GoTo and Kite at one place alike, so under `strict,kite` a mode is the place's own row (S5-C note). Under `strict` the question does not arise.
- Windows the oracle is not asked at (a committed leg, an order of its own that stands) have no decision. A need is a sum over the windows that were asked.
- A passive player is a player whose blows count for nothing. A flyer group is three at most. A chained group stands where the first did.
- `mode_accept.py` cannot see a mode the generator never makes good: that is what the rows and the fought table are for.

### 24.7 The tune's FOLLOW-UP round (design note; BUILT on `feat/tune-followup`, section 25)

Written read-only on `feat/s5-d` @ `181378c9` while the T1/T2 round (`_tuning/t1t2-1125`, binary `t1t2-src` @ `0bd3fee1`) runs. That round's binary and `Utility` stay as they are; everything here goes in the follow-up branch, after that round's summary.

**1. U in marth's order (team win / player alive first, his own survival second, the other followers third).** Today `Oracle.h Utility` (line ~66) is class-blind and party-blind in the wrong way: a dead player caps U at `10 x removed`; else `50 x removed + 15 x (1 - now / maxSec)` for a win (a TIME bonus, no flat win term) `+ 15 x player hp + 10 x (1 - partyDowns / nf) + 5 x partyHp / nf + resTerm`. `partyDowns` counts his own downs and every ally's alike (World.h `Down`: `++t.partyDowns` for any follower), so a follower's own down weighs exactly an ally's, and nothing pays for the win beyond the foe health removed and the time bonus.
- Change, in ONE table in `Oracle.h` (new `struct UtilityWeights` / `inline UtilityWeights g_util`, every term a named knob the tune can `--set`): `util.removed` 50, `util.winFlat` (new, a flat term for a won fight with the player alive), `util.winTime` 15, `util.playerHp` 15, `util.selfUp` (his own downs: `t.downs`, the subject's, `x.ctl == 0`), `util.allyUp` (the other followers: `t.allyDowns`, already on the branch's `World.h`), `util.partyHp` 5, `util.res` 5, `util.deadCap` 10 (the dead-player cap's factor). Order held by checks at load and unit rows: (a) a won fight with the player alive scores over every lost one, whatever the downs and health (the win term over the sum of the survival and health terms, as `kGenWin` does with team > self + ally); (b) a dead player scores under every won fight (`deadCap < winFlat`); (c) one own down costs more than one ally down (`selfUp > allyUp` per down). The split of the 10 points of `partyDowns` into `selfUp` 6 / `allyUp` 4 is the starting value; the numbers are PLACEHOLDERS to be searched, the order is the ruling.
- ONE reader of the win: `ModeGen.h GenWon` (`t.won && !t.playerDied`) and Utility's `win` (`foeHp <= 0`, late groups included) must become one predicate (move it to `World.h` beside `Tally`, `GenWon` calls it) so the acceptance's win and the tune's are the same thing; `GenScore`'s weights (`kGenWin`) then read the same table or are retired for U.
- `sim.cpp Objective` / `ObjectiveClass` (lines ~321-355) need no new structure: they already average `Utility(F)` over `HeadlineScenarios` and `RandomFight` (the player in every fight, 0 to 2 T1 mates, so `allyUp` has allies to weigh). Two knobs to name there: the scenario / natural blend (`0.5 / 0.5`, and `0.35 / 0.65` in ObjectiveClass) stays; a switch `--utility v1|team` (default `team` in the follow-up, `v1` kept for comparisons with old numbers like `g_potLegacy`) so the old J is reproducible. The oracle (`Oracle.h` rollouts, line ~523, and the mode leads) scores with the same `Utility`, so oracle and tune move together.
- Proof: a unit row per order clause and C++ mutants (drop the self term, swap self / ally, let a dead player's U pass a won fight's) as for `GenScore`; `--utility v1` byte identical with the old binary on the road-off baselines.

**2. Any-class potion kits (`Setup.h FillConsumables`, line ~245).** Today the kit draws only FortifyHealth, FortifyStamina (weapon users), FortifyMagicka (casters), FortifySkill (weapon users, his weapon line only) and one of ResistFire / Frost / Shock. Change: ANY class may carry ANY kind: drop the `weapon` / `caster` gates and draw every `BuffKind` that IAUS reads (`Generate.cpp` DrinkBuff, ~525): ResistFire, ResistFrost, ResistShock, ResistPoison, ResistMagic; FortifyHealth, FortifyStamina, FortifyMagicka, FortifySkill (any skill line: melee, ranged, every magic school, sneak), FortifyAttack; RegenHealth, RegenStamina, RegenMagicka; Invisibility. Not drawn: WaterBreathing, CurePoison, CureDisease (catalogued only, no family reads them). IAUS's own `useful` filter (weapon / casts / drawn posture / school / sneaking) then decides, which is the point: a Knight with a magicka potion must learn to leave it. Knobs (one table, `struct KitDraws` in Setup.h): the stock share per kind (today 0.6), the count range (1 to 2), the magnitude tiers, the durations and baseCost (MODEL values, sourced as today's comment says), one resist or several. TWO SIM GAPS first: `World.h` Drink (line ~1230) gives Regen* and Invisibility NO effect (only resist, fortify pools, skill / attack), so before they are stocked the sim must apply a regen as a per-second restore for its duration (as `potDur` does) and an invisibility as the sneak model's undetected state until an attack; else the tune learns they are worthless. The draws keep their own stream (seed x slot), so `--consumables off` stays main's kit draw for draw.

**3. Which stages rerun, and the cost.** A changed `Utility` or kit changes every combat fight and the binary's identity, which is part of every cache key (`tune_driver.py ident`), so nothing is served from the old cache. Rerun: `prep` (the potion-worth tables are measured with U), `rejudge`, `classes`, `edge`, `follow` (oracle gap = oracle U less IAUS U), `spells` (regret = paired oracle U leads), `worth` (the kits are its input), `joint`, `gap`, `globals`, `consts`, `floor`, `recalib`, `loot` (its uses.txt comes from the combat world with consumables on). Not needed: `logistics` (the loot world, its own objective; 3 s anyway), `rating` (strength rating only; 35 s, rerun for free). The S5-D calibration and acceptance tables are remade by the follow-up binary anyway (`bin=` refuses older ones). Estimate from the running round's own stage times (16 jobs, idle priority, 37 to 69 percent served from the round's cache): prep 1.2 h, classes 14.8 h, edge 0.7 h, follow 14.3 h, spells 4.9 h, worth 2.1 h, joint 0.8 + 1.5 h, gap 61.8 h, globals 1.3 h, consts 0.2 h, recalib 1.1 h, loot 0.5 h: about 105 h wall, the round that started 11-25 12:15 and reached loot 11-29 21:37. `gap` is 60 percent of it; a follow-up that changes only U and the kits could run `gap` at the round's `--cells 15` but with the accepted values as the start, which does not shorten it (its cost is the oracle fights). Plan for about 4.5 days wall at idle priority on the same 16 jobs.

## 25. The tune's follow-up round, as built (branch `feat/tune-followup`, 2026-11-30)

The design note is 24.7. marth's rulings (11-29, verbatim): "I wanted to make sure every class knows it can use any potion and the options are weighed", "Self survival is still important. But the team winning the fight or keeping the player alive is the most important", and earlier, a protector's goal is to protect others and win, so "running knight or a support class in a solo sim gives false results". Nothing native changed: no DLL, co-save, ABI, address id, hook seat, INI or ESP change. The follow-up round itself is NOT started.

### 25.1 U in marth's order (`Oracle.h UtilityTeam`, `--utility v1|team`, default team)

One table, `Oracle.h UtilityWeights g_util`, every term a knob by name (`--set util.<name>=<v>`, `--list-params`):

| knob | default | term |
|---|---|---|
| `util.removed` | 50 | x the share of foe health removed (late groups included) |
| `util.winFlat` | 40 | a won fight with the player alive (NEW) |
| `util.winTime` | 15 | x (1 - time / maxSec) on a win |
| `util.playerHp` | 15 | x the player's health share |
| `util.selfUp` | 6 | x (1 - min(1, his own downs)) |
| `util.allyUp` | 4 | x (1 - min(1, the other followers' downs / their count)), paid in full with no other follower |
| `util.partyHp` | 5 | x the followers' mean health share |
| `util.res` | 5 | x (half magicka left, half the bag), less the potions and consumables used up |
| `util.deadCap` | 10 | the player dead: U = deadCap x (removed - 2), less the same potion charge a living fight's res term takes (fix round, review F4: from -2 deadCap to -deadCap, under every living outcome) |

A down for good (`--follower-death`) is three downs, as v1 counts it (`Tally::selfDeaths` / `allyDeaths`). selfUp 6 / allyUp 4 is v1's 10 points of party downs split as the note says. Every number is a PLACEHOLDER, only the ORDER is ruled. `UtilityOrderOk` holds it: a `static_assert` on the defaults, the same check on every `--set util.*` table at load (a table out of order is REFUSED, exit 2), and unit rows:

- (a) a won fight with the player alive scores over every lost one, whatever the downs, health and resources: `winFlat > playerHp + selfUp + allyUp + partyHp + res` (35 at the defaults, so winFlat starts at 40). The worst win (player at 1 percent, every follower down, out of time) beats the best loss (a sliver of foe health left, nobody hurt).
- (b) a dead player scores under every won fight: `deadCap < winFlat`. Also under a living player's lost fight that removed as much: `deadCap <= removed` (my addition, from "keeping the player alive is the most important"). FIX ROUND (review F4 of cd978c55): that was not enough, a dead player who removed most of the foes could still beat a living one who removed little (at `--set` tables inside the range). The dead branch is now `deadCap x (removed - 2)` (from -2 deadCap to -deadCap), UNDER 0, and 0 is the floor of every living outcome (each term is >= 0), so a dead player scores under EVERY living outcome, won or lost, with `deadCap > 0` (checked like the rest). The potion charge is taken on both branches alike, so the order compares outcomes.
- (c) one own down costs more than one ally down: `selfUp > allyUp` (the allies' term is divided by their count, so an ally down never costs more than allyUp).

The potion charge stays OUTSIDE the order: it is the price of what was drunk, so (a) is about outcomes, not about a fight that drank its way to a win against one that drank nothing.

ONE WIN PREDICATE: `World.h TeamWon` (the player alive, no foe up, no late group). `ModeGen.h GenWon` calls it and `UtilityTeam` reads it. It reads the fight's STATE, because a rollout is cut at its horizon (Oracle.h) and the loot world goes on after a fight and keeps `t.won` from the first one (LootLab.h). At a fight's end it is the world's verdict (`t.won && !t.playerDied`) but for a last foe that falls on the very tick the clock runs out (the world: a timeout, TeamWon: won). That is a change of the acceptance's win, so the generator is `g2.3` and refuses every older table. `GenScore` / `kGenWin` (the acceptance's own score) are kept as they are. Retiring them for U is open.

`--utility v1` is the J before this round, byte for byte: `UtilityV1` is the old function verbatim, and naming v1 also turns `--kits v1` and `--protector-fights off` on unless they are named. Nothing new is printed under v1. Under team the mode string (`t2=`, HEADLINE, the baseline's #meta) carries `+utility=team`, `+kits=any` (with consumables on) and `+protect`.

Loot episodes (`LootLab.h EndFight`) charge each fight its OWN downs (the four counters are differenced per fight, as partyDowns already was).

### 25.2 Protector fights and the party gate

`GenProtects` (the class table's kShortLeash or kNearPlayer) moved to `Setup.h`, still the ONE reader. `--protector-fights on|off` (default on): a protector's natural fight (`RandomFight`) always has another follower (a T1 mate from a stream of its own when the party draw gave none, so every draw of the fight's stream is main's) and every second foe opens on an ally (the other followers first, then the player) for 8 s (`FightSpec::onAllies`). A non-protector's natural fight is main's, draw for draw (a unit row). The headline scenarios are unchanged.

THE PARTY GATE (`tune_driver.py PARTY_GATE`, `PARTY_WIN`, `party_rows`): under `--utility team` every objective seed also prints `PARTY <seed> <allyDn/f> <pdead/f> <teamWin/f> <fights>`. The driver caches all three with J, and `judge` adds per gated cell and config a row `steps.party`. As FIXED (review F2 of cd978c55, marth 11-30 "Only when nothing better"): a value that raises the player's deaths per fight beyond noise (2 se, 2.5 over many cells) and beyond its floor (0.01 per fight) is ALWAYS refused; a value that raises the other followers' downs beyond noise and floor (0.02 per fight) is refused ONLY when the team's win rate did not rise beyond noise AND the player's deaths did not fall beyond noise; the win rate itself never refuses. A rule, not a knob. No PARTY values (v1, an older binary) = no party rows, except under `--followup`, where a judged run without them stops the driver (never a silently-off gate).

### 25.3 Any-class kits and what the potions do (`Setup.h KitDraws`, `World.h Drink / Regen`, `--kits any|v1`)

Every class may carry every BuffKind that `Generate.cpp DrinkBuff` reads: the five resists, FortifyHealth / Stamina / Magicka / Skill / Attack, Regenerate Health / Stamina / Magicka, Invisibility. Not WaterBreathing or the cures. IAUS's own `useful` filter decides (a Knight with a magicka potion must learn to leave it). ONE table `KitDraws` (rows: kind, three magnitude tiers, duration, baseCost. Knobs `kit.share` 0.6, `kit.countLo` 1, `kit.countHi` 2, `kit.resists` 2 of 5, a range check at load). FortifySkill names one skill line drawn evenly from `kKitSkills` (one-handed, two-handed, archery, the five schools, sneak). The resist, fortify-pool and fortify-skill rows keep the v1 numbers. FortifyAttack, the regenerations and invisibility are MODEL rows (Setup.h comment). The draw has its own stream (seed x slot), so `--consumables off` is main's kit draw for draw and `--kits v1` is main's draw verbatim (`FillConsumablesV1`).

What a drunk potion does (all new effects only under `--kits any`):
- Regenerate Health / Magicka / Stamina: the pool's OWN regeneration rate x (1 + magnitude / 100) for the duration (effect 8, the engine's HealRateMult / MagickaRateMult / StaminaRateMult). The note said "a per-second restore as potDur does", which is a Restore potion's effect, not a Regenerate one's: the rate multiplier is what the engine does, so the tune learns what they are really worth (small in a fight, since combat regeneration is slow).
- Invisibility: `Body::invisUntil`. No foe group has him (`GroupHas` / `GroupDetects` false), a foe on him drops him at its next target pass, a sneaker's group record loses him at once (as the H10 cloak), his sneak attack applies. His next attack (swing, power, bash, shot) or cast ends it, as the engine dispels it. For a body outside the stealth model (not a sneak class) the foes have him again the moment it ends (there is no detection record to search with). IAUS only drinks it while sneaking anyway.
- FortifySkill now works on its OWN line: one- or two-handed blows (by the weapon in hand), archery shots, a school's spell cost less by its percent (release and stream beats), sneak skill points in the detection formula. Under v1 it still raises every weapon's damage, as main did.

A SIM BUG FOUND: a drink's action code was 10 + kind for a buff potion and 20 + family for a food, so from RegenHealth (kind 10) on a buff potion was eaten as a FOOD (and read `restoreFood` past its three rows). Main's kits never held those kinds, so nothing it measured moves. The food code is now `World.h kFoodAct` = 40.

### 25.4 The driver (`tune_driver.py --followup`) and the cost

`--followup` sets `--stages FOLLOWUP_STAGES` (unless `--stages` is given) and, fix round (review F1 of cd978c55), the built-in world's own potion-worth table `<out>/potworth-builtin.txt`: prep measures it like a list's, with the round's wrapper (the stamp keys on the wrapper, so the binary and the flags), because `PotionWorth.h` is in the old U's units (24.7 item 3). Every built-in run then reads it (`--potion-worth`); a run before prep stops; `--builtin-worth` is refused under `--followup`. The stages: prep, rejudge, classes, edge, follow, spells, worth, joint, gap, globals, consts, floor, rating, recalib, loot, summary (logistics is left out: the loot world's own objective, not U), and adds `--utility team --kits any --protector-fights on --consumables on` to `--sim-flags` (a contrary one in `--sim-flags` is refused). The binary's identity is in every cache key, so nothing comes from the old round's cache. A start, as the running round was started (NOT run here):

`python3 tools/iaus_sim/live/run_round.py --out <dir> --priority idle --label "follow-up: U in marth's order, any-class kits" -- --followup --cells 15 --worlds builtin,LoreRim,Tuxborn,Vanilla --loot-places Tuxborn --jobs 16`

THE COST, measured on a small sample (`_tuning/followup/cost3.sh`, 2026-11-30, cores 0-7 at nice 19 while the T1/T2 round ran at idle, and the two arms of a pair ran side by side, so both saw the same load). The round's two kinds of run, main's binary against the follow-up default (team, any kits, protector fights, consumables on, the v4 train places, field books):

| run | knight | healer | archer | mage | all |
|---|---|---|---|---|---|
| J run (`--fights 48`, 24 seeds), main / follow-up, s | 12.1 / 12.3 | 21.8 / 21.5 | 10.1 / 10.0 | 4.4 / 4.2 | 48.4 / 48.1 (0.99) |
| gap oracle run (`--class-oracle 4 --gap-scenarios 1`, the cuts, 2 seeds), s | 499 / 477 | 1364 / 809 | 125 / 108 | 465 / 715 | 2453 / 2110 (0.86) |

The J runs cost the same. The oracle runs are 0.86 of main's over the four classes, but per class they spread from 0.59 (healer) to 1.54 (mage: the any-class kit gives a mage potions to race that he never had) on two seeds, so that is noise around 1, not a saving to plan on. ESTIMATE: the T1/T2 round's 105 h (24.7 item 3) x (0.6 gap and oracle stages x 0.86 + 0.4 the rest x 0.99) = about 96 h, with the per-class spread read as 85 to 120 h. Plan for 4 to 5 days wall at idle priority on the same 16 jobs. Nothing is served from the old round's cache (a new binary), and the round's own reuse between stages is as before.

### 25.5 Proof

On the code of `d86012fe` (the C++ is unchanged since, later commits are docs, the driver and run.sh), binary built from the worktree, main built from `7ac7c3ad` (`simbase`), logs in `_tuning/followup/proof/`:

- `--util-test` 36 rows / 0 failed (the order clauses, the refusals, the knobs, TeamWon on states, the kits, the potion effects, the protector fights), `--mode-unit` 23 / 0, `test_mode_accept.py` 67 rows / 0 and 50 mutants / 0 survived, `test_tune_driver.py` 84 / 0 (four new: the party gate and `--followup`), `envs/make_fixtures.py --check` ok.
- 27 C++ mutants (`_tuning/followup/mutants.sh`, -O0, sim.cpp and RealClasses.cpp rebuilt), every one caught by a row: the self term dropped, self and ally swapped, a dead player's U passing a win, the flat win term dropped, the order check without (c), a death counted once, TeamWon without the player or the late groups, GenWon back on the end flags, a class gate back in the kit, all five resists, `--kits v1` lost, one skill line, water breathing drawn, regeneration dropped / never ending / under v1, invisibility not ended by an attack / not hiding him / not losing the sneaker's record, the food code back at 20, a skill potion on every weapon, no school discount, protector fights off / with no foe on an ally / for every class, the protector reader without the healers.
- `--utility v1` against main, byte for byte, at 1 and 8 threads: baselines on v2, v3, v4 (beta1), v4 with consumables on, the point, pinned and strict roads, the tune's J run shape with consumables on (knight, healer), the oracle's order race (108 lines), `--mode-test`, a loot report.
- team (the default) at 1 and 8 threads: the v4 consumables baseline, the J run with its PARTY lines, `--mode-calib` 1 = 4, `--mode-accept` 1 = 8 (231 lines), `--mode-test --mode-source gen`. It differs from v1, as it must.
- `--spot-test` 69 scenarios, 138 checks, 0 failed. `tools/iaus_harness/run.sh` 0 failed. CLI-CHECKS PASS (`proof/cli3.log`, on the final run.sh). The checks that pin an old J, a committed baseline or the old headline text now run with `--utility v1` (they are main's numbers), the headline-road checks expect the new tags, and one new check covers the follow-up switches and refusals.
- No native file changed, so no MSVC build.

### 25.6 Open, and for marth

- The U weights cannot be searched by maximising U itself (the objective would tune its own scale). They are knobs so a ruling or a separate criterion can set them. The driver does not search them.
- The driver's potion gate (`card_potion_gate`: "non-restore potions, % of action time (emergency only)", may not rise) predates the any-potion ruling. Both sides of every comparison carry the new kits, so it only refuses a value that makes him drink MORE buff potions than his start table, but its "emergency only" reading may be at odds with "the options are weighed". Not changed here. DECIDED, marth 11-30 (verbatim): "Depends on number in stock. A high volume loosens to a cap." Built in the fix round (25.7, the gate) and in game (25.8, the lever).
- The party gate's veto on the other followers' downs (review F2 of cd978c55). DECIDED, marth 11-30 (verbatim): "Only when nothing better". Built in the fix round (25.7): an ally-downs rise is refused only when the team's win rate did not rise and the player's deaths did not fall, each beyond noise; a rise in player deaths is always refused.
- The block and armor skill lines are not drawn: the lab has no block-skill or armor-skill model for a fortify potion to work on.
- `kGenWin` / `GenScore` (the acceptance's score) are not yet the same table as U.
- A datum from the cost sample (24 seeds of the J run, start tables, the PARTY lines): the player dies in 28 percent of the Knight's objective fights and 24 percent of the Mage's (healer 4, archer 3), the other followers go down 0.05 times a Knight fight. Most of the Knight's are his headline scenarios (foes on the player): with `--protector-fights off` it is the same 28 percent, so it is not this branch's fights. It is what the party gate now watches and what U's order now prices first.

### 25.7 The review's fix round (branch `fix/tune-followup`, 2026-11-30)

The review of `cd978c55` (`_agentlogs/mfo/review-tune-followup.md`) found nothing above SEV-3. Fixed here: F1, F2, F3 (both ruled by marth 11-30), F4 and F9. F5 to F8 are in `Docs/REVIEW-BACKLOG.md` "TUNE-FOLLOWUP". Host tools only, NO native change. The follow-up round is still NOT started.

- **F1, the built-in world's potion worth.** `--followup` names the round's own table `<out>/potworth-builtin.txt` (`followup_args`). Prep measures it with `measure_worth` (calib_seeds, the round's wrapper as `--bin`, so its stamp keys on the binary and the flags), as it already did for each list. Every built-in run reads it through `world_args`. `check_world` / `ident` stop a run that would come before prep, so no result is ever keyed on or measured with `PotionWorth.h` (the old U's units). A hand-named `--builtin-worth` is refused under `--followup`.
- **F2, the party gate (marth 11-30: "Only when nothing better").** `run_chunk` now caches `teamWin/f` from the PARTY line as well (tuple index 5, `PARTY_WIN`). `party_rows`: a rise in player deaths beyond noise and floor is always refused. A rise in the other followers' downs beyond noise and floor is refused only when the team's win rate did not rise beyond noise AND the player's deaths did not fall beyond noise. Under `--followup`, a judged run with no PARTY values stops the driver.
- **F3, the buff-potion gate by stock (marth 11-30: "Depends on number in stock. A high volume loosens to a cap.").** The sim counts each fight's buff potions in stock at the start for the subject (`World.h Tally::buffStock0`, set in `Setup.h BuildFight`). `sim.cpp Agg` bins his action time and his drink_buff time by that count (0 to 14, then 15 or more), and `--baseline` prints `bstk.<n>.f%`, `.act` and `.buff` ONLY under `--utility team` with `--consumables on`. So the v1 output and the consumables-off output are both byte-identical to before. There is ONE table, `tune_driver.py BUFF_STOCK`, and every value in it is a PLACEHOLDER: `low_cap` = BUFF_SHARE_CAP 1 %, `high_from` 10 potions (about the median any-class kit), `high_cap` 8 % of action time. It has ONE reader, `buff_stock_shares`, which `play_metrics` calls per seed to give `buffLo%` and `buffHi%`. `card_potion_gate` splits the old single row in two. In a LOW-stock fight he may only drink in an emergency and the share may not rise, which is today's rule. In a HIGH-stock fight the share may rise, and it is refused only when it rose and ends over `high_cap`. Without bins (v1, an older binary) the gate keeps the old single row. Under `--followup`, card runs without bins stop the driver. A datum from a Knight spot run (v4, team, consumables on, 40 fights): his start stock ran from 3 to 15 or more, with most fights at 7 to 12. His buff share was already 5.7 % of action time on his start table, well over the old 1 % cap. That is why the high-stock cap is sized like DRINK_SHARE_CAP.
- **F3, the in-game side (was OPEN; BUILT on `feat/buff-stock`, 25.8: marth chose to build it in game before the round).** In game, IAUS reads a buff potion's stock only as a gate: `Cons::Stock` is "count > 0" (`native/iaus/Catalogue.cpp:872`). It also reads it as a per-ITEM scarcity in the worth-the-gold rule: `ConsumableWorth.h CostShare`, where the cost share is divided by 1 + scarcityRate 0.5 x (that potion's count - 1), called from `Generate.cpp` `SetWorth` with `p.count`. That makes him more willing to drink a potion he carries many of, but only by easing the gold cost's veto. NOTHING reads his TOTAL buff stock, and no rule loosens his buff drinking with volume or caps it. So the gate the tune now applies (a high total stock may rise to a cap) has no matching lever in the policy the tune searches. The tune can reach a higher share only through per-item scarcity and the other considerations. Whether IAUS needs a stock-volume consideration is a native change (tier B by shape) for the coordinator and marth.
- **F4, a dead player under every living outcome.** `UtilityTeam`'s dead branch is now `deadCap x (removed - 2)` (from -2 deadCap to -deadCap), less the same potion charge a living fight's res term takes. Every living term is >= 0, so this is under every living outcome, won or lost. `UtilityOrderOk` adds `deadCap > 0`, and the refusal text names it. There is a new `--util-test` row with the worst living fight (nothing removed, the player at 1 %, everyone down, no magicka), checked at the defaults and at the extreme `--set` table (deadCap 39 = removed, every other term at 0 except winFlat 40 and selfUp 0.001). The refusal row covers deadCap 0. The old dead branch fails the new row (mutant build).
- **F9.** `sim.cpp Optimise` refuses any `util.*` or `kit.*` parameter, as `--regret-alt` does (CLI-CHECKS row extended).
- **Proof** (sim built from `85c9c00e`, the final C++. Later commits change only docs and one driver line, which keeps `bstk.*` out of `play_changes_natural`. Main is `simbase` from `7ac7c3ad`. Logs: `_tuning/followup-fix/proof/`):
  - `--util-test` 37 / 0. `--mode-unit` 23 / 0. `test_mode_accept.py` rows pass, 50 mutants / 0 survived. `test_tune_driver.py` 93 / 0, with 9 new rows; 11 driver mutants were all caught. Fixtures ok. Harness 0 failed. `--spot-test` 69 scenarios / 138 checks / 0 failed. CLI-CHECKS PASS.
  - `--utility v1` is byte for byte main at 1 and 8 threads on the v2 / v3 / v4 baselines, the v4 consumables baseline, the point / pinned / strict roads and mode-test. At 1 thread: the tune's J run shape with consumables on (knight, healer). At 8 threads: the same J shape (knight, mage). Also the oracle orders (108) and the loot report.
  - Team at 1 and 8 threads: the consumables baseline (with its bins), the J with PARTY lines, calib 1 = 4, accept 1 = 8 (231), mode-test gen.

### 25.8 The buff stock in game, and the driver's three rulings (branch `feat/buff-stock`, 2026-11-30)

> **SUPERSEDED IN PART by 25.8.1 (the fix round, same branch).** The TOTAL-stock ramp below (`buffStockFrom / Full / Need`, `BuffStockNeed`, `Kit::buffPotions`, `BuffStockOf`, `IsFightBuff`, the `high_from` gate) is REMOVED: marth ruled the rule PER BUFF TYPE. Sections 3 to 5 (G1, F7, G2) stand.

marth's rulings, 11-30 (verbatim): the buff-potion gate "Depends on number in stock. A high volume loosens to a cap." (he chose to build it IN GAME before the round, so the tune searches a lever the game has); review G1, the player-deaths veto: "Noise only, no floor"; review F7, the driver's fixed J thresholds: "Rescale to new range". G2 (review of `c7da0250`) fixed with them. The follow-up round is still NOT started.

**1. The in-game rule (native, tier B by shape; NO co-save, ABI, address id, hook seat, INI or ESP change).** 25.7 found that IAUS read a buff potion's stock only as "has one" (`Cons::Stock`) and as a per-ITEM scarcity in the worth-the-gold rule, so the tune's stock gate had no lever in the policy it searches. Now:
- ONE table: three rows of the potion table `WorthTable` (`iaus/ConsumableWorth.h`, so `potions.txt` `worth.buffStock*` in game, `--set worth.buffStock*` in the sim): `buffStockFrom` 10 potions, `buffStockFull` 15, `buffStockNeed` 0.5. PLACEHOLDERS.
- ONE rule, `BuffStockNeed(stock, table)`: the NEED a stock lends a buff kind. 0 under `buffStockFrom` (today's emergency rule, exactly). From there `buffStockNeed x (stock - from + 1) / (full - from + 1)`, held at `buffStockNeed` from `buffStockFull` on (the cap). `Generate.cpp`'s buff-potion block lifts each kind's need (the fight's pressure for a fortify or resist, the resource for a regen; mixed items as before) to at least that before the worth-the-gold rule prices it, so a well-stocked follower also drinks a buff that would only HELP. It never lowers a need, and every other gate stays: the kind must be useful to him, a resist must answer an incoming element (`buff_threat`), the worth floor, the kind not already live, the hard cooldown. Invisibility has no need (n/a) and is untouched.
- ONE reader of "his buff stock": `Snapshot.h BuffStockOf(Kit)` over the new `Kit::buffPotions`: the POTIONS he carries (not food) that hold at least one kind a fight drinks for (`PotionBuff.h IsFightBuff`: resist, fortify, regen, invisibility; not water breathing or the cures), each potion ONCE however many kinds it holds. `Kit::buff[i].count` counts a mixed potion once per kind, so a sum of those is NOT the stock. In game it is counted on the MAIN thread inside the SpellBook measure (`SpellBook.cpp NoteConsumable`, the same pass that fills `Kit::buff`) and read by the worker from the published book: no new engine read and no new thread crossing. The sim fills it in `Setup.h FillConsumables` (both kits) and lowers it on a drink (`Policy.h`); `World.h Tally::buffStock0` (the bins the gate reads) now reads `BuffStockOf` too.
- THE MAPPING to the tune's gate. The driver's `BUFF_STOCK` is about an OUTCOME (a share of his action time); the game needs a per-DECISION lever. So: `high_from` IS the game's `buffStockFrom` (the driver reads it from the header, `native_default`; the search leaves it alone, `WORTH_NOT_SEARCHED`, because it is the line the gate bins by); `high_cap` 8 % stays the gate's bound on what the lever does; the lever itself is `buffStockNeed` (the cap on the decision) and `buffStockFull` (how fast the stock reaches it), both in `WORTH_KNOBS` with the other potion knobs, so the worth stage searches them and the card / potion gate refuses a value whose high-stock fights spend more than 8 % of his action time on buffs, or whose low-stock share rose at all.
- Logs: the `[spellbook]` signature prints `buff-potions ... stock=N`; the `[iaus] buff-potion` line prints `(buff stock N)`. Rows: harness batch 14 "buff stock" (12 rows: the shape, the off switch, the knob ranges, the reader, a fortify against a mudcrab NOT offered one under From and offered at Full, a hard fight unchanged at any stock). DEV self-test `buffpotion.stock_loosens` (20 Potions of Resist Fire through the real SpellBook measure; the worth against a weak fire foe at his stock above the worth at stock 0, and equal with the rule off).

**2. The sim mirror.** The sim compiles `native/iaus`, so its policy IS the rule; nothing is duplicated. ON under `--utility team` (the default), OFF under `--utility v1`: `sim.cpp` sets `worth.buffStockNeed` 0 when `--utility v1` is named, before `--set` (so a `--set worth.buffStockNeed` still names it). `--util-test` adds a row: the stock reader agrees with the kit (any and v1 kits, 300 seeds each).

**3. G1.** `PARTY_GATE` pdead floor 0: a rise in player deaths per fight beyond noise (2 se, 2.5 se over many cells) is refused, however small. The ally-downs floor (0.02 per fight) stays.

**4. F7.** `worse()`'s floor (0.05 J) and the 31.11 bands (`band`: 0.5 J, 0.25 for the TIGHT classes) are multiplied by `U_SCALE` = the team U's living range over v1's: the sum of `Oracle.h UtilityWeights`' living terms (removed, winFlat, winTime, playerHp, selfUp, allyUp, partyHp, res; parsed from the header, then any `--set util.*` in `--sim-flags`) over `V1_U_MAX` 100 (UtilityV1's own terms). 1.4 at the defaults. Under `--utility v1` it is 1 (unchanged). A run with no `--utility` is team (the sim's default) and scales. The se-based terms need nothing (se is in J's units).

**5. G2.** Under `--followup`, `check_world("builtin")` outside prep also requires the table's `.inputs` stamp to name `bin:sha(A.bin)` (the round's wrapper: the binary and the flags), else the driver stops and says to rerun prep (`worth_stamp_names_bin`). Prep itself measures it first.

**6. A spot: the buff share by start stock moves when the threshold moves** (`_tuning/buffstock/spot/`, v4, team, consumables on, knight / mage / archer, seed 3, 16 fights a scenario; the % of his action time on buff potions, by the buff potions he started the fight with; `off` = `--set worth.buffStockNeed=0`, i.e. today's rule; `from6` = `buffStockFrom 6, buffStockFull 11`, `from3` = `3, 8`):

| class | start stock | off | from 10 (default) | from 6 | from 3 |
|---|---|---|---|---|---|
| knight | 3-5 | 3.69 | 3.69 | 3.69 | 3.67 |
| knight | 6-9 | 4.11 | 4.11 | 4.15 | 4.26 |
| knight | 10-14 | 4.51 | 4.61 | 4.94 | 5.07 |
| knight | 15+ | 5.47 | 6.11 | 7.00 | 7.00 |
| mage | 6-9 | 0.21 | 0.21 | 0.32 | 0.52 |
| mage | 10-14 | 0.31 | 0.37 | 0.69 | 0.70 |
| mage | 15+ | 0.19 | 0.93 | 0.93 | 0.93 |
| all three | 3-5 | 1.72 | 1.72 | 1.71 | 1.71 |
| all three | 6-9 | 2.84 | 2.85 | 2.90 | 3.04 |
| all three | 10-14 | 2.97 | 3.04 | 3.30 | 3.34 |
| all three | 15+ | 4.92 | 5.36 | 5.58 | 5.58 |

A bin under the threshold keeps today's share (the small moves under it, 0.01 to 0.02 points, are his party mates: their own stock is drawn apart from his and loosens on its own); at and over the threshold the share rises, and the most at the full stock. The archer barely moves (his `useful` filter already lets most kinds through on a bow, so his needs were already high). The numbers are what the defaults do, not a tuning: the worth stage searches `buffStockNeed` and `buffStockFull`.

**7. Proof** (sim built from `797662b3`, the final code; later commits are docs only. Main = `simbase` built from `182835a6`. Logs: `_tuning/buffstock/proof/`):
- `--util-test` 38 / 0 (the new stock row). `--mode-unit` 23 / 0. `test_mode_accept.py` 67 rows / 0, 50 mutants / 0 survived. `test_tune_driver.py` 97 / 0 (4 new: player deaths without a floor, the built-in worth stamp, U_SCALE, the stock split from the header; the worth-knob parity test now also checks every searched worth knob starts from the header's value). Fixtures ok. Harness 0 failed (12 new "buff stock" rows). `--spot-test` 69 scenarios / 138 checks / 0 failed. CLI-CHECKS PASS.
- `--utility v1` against main `--utility v1`, byte for byte, at 1 and 8 threads: baselines v2 / v3 / v4, v4 with consumables on, the point / pinned / strict roads, `--mode-test`; the J run shape with consumables on at 1 thread (knight, healer) and 8 threads (knight, mage); the oracle's order race (108); the loot report.
- Team: the consumables baseline 1 = 8, the J with PARTY lines 1 = 8, calib 1 = 4, accept 1 = 8 (231), mode-test gen 1 = 8. Team with the rule OFF (`--set worth.buffStockNeed=0`) is main's team byte for byte at 1 and 8 threads: the rule is the only behaviour change.
- Mutants: C++ (harness): the stock need REPLACING the need (so it can lower it), the rule never applied, no cap: each caught; "applies from one under From" is equivalent (the formula is 0 there). Python: the player-deaths floor back, worse / band unscaled, a hard-coded 1.4, v1 scaled, deadCap counted as a living term, the G2 check removed, any stamp accepted: each caught; a hard-coded `high_from` 10 is equivalent while the header says 10.
- Native: local MSVC build (msvc-wine) green, release and DEV self-test configurations, on the final SHA; GitHub CI on the branch.

#### 25.8.1 Fix round: the rule per buff type (marth 11-30), review F1 / F3 / F4

marth's rulings, 11-30 (verbatim): "above 3 of one type unlocks that type, useful types are looted and bought"; his pick for what counts: "Fight buffs useful to his class"; and "Aiming for 10-20 loosely, they'll always loot them if available, only buy them if under 10". They replace the total-stock ramp of 25.8 (review F2's "gate-opener, not a cap" went with it).

**1. The rule.** A TYPE is a `BuffKind`, and Fortify Skill per skill line. His stock of a type counts POTIONS only, each potion once per type (`PotionBuff.h BuffTypeStock`, `Kit::buffTypes`). A type useful to his class that he holds MORE than 3 of is UNLOCKED: `Generate.cpp` gives its candidate need 1, so the worth-the-gold gate opens at any price, and he drinks it whenever the other gates say it is useful (the fight's useful switch, buff_threat, already_active). At 3 or fewer it is today's emergency rule exactly. So the last 3 are his reserve. Table: `WorthTable` "BUFF TYPES": `buffTypeReserve` 3, `buffTypeBuyBelow` 10, `buffTypeAim` 20 (marth's rulings: not placeholders, never searched) and `buffTypeRule` (the switch, 0 under `--utility v1`).

**2. Useful to his class (review F1).** ONE judgement, `PotionBuff.h BuffUseful(kind, skill, roles)`: every resist, fortify / regen health: all; stamina and attack kinds: a weapon user; magicka kinds: a caster; Fortify Skill by line: the melee lines to a melee user, archery to a ranged one, the schools to a caster, SNEAK to a class that sneaks, pickpocket, lockpicking, smithing, alchemy, speech, enchanting: never; invisibility: a class that sneaks. IAUS feeds it from the class reader it already has (`ClassGate`, `Snapshot.h BuffRolesOf`: class weapon set, casting class, sneak / dark class); the loot scorer feeds it from its own role read (`LootInv`). No class logic was added to MFO.dll: both role reads existed. Because the stock is per type, 12 Fortify Smithing and 1 Resist Fire no longer loosen the resist (a harness row pins it).

**3. Loot and buy.** LOOT: the existing IAUS loot road (`iaus/LootNeed.h`) had a per-kind filter (`BuffTarget`); it now calls `BuffUseful`, and `BuffCarryNeed` wants a useful POTION type up to the loose aim 20 (`BuffLootAim`, read live from `DefaultTuning().worth` on the worker in `ReadLootInv`). Under the aim a useful potion scores at least needBase x buffScale (0.52 at the placeholders, over the take threshold 0.5), so he takes it whenever one is there; carry room, the theft gate and the crime pre-checks are unchanged. BUY: no road buys buff potions (`TradeBridge.h NeedCat` supply kinds are the three restore families, arrows, bolts and food; vendor stock evidence and the potion cap are per those kinds). Buying under 10 needs a new mechanism and is NOT built here (the report gives its shape); `buffTypeBuyBelow` is read by nothing yet.

**4. The sim and the tune's gate.** The sim compiles the rule. Its kits fill `Kit::buffTypes` through `BuffTypeStock::Note` (the counts `KitDraws` drew) and the drink lowers it. Every buff drink is classified by the same `Snapshot.h BuffTypeOpen` at the moment he drinks: `Tally::buffOpenSec`, printed as `btype.act / lo / hi` only under team with consumables on AND the rule on, so a rule-off run prints main's lines. `tune_driver.py BUFF_STOCK` now grades drinks of a LOCKED type (may not rise, low_cap) and of an UNLOCKED type (may rise to high_cap 8 %, a placeholder); its `reserve` is read from the header for the labels. The four rows are in `WORTH_NOT_SEARCHED`. CAUTION: the default `KitDraws` draws 1 to 2 potions of a kind, so NO type ever unlocks in a default sim run; a round meant to see the rule needs `--set kit.countHi=` above 3 (an open choice for the coordinator / marth).

**5. A spot: drinking unlocks at 4 of a type** (`_tuning/buffstock/spot2/run.sh`: v4, team, consumables on, seed 3, 16 fights a bracket; every drawn kind at exactly N potions, `kit.countLo = kit.countHi = N`; % of his action time on buff potions, split locked / unlocked; balanced bracket):

| class | N=2 | N=3 | N=4 | N=5 | N=8 | N=4 rule off | N=8 rule off | default kits |
|---|---|---|---|---|---|---|---|---|
| knight | 4.57 / 0 | 4.57 / 0 | 0 / 4.91 | 0 / 4.91 | 0 / 4.91 | 4.57 | 4.57 | 4.54 / 0 |
| mage | 0.32 / 0 | 0.32 / 0 | 0 / 0.64 | 0 / 0.64 | 0 / 0.64 | 0.32 | 0.32 | 0.28 / 0 |
| archer | 6.44 / 0 | 6.44 / 0 | 0 / 6.45 | 0 / 6.45 | 0 / 6.45 | 6.44 | 6.44 | 6.44 / 0 |
| thief | 9.11 / 0 | 9.11 / 0 | 0.67 / 8.39 | 0 / 9.06 | 0 / 9.06 | 9.11 | 9.11 | 8.14 / 0 |

(locked / unlocked). At 3 of every type nothing is unlocked and the share is today's; at 4 every drink is of an unlocked type and the share rises where today's rule was holding him back (knight 4.57 to 4.91, mage 0.32 to 0.64); the archer's `useful` filter already let most kinds through. The thief's locked share at N=4 is a second drink of a type he had just taken down to 3. Rule off at 4 or 8 = N=3's numbers.


#### 25.8.2 Fix round 2: one roles reader, Fortify Skill per line, stealing, the weight cap, the sim's loot (review 2 of bdad70d2, N1-N9)

marth's rulings, 11-30 (verbatim): "With current rules (never steal if get caught, making getting caught impossible) stealing has the same rules as looting"; "Cap potion weight to a reasonable percentage of carry weight, and implement a similar system to arrows where the most useful potions have priority"; and, for the follow-up round's kits, "Mixed stock".

**1. ONE roles reader (N1).** Before this round the IAUS unlock read his roles from `ClassGate` and the loot aim from the loot side's own read, and they disagreed (a Knight with a cast gambit looted 20 Fortify Magicka he could never unlock). Now both read ONE pick, `Snapshot.h BuffRolesFor(gate, loadout)`: with classes ON for him (the gate is `treeOn` and resolved) his CLASS decides, because marth's words are "useful to his class"; with classes OFF the gate restricts nothing by contract (marth Q63), so it says nothing about him, and his LOADOUT decides (the loot side's old read: `ComputeWeaponRoles`, `IsCasterFollower`, an act.sneak row; `logistics/LootNeed.cpp LoadoutRoles`). The game fills `Snapshot::buffRoles` through `Logistics::BuffRolesFor` (`iaus/Candidates.cpp Build`, only while he carries a buff item) and `LootInv::buffRoles` in `ReadLootInv`; `BuffTarget` / `BuffAimTarget` / `BuffTypeOpen` read only those.

**2. Fortify Skill per line (N2).** `Kit::buff[FortifySkill]` held ONE best potion over every line, so 20 Fortify One-Handed and 1 stronger Fortify Smithing offered only the smithing one (never useful). `Kit::skillBuff` (`PotionBuff.h BuffSkillStock`) keeps the best potion and the count per line, filled beside `buff` (`SpellBook.cpp NoteConsumable`), and `Generate.cpp BuffPotions` makes one candidate per line, at the kind's place (a kit with one line generates exactly what it did). `Snapshot.h KitBuffOf` finds a candidate's own record (the pick log, the sim's drink).

**3. Stealing follows looting for a useful buff type (N3, marth's ruling).** `LootVerdict::buffAim` marks a verdict whose need is a useful type's loot aim; `ScoreStealNeed` then takes exactly when looting would (the same need, the same count, no risk term, no `stealNeedMin`), and `IausLootPlan` arms the steal road on it. Any other need keeps the steal rule. The witness check, `TheftGate` and every crime pre-check are untouched and still decide the real take.

**4. The buff-potion weight cap (N7, marth's ruling).** The arrow road (`logistics/SwapUp.cpp SwapUpAmmoTakeSet`): a bound on what he carries, the best taken first, and a stack that would land past the bound is not taken; obsolete held arrows are sold at the next vendor. The potion twin: `WorthTable::buffTypeWeightShare` 0.15 (PLACEHOLDER, not searched: no fight reads it) of his carry weight is the most his buff potions may weigh for the AIM to take more (`ConsumableWorth.h BuffWeightCap`, `LootInv::buffWeight / buffWeightCap`, `LootNeed.h BuffAimRoom`): the aim's count is bounded by what fits, and over the cap the aim drops out (the table's small carry targets, today's rule, still stand). Priority is the loot score itself (no second judgement: `BuffUseful` over the one roles reader, then the shortfall of the type), and one visit takes the best first (`LootConsumablesNeed` sorts by it and re-judges after each take). NOT BUILT (STOP shape): the arrow road's SELL half. Nothing he holds is shed: there is no ALCH sell road (`LootTuning::consumableSellRoad`, review F2 of the loot round), so over-cap low-priority potions stay until drunk.

**5. The sim sees the rule (N4).** The sim's loot arm fills the per-type stock, the aim (`BuffLootAim(Tune().t.worth)`, 0 under `--utility v1`), the weight cap and the roles (`Logistics.h FillBuffTypes`, `Loot.h InvOf`), so the loot search tunes against the rule. The fight side fills `Snapshot::buffRoles` (`Policy.h SimBuffRoles`), `Kit::skillBuff`, and classifies the drink split with the deciding policy's tuning (N8). The follow-up round's kits are mixed stock: `tune_driver.py FOLLOWUP_SETS` adds `--set kit.countLo=1 --set kit.countHi=20` (drawn per type), and the driver refuses `--followup` when no fight of a card run held an unlocked type at its start (`btype.open%`, `World.h Tally::typeOpen0`), so the type gate is never graded vacuously.

**6. Small.** N5: the switch's wording (rule off = no unlock, no aim, no cap; the usefulness filter on the loot's carry targets is not part of it). N6: the in-fight Stealth case is Sneak only (`BaseSkillAv == 15`), like `BuffUseful`. N9: `Docs/REVIEW-BACKLOG.md`.

**7. Proof.** See the branch report (`_agentlogs/mfo/buff-stock.md` FIX ROUND 2): harness rows `buff roles (N1)`, `buff types (N2)`, `buff (N6)`, `steal (N3)`, `weight cap (N7)`; sim `--util-test` rows for the per-line kit and the 1..20 kits; driver tests for `FOLLOWUP_SETS` and the vacuous-gate refusal; `--utility v1` byte-identical with main 182835a6 at 1 and 8 threads; team with the rule off = main's team.

#### 25.8.3 Steal follows loot and the ranked keep (branch `feat/steal-loot-targets`, 2026-11-30; marth's 11-30 rulings on review 3 R1 / R3)

marth, verbatim: "With current rules (never steal if get caught, making getting caught impossible) stealing has the same rules as looting"; "stealing will acquire any items set as looting targets through stealing, alongside the regular looting, preferred over buying in most cases. This will include pickpocketing as well in the future"; on the weight cap he picked "Rank + sell displaced": "Rank types by usefulness like arrows, take a better type at the cap, and sell the displaced potions at a vendor".

- **Steal follows loot (sim mirror).** `Loot.h StealWants`: a Thief's owned loose item is stolen iff a loot kind of his plan (`Plan`'s free-loot kinds he may steal: `iaus/LootNeed.h MayStealKind` at `FState::stealTier`, his sim class tier, so coin / valuables / jewellery only at T3+ (fix round, marth 11-30)) takes it by its own pick (`Picks`, unweighed like the game's loose scan). The game: `LootScan.cpp`'s loose switch is the lambda `looseFor`, the IAUS steal scan runs it for every followed category (`IausStealLootCats`). `Rules::stealLoot` (`--loot-rule stealLoot=0`) is the builds before it (`ScoreStealNeed`: potions / lockpicks / soul gems, need - risk >= stealNeedMin); the four `loot.steal*` knobs are read only by that arm now.
- **The ranked keep (sim mirror).** `Logistics.h FillBuffTypes` builds `LootInv::buffHeld` (`BuffHeldAdd` per buff potion stack, `FillBuffRanks`, `BuffHeldFinish`); `Loot.h InvOf` re-finishes it after the roles change (a sneak class ranks invisibility). The aim takes what lands inside the kept set (`BuffAimRoomRanked`); the sim has no potion sell road, so obsolete potions stay in his pack (the game sells them, `Economy.cpp`). New WorthTable rows `worth.buffRank*` (7, placeholders, in `WORTH_NOT_SEARCHED`: loot side, no fight reads them). Off under `--utility v1` and with `worth.buffTypeRule=0` (no cap = unbounded room, nothing obsolete).
- **Not built (STOP): steal before buy.** The buy planner (`Economy.cpp` BUY NEEDS -> `TradeBridge::PlanBuy`, the errand's `ErrandTrip` partition) has no record of a known, undetectable steal candidate to prefer; that needs a new session-only mechanism (see the branch report).
- **Proof** (sim at `de6c3502`, main = `c4dbde37`, logs `_tuning/steal/proof`): util 40/0, unit 23/0, judge 67 rows + 50 mutants/0, driver 98 OK, fixtures, loot tests 24/0, spots 69/138/0, harness 0 failed; `--utility v1` == main at 1 + 8 threads (v2 / v3 / v4, consumables, the three roads, J knight / healer, orders 108, mode-test); v1 LOOT == main with `--loot-rule stealLoot=0` (the new steal rule is the only loot change: thief + knight seed 3 J 125.19 -> 124.16, a SMALL loss on one seed, not searched); team fights == main team at 1 + 8 (the ranked keep is loot side only), team with `worth.buffTypeRule=0` == main's rule-off at 1 + 8, team loot rule-off + old steal == main team. The live-tools CLI row failed once in the proof run and passed standalone and on the re-run (tools/iaus_sim/live untouched).

## 26. The tune driver's cost cuts (sim-plan-1130 S1a, branch `feat/sim-s1a`, 2026-12-01)

Driver and tests only (`tools/iaus_sim/tune_driver.py`, the NEW `tools/iaus_sim/store.py`, `test_tune_driver.py`, `live/`). No C++: a round's numbers are the simulator's, unchanged. The plan is `_agentlogs/mfo/sim-plan-1130.md` S1a; the work log is `_agentlogs/mfo/s1a-driver.md`.

### 26.1 Dashboard renders are bounded (item 1)

`Emitter` (`tune_driver.py`, `EMIT_MAX` 4): at most 4 renders wait; a new one replaces the OLDEST waiting (the dashboard wants the latest sweep, not every sweep). The `emit:` mark is written when a render FINISHES, not when it is submitted. At the end the waiting renders are dropped (`finish_emits` logs how many) and DONE never waits on one. `--emit-redo` renders again the sweeps whose render was dropped or failed. Test rows: `EmitBound`.

### 26.2 The result store (item 2)

`store.py`: ONE SQLite file per machine (WAL, `synchronous=NORMAL`, one transaction per finished job), default `<parent of --out>/store/results.sqlite` (`--store`, or `$MFO_TUNE_STORE`), shared by every round. `CACHE` and `TEXT` are views on it (`RowView`, `TextView`): the driver holds no results in RAM. Keys are EXACTLY the driver's (`key_of` for a J row; `<kind>:<args>#<ident>` for a text run, with its file paths made path-free by `store.norm_text_key`, since the files' sha256 are already in `ident`). A round made before the store keeps its `<out>/cache.jsonl`: the driver imports it once (`store.py import <out>`, `store.py verify <out>` proves every row and text byte-equal). `--store-only` serves from the store and STOPS on any miss (a replay or an audit).

Proof (t1t2-1125, on a copy): import 1,200,748 rows + 36,347 texts in 34 s, 290 MB (the jsonl was 1.62 GB); `verify` 1,237,095 checked, 0 differ. The round's own driver arguments with `--stages joint,summary --store-only`: 126,720 seed runs, 100.0% served, 3.8 s wall, RSS 352 MB (main's driver on the jsonl: 2.17 GB). `summary.json` equal to main's driver on the same copy except `cache_stats` wall time, the out dir's path and `config.store`; the joint and ship blocks equal to the ORIGINAL round's.

### 26.3 Verified reuse across binaries (item 3)

A key still carries `bin:<sha16>`; reuse is an ALIAS layer, never a copy. Reuse is per SCOPE (review-s1a F2): the class cell, the world and the J config, `store.scope_of` = `<cell>@<world>/<cfg>` (text runs: config `g3`; card and metrics1: the built-in world), read by `store.parse_scope`; `tag_of_key` / `tag_of_text` tag every result with it. `behaviour_id(path, scope, level)` = sha256 of a fixed witness battery's stdout, played in that scope's world (`world_args`) and config (`CONFIGS`) (`REUSE`: the cell's J shape on seeds 1 to 4 at the shipped table and at `family.0=1.25`; the `oracle` level adds one natural gap fight with `--gap-dump --spell-regret`), recorded per (binary, scope, level) in the store. So a change that only shows on a list world (its spells, combat mods, potion worth) or under `off` / `shipped` gets its own id and never borrows the built-in world's verdict. Two binaries with an equal id for a scope share that scope's results through `Reuser`. Every reuse is CHECKED: the first 8 of each (binary, source, scope, level) pair (so at least 8 exact checks per world and config) and then a fixed 2% (`sample_every` 50) are re-run on the current binary and must be byte-equal; one mismatch POISONS the pair in the store and STOPS the run (never averaged: rows already served may have fed a decision; the resume measures that cell itself). A source path whose file no longer hashes to its sha (rebuilt in place) never vouches. `carry_over` carries an old summary only when every cell's behaviour id is equal (`same_behaviour`: every world of the old run, and every other scope the old binary measured the cell in). A store tagged before scopes (meta `tagver`) has its source counts recounted on open; its bare-class behaviour rows are never read again. `--no-reuse` turns it off.

The simulator's stdout carries one MEASURED column (DECISIONS `dec.us`, host time), so two runs of one binary differ there: `store.norm_output` (`TIMING_COLUMNS`) blanks it for the behaviour id and the reuse comparison only; the stored text is the run's own. Any byte-equality claim about a TEXT run therefore uses `norm_output` (J rows are byte-deterministic). Real-binary proof (`s1a-work/scripts/bid_proof.py`): main, main rebuilt in another directory, and a loot-only plant (`Loot.h` abandonDelay 45 -> 46): ids EQUAL on knight, warrior, mage, archer, healer (j) and knight, archer (oracle); a combat plant (`World.h` powerMult 1.55 -> 1.56): every id differs. Test rows: `VerifiedReuse`.

### 26.4 The gap sample rule (item 4; marth 11-30 on Q2, verbatim: "Yes, cap. But if its looking bad get a map seed refresh")

`GAP_SAMPLE` + `gap_settled` / `gap_looks_bad` / `gap_sample` (`stage_gap`, `follow_class`). First look 12 seeds, cap 48 SEEDS (`gap_max_seeds`). A gap seed is NOT one fight (review-s1a F6 corrected this line): `gap_cmd` passes `--class-oracle gap_nat` (4) and `--gap-scenarios gap_scen`, and `gap_parse` needs at least `gap_nat` fights per seed, so a seed is 4 natural fights plus one fight per named scenario of the class. The cap is 48 seeds, as on main and in the plan. A cell grows only while a READER of its sample is unsettled: (ii) the class-pooled top `gap_families` (a) families changed between the last two looks (at the first look: against its first half), (iii) under 2 fights; (i) the paired tuning change (`tune_reader`, ON: marth 12-01 "Keep it precise", so summary.md's change column is as precise as main's; it is a report no gate or search reads, and as a growth reader it grows the stage to 114-134% of main's seeds on 1125's own runs; `False` = decisions only, 64% or less). A cell that LOOKS BAD (a reader unsettled at the cap, or a per-fight gap sd over `bad_sd_u` 31 U, PLACEHOLDER, about p90 of 1125's cells) gets a MAP SEED REFRESH: marth 12-01 "Add fresh maps on top" (review-s1a F1): a fresh seed block (6501.., +100 each) of the first look's size is ADDED on top of the seeds already run, never replacing them (a cell unsettled at the cap ends with up to 48 + 12 = 60 seeds), at most `refreshes` 1 (PLACEHOLDER). `sample_seeds` is the one reader of a sample's seeds (gap_sample, follow_class, gap_search's re-measure; the cell records `seed_list`). Every reader reads ALL the seeds run, and the look after a refresh is compared with the look before it, so a fresh block never settles a cell on its own; growth counts every seed run toward the cap of 48. Each cell records its looks, refreshes (`block`, `seeds`, `after` = the sample size it was added to) and whether it settled; the log names the reader that kept it growing. The oracle inside each fight is untouched (unlimited tries). Measured on 1125's cached gap runs (before the 12-01 rulings): the old rule 1872 seed-cells, decision readers only 1200 or less (64%), with reader (i) 2136 to 2508 (114-134%); the added refresh blocks come on top of that. Test rows: `GapSampleRule`.

### 26.5 Order carried, never numbers (item 5)

`liveness` (`search_class`; `CARRY`): the classes stage's liveness screen (dead knobs, per-knob probe sensitivity) is written to the store by (class, behaviour id of `<class>@builtin/g3`, context). The context (`liveness_ctx`) hashes the base table, the probe seeds, `min_probe`, the built-in world's identity and every knob's definition as probed (name, template, first and last value: review-s1a F4). The same id and context, and a carry fed by NO row served from another binary (`fed_by`, review-s1a F3): the carried dead knobs are not probed again. Anything else (another id, another context, or a carry fed by reused rows): every carried dead knob is probed (`CARRY` sample 1.0, coordinator 12-01 on review-s1a F5). A POISONED reuse pair deletes the carry of its classes under both binaries' ids. Gates always measure on the current binary. Test rows: `OrderCarry`.

### 26.6 Text runs on the serve workers (item 6)

`text_run` sends every text run (card, metrics1, gap, gapi, floor, rating, logi, uses, lootrep, ...) to a persistent `sim --serve` worker like the J chunks (`run_worker`; `--no-worker` keeps the direct run), so the lists are parsed once per worker. A worker joins the child's stderr to stdout; `worker_stdout` drops the stderr lines a normal run writes (`STDERR_LINES`: today only `ENV SKIPPED`, written before any stdout). TO ADD a new non-fatal stderr line of a normal run: a row in `STDERR_LINES`, else it would be stored in the text. Proof (`s1a-work/scripts/worker_text_proof.py`, main's sim, the tune's flags): card, metrics1, gap builtin, gap LoreRim, gapi LoreRim, rating, floor-like all equal to the direct run under `norm_output`. Test rows: `TextOnWorkers`.

### 26.7 End to end, measured (2026-12-01, `s1a-work/scripts/smoke.sh`)

One `--smoke` round (knight and mage, builtin and LoreRim, `--sim-flags "--consumables on" --loot-places Tuxborn --jobs 8`, cores 0 to 7 at nice 10, another round sharing the host), three times in a row on one host:

| run | wall | RSS | note |
|---|---|---|---|
| main's driver (`10c9942c`), sim-main | 1:35:39 | 257 MB | the stages done at 39:50; DONE then waited on its 9 queued dashboard renders (one a 15-class oracle run) until the last one was killed by hand at 1:35:39 |
| S1a driver, sim-main, fresh store | 37:09 | 257 MB | DONE at once after the stages (1 waiting render dropped). Includes the behaviour-id witnesses of both wrappers (a once-per-binary cost: the joint stage's 438 s is mostly the 13 other cells of the pooled `beta1`) |
| S1a driver, sim-main REBUILT elsewhere (another sha), the same store | 18:12 | 257 MB | 6,556 rows and 82 texts served by verified reuse, 214 rows and 84 texts re-run and compared exactly, 0 poisoned; what remains is the new binary's witnesses and the oracle texts' re-checks |

Results: the S1a run and main's run agree on every stage but follow and gap (the gap sample rule: a cell settles at its first look, the knight's follow sample LOOKED BAD, per-fight sd 56 U, and got a map seed refresh) and the out dir's path; ship, open decisions and withheld are equal, and the automatic decisions differ only in the gap stage's report-only oracle ledger rows (38 against 37), which read the gap sample. The reuse run's `summary.json` equals the S1a run's on every stage (the out dir's path aside).

## 27. The live table, round manifests and the round's gates (class-agnostic plan slice CA-1, branch `feat/ca-1`, 2026-12-15)

Python and docs only (`tools/iaus_sim/live/table.py` NEW, `tune_driver.py`, `live/run_round.py`, `tools/iaus_sim/rounds/*.json` NEW, tests). No C++.
Plan: `Docs/research/2026-12/class-agnostic-rounds-plan.md` 2.1 and 4.1, adjusted by marth's rulings of 12-15 (plan section 8).

### 27.1 What the live table is (marth 12-15)

"every round is always against oracles unless that thing has no oracle. In the cases with no oracles most things will be pass fail. looting
for example, or a town run. If there are non pass fail, non oracle rounds being run. Measured against in those cases is against their own
tweaking, as those passes are to get improved weights. comparing old runs with different parameters nay not be valid."

The live table (`table.json`, `live/table.py`) is the RECORD of what ships and the BASE a round's delta is applied onto. It is never a gate.
Rows: one per knob, `file` from ONE reader (`file_of`: `<class>` / shared / potions / looting), the round that set it, its evidence; a
history entry per applied round with the rows it replaced. `sha` hashes the values only. `apply` takes a lock and REFUSES a delta measured
on another base (two rounds may run side by side, only one ships first). `drop` undoes the newest entry only. `remove` takes the rows of
named files out (a revalidation's failing cells), as a history entry. `write_files` writes every game file, headers from the shipped
folder, read back.

### 27.2 The anchor: one choke point

`--live <table>`: the round copies it to `<out>/live-base.json` once and reads only the copy. `wrapper_texts` appends the COMBAT values
(`--curve` per class row, one `--set` of every shared row a fight reads) after the round's switches. So the base arm of every comparison
(an empty table, no `--set`) IS the live table played in this round, a candidate given later overrides it, and the live table is in every
key (ident hashes the wrapper). Without `--live`, or with an empty table, the wrapper text is unchanged byte for byte.

CHECKED ON THE REAL BINARY (acceptance 4, sim built from main `88fa88d3`): `--print-classes` does NOT print a class row's values, so the
check is behavioural (`store.norm_output` of a 24-fight run, warrior + melee + mage, `--followup` switches): `--curve melee:family.0=3.1
--curve melee:family.0=1.9` equals `--curve melee:family.0=1.9` and differs from `=3.1`; `--set worth.ratioCap=4 --set worth.ratioCap=2`
and `--set worth.ratioCap=4,worth.ratioCap=2` equal `=2` and differ from `=4` and `=0.5`. The last value of a repeated switch stands.

LOOT-SIDE values (`loot.*` and the eight loot-side `worth.*` rows; ONE classifier `table.is_loot_side`, `LOOT_WORTH` = the rows
`WORTH_NOT_SEARCHED` says no fight reads) never enter the wrapper: `live_loot_args()` puts them BEFORE a command's own `--set` on the four
loot sites (`sim_cmd` `epi:` and `logi:`, `loot_report`, `loot_values`), and `key_of` adds `liveloot:<sha>` to the `epi:` / `logi:` keys.
A loot ship moves no combat key.

`knob_candidates` is the ONE place a shared knob's candidates are made (`shared_search`, `stage_worth`'s edge test): the start is the live
value (else the compiled default); with a live value the candidates are the tuple's plus the compiled default, less the current one.

### 27.3 The gates, per kind of round

- WITH AN ORACLE (worth, the tree-OFF rows, globals): the search is unchanged (its own base, this round). The joint now also runs
  `oracle_gate_check` under `--oracle-gate`: the whole table and its base on the class oracle's gap fights, seeds 7801.. (read by
  nothing else), every cell and world, the oracle run on EACH table; the score is the oracle gap (oracle U - IAUS U, paired per fight).
  RULE (fix round of 49baf7d5, marth 12-15 option 1): a CELL fails when its gap rose by at least `ORACLE_GATE_MIN_EFFECT` (=
  `ACCEPT_MIN_J`, 0.15 J, the search's own acceptance bar) AND Holm's step-down over the cells tested rejects "no rise" at family-wise
  `ORACLE_GATE_ALPHA` 0.05 (one-sided normal); the POOLED gap fails on any rise beyond noise (d > 2 se); fails closed on unpaired fights;
  the oracle's U shift is reported. The RATCHET: the gap itself on each table (`level`) goes into the round's history entry
  (`oracle_gap`), a record of the trend toward the oracle, never a gate. Every combat manifest sets the flag and `run_round.round_delta`
  refuses a combat value from a round without it (and a revalidation PASS without the oracle line; `live.identity` carries `:oracle-gate`).
  Cost: plan section 3 (ESTIMATE about 80 CPU h / 5 h wall per gated joint).
- WITHOUT AN ORACLE (loot; town later): pass / fail rows first (unchanged), the value against its own base in this round, and the GOLD FENCE
  (marth 12-15: "today's rate + fence"): the held-out value WITHOUT gold, read from the same report text (no new run, no new key), may not
  lose either (`stage_loot_episodes`, `heldout_value_no_gold`).
- NEVER against an older run: `carry_over` carries nothing from a summary of another live table or mode (`summary.json live.identity`).
- `--revalidate`: the wrapper carries no live value and `final_curves()` / `final_sets()` are the live table's, so the joint (with the
  oracle gate) grades the seed's tweaks against what they tweaked, in this round. Refused with any search stage. `ship_state` ships
  nothing and records `revalidate.verdict` and `failing_cells`. It is a record, not a baseline any later round reads numbers from.

### 27.4 Rounds

`tools/iaus_sim/rounds/<name>.json`: `revalidate`, `worth`, `loot`, `base-off` (the three tree-OFF cells: marth 12-15 "perfect IAUS for
players WITHOUT the classes add-on first"; replaces the plan's `t1-base`, the T1 class rows come with the class rounds), `globals`.
`base-off` and `globals` are `blocked` (CA-3; the globals stage's winners are not in `final_sets()`). `run_round.py --round <name>`:
refuses blocked and unmet `needs`, prints the gate, adds `--live`, and after the driver: `round_delta` -> `gen_class_files.plan()` when class
rows ship -> `table.apply` (which writes the game files under its lock). A smoke round never reaches the table (`--smoke-ok` is for the
tests). Each round its own `--out` (`table.check_copy`); `--decisions ask` and a summary with open decisions never ship. town.txt is its own
file kind (`table.FIXED_FILES`, `side_of` town): in the table as the record, never in the simulator, written back into its shipped text.

## 28. Baseline rewrite for fix/classless-flee (2026-12-15)

The flee no longer needs the class tree (`Disengage::FleeWanted`), so the tree-OFF cells (`melee-off`, `ranged-off`, `mage-off`) flee now. All three baselines were rewritten once (`baseline_builtin.txt`, `baseline_v3_builtin.txt`, `baseline_v4_builtin.txt`), `#meta` lines unchanged. Only `*-off|` lines moved, each with a flee/run metric moved too. One tree-ON line also moved, v4 `thief|balanced|sw/min` 21.2434 to 21.1361: main's own build writes 21.1361, so that line was already stale before this branch. Each baseline compares with `0 metric(s) changed` at 8 threads.

## 29. Sim batch T2: unfinished classes out of the sim, the class report's metrics and the shape gate (branch `feat/sim-batch-t2`, 2026-12-15)

Plan: `Docs/research/2026-12/sim-batch-t2-plan.md` (Fable). marth's rulings on its open questions (2026-12-15): the shape thresholds are gated now
with labelled placeholders and derived next; only the correctness rulings stay hard; item A (hold an untested control cast) is DROPPED
("What woudl a real human do? He would try it.").

### 29.1 Item C: a class that is not finished is not run

marth: "we will grey out any unfinished class and not run it in the sim until its ready".

- `SimClass::choosable` (`Setup.h`) is `Classes::Choosable` of the class's row (`RealClasses.cpp`, the game's own predicate: tier cap and Finished).
  The three tree-OFF base cells copy a T1 row and are always choosable. TO CHANGE which classes the sim runs: `Classes::Choosable`, nothing in the sim.
- `sim.cpp`: ONE test, `RunsAsCell(c)` = `c.choosable || g_unfinished`, and `ScenarioRuns` (the scenario's subject class through the same test).
  `--classes real` and no `--classes` run the classes that pass it: the class report, the rating-only table, the potion, damage, decline and disengage
  reports, the headline J (`Objective`'s scope, which keeps the original scenario and class indexes, so its fights do not move) and the named scenarios.
  A class NAMED in `--classes` or `--opt-class` that fails it is an error (exit 2, "class <slug> is not finished (Classes::Choosable): pass --unfinished
  to run it"), never a silent drop. `--unfinished` runs them all. The class table keeps every row: companions, `Mastered()` and curve rows read all 38.
- Not finished today: `ranger`, `wizard` (Todo rows), the eight T4 classes and `dragonborn`. 27 cells run (`--print-choosable` prints them).
- The headline of a run with no `--classes` says `covers=all finished classes` (`all classes` with `--unfinished`).
- NOT filtered (they never ran unfinished classes by default): the loot report (the three T1 cells by default), the path report (Beta 1 by default) and
  the logistics world (`Logistics.h`, every class by default; outside this batch's files, so it still plays every row there).
- `tune_driver.py --cells all` = the 15 + the names of `NEW_CELLS` the binary's `--print-choosable` prints (order kept, `choosable_cells`, `apply_cells`).
  `--cells all --unfinished` = all 38 and adds the sim's `--unfinished` to every run. `summary.json config.unfinished` records it, and a resumed
  `--out` whose `--unfinished` differs drops joint and recalib like a `--cells` change. All shipped round manifests use `--cells 15`: unaffected.
- Trap kept (plan 1.3): the class report seeds a cell by its index in the NARROWED list, so a `real` run plays other fights for every class after the
  first one left out. No committed number is a `real` run. The seeding is not changed here.
- Proof: `run.sh --compare` on each of the three committed baselines (all 15 Beta 1 cells, all choosable) prints `0 metric(s) changed`. New CLI checks
  (`SIM_CLITEST`): `--print-choosable`, the refusal by name, `--unfinished`, a `real` class report with no unfinished row.

### 29.2 Item B: four metrics redefined, the bands informational, the shape gate

marth 2026-12-15: "Right the oracle is teaching each class how to play its class the best. So if its numbers differ from whatever ruling I have, thats
probably ok as long as teh overall shape of actions represents what that class is supposed to be".

The metrics (the old reading stays under a new name, so old tables stay readable):

| Key | Now | Old reading |
|---|---|---|
| `powShare%` | STARTED power attacks over started swings + power attacks of the subject (`Tally::atkStarted`, the ch.18 window's unit). -1 under 8 started | `powTime%` (seconds in the body) |
| `pow/min` | the power attacks his ROW or IAUS pick fired (`StartSwing` fromIaus, `Tally::powIaus`) | `powAll/min` (the engine's draws too) |
| `prio%` | his own choice: of the hostile acts he starts (swing, power, shot, cast at a foe) while a priority foe (tag healer, caster, archer) and another foe are up, the share at a priority foe (`Fight::NotePrio`) | `killOrd%` (the party's kill order) |
| `contact%` | unchanged, plus `contact.corner%` (the one cornered reader, `pathCorneredSec`, moved this step), `contact.rush%` (the episode was opened by the foe: at its first step, over the last `kHistSec` = 1.0 s the nearest foe in contact closed more of the gap than he did; latched to the episode's end; `Fight::posHist`, `ContactOpener`), `contact.chosen%` (he walked in), `contact.unknown%` (fix round, review F6: the episode began without a full contiguous second of positions, the fight's first second, the first second after he got up, a body past `kHistBodies`; never latched as chosen). The four sum to `contact%` | |

The bands of the classes that keep their distance (14 rows, every `atMost("contact%", ...)` but the Thief's) read `contact.chosen%` with the same
number. The presence bands (`atLeast("contact%", ...)`) and the Thief keep `contact%`. The `P-<class>-<n>` ruling ids do not move; their metric does,
so a dashboard trend of `rulings_pass_pct` steps once here (and once more in the fix round: the soft ruling `W-CTRL-REPEAT` is a new row).

CHANGED MEANINGS OUTSIDE THE BANDS (fix round, review F7): the results file's `power_per_min` (`Results.h` SchemaMetrics, `pow/min`) and so the
dashboard's "power/m" column now mean the power attacks his row or IAUS pick fired, not every power attack (the engine's draws are `powAll/min`): its
trend steps once here. The scenario headline metric `prio%` (`Scenarios.h`) is now the subject's own choice of target, not the party's kill order
(`killOrd%`): a scenario's `prio%` trend steps once too. The dashboard keeps its labels (a relabel is a follow-up). And the driver's card screen no
longer fails a band that the start table sampled and the new one did not: the persona counts only the sampled bands, so a failing band that vanishes
can RAISE the persona (acceptable for a screen; the round's oracle gate is the gate).

Hard and informational (marth's ruling 2): only the correctness rulings stay hard (`R-NO-SPLASH`, `R-BAD-FACTS`, `R-INVALID`, `R-BUDGET`). Every class
band (`P-<class>-<n>`) and the two mage-melee rulings are `"informational":true` in the results file: `pass` now means "inside the card".

THE SHAPE GATE (`Playstyles.h`, after `Persona`): `ShapeMatch` (per band: full credit when IAUS is inside the card's bound OR where the oracle is,
`max(BandCredit(I), 1 - |I - O| / max(5, 0.5 |bound|))`; a band IAUS has no sample of is skipped; under half the bands sampled = -1) and ONE table,
`kShapeGate{ oracleMin 60, iausMin 70, dropSe 2 }`, all labelled PLACEHOLDERS (marth's ruling 1: gate now, derive next; derivations in the table's comment and
the plan's 2.6). The gap pass prints, per class, from the SAME gap fights `ORCSURV` reads:
`SHAPE <class> pers.O <x> pers.I <y> shape.I <z> => OK | ORACLE-OUT | IAUS-OUT | NO-SAMPLE | NO-CARD` and one `SHAPEBAND` line per band (the sheet
marth reads). `NO-CARD` (not in the plan): a class with no card in force (a parked row without `--parked`). The three tree-OFF cells play their role's
card (fix round, review F3: `Playstyles.h kCardAlias`, ONE table, `CardOf`; the driver's `card_alias()` parses it, so the sim's SHAPE, the sim's
`persona` metric and the driver's card screen grade the same card; rulings, forbid bits and passives still read the cell's own row).
`class_gaps[]` in the results file gains `pers_o`, `shape_i`, `shape_verdict`. The `CHECKS` line and the exit code do not read the shape.

The driver (`tune_driver.py`):
- the card screen (`card_potion_read`, the replay's class card read): the per-band rows are kept as `"verdict":"info"`; the gate is ONE aggregate, the
  persona (`persona()`, the mirror of `Persona`, tested equal to the sim's own on the committed v4 baseline): FAIL when `persona(new) < persona(start) -
  max(SHAPE_SCREEN_DROP, 2 se)`. `SHAPE_SCREEN_DROP = 10` PLACEHOLDER (derivation beside it). `CARD_SLACK` is only the info rows' tolerance now.
- the oracle gate (`oracle_gate_check`): parses the `SHAPE` / `SHAPEBAND` lines of its own gap runs (`gap_parse` "shape"), the means per cell and table
  (`shape_of`, with `shape_i_se` from the per-run spread) graded by `shape_verdict` (the mirror of `ShapeVerdict`, thresholds read from `kShapeGate`,
  never copied). The rule is `shape_fail` (fix round, review F1 to F3 of 709a7a4e), per cell: FAILS on `NO-SAMPLE` on the table (closed); on `NO-CARD`
  for a cell with a card in force (`card_in_force`: its alias's row, `kBeta1Classes` or `--parked`; a lost card is not a pass); on `ORACLE-OUT` on the
  table and not on its base AND pers.O dropped by more than `dropSe` se (`oracle_dragged`; the class oracle is a rollout over IAUS, so the table dragged
  the teacher out of character; a noisy flip near `oracleMin` is treated as out on both); and when shape.I on the table is under `iausMin` AND under
  the base's by more than `dropSe` se (a cell near the line does not flip on noise, and a cell already out on its base is gated on its drop, never
  exempt). Both ses are of the PAIRED per-run differences (`paired_drop`: runs aligned by index, same seed and world; runs that cannot be paired fail
  closed; review F-A / F-B of 086fc039). An `ORACLE-OUT` not failed as dragged is also an open decision with the per-band sheet. The
  result dict gains `shape`, `shape_bad`, `shape_gate`; the round's history entry (`live/run_round.py round_record`) records the verdicts, pers.O,
  shape.I and its se per cell and table, `shape_bad` and `shape_gate`.
- the round manifests' gate strings name the shape gate.

Baselines: the three were rewritten once. PROOF (`--utility v1`, `--classes beta1`, each world): with the lines of `powShare%`, `pow/min`, `prio%` and the
new keys (`powTime%`, `powAll/min`, `killOrd%`, `contact.corner%`, `contact.rush%`, `contact.chosen%`, `ctrlFail.first%`, `ctrlFail.repeat%`,
`ctrlFail.rider%`) removed, old and new are identical (17291, 17292, 20160 lines; `#meta` equal). `powTime%`, `powAll/min`, `killOrd%` equal the old
`powShare%`, `pow/min`, `prio%` line for line (270 each). `contact%` equals the sum of its three parts on every cell (worst 0.00011, the printing).

### 29.3 Item A dropped, the control-fail split instead

marth 2026-12-15, asked what a Warlock does with an untested control spell on a new foe: "What woudl a real human do? He would try it." The first cast at a
new (spell, foe) pair stays a try (no hold, no DLL change). The control fails are split where the cast lands (`World.h`, the subject's): `ctrlFail.first%`
(a failed first try at the pair this fight: expected, informational), `ctrlFail.repeat%` (a failed retry the will-work mirror answers No for, read before
this landing's zero-effect reading can hold the pair: should not happen, rare is fine), `ctrlFail.rider%` (a failed retry the mirror still answers Yes
for: the spell's damage lands, the foe's paralysis immunity is not seen yet, or the pair is not held yet after `kZerosToHold` readings; by design, so it
includes the by-design second try at an immune foe). Shares of `ctrlCasts`; they sum to `ctrlFail%`.

SOFT, NOT A GATE (fix round, review F4; marth 2026-12-15: "soft, it shouldnt happen. But its not a problem if its rare"): `Results.h` rulings gain
`Ruling::warn` and the row `W-CTRL-REPEAT` (`ctrlFail.repeat% <= 2`, a LABELLED PLACEHOLDER: one repeat in 50 control casts; derive it as the highest
per-cell reading over the natural cells at 48 fights on a known-good table plus 2 se, rounded up). It is informational: the sim prints one
`WARN W-CTRL-REPEAT <class>: ...` line per natural cell outside it (never the CHECKS line or the exit code), the results file marks the row
`"warn":true`, and the dashboard lists it under "WARN" (report) and tags it WARN (detail view). The report's "FAILING RULINGS" now counts the hard
rulings only; the informational class bands are listed apart as "OUTSIDE THE CARD".

Measured on the branch: `ctrlFail.repeat%` = 0 and `ctrlFail.rider%` = 0 in every cell of the three baselines and of `--world v4 --seed 1 --fights 48
--classes beta1 --class-oracle 0 --rating 0` (default utility). Every control fail is a first try. Warlock natural: 55.9 % (v4, 48 fights), 63.6 / 46.2 / 55.6 %
in the v2 / v3 / v4 baselines. So no WillWork defect is seen: the remaining fails are the tries a person would make.

## 30. Cost cuts, the measured budget and the freeze candidate (s5-plan.md package S5-F, branch `feat/s5-f`, 2026-12-15)

Sections 27 (CA-1), 28 (the classless-flee baseline rewrite) and 29 (sim batch T2, `feat/sim-batch-t2`) were taken on main while S5-F ran, so S5-F's record is 30 (renumbered from 29 when the fix round 3 merged main `4dd27904`). Numbers, tables and verdicts live in s5-plan.md 7.1 (the 20 fights with the claim and the order race), 7.2 (the cuts, the cut-4 replay table), 8 (the round re-priced) and 9.1 (the residue arms). This section is what was built and how it was proven.

### 30.1 Built

- `--oracle-order-pair <U>` (`Oracle.h OracleCfg::orderPair`, `orderPairW`): the order race's own pair width. Unset, the order race uses the action race's (`pairW`), so every existing output is unchanged. Cut 4's replay passes only at 0 (twins only, with `--oracle-nmin 4`): every road-on run sets `--oracle-order-pair 0`.
- The oracle dump (`--oracle-dump`) carries what the strict road's pick reads: `pick` (the option played), `di` / `dl` (the defaults `Choose` was given), per option `f` (its fresh streams) and `gd` (the pair guard), and for an order race `g` (the first option that is the same order). `--oracle-dump-only actions|orders` (DIAGNOSTIC) keeps one kind of race out of a dump. The fresh streams are paid only by the dump.
- `oracle_replay.py` rewritten to mirror `RunRace` line for line, the twin rule under the pair rule, `Choose`, and the order races in their own table. `tcrit` carries `Oracle.h TCrit`'s fifth term under 8 streams: without it the nmin-4 replay was off by one decision in 30. (Corrected by the review, F7: 15.7's replay PREDATES the C++ fifth term, so 15.7 was right for the race of its time; what is stale is that the race the tune runs, with the fifth term, was never re-measured. 15.7 is annotated.) `--check [--pair=<effective width>] [--nmin=N]` asserts the dump's own played option and rollout count. Fix round: every dump line records the race it ran (`rp` the pair width `RunRace` used, `nm` nmin, `cl` the ceiling; `Oracle.h DumpRaceTag`, review F12) and `--check` reads them, the switches only override; a dump without the tag prints a warning. A dump without the guards (`gd`, from before S5-F) is replayed with C++'s own guards: the default and the incumbent for an order race, IAUS's pick and the action he is on for an action race (review F8; an alternate's pick is not in such a dump).
- `--mode-lines` (`ModeSet.h ModeOpts::lines`): `--mode-test` prints one `MODESCEN` line per (scenario, class) with each arm's mean, fights and standing.
- `tools/iaus_sim/residue_arms.py` (`run` / `read`): the residue arms of s5-plan.md 9, paired by scenario, flips pooled over the classes, a three-way verdict (s5-plan.md 13 decision 7 holds whether it stands). TO ADD A ROW: a `kResidue` row in `Move.h` and an entry in `ROWS`. Fix round (review F6): the lead reads only arms that played their line's full fight count (the `MODESCEN` line's own `n=`, per line since fix round 3, review r2 R2); `run` refuses an unknown switch and reuses an arm's output only when its `<arm>.meta.json` (simulator and calibration sha256, the fixtures' hash (`--envs`, passed to the simulator as `MFO_SIM_ENV_DIR`; fix round 3, review r2 R6), `--n`, `--fights`, `--caps`, the residues) matches; the verdict prints its marks (no multiplicity control, a one-mark row is labelled); tests `tools/iaus_sim/test_residue_arms.py`.
- `tune_driver.py ORACLE_ORDER_CUTS` + `oracle_cut_args` (fix round, review F1): `--oracle-order-pair 0` on every oracle command that plays the strict road, nothing on a road-off one (its cache key unchanged). Fix round 3 (review r2 R1): the road is read from the mode the simulator will run (`ORACLE_ROAD_MODES` + `oracle_plays_road`, in `sim.cpp`'s dispatch order: `--mode-test --mode-oracle` and `--mode-accept` without `--mode-iaus-only` put the strict road on themselves), else from a strict `--position-road`. Nothing in the repo builds those mode commands yet (s5-plan.md 7.2 names the owner).
- `MFO_SIM_ENV_DIR` (`Env.h g_envDir`, fix round, review F2): the fixtures' folder at RUN time, before the `SIM_ENV_DIR` baked in at build time.
- NOT built: cut 5 (static spots), cut 6 (the frozen rollout pass, to be measured after S1b's RayMemo lands, cap 28 to 39 percent), the place clustering of cut 4 (off by default, `ORCORDER clustered 0.0`).

### 30.2 Proof

- Identity (`_tuning/s5-f/compare.py`, outputs under `store.norm_output`): the freeze candidate `sim2` and `sim1` (the same code without the flag) against `simbase` (main `88fa88d3`) on 14 command shapes (road off v2, v3, v4, v4 on the list, point, strict, strict with kite, the spot test, the unit and util tests, the mode test, the mode generator, the road-off and the strict oracle) at 1 and 8 threads: the same output everywhere but the mode generator's header `bin=` (the FNV of the binary, by design: the rest of those lines is equal). The whole `--baseline` metric tables of v4, point, strict and strict with kite at 1 and 8 threads: the same.
- 1 against 8 threads: the road-off and the strict oracle differ between 1 and 8 threads in BOTH binaries (main too). Re-read for this section: under `norm_output` the 1-thread and 8-thread outputs are the same multiset of lines, only the ORDER of the per-fight lines differs. The values do not.
- `_tuning/s5-f/proof/RESULT` (from `proof.sh`) says SOME-DIFF only because its `sed` misses the tabular `dec.us` column (host time). It is not the reader: `compare.py` is (review F12), and it gives the result above.
- Replay: `oracle_replay.py --check` 0 differences on 142 order decisions (knight 30, archer 19, warrior 66, evoker 27) and on the smoke dump (85). Planted mutants on the smoke dump: without `Choose` 61 differ, without the order group 25 differ.

### 30.3 The freeze candidate

`_tuning/s5-f/sim2`, sha256 `3eb432978f6074834094d3a9dcbb7ae8b87c37dd3c76104681901f445d9b4ae9`, built at code `c2f4e9c0` (`_tuning/s5-f/build.sh`, -O2, the gen'd vocabulary and sim knobs as `run.sh`).

The branch then merged main `a0cfdc92`. Of the sim's inputs main changed `native/iaus/TownNeed.h` (new) and `native/iaus/TuningFile.cpp/.h`. No sim translation unit includes them (`obj-sim2-O2/*.d`). Re-proven, not assumed: `sim3` was built from the merged tree with the same script (`RT=` this worktree). Its sha256 differs (`1530979f...`), and every difference was accounted for: the worktree's path inside `SIM_ENV_DIR` (in `sim.o` and `RealClasses.o`, the two paths are the same length) and the GNU build-id, which hashes the rest. With the path set back (`sed`) and both build-ids removed (`objcopy --remove-section .note.gnu.build-id`), `sim2` and `sim3` are the same bytes (sha256 `969cef89...` for both). The other 14 objects are byte-equal as built, `sim.o` and `RealClasses.o` after the path swap. So the merge does not change the simulator: **sim2 stays the freeze candidate**. A build from another checkout path gives another sha256 for the same code. Compare with the path normalised and the build-id removed, as above.

**What the sha256 does not pin (review F2).** `sim2` reads its fixtures at RUN time from the folder baked into it: `.claude/worktrees/agent-ae89e124131253878/tools/iaus_sim/envs` (seen with `strings`), and it has no override (the `MFO_SIM_ENV_DIR` override came after it). If that worktree is removed `sim2` exits 2; if another checkout sits at that path it plays those fixtures without a word. So the freeze also pins the fixture folder by its hash, `cd <envs> && LC_ALL=C sha256sum *.mfoenv | sha256sum` = `e04f3aab386688c765ce31aaceecf03ac2ab61c2957e83550422fcaf1cea5124` (54 files; the same in that worktree and in the committed `tools/iaus_sim/envs` of this branch, unchanged since 6b7bdc7d). The worktree must stay until a re-freeze. `_tuning/s5-f/compare.py` also imports `store.py` from it.

**sim2 is no longer the merged branch's code (fix round, 2026-12-15; rewritten by fix round 3, review r2 R3 and R7).** Two merges of main moved the simulator under it. (1) Main `ea778ebb` brought `fix/classless-flee` (`native/iaus/Disengage.h FleeWanted`, `Oracle.h` Ext::Flee, `Policy.h`; section 28): the tree-OFF cells flee now. The same merge ALSO changed `native/classes/ClassTable.cpp` (a sim translation unit: the Conjurer's summon rows applied and re-ordered, the G1 sneak Todo rows dropped) and `native/classes/Classes.h`. Checked by the review on the class report (seed 1, 24 fights, the timing column ignored): sim2 against a build of 79db7676, knight and conjurer identical, mage-off differs. Conjurer is one of the 8 mode classes of every residue arm and its `MODESCEN` shape was NOT re-checked, so the re-freeze proof below includes it rather than assuming tree-ON = unchanged. (2) Main `4dd27904` brought sim batch T2 (section 29): the driver now calls `<bin> --print-choosable` (`--cells all`; `choosable_cells` exits if the binary cannot) and its oracle gate parses the gap runs' `SHAPE` lines (a binary without them gives NO-SAMPLE, and `shape_fail` fails closed on every cell). A binary built before 4dd27904 cannot serve main's `--oracle-gate` round.

**THE RE-FREEZE, exactly (owed before the round; not done in the fix rounds, the briefs forbid `_tuning` and the old worktree).**
1. **Build** from THIS merged head (the s5-f branch after its merge of main `4dd27904`, fix round 3), never from 79db7676 or sim2's code: the same script as sim2 (`_tuning/s5-f/build.sh`, `run.sh`'s -O2 line, `gen_vocab`, `simknobs`), into a DURABLE folder (not `/tmp`, not a worktree that will be removed).
2. **Fixtures**: copy `tools/iaus_sim/envs` to a durable folder and run the binary with `MFO_SIM_ENV_DIR` = that copy (or bake `SIM_ENV_DIR` to it). Verify the copy: `cd <copy> && LC_ALL=C sha256sum *.mfoenv | sha256sum` typed in an en_US.UTF-8 shell = `e04f3aab386688c765ce31aaceecf03ac2ab61c2957e83550422fcaf1cea5124`. NOTE (fix round 3): that command's glob is expanded by the shell BEFORE `LC_ALL=C` applies, so the pin is the en_US glob order (`doorway.mfoenv` before `doorway-open.mfoenv`). With the glob in C order too, `(export LC_ALL=C; sha256sum *.mfoenv | sha256sum)`, the same 54 files give `90288885b569b8e4c5136c896410fa1e2a4c24f0a00ef01d22b7cd73e6ea7a5e`; that C form is what `residue_arms.py` records (`fixture_hash`). Record both.
3. **Re-measure the mode calibration** (review r2 R3b): the calibration table is bound to the binary (`--mode-test` / `--mode-accept` with `_tuning/s5-f/calib/gen.txt` on a new build refuses: "the table is of another run ... bin=... wanted bin=..."). Re-run `--mode-calib` (gen, 120 scenarios, caps `strict`; about 2,750 user s) on the new binary into the durable folder.
4. **Pin beside the binary** (the freeze record, here): its sha256, the commit it was built from, the fixture hash (both forms), the new calibration table's sha256, and `tools/iaus_sim/Playstyles.h`'s blob id at that commit (`git rev-parse <commit>:tools/iaus_sim/Playstyles.h`): main's driver reads `kShapeGate` from the CHECKOUT's `Playstyles.h` at run time (`tune_driver.py shape_gate`), not from the binary, so the round must run from a checkout at that commit or one with the same blob.
5. **Proof** (`compare.py`, outputs under `store.norm_output`): copy `_tuning/s5-f/compare.py` and the `store.py` it imports out of the `agent-ae89e124131253878` worktree into the durable folder first; only then may that worktree go. Run the 14 command shapes of 30.2 at 1 and 8 threads, the new binary against sim2. Expected deltas, and ONLY these: the three tree-OFF cells (`melee-off`, `ranged-off`, `mage-off`; classless flee); sim batch T2's redefined metrics (`powShare%`, `pow/min`, `prio%`, the `contact%` split corner / rush / chosen / unknown); the new `SHAPE`, `SHAPEBAND` and headline `covers=` lines; and the generator header's `bin=`. PLUS one more shape: `--mode-test --mode-source gen --mode-lines --mode-class conjurer` on the DESIGN family (the residue arms' command, a few scenarios, with each binary's own calibration table), whose `MODESCEN` lines must be the same (review r2 R7: the Conjurer's ClassTable rows moved). Any other delta stops the freeze.
6. After the proof: the 12 residue arms stay as read-only evidence (their provenance binds them to sim2 and the old table; `residue_arms.py run` will not reuse them on the new binary). Nothing else of S5-F's numbers needs re-measuring if the proof holds: 7.1's timing, the cut-4 replay table, the pilot cost and the residue arms are all on the 8 tree-ON mode classes.

### 30.4 Differences from the plan

- The residue arms ran 12 of 25 arms, 120 scenarios not 180, caps `strict` (s5-plan.md 9.1 names the 13 not run).
- The oracle pilot ran scenarios 0 to 5 (not 40) at 4 lucks. The judge resolves no scenario under 8 lucks, so the pilot measured cost and not the resolved share. 5.5 and section 8 count about 4 fights a scenario, the judge needs at least 8: s5-plan.md 8 records the conflict for a decision.
- 7.1's rank and off casters and off blades were not re-run on the claim binary (trim). The older rows stand in, labelled.
- Section 8's budget is now 3.75 times the plan's first estimate (750 s an oracle fight on the road, not 200).
- Outside the brief's file list (s5-plan.md 2: `Oracle.h`, `MoveWorld.h`, `sim.cpp`, docs), and not reported as a departure at the time (review F9): `ModeSet.h` (`--mode-lines`, behind the flag, default output unchanged: mode test SAME on 1 and 8 threads) and the new `tools/iaus_sim/residue_arms.py` (section 9's instrument). Both additive.
- NOT DONE (review F9): plan S5-C item 8, "S5-F prints how often each ext move wins with order options present". It is still owed.

## 31. The simulator plays the game as it ships: the ship table (slices SG-1 and SG-2, branch `feat/sim-ship-table`, 2026-12-22)

Plan: `Docs/research/2026-12/sim-matches-game-plan.md`. The game's switch values are parsed, never typed.

- **The table** is `tools/iaus_sim/shipped/ship_rows.py`: one entry for every key `native/Config.cpp` reads. `fight` = bound to a switch of the simulator, `unmodelled` = a fight reads it and the simulator has no switch (note and date required, listed in every round's summary, `lab=` pins the value the lab plays anyway), `OTHER` = no fight reads it.
- **The generator and check** is `ship_table.py`: `--write` makes `tools/iaus_sim/ShippedGame.h` with `kShipHash`, `--check [--bin <sim>]` fails with the key's name and both values. The nine checks are in its head.
- **In the simulator** (`Ship.h`): `--ship legacy | game | target`, `--ship-set <switch>=<v>`, `--print-shipped`. Legacy is the default until slice SG-5, so every baseline stays byte for byte. Every run says its mode and hash first, on stderr (`SHIP mode=... hash=...`). A run that is not plain legacy carries `+ship=...` in its `t2=` text and in a calibration table's identity.
- **`--ship target` is refused today**: the hide road without the sneak stance is no position of `--stealth` (slice SG-4). `--print-shipped` prints `stealth=unplayable`.
- **The drivers**: `ship_config.py` is the one place that states a configuration's switches (`g3`, `off`, `shipped`) and the mode. `tune_driver.py`, `edge_search.py`, `proof.sh` and `tools/gpu/dense/rec.py` read it. `tune_driver.py --ship`, `--ship-set`, `--ship-accept <hash>`. The start runs all checks on the binary and stops before any work. A folder keeps the mode it began with.
- **The store**: `ident` holds `ship:<hash>:<mode>` and the hash of the configuration's expanded switches. No row from before is served.
- **Under `--ship game` the three configurations are the same game** until SG-4 makes them `shipped` and `target`, so a gate over all three costs three times one.

**TO ADD A SWITCH: one row in `ship_rows.py`** and its line in `Ship.h` `kSwitches`, then `ship_table.py --write` and a rebuild. A key that no fight reads: its name in `OTHER`. The suite (`test_tune_driver.py`, classes in `test_ship.py`), `proof.sh` item 0 and the drivers' start fail until it is there.

**The taunt (slice SG-2).** The game ships `bTaunt` OFF. Three switches: `taunt`, `tauntReach` (`fTauntRadius`, 1024 in the game, 600 in legacy) and `tauntMaxFoes` (`iTauntMaxFoes`, 4 in the game, 0 = no cap in legacy). With a cap the foes are picked as `Taunt.cpp` picks them: his chosen foe first whatever its distance, then the nearest. With the taunt off there is no candidate (so none in the oracle's list), no gambit row, no row in the library and no taunt row in `--print-rows`. `--taunt-hidden` is not the off switch. Foes never taunt in this simulator.
A round with the taunt off (`tune_driver.py`): `knight_floor` returns `measured: false` and the summary prints guardAll% (his guard over every blow) instead. The bands of `Playstyles.h` `kTauntBands` (`taunt_per_min`, `guard2%`) count neither for nor against a card, in the persona, the shape and the rulings. The weights only the taunt reads (`ship_config.py` `FROZEN`: the Taunt family, `t.tauntCd`, `block.guard_line`) are in no search, keep the live table's value and are listed in the summary as "not trained this round: taunt off". A round WITH the taunt and an empty floor tally still stops.
**TO FREEZE KNOBS WITH A SWITCH: one row in `FROZEN`. TO ADD A BAND only the taunt can fill: its metric in `kTauntBands`.**

## 32. The two processor benches of the ground-up GPU plan: labels (B1) and sibling merges (B2) (branch `feat/oracle-label`, 2026-12-21)

The questions are gpu-ground-up-plan.md 5. Code: `tools/iaus_sim/OracleBench.h`, `Digest.h`, `DigestTest.h`, small hooks in `Oracle.h`. Everything is off by default. Scripts, raw output and tables: `_tuning/gpu-plan/ground-up/b1` and `b2`.

### 32.1 The identity against the code (written before anything was run)

The claim: the oracle's gain over IAUS in a fight equals, on average, the sum over its decisions of (value of the option it played - value of IAUS's pick). That is exact when "value" means "this one call, then IAUS for everybody to the end", when both sides start from the same state, and when EVERY call of the oracle's policy that differs from IAUS's is in the sum. The race's own leads do not mean that. Where it breaks:

1. **Commitment.** A rollout holds its option for `OracleCfg::commit` (2.5 s). The fight does not: it plays the option's first action and decides again on his next lap. So the race's lead is the value of another policy.
2. **The next lap.** `Stream` copies the fight inside `Serve`, before `F.rr` moves on. Every rollout therefore serves the same follower again on its first lap (parties of two or more).
3. **He agrees, but the call is not IAUS's.** When the oracle plays IAUS's pick it does not do the rest of `IausPolicy::Serve`: the posture, the wants and ask lists, `chosenForm`, `healerThreat`, and the walk past a first try that was declined.
4. **Laps while he is busy.** The oracle returns without a decision when his body is held. IAUS decides there too, and its attack row steers.
5. **Two ranks.** The oracle's idea of "IAUS's pick" is `Decide` at rapport rank 5. The IAUS arm plays the follower's own rank.
6. **No row for IAUS's pick** (hard cooldown, refusal, summon gate): the race calls idle IAUS's row. Then the pair compares with idle, or cannot be rolled at all.
7. **Orders.** The race is over (order x paired action), the fight plays the order only, and "the same order with another action" counts as IAUS's.

Not breaks: the horizon (rollouts run to the fight's end), U at a death, twins and pruned options (they never change what was played), the incumbent rule (what counts is what was played), the split random streams (same law).

**The repair of all seven is to label the CALL and not the option**: copy the fight before the oracle's call. Side B is the fight as the oracle's call left it. Side A is the copy after `IausPolicy::Serve`. Both move the pump on and are then played by plain IAUS on N fresh paired streams. This at every lap that serves him, busy ones included, and at every movement window he gives an order in. Its sum has the mean of `uO - uI` exactly. Both sums are printed: `held` (the plan's) and `call` (the exact one).

### 32.2 The switches

- `--oracle-label N` (2 or more): one `ORCLABEL` line a fight in `--mode-accept` and in the class report's oracle pass. `dU` = uO - uI of the pair, `held=sum/error`, `call=sum/error`, then the parts as `sum/error/labelled/could not be labelled`: `heldAct`, `heldOrd` (the plan's label on actions and orders), `same` (he played IAUS's pick), `other`, `busy` (3 and 4 above), `order`. `alike` = calls that left the very state IAUS's does (worth 0, nothing played). `ticks` = world steps of the races with their confirmation, of the mode leads, of the two labels. Label streams are never the race's, its confirmation's or the mode leads', and the fight itself is unchanged (`run.sh` test).
- `--oracle-digest <file>` with `--oracle-digest-every N`: one JSON line a watched race of the subject (the race's rollouts only, not the confirmation). The state is digested every 15 ticks and at the end.
- `--oracle-digest-loose <file>`: a second digest without the fields the file names. It is NOT sound and may never become a cut. It answers "how much more would merge if stale memory were let go, and how often is that wrong".
- `--digest-test`: 29 rows. Copies equal in digest play on to the same end. One bit planted in any of 813 (road off) or 1289 (strict) fields moves the digest. What the digest leaves out (the report's counters, the movement pass's caches) is replaced and the fight ends the same. **To add a field to a struct the fight holds: the build breaks in `Digest.h` until the field is named there.** Name it, and mark it REPORT only when every reader has been read.
### 32.3 B1, the verdict from the races: the plan's label is biased, the repaired one holds and is worth 1.64 against paired fights, 0.92 against what the check reads

**The correction (review, 2026-12-22), read before the ratios.** Every ratio in the two tables below is against the paired uO - uI.
The check does not compute that. Its lead is the mean oracle score of the Stand arm less the mean oracle score of the Free arm
(`residue_arms.py`, `ModeSet.h` returns `Utility(F)`), with no IAUS fight subtracted. Pooled inside the cells the variances are:
uO 2984, uO - uI 5822, `call` 3240, the mix 1941. So against var(uO), in fights: **`call` 0.92 (worse than no label), the mix 1.54**
(archer 1.67, knight 1.45). The "baseline is worth 1.95" line below is only var(uO - uI) / var(uO), which today's check already has.

**What was run.** The pilot's command with `--oracle-label 32`, one job a fight: archer and knight, generated set, scenarios 0 to 5, lucks 0 to 15, so 192 fights in 12 cells and 35.7 processor hours. The IAUS arm was also played alone on 4096 other lucks a cell (`b1/iaus.txt`). Table script `b1/table.py`, written before the first fight was read. Its output is `b1/t192.out` (all 192) and `b1/t96.out` (lucks 0 to 7). The binary is the one of commit `4359bf34`.

**Registered before the run.** Both sums are printed. The verdict is on the whole set: a sum agrees when its mean is within 2 standard errors of the paired difference uO - uI, and the variance ratio is then read against the plan's lines.

**The verdict** (`b1/t192.out`, "ALL: 192 fights", means over cells with equal weight, one standard error):

| | mean a fight | minus uO - uI | verdict | fights for the same error | processor for the same error |
|---|---|---|---|---|---|
| paired fights uO - uI | 49.69 +- 5.51 | | | 1 | 1 |
| `held`, the plan's label | 91.82 +- 6.83 | +42.14 +- 8.43 (5.0 se) | **biased: REJECTED** | / 0.65 | / 0.64 |
| `call`, the repaired label | 49.56 +- 4.11 | -0.13 +- 6.46 (0.0 se) | agrees | / 1.80 | **/ 1.64** |

A bias under 18.1 in `call` would mostly be missed (80 percent power at 2 se). The label rollouts cost 9.5 percent of the race's rollout ticks at N = 32, which is the step from 1.80 to 1.64. At other N the script extrapolates from this run's split of path and label variance (not run): N = 8 gives / 0.69, 16 / 1.13, 64 / 2.03, 128 / 2.12, 256 / 1.85.

**SUPERSEDED as a statement about the check** (the correction above: the denominator is wrong). It is left as it was written.

**The plan assumed 3** (low 1, high 8). The measured 1.64 falls in the plan's "1.5 to 4" line: build it, and 9 days then holds in the middle only with levers B and C beside it. Lever B is dropped (32.4).

By class (`b1/t192.out`):

| class | uO - uI | `call` - (uO - uI) | `held` - (uO - uI) | `call`: fights, processor | `held`: fights, processor | `call` - (uO - IAUS mean of 4096) |
|---|---|---|---|---|---|---|
| archer, 96 | 40.95 +- 7.39 | +5.81 +- 8.37 | +18.43 +- 8.26 | / 1.87, / 1.69 | / 1.70, / 1.66 | +19.81 +- 6.57 (3.0 se) |
| knight, 96 | 58.42 +- 8.17 | -6.07 +- 9.85 | +65.84 +- 14.70 | / 1.74, / 1.60 | / 0.43, / 0.42 | -2.70 +- 7.35 |
| all, 192 | 49.69 +- 5.51 | -0.13 +- 6.46 | +42.14 +- 8.43 | / 1.80, / 1.64 | / 0.65, / 0.64 | +8.55 +- 4.93 (1.7 se) |

What does not fit:

- **Archer, against the sharper reference.** The registered test is against the paired uO - uI. Against uO minus the mean of 4096 IAUS fights, which carries far less noise, the archer `call` sum is high by 19.81 +- 6.57 (3.0 se). This comparison was not the registered one, and it is one of several in the table. **The review reads it as chance** (sign-flip p .0036, about p .01 to .02 after the number of looks): the IAUS fights of these 16 lucks are 14.0 under their own long mean (2.0 se), and 40 percent of the figure is one cell, archer scenario 1 (+47.2), where IAUS won 1 of 16 against a long share of .362.
- **A cell's printed standard error can be far too small.** On that cell it prints 6.1 and is in truth about 17, because in 10 of 16 fights the oracle never changed the end. The same holds for the t values of single cells.
- **No bias is shown directly, not by the tables.** The review played 18,537 fights with one oracle call each: side A of the label, played on, equals the paired IAUS fight and side B equals the oracle's fight, bit for bit, 18,537 of 18,537. In 49,152 IAUS fights the rollout copies end like the real fight within the noise.
- **The first 96 fights** (`b1/t96.out`, the size the brief asked for): `call` -8.56 +- 8.86 (agrees), / 2.24 and / 2.05. `held` +30.64 +- 10.95 (disagrees). The ratio moves a good deal between 96 and 192 fights, so its second digit means little.
- **Single cells** are far apart. Knight scenario 0 has a `held` mean of 302.50 against uO - uI 79.35, and there `call` has more variance than the paired fights (ratio 0.56).
- **The plan's label could not be rolled** for 1.41 actions a fight (knight 2.82): IAUS's pick had no row (32.1, reason 6).

**POST HOC: a mix with the cheap IAUS baseline. Chosen after the data was seen, so it decides nothing until a second set confirms it.** `b1/mix_posthoc.py`, output `b1/mix.out`, variance pooled inside the cells:

| | archer | knight | all |
|---|---|---|---|
| uO minus the mean of the 4096 IAUS fights of the cell | / 1.52 | / 2.55 | / 1.95 |
| `call` | / 1.87 | / 1.74 | / 1.80 |
| mix of the two, best weight | / 2.54 (w 0.42) | / 3.69 (w 0.61) | **/ 3.00 (w 0.53)** |
| correlation of the two | 0.34 | 0.16 | 0.25 |

(w is the weight of the baseline.) These are ratios of variance, that is of oracle fights. With the labels' 9.5 percent the processor gain is about / 2.7. The baseline's own processor time was not recorded and is not in that figure. Pairing the IAUS and the oracle fight on one luck is worth little here (correlation inside a cell 0.19), which is why the many-luck mean is the better baseline.

**How the second set must be run before the mix is used.** All of this is fixed and written down before its first fight:

1. The weight is 0.5 for the baseline and 0.5 for `call`. It is not fitted again. N = 32 (or 64, chosen before the run).
2. New scenarios and new lucks: none of scenarios 0 to 5, lucks 0 to 15 or the baseline's lucks 16 to 4111. The calibration table has to be made for the new scenarios. The IAUS baseline is played again for them.
3. The agreement is read against uO minus the many-luck IAUS mean of the cell, not against the paired uO - uI. The paired difference has a standard deviation of 70.3 U a fight and needs 4.2 times the fights of the other (34.2). (The mix less that reference is half of `call` less that reference.) **The second set confirms the variance ratio only.** The claim of no bias rests on the exactness proof above (18,537 fights, bit for bit), not on this set.
4. The ratio is read against var(uO), the check's own denominator, in processor time, and against the plan's lines (under 1.5 drop it, 1.5 to 4 build it). On the first set that is about 1.40 for the mix, under the line. The exact line is written into the log before the first fight.


**Not measured: the forced arms' own spread and the pairing between two arms.** 2984 is the variance of the unforced oracle arm of B1,
not of a Stand or Free arm of the check. No stored result can give it (searched `_tuning/gpu-plan/oracle-race` and `ground-up`, and the
runner's folder `_tuning/s5-f`). `--mode-test` prints only an arm's mean over its fights (`MODESCEN`), the check was never started
(`s5-f/oracle-arms-1215`), and the small `--mode-test --mode-oracle` jobs of the E1 proofs keep no score per fight. A run that would
measure it, with the simulator as it is (one fight's score is k x mean(k) - (k-1) x mean(k-1), fights 3 to 8 one by one):

```
for c in archer knight; do for k in 2 3 4 5 6 7 8; do
  $SIM --no-json --threads 6 --mode-test --mode-oracle --mode-lines --mode-source gen --mode-family design --seed 1 \
       --mode-cal $CAL --mode-n 6 --mode-class $c --mode-fights $k --move-caps strict \
       --oracle-prune target --oracle-pair 0.10 --oracle-nmin 4 --oracle-order-pair 0 > $OUT/$c.$k.txt
done; done
```

`$CAL` is the table of `--mode-calib --move-caps strict --mode-family design --seed 1 --mode-n 6` of the same binary. The command was
read against `sim.cpp` and not run. ESTIMATE: 2 classes x 6 scenarios x 5 arms x 35 fights (2 + 3 + ... + 8) = 2,100 oracle fights at
750 processor seconds (the figure of `review-s5-f-oracle-arms.md` R2, not measured for these forced arms) = about 440 processor hours, at
least 27 hours on 16 threads. A print of each fight's score in `ModeSet.h` (a few lines, not written) would need one run of 8 fights an
arm: 480 fights, about 100 processor hours, about 9 hours on 12 threads. Either gives 30 or more degrees of freedom a class, so a
variance to about a quarter and a correlation to about 0.17.

### 32.4 B2, sibling merges: 1.2 percent of the rollout ticks. Nothing is built

273 races of the subject (every 4th race of each kind, 8 classes, seeds 11 and 12 strict, 6001 and 6002 road off, the tune's cuts), 246,440 rollouts. A rollout merges at the first 15-tick mark where its digest is an earlier option's on the same stream. After a merge the two were compared again at every mark and at the end: no pair ever parted (`broken` 0).

| road, race | races | rollouts | ticks after a merge | equal at tick 0 | rollouts that ever merge | same end score as an earlier option |
|---|---|---|---|---|---|---|
| strict, actions | 80 | 37,536 | 0.3 +- 0.1 % | 0.0 % | 0.5 % | 17.3 % |
| strict, orders | 116 | 158,948 | 1.7 +- 0.2 % | 0.0 % | 1.8 % | 53.9 % |
| road off, actions | 77 | 49,956 | 0.4 +- 0.1 % | 0.1 % | 0.5 % | 21.1 % |
| **all** | **273** | **246,440** | **1.2 +- 0.1 %** | **0.0 %** | **1.3 %** | **41.7 %** |

By class (ticks after a merge, percent):

| class | strict actions | strict orders | road off |
|---|---|---|---|
| archer | 0.0 | 1.8 | 0.1 |
| conjurer | 0.4 | 1.9 | 0.1 |
| evoker | 0.0 | 1.2 | 0.9 |
| healer | 0.0 | 3.5 | 0.5 |
| knight | 1.5 | 1.4 | 1.2 |
| mage | 0.9 | 1.2 | 0.3 |
| thief | 0.0 | 1.9 | 0.0 |
| warrior | 0.0 | 1.3 | 0.1 |

At the plan's own ticks (0, 15, 30, 60, 150, 300) the share is 1.1 percent. Leaving the luck counters out changes nothing. This is the plan's "under 10 percent" branch: **nothing is built and the time table's merge row is 1.0.**

**The duplicates are equal end SCORES, not equal fights.** 40.3 percent of the rollouts end with an earlier sibling's score and never share its state. What differs:

- **After an action:** it leaves its cooldown stamp (`Ctl::firedAt`) and the spell-target pairs it asked about (`Ctl::wwMirror`), and neither is ever cleared. Two different first actions therefore cannot become the same state again, although the stamp stops mattering when the cooldown is over. A foe's own clock and draw count (`Body::retargetAt` with `xs`) is the most common pair that differs alone. These are the counters that no longer matter.
- **After an order:** mostly real things (where he stands, his walk, his places), and the record of the order that is over (`MoveClaim::pick`).
- `Mind::epoch` (his decision count) looks like a counter and is not: it seeds his choice roll.

**Would a more forgiving digest save it?** Asked with a second digest that lets go of every field whose large change left the rest of the fight the same in 90 percent or more of up to 120 plants, plus the ones above. 59 percent of its merges end with another score, so it is no cut. The merges that did end alike cover 4.4 percent (strict actions), 7.7 (road off) and 23.8 (strict orders) of the ticks. On actions even a perfect rule for letting these fields go would therefore still miss the 10 percent line. On strict orders there may be something, but only behind a rule that tells the right merges from the wrong 61 percent, and none is known.

The first start of this bench was stopped and is not in the numbers: its digest still held fields only the report reads (leg measurements, log readouts). They were found by planting a change in every field, confirmed by reading their readers, and marked REPORT.

### 32.5 Proof

- **Switches off, the outputs equal main's (E1, gpu-sim-plan.md 6).** 23 job shapes at 1 thread and the oracle jobs again at 4 threads, main's build against the branch's. On the merged branch (`27e81579`) against main `9712759a`: 70 outputs the same, 0 different, all 60 runs rc 0 (`_tuning/gpu-plan/ground-up/fin/e1`). Before the merge, the binary of `4359bf34` against `5c48e37f` gave the same 70 and 0 (`ground-up/e1`).
- **`--digest-test`** on the merged build: 29 rows, 0 failed (`fin/build/digest.log`).
- **The sim's command line test** (`SIM_CLITEST=1`): `CLI-CHECKS PASS`, one check skipped because a worktree has no field logs (`calib_damage.py`). The driver's tests (`test_tune_driver.py`): 174, OK.
- **What the merge brought in under the numbers.** B1 and B2 ran on builds from before main raised the candidate cap from 384 to 2048 (MFO-B1053). Between the two mains, 39 of the 40 base outputs that E1 writes are equal and one differs (`v4list`, the run on the game list's world). The benches used no list. The review then played all 49,152 IAUS baseline fights on the merged source: every one equals `b1/iaus.txt` to 1e-3. The higher cap does not move these numbers.
- **The second merge** (main `36411903`, the ship table of section 31, merge `f8fb96b8`): one line of `sim.cpp` needed both sides (`--digest-test` also gets `Ship::Again()`), and `Digest.h` needed no new field. E1 against main `36411903`: 70 outputs the same, 0 different, all 60 runs rc 0 (`ground-up/fin2/e1`). `--digest-test` 29 rows, 0 failed. `ship_table.py --check --bin` passes. The driver's tests: 199, OK.

## 33. Bench B3: the movement window and the rest of `StepWorld` as stages on the card (branch `feat/gpu-b3`, 2026-12-22)

`tools/gpu/b3`, tools only. Raw output: `_tuning/gpu-plan/b3/out`. Card: RX 7800 XT at 75% duty, shared with the desktop. One launch over 20 ms stops a run.

**Verdict: do not build the window server.** Its ceiling is 1.2 to 1.8 times on a labelled moment, before the parts that are not built.

> **Review (Opus, 2026-12-22, `_agentlogs/mfo/review-gpu-b3.md`), read with the tables below.**
> - The "against" column of 33.2 is at full duty and against ONE thread. Against the whole processor (ESTIMATE: 16 threads = about 10 quiet ones, 5.85 us a window) and at 75%
>   duty the card alone is 0.3 / 0.8 / 1.1 / 1.3 times at batches of 256 / 1,024 / 4,096 / 16,384.
> - 33.4's cause is OPEN. The launches are timed record to record, which D1 saw read 102 ms on a 0.02 ms kernel (`dense/decide_dev.hip:14-16`), and this bench has no warm-up.
> - The one Body difference is explained (from reading): the foe was airborne, the recorder reads his place before `FlightStep`, the simulator tests the escape after it
>   (`World.h:1978`). W-b must put flight before the escape test.
> - "85 times" was also inflated by a loaded reference (98.9 us). The table form was about 50 times one quiet thread. Table ways changed 14 of 19,519 picks (0.07%): a later choice.
> - Whole engine, ESTIMATE low / middle / high: card alone 0.7 / 1.3 / 2.3 times the processor, both 1.7 / 2.3 / 3.2. Base round 7.3 days becomes 4.7 / 3.7 / 2.9, a master round 2.5
>   days a class becomes 1.6 / 1.3 / 1.0. The tuner's fit alone saves 0.1 to 0.2 days of a base round.

### 33.1 The answers are right, stage by stage

| Set | Windows | Sent to the processor by a stage's own flag | Differing at any stage, host and card |
|---|---|---|---|
| strict tune tapes, 38 classes | 10,134 | 0 | 0 |
| G5c's shadow windows and the 42 golden ones | 4,042 | 38 (kite and retreat kinds, over 80 walks, too many pairs) | 0 of the other 4,004 |

- A planted defect in every stage shows in 132 of those 4,004 windows.
- The first version of this bench was compared too and was NOT equal: Route differed on 7.95% of its items and Reach on 0.92%. It took the ways from tables, and its
  reference ran without the path cache. Its 1,157 ns a window and "85 times one thread" are withdrawn. Reach and Route now run the pass's own search.
- `StepWorld` stages (Choose, Tally, Burst, Away, Hide) over 1,005,960 ticks of the tune road, not the strict one: 0 differ. Body: 1 of 68,877 differs, not explained. 883 choices
  (orders, staves, a dragon) are left out.
- **What this does not prove.** Every stage reads the serial text's own input for it. The glue that turns one stage's rows into the next one's
  lists is not built, so no window has run from end to end on the card.

### 33.2 A round trip, real windows (MEASURED)

ns a window. "Card" is wall clock from the start of the upload to the end of the download, all 11 stages with a wait after each. "CPU" is packing and unpacking on one thread.

| Batch | Up | Compute | Down | Card | CPU | One trip | Against the serial text, 58.5 us on one quiet thread |
|---|---|---|---|---|---|---|---|
| 256 | 1,158 | 12,104 | 382 | 13,645 | 1,582 | 3.5 ms | 4.3 times |
| 1,024 | 541 | 4,618 | 347 | 5,506 | 1,658 | 5.6 ms | 10.6 |
| 4,096 | 430 | 3,187 | 334 | 3,951 | 1,671 | 16.2 ms | 14.8 |
| 16,384 | 338 | 2,711 | 331 | 3,380 | 1,512 | 55.4 ms | 17.3 |

- A window is 9.3 KB up and 9.4 KB down. At 75% duty the card column costs a third more: 5.3 us at 4,096.
- The stages' inputs were already on the card. The same bytes were moved there and back once and are in "compute", as a stand-in for the glue. The real glue will cost more.
- The table is one trip that opens AND closes a window. The simulator casts the rays over the half second between, against foes who move. To keep its results a server needs
  two trips, or the close stays on the processor.
- The other half, `StepWorld` outside W0's slice: 55.5 ns a tick held against 822 for the same dense text on one thread, 14.8 times. Longest hold 40 s; no hold reached 60 s (33.4).

### 33.3 What it buys

The pass's share of one oracle fight's processor time (MEASURED: 8 s a class, first strict fight of D1's lines, races included; 25 s and 150 s runs of the archer agree within 0.03).

| Class | Open | Close | Together | Open on the card | Both on the card |
|---|---|---|---|---|---|
| archer | 0.341 | 0.106 | 0.447 | 1.50 times | 1.76 |
| evoker | 0.315 | 0.038 | 0.353 | 1.43 | 1.48 |
| healer | 0.278 | 0.045 | 0.324 | 1.36 | 1.42 |
| knight | 0.183 | 0.049 | 0.232 | 1.19 | 1.23 |

- The speed-ups are ESTIMATES: the measured share, 1.6 us of packing a trip, a card that is never waited for, no glue. So they are ceilings. "About half of a strict tick" holds for the archer only.
- With all 16 threads feeding it, a knight's windows arrive every 6 to 8 us and the card needs 5.3 (one trip) at 4,096. A second trip brings it to about 6.6 and the card becomes the limit there.
- **Rollouts in flight (ESTIMATE).** A rollout has one open window at a time, so a batch of 4,096 needs about 8,200 fights alive: one batch filling, one on the card. An open
  call's whole race is about 900 to 1,050 rollouts, played in rounds that each wait for the last, so that is dozens of moments at once. At 256, which one race could fill, the card is 4 times one thread, less than the processor's own cores.
- **A base round (ESTIMATE).** Weighted by the seconds a moment of these four classes: 1.37 (open) to 1.47 (both). Labels are about 77% of the 7.3 days, so 1.5 to 1.8 days at the very most. The
  rounds plan guessed 1.7 to 2.5. Against that stand the glue, a simulator that suspends thousands of fights in mid tick, and 33.4.
- By B3's own rule (ground-up plan section 7) both halves land between 5 and 20 times one thread.

### 33.4 Launches that take 25 to 435 ms

They come back in every stage, on every longer run: Offer 330 ms, Reach 48 ms with 64 items, Gen 435, Route 115. The same launch takes 1 to 3 ms before and after, and the processor hands it over
in microseconds. The cause is open (see the review note). One guess: the card serves the desktop at those moments (a browser, Steam and the desktop were drawing). The 20 ms
refusal stays. A server on this card would have to live with such stalls.

## 34. What a spell costs (slice SG-3, branch `feat/sim-ship-cost`, 2026-12-22)

Plan: `Docs/research/2026-12/sim-matches-game-plan.md` 3.2 (audit rows M5 and M6). Default stays legacy: every price is the lab's one number of before.
Second half (the fix round after `review-sim-ship-cost.md`): 34.2 to 34.5.

### 34.1 The curve, the switches, who reads which number

- **The curve is the DLL's own text.** `Curve` and `Factor` moved from `native/cast/CostParity.cpp` into the pure part of `CostParity.h`. The simulator includes that part. Nothing else in the DLL changed.
- **Four switches** (`Ship.h`): `costCurve` = `lab` or `engine` and `novicePerk` (no INI key: rules of the engine and of the list's perk tree, `ship_rows.py` `MODEL`), `costParity` (`bFollowerSpellCostParity`, ships ON), `reserve` (`fMagickaReserve`, ships 0).
- **Under `lab`** a follower pays `max(0, 1 - Mult*(Base*skill)^Scale)` of the record cost. Everyone else pays the whole record cost: the lab never applied a skill to a foe. The plan's table says a foe paid 0.750 at skill 50. The code took 1.000, so the error was four times, not three.
- **Under `engine`** every body pays `(1 - (Base*skill)^Scale) * Mult` with the skill cut to a whole number, floored at 0. A spell of no skill (actor values 6 to 23) has no curve.
- **With parity** a follower is charged the player's curve where it is the costlier one, under `CostParity.cpp` `Compute`'s own conditions. Foes and summons never are. The player model casts nothing today; `CostOf` gives him his own curve for the day he does.
- **Who reads which number** (`World.h`): `PickCost` = what IAUS, the gambit rows and the gates compare with the pool (the charge, capped at his full pool of the moment less the reserve and half a point; a stream: ONE SECOND of it). `ChargeOf` = what is taken, never under 0 left (a stream: the 2 s the lab plays at once). `EngineGate` = what his OWN AI compares: the engine knows only its own price and the DLL tops the cast up afterwards. `CostOf` = everyone else. `RepriceBook` writes `PickCost` into the live book each step, so a reader of the book is right by itself.
- **A stream** is priced per second beside an effect that is per second (`iaus/SpellBook.cpp:410`), starts when he can pay one second, pays every second and ends when he cannot pay the next (`cast/DirectTarget.cpp:381`). A concentration ward or buff is billed the same way: nothing at the release, a second at each beat.
- **The card's copy** (`GpuRec.h`, `tools/gpu/w0`) holds one cost a spell: the pick's, for a stream the 2 s of it. A follower whose price is above his full pool is charged the capped price there until slice SG-4 gives `SpellR` its charge.

### 34.2 What the record costs: auto-calc spells

A spell without the manual cost flag pays what the engine works out from its effects when the game loads. The number stored in the record is never read. `Data.h EffectCost`, read off 1.6.1170 (id 26504 @0x41A990, summed per effect by id 11321 @0x14C1F0):

`base x max(1, fMagicAreaBaseCostMult x area) x (D x max(1, magnitude)) ^ fMagicCostScale x (Aimed ? fMagicRangeTargetCostMult : 1)`, `D` = duration / 10, and 1 for no duration or a CONCENTRATION effect.

The area and target factors are 1 on all three lists. The review could not reproduce concentration spells because it read their duration of 1 as a tenth: with `D` = 1 they fit, so they are computed too.

| Auto-calc spells whose stored cost equals the formula | Vanilla | Tuxborn | LoreRim |
|---|---|---|---|
| fire and forget | 352 of 388 | 1443 of 1709 | 1486 of 1692 |
| concentration | 96 of 116 | 305 of 368 | 271 of 327 |

The rest are stale or 0 in the record. The Tuxborn field log settles which number the game takes: Mystic Wind (stored 58) was priced from 58.73, Longstride (concentration, stored 13) from 13.49.

| Pool spells the change moves by over 25%: fire and forget / concentration, then those stored as 0 | Vanilla | Tuxborn | LoreRim |
|---|---|---|---|
| followers' pool | 36 / 17, 86 / 10 | 217 / 41, 525 / 100 | 159 / 51, 1090 / 164 |
| foes' | 20 / 8, 2 / 0 | 29 / 6, 14 / 0 | 25 / 3, 1 / 2 |

The lab's own number (`cost0`, a duration not divided by 10) stays as it was: it picks school, tier and row, so the books. The engine's number has its own fields (`costEng0`, `costSchool`).

### 34.3 Perks

- **Foes (`costPerk`).** `extract_cast_perks.py` reads which mastery perk each spell names. `compile_world.py` `npc_cost_perks` then evaluates every EP 38 entry of an actor's perks for each of his spells (armor, race, school, the spell's perk, not dual casting) and writes the product beside his spell list. Vanilla 0 actors of the pool, Tuxborn 379, LoreRim 1646. An entry with a condition the compiler cannot tell is left out and counted (`stats.costPerkUnknown`): on LoreRim the penalty for a stamina under 10 and the one for casting in heavy armor.
- **Followers' novice perks (`spellCostNovice`, switch `novicePerk`).** The perk table skipped every perk without a skill requirement, so no novice spell found its perk. x0.5 on Vanilla, x0.75 on Tuxborn, x0.4 on LoreRim, for a spell that names the novice mastery perk of its school (18, 230 and 211 pool spells).
- **This one moves the books**, because what he can afford decides what he knows. It is a switch of its own for that. `costCurve` and `costParity` alone still fight the same fights with the same spells (trap T4: `Load.h` `costOf` stays the lab's, and so do the strength bands).

### 34.4 The compiled data

`<list>.sim.json` gains `costSchema` (2), `costPerk` per actor, `novicePerk` per spell and `follower.perks.spellCostNovice`. Every field of before is byte for byte the same, and the legacy mode plays the same fights on the old and the new file. The file's hash changes, so every result key of a list changes once: old results of a list are not reused, legacy ones included. Under `costCurve=engine`, `costParity` or `novicePerk` the simulator refuses a file without `costSchema` 2 (exit 2).
TO MAKE THE DATA: `extract_cast_perks.py` for the list, then `compile_world.py --name <list>`.

### 34.5 Still missing: he is NOT the game's mage yet

- **Enchanted gear.** He wears none: no magicka, no regeneration, no school cost from robes, rings and amulets, and no MEO gems. The game's followers do. This is the largest gap and it makes him poorer than the game's.
- **MFO's 15 / 80 / 5 split** of a mage's level points (`progression/Hms.cpp`, on by default). His pool is the record's class share.
- **Dual casting**: neither its cost nor its strength (MFO-B1097).
- **Foes' streams** pay 2 s at once and are gated on 2 s, as before.
- **The effect of a concentration ward or buff** lasts its lab duration from the release and does not end with the stream. Only its price is per second.
- **School-wide cost perks** (Tuxborn's `MAG_*` lines that cover every tier) count for a follower only where the table by school and tier finds them. 9 Tuxborn and 55 LoreRim spells name a mastery perk of another plugin and find none.
- **An auto-calc spell of two schools** takes the curve of its costliest effect for the whole price, the same shortcut `CostParity.cpp` takes.

### 34.6 When he cannot pay (review F6)

The shipped game lets him cast on below the player's price. The road:

1. `CombatStyle` stance: a follower with a class has his stance forced (`scheduler/CombatScan.cpp:1603`) with no look at his magicka. The latch that turns a dry caster to his blade (`:1614` to `:1628`, on `GateCost`) is asked only of a follower without a class.
2. The spell stays in his hands and on the allow list (`CasterConsent.cpp:1362`, and `:778` lets any gambit spell through). Neither list knows a price.
3. His own AI starts the cast and compares his pool with the ENGINE's price.
4. `Diagnostics.cpp:631` reports the cast, `CostParity.cpp` `BillOnMain` tops it up and `Deduct` stops at 0.

MFO's own gates (`cast/CastOn.cpp:321` and the direct roads) are not on that road. Field log 12-22, Tuxborn: 57 of 116 logged top-ups were cut short by an empty pool (Incinerate, player 58.97, engine 17.13, topped up 9.59).
The simulator now does the same: `World.h` `StyleOf` asks the dry latch only of a follower without a class. Whether the game SHOULD allow it is a rule question for marth: as it is, a class mage low on magicka pays about the engine's price, so parity stops counting for him there.

**The test** is `--cost-test` (`CostTest.h`, 39 rows, on the built-in data and on any `--list`), in `run.sh`'s `SIM_CLITEST` and in `test_ship.py` `CostBinary`. It is its own flag because `proof.sh` compares `--util-test`'s text byte for byte.
**TO CHANGE A PRICE: `Data.h` `EffectCost` (the record), `SpellPrices` (the numbers), `World.h` `PickCost` / `ChargeOf` / `EngineGate` / `CostOf` (who reads them). TO ADD A PERK CONDITION: `compile_world.py` `entry_applies`. TO ADD A RULE OF THE ENGINE WITH NO INI KEY: one entry in `ship_rows.py` `MODEL` and its line in `kSwitches`.**

A `<style>-off` cell stands for a follower with the class tree off and the Gambit tab on Auto. With a style picked there the game forces its stance too (`ClassResolve.cpp:93`); measured effect 0.2 points of win rate or less (re-check R2).
A stream his own AI began is judged each beat at the engine's price, as at its start, and topped up; one IAUS began at the player's (re-check R1).

### 34.7 What it does to a fight: a LOOK, not a result

`--world v3`, default tables (made under the old costs), `--potion-worth legacy`, 48 fights in each of the six brackets, seeds 1 to 4, so 1,152 fights a cell and about 1.4 points of noise on a win rate. Every other switch at legacy.
Each cell reads: legacy / `costCurve=engine,costParity=on` / the same with `novicePerk=on` (what the game ships). `dry%` = the share of the fight he cannot pay for his cheapest spell, for a stream one second of it (legacy asks two).

| Class | Vanilla win% | Vanilla dry% | LoreRim win% | LoreRim dry% | Tuxborn win% | Tuxborn dry% |
|---|---|---|---|---|---|---|
| mage | 70.8 / 67.1 / 67.7 | 6.5 / 7.2 / 3.8 | 40.0 / 39.0 / 39.5 | 8.0 / 15.9 / 11.9 | 49.1 / 46.6 / 46.9 | 9.6 / 5.8 / 4.8 |
| evoker | 70.5 / 66.7 / 67.9 | 4.2 / 4.9 / 2.7 | 40.2 / 39.4 / 39.4 | 7.1 / 16.0 / 12.6 | 49.4 / 46.6 / 46.9 | 7.1 / 5.6 / 5.0 |
| healer | 74.7 / 71.4 / 71.9 | 6.0 / 6.8 / 3.8 | 41.6 / 40.5 / 40.8 | 7.5 / 16.4 / 12.5 | 52.4 / 49.3 / 49.3 | 8.5 / 5.6 / 4.9 |
| conjurer | 70.4 / 67.1 / 67.9 | 4.6 / 5.2 / 2.9 | 41.3 / 40.9 / 40.4 | 6.6 / 14.7 / 10.8 | 49.1 / 46.9 / 47.2 | 6.4 / 4.2 / 3.5 |
| knight | 80.1 / 76.5 / 76.7 | 0.0 / 0.0 / 0.0 | 47.7 / 46.9 / 46.8 | 0.0 / 0.0 / 0.0 | 65.9 / 61.6 / 61.5 | 0.0 / 0.0 / 0.0 |

- The knight casts nothing, so his row is the foes alone: enemy casters who pay the engine's price and count their own perks cost him about 3.5 points on Vanilla, 1 on LoreRim and 4.5 on Tuxborn. The mages lose about the same, so most of their loss is the foes, not their own bill.
- On LoreRim a mage stands dry about half again as long as in legacy (it was three times before this round's fixes). He wears no enchanted gear here (34.5), so the game's mage is better off than this.

## 35. The rest of the shipped game (slice SG-4, branch `feat/sim-ship-rest`, 2026-12-22)

Plan: `Docs/research/2026-12/sim-matches-game-plan.md` 3.3 to 3.6. `--ship legacy` is unchanged, byte for byte. Everything below is a row of the ship table (section 31), so a value that moves in `native/` or in an INI fails `ship_table.py --check`.

### 35.1 Two stealth roads instead of one level

| Switch | Key | What it holds |
|---|---|---|
| `sneakInCombat` | `bSneakInCombat` (ships OFF) | the stance all fight, the hold row, the flank bonus, the cloak, the free entry, the stealth scenarios |
| `hideRoad` | `bIausHideRoad` (ships OFF, `target` ON) | the four short runs: hide, flee, back-off, hidden step |

`--stealth off | g1 | hide | g3` stay as names for the four old combinations.
**Hide road ON, sneak OFF** (the game after the movement plan's F2b) is new. He fights standing. A hide run starts from standing and takes the stance by its own claim, at the point or on the way when nobody sees him any more. The claim outlives the pick: it stands until the blow from stealth resolves (a shot or a cast 1.5 s longer), a foe sees him, or he goes down (`World.h` `InStance`, `Ctl::blow`, `Policy.h` `ServiceBlow`, after `Concealment.cpp` `NoteBlow`). A class that does not sneak flees and backs off, and never crouches.
With sneak OFF the stealth SCENARIOS are not in the bracket set, so such a class is measured without them.

### 35.2 The fills

`fillArmor`, `fillHit`, `fillLoss`, `fillSpells`, `fillCasting`, each on its own key (`Data.h` `g_fill*`, `Policy.h` `TellEstimate`). `--no-estimates` still means the four estimates off. **The game ships `bIausFillCasting` OFF**: IAUS is not told that a foe is casting, so under `--ship game` nothing answers an open cast.

### 35.3 The leash, the chase cap and the hand-copied numbers

The leash was one constant (2256). `leash=confidence` is the game's (`Confidence.h` `LeashRadius`): `fLeashMin` + confidence x (`fLeashMax` - `fLeashMin`), x `fClassLeashMult` for a short-leash class, never under `fLeashMin`. One reader: `World.h` `LeashOf`. The chase cap reads the same confidence (`ChaseCap`).
Against one EVEN foe confidence is at most 0.72 (0.90 / 1.25), so the leash is at most 3023 of 4000; one weak or nearly dead foe (weight 0.5) gives 3302. At 20% health with no stamina it is 889, bleeding fast 625.
Read from the table too: `fChaseMin`, `fChaseMax`, `fAversionConjurer`, `fAversionHealer`, the five `iAimBudget*`, `fBlockHoldSeconds`, `fTauntDuration`, `fSuppressWindow`.
**Copied rules without a key** (the confidence and trend formula, the foe weight, one block renewal at 60%, the temperament, the 1.5 s of a shot in the air) are rows of `ship_rows.py` `CONSTS`: check 10 fails when the native number moves or its text is gone.

### 35.4 Configurations

`ship_config.py` `ROLES` says which configuration trains and which may lose nothing. No driver types a name.

| Mode | Trains, holdout, confirm | Gate |
|---|---|---|
| `--ship legacy` (default until SG-5) | `g3` | `off`, `shipped` (the lab of before) |
| `--ship game` | `shipped` | `target` |
| `--ship target` | `target` | `shipped` |

A configuration IS a mode: `target` is `--ship target` after the round's own `--ship game`, and the last one on a line stands. A `--ship-set` stands on top of both. When the two games are the same switches, the pair runs once. The driver refuses at the start a gate the simulator cannot play. The rule texts in `summary.md` still say "g3", "off" and "as shipped" in places, and the summary's first lines say how to read them.
**`target` differs from `shipped` by the hide road alone today.** A row's `target=` in `ship_rows.py` adds the next one.

### 35.5 The GPU benches

- `tools/gpu/dense/rec.py` records `--ship game` by default: each cell at `shipped`, the pooled runs at `target`. New rows for rules whose roads ship OFF: `extra.taunt`, `extra.taunt-mortal` (with `fillMortal`), `extra.legacy-roads`. A recorder of another game records nothing. The old corpus: `--ship legacy`. The full re-record is SG-5's.
- `tools/gpu/w0`: `SpellR` has two prices, `cost` (what his AI compares his magicka with) and `charge` (what the cast takes). A worlds file of the old layout is refused. Test: `charge_check.cpp`, no card needed.

### 35.6 Known differences that stay

- **A healer is worth less here than in the game.** The game offers a self-delivery HEAL to an ally wherever a proxy road serves it (`iaus/Candidates.cpp` `HealServedAtAlly`). The lab sets the ally road for LIGHTS only (`Policy.h`), `Load.h` has no such field, and `KGenerate.h` `HealCastableOn` then refuses the heal for anyone but the caster. This answers the plan's open question. MFO-B1100.
- **The melee HOLD of the leash** (`Scheduler.cpp` `ServiceLeashWithReachHold`: a melee-only follower without a reachable foe is held at `fLeashMin`) has no counterpart. MFO-B1101.
- `kBlowCapMs` (6 s cap of one blow from stealth) is not in the lab: no act there is that long. MFO-B1102.

**The test**: `--ship-test` (`ShipTest.h`, 30 rows, on the built-in data or any `--list`), in `SIM_CLITEST` and `test_ship.py`.
**TO MIRROR ANOTHER NUMBER:** a global in `Data.h`, one `SHIP_NUM` / `SHIP_INT` line in `Ship.h`, one `fight` row in `ship_rows.py`, `ship_table.py --write`, a row in `ShipTest.h` that moves it. A number without a key: one row of `CONSTS`.

## 36. The price of a blocked hit and a posture meter in every world (posture-and-chaos-plan.md slice A, branch `feat/sim-posture`, 2026-12-23)

marth, 2026-12-22: "Id implement the same system lorerim uses in the sim for EVERY game. Which is essentially a posture meter, it takes stamina and posture to block", then "Sorry not to blovck, to take a hit while blocking". So raising and holding a guard is free, and a HIT taken behind it costs stamina and posture.

### 36.1 The switches (`Ship.h`, start values in `Data.h`)

| Switch | `--ship legacy` | `--ship game` | What it is |
|---|---|---|---|
| `blockStamina` | off | engine | A blocked hit costs `fStaminaBlockBase + fStaminaBlockDmgMult x blocked share x damage + fStaminaBlockStaggerMult x stagger`. A bash costs `fStaminaBashBase` (20 before) |
| `blockStaggerTerm` | 0 | 0 | MODEL. The stagger figure of that formula: a plain swing has none, a power attack's is not modelled |
| `guardBreak` | off | model | MODEL, the owner's rule: a blocked hit that leaves no stamina drops the guard. His own AI raises none without stamina for one plain blow of the foe he faces. MFO's held guard asks for none at the raise, as in the game (36.8) |
| `ownGuard` | lab | engine | A fighter's own AI raises his guard at the engine's chance, followers and foes alike (36.7). lab = a roll of the lab's own when a foe's swing starts |
| `ownGuardHold` | 2.5 | 2.5 | MODEL. The cap in seconds on how long that guard is held |
| `ownGuardAsk` | 0.75 | 0.75 | MODEL. He rolls for it once per so many seconds of his last blow |
| `posture` | list | all | off = the vanilla stagger model. list = a list's own Chocolate Poise, nothing elsewhere. all = a world without one plays LoreRim's figures |

`legacy` plays `list`, not `off`: the lab before already gave LoreRim its meter.

### 36.2 The engine's formula, and what was wrong in the plan

FACT by reading 1.6.1170 (not yet seen running): `0x1404184d0`, called once, at `0x1406b86f9`, only while the blocker has stamina. AE 44014 (`0x1407dbd20`) writes the damage it reads (`HitData +0x54`) before armor (`0x1407dbebd`) and before the block (`0x1407dc183`). `+0x5C` is the blocked share, `+0x68` the blow's stagger after the block's own resistance.

The winning values, from each list's compiled GMSTs (the plan's table took 10 for a base that Skyrim.esm sets to 0):

| | base | x damage | x stagger | bash | a blow of 40, 60% blocked, stagger 0.25 |
|---|---|---|---|---|---|
| Skyrim.esm | 0 | 0.25 | 5 | 35 | 7.25 |
| Tuxborn | 10 | 0.25 | 5 | 39.99 | 17.25 |
| LoreRim | 0 | 0.10 | 5 | 20 | 3.65 |

So on LoreRim the stamina side is cheap (2.4 for that blow without a stagger figure) and its posture meter does the work.

### 36.3 The posture meter

`Load.h` `ApplyPosture`, once, after the world's data. A list's own settings always stand. A world without a meter gets `Data.h` `kPostureDefault` (LoreRim's fourteen numbers) and, with `--posture-default <LoreRim.combatmods.json>`, its race and weapon tables. The driver passes that file and its hash is in the store key. The mode line and the headline say `posture=default(LoreRim)`, or `(LoreRim, no race or weapon table)`.
Under `all` LoreRim's Break Stagger bars a new stagger for 2.0 s after one ended (2.5 s for the player). MODEL: only the settings were read.
A `.combatmods.json` from before this slice (no `modsSchema` 2) is refused under `all`, by the simulator and by the driver, and still plays under `legacy`.

### 36.4 The round

- **`posturecheck`**, after the last stage: the final table and the incumbent play the same paired seeds (its own, from 11001) once more with `posture=off`. A list with a posture meter of its own is left out: nobody there plays without it.
  - **A cell fails** when Holm at 0.05 over every cell tested finds it worse AND it loses at least 0.15 J. Its values are held, and the joint gate runs again without them.
  - **A failing cell with no value of its own** has nothing to hold. It keeps the incumbent rows it plays already, the rest of the table ships, and the loss is an open decision (the shared or the companions' values do it).
  - **A world fails** when its cells together, one mean a seed, lose by more than 2 standard errors. Only that holds the whole table.
- `potion_worth.py` takes `--posture-default` like every other run of the round, and the file's hash is in the worth table's stamp.
- The summary prints the guard table per world: blows met by the guard, stamina when one lands, what it takes, guard breaks as a share of the blocked hits.
- With either switch on, `--baseline` rows `blk/f`, `blkSp%`, `blkCost`, `guardBrk/f`, `guardBrk%`, `blkAll/f`, `guardBrkAll/f`, `blkNoSp/f`, and with `--guard-why` a seventh reason `ung2pay%`.

### 36.5 A look, not a result (before the fix round: the numbers of 36.7 replace the guard columns)

16 seeds a cell, `--world v4`, train places, field books, legacy potion prices, the shipped table. "On" is `--ship game`, "off" takes all three switches back (`blockStamina=off,guardBreak=off,posture=list`). J is on minus off, paired, with its standard error. The knight's guard columns, over 96 natural fights:

| World | melee-off | ranged-off | mage-off | knight | Knight: blows guarded, on / off | blocked hits a fight | stamina when one lands | it takes | guard breaks |
|---|---|---|---|---|---|---|---|---|---|
| built-in | +1.48 (1.99) | +0.64 (2.42) | +2.24 (2.20) | +0.26 (1.01) | 3.4% / 4.4% | 0.12 | 49% | 6.1 | 0 |
| Vanilla | +0.93 (1.16) | -0.20 (0.84) | +1.73 (0.81) | +2.20 (0.69) | 4.4% / 2.2% | 0.05 | 52% | 4.7 | 0 |
| Tuxborn | -1.00 (1.37) | +0.77 (1.75) | +1.75 (2.08) | +2.24 (0.66) | 4.4% / 4.4% | 0.08 | 43% | 14.4 | 0.006 a fight (7.7% of them) |
| LoreRim | -0.02 (0.74) | +0.77 (0.96) | -1.45 (1.26) | -1.09 (0.69) | 9.0% / 10.3% | 0.17 | 60% | 4.4 | 0.002 a fight (1.2%) |

- **Guards are rare here**: a classless follower blocks 0 to 0.02 hits a fight, a knight 0.05 to 0.17, everybody together 0.15 to 0.7. So the price of a blocked hit and the guard break (at most 0.4 J, inside its error) decide next to nothing today. What moves a knight in a list without a meter is the meter itself.
- `posturecheck` on real fights, the shipped knight table made worse, 192 paired seeds: his attack weight at 0.3 is flagged (-1.26, se 0.27). His Block weight at 0.2 is not, because it costs him nothing (+0.05, se 0.03).

### 36.6 Not in the simulator

The block share from the list's GMSTs (MFO-B1107), Parrying RPG (B1108), the poise perks (B1109), the posture fact for IAUS (B1110), w0's cost (B1111), the length of a poise stagger (B1112), the stagger figure of a power attack (B1114), a stagger spell on a dragon (B1115), the engine's guard as an ANSWER to a blow and its real asking rate (B1120), w0's own guard (B1121).
**TO CHANGE WHAT A BLOCKED HIT COSTS:** `World.h` `PayBlock` / `BlockCost`. **WHEN A GUARD IS REFUSED:** `CanGuard` (his own AI's). **WHEN HE GUARDS BY HIMSELF:** `OwnGuard`, how long `OwnHold`, what ends it `OwnGuardStep`. **THE DEFAULT METER:** `Data.h` `kPostureDefault`. Tests: `ShipTest.h`, the block "the price of a blocked hit".

### 36.7 A fighter's own guard (`ownGuard`, the fix round, 2026-12-23)

READ in 1.6.1170 (sha256 f40f02fa...), not yet seen running:

| What | Where | Rule |
|---|---|---|
| Chance | `0x1408dce60`, rolled at `0x14041fd40` | lerp(`fCombatBlockChanceMin`, `Max`, the style's defence) x (a shield ? 1 : `fCombatBlockChanceWeaponMult`) |
| Start test | `0x14086ae30` | the target fights hand to hand (`0x140853d80`), faces him (`0x140852c30`), is not blocking (`0x14069c3e0`, by its use), is not backing off, and is near enough (`0x1408dcec0`) |
| Time | `0x1408dcfe0` | lerp over `fCombatBlockTimeMin` / `Mid` / `Max` by 2 x defence - 1 |
| Early end | `0x14086b0e0`, `0x1408dcf50` | past lerp(`fCombatBlockStopDistanceMin`, `Max`, defence) + radii + reach |
| Asking | tree builder `0x14086b780` | a repeat with a 0.25 s idle, in a slot BESIDE the melee slot |

| | chance min / max | x without a shield | time min / mid / max |
|---|---|---|---|
| Vanilla | 0 / 1 | 0.25 | 4 / 8 / 10000 |
| Tuxborn | 0 / 1 | 0.25 | 4 / 8 / 16 |
| LoreRim | 0.4 / 0.5 | 1 | 1.25 / 2.5 / 5 |

**Two MODELS, because how the block slot and the melee slot share his body was not read:** before each blow he rolls once per 0.75 s that his last blow took (at least once), and the time is capped at 2.5 s. One Deck log line settles both (MFO-B1119).
- The time of the blow matters: asked once a blow, whatever its length, a two-handed follower on Tuxborn blocked 2.7% and a one-handed one 5.3%.
- One place for everybody: `World.h` `OwnGuard`, called from `Brain` before the blow is chosen. The player model keeps the lab's roll.
- After a guard comes the blow, so a chance of 1 never ends his blows.
- A cast or a stream on his left hand, a bow drawn or spells in his hands: no guard. MFO's own held guard takes over his, and so does any other action.
- The draw is a hash of the fight, the body and his own count of asks: no new draw site, nothing taken from the fight's streams, and two arms that part in time still draw alike.
- A list file without these settings is refused under `engine`, like the stamina settings.

**A look, not a result** (`_tuning/posture/look2.py`, 16 seeds a cell, `--ship game`, `ownGuard=engine` minus `lab`, paired, standard error in brackets):

| World | melee-off | ranged-off | mage-off | knight |
|---|---|---|---|---|
| built-in | +2.82 (1.58) | +5.15 (1.35) | +5.63 (1.41) | -2.46 (0.92) |
| Vanilla | +1.00 (0.57) | +0.64 (0.51) | -0.96 (0.85) | -0.74 (0.49) |
| Tuxborn | -0.30 (1.15) | -0.69 (0.75) | -0.29 (1.41) | -2.98 (0.53) |
| LoreRim | -0.03 (1.60) | +1.03 (1.46) | -0.08 (1.18) | -0.89 (1.42) |

Melee blows that met a guard, out of all that landed on a man with something to block with (256 natural fights). Followers without a shield are the classless melee cell's party, with a shield the knight; foes are those of the classless melee cell:

| World | follower, shield | follower, no shield | foe, shield | foe, two-handed | foe, one-handed | the knight before (`lab`, all blows on him) |
|---|---|---|---|---|---|---|
| built-in | 34.3% | 7.9% | none | 27.5% | 18.6% | 3.8% |
| Vanilla | 29.2% | 6.4% | 15.2% | 7.2% | 4.0% | 4.1% |
| Tuxborn | 26.7% | 6.9% | 25.2% | 5.6% | 3.4% | 4.7% |
| LoreRim | 31.1% | 14.6% | 22.6% | 17.6% | 11.7% | 9.9% |

**The fit.** The classless cell carries a one-handed weapon, so a private build gave it a two-handed one (`look2h.txt`): on Tuxborn **6.5%** of the melee blows on it meet a guard (Deck 2026-12-22: 5 to 9%, Adelinda 8.8%, Cicero 4.4%). Vanilla 5.6%, LoreRim 11.3%, built-in 7.4%. That is one seed of 256 fights with about 13 blocked blows on the subject, and the Deck's 8.8% is 28 of 320 (standard error 1.6): a rough fit, not a measurement. The Deck fixes one number, not two: a cap of 1.5 s with a try each 0.5 s gives 5.3%, 4 s with a try a second 6.0%.
- What it moves: the shipped knight loses 0.7 to 3 J, about 5 standard errors on Tuxborn. The guard itself costs it (Opus re-check, 12 seeds, Tuxborn): he guards 16% of his time, deals 20% less and takes 12% less; with only the party guarding he loses 5.2 (0.9), with only the foes guarding he gains 2.3 (1.1). So what a shield is worth hangs on the two models below the fit, not on the blocked share alone (MFO-B1122). The classless cells gain on the built-in world and stay near their errors on the lists.

**The recoil off a shield is no stagger:** it has its own path (`Stagger(.., recoil)`), and Break Stagger's bar counts from `staggerEnd`, which only a real stagger writes. So blocking a man no longer makes him immune for 2 s.

### 36.8 MFO's held guard and stamina

Harbinger's hold asks for no stamina at the raise (`CombatMoveBlock.cpp` `CannotGuard`) and ends when the guard is down and stamina is 0 (`:447`). The simulator now does the same: the raise is free, the blow that leaves none drops the guard, then MFO's 1.5 s rest. No dead loop: at no stamina for a whole minute, with a blow a second, he raises 30 times and all 30 meet a blow (`ShipTest.h`). A guard of his own AI that breaks starts no rest: that rest is MFO's rule.

## 37. What the fighters wear, and where a follower's attribute points go (slice EQ-3, branch `feat/gear-dressing`, 2026-12-23)

Plan: `Docs/research/2026-12/equipment-round-plan.md` 2.2 to 2.4. Code: `tools/iaus_sim/Dress.h` (everything), `GearReport.h` (what it says), `GearTest.h` (`--gear-test`, 36 rows). Three ship switches, off in legacy. Ship hash `d08dec46d8c27ac1`. (With section 39's two switches: `68d9e8b29cc91841`.)

| switch | `--ship game` | what it does |
|---|---|---|
| `gear` | on (MODEL) | followers and the player wear pieces of their list and level, picked by the DLL's own judge (`KGear.h` `PickOutfit`); foes and summoned creatures wear the enchantments of their records |
| `gearJudge` | `shipped` (MODEL) | the judge's table: `GearTuning{}`, today the dearest piece for a mage. `fitted` = `--gear-set`, until `gear.txt` exists |
| `hmsSplit` | on = `bHmsRedistribute` | from the level he joined on, his points go to the pools below his class's share (`progression/HmsRows.h`, the converge rule of `Hms.cpp`) |

### 37.1 How a follower is dressed

He is built bare as before, with every draw of before. Then, out of a hash of the fight's seed and his place in it, each slot is offered `--gear-k` pieces (4, MODEL) at or below his level that he could wear; a larger k only adds pieces, and every arm of a paired comparison is offered the same. The plain pieces of his kit are offered as worn. The judge sees him bare (trap T6). His armor type is his kit's (MODEL). The strength bands read everybody bare, so the same seed is the same fight, foes and places, with gear on or off and with either judge.

With no pieces in the file he is the build of before to the bit, and every number of the run is the number of `gear=off` (checked on LoreRim and Tuxborn, four classes). The built-in world has no gear data: gear on is gear off there.

### 37.2 What is played, what is not

Played: the three pools, their recovery (flat on the rate, percent on the multiplier), fire, frost, shock, poison and magic resistance, armor rating, a skill itself, and a skill's Modifier and PowerModifier values where a perk of the wearer reads them (`readers` of the gear file) for spell cost, spell magnitude, spell duration or attack damage. An effect no perk of his reads is listed as `dead`. On Vanilla that is every school cost ring: followers hold none of those perks.

NOT played, printed as `gear unmodelled` in the header of every run with gear on: conditioned effects, scripts and other archetypes, the values the lab has no use for (movement, reflect, ward, noise and the like), LoreRim's weapon and block Modifiers (MFO-B1138), the second value of an effect with two, gem sockets, the race flag for health recovery in a fight (bit 19, not in the world's data). The weight of what he wears reaches nothing (MFO-B1137). `--steal-lab` and `--cost-test` build their men bare.

### 37.3 The dry rate of a mage (owner, 2026-12-22)

Share of his time he cannot pay his cheapest spell, classless mage, percent, 12 seeds x 480 fights, mean of the six brackets, in brackets the paired move and its standard error. Sensible = `clothingByValue 0, goldTie 1, ratedEffects 1, fromWearer 1, wholeOutfit 1, swapMargin 0.05`.

| | before | split only | gear only | shipped judge | sensible table |
|---|---|---|---|---|---|
| LoreRim | 13.2 | 11.1 (-2.1, 0.4) | 11.5 (-1.7, 0.4) | 10.3 (-2.9, 0.4) | 7.7 (-5.5, 0.3) |
| Tuxborn | 4.1 | 3.1 (-1.0, 0.1) | 3.5 (-0.6, 0.2) | 2.5 (-1.6, 0.2) | 2.2 (-1.9, 0.1) |
| Vanilla | 3.6 | 2.5 (-1.1, 0.2) | 2.7 (-0.9, 0.1) | 1.9 (-1.6, 0.1) | 1.3 (-2.3, 0.2) |

The shipped judge gives him clothes of the highest price, mostly without an effect; only ring and amulet do something. The sensible table gives him robes with magicka recovery: LoreRim 1.14 magicka a second in a fight bare, 1.68 shipped, 2.48 sensible. His spells cost hardly less either way (111 to 108): a piece takes 5 to 17% off ONE school (median 10), and the shipped judge does not look for it. So on LoreRim gear covers the steep costs by recovery and pool, not by price.

### 37.4 How the fights moved (a look, no verdict)

J of the classless followers, 24 paired seeds, `--ship game` with and without the three switches. The player is dressed too.

| | LoreRim | Tuxborn | Vanilla |
|---|---|---|---|
| melee | +2.7 (1.3) | -0.2 (0.8) | +0.9 (0.6) |
| ranged | +2.7 (0.7) | -0.6 (0.8) | +0.7 (0.7) |
| mage | +4.5 (1.4) | -0.8 (1.2) | +0.0 (0.6) |

The split alone costs health (melee on Vanilla 370 to 293 on average over levels 12 to 45) and moves J by -1.4 to +1.4, within two standard errors everywhere. The foes' enchantments alone move nothing beyond a standard error: 862 of 6778 records on LoreRim, 201 of 7582 on Tuxborn, 577 of 5753 on Vanilla have one the lab plays, mostly magicka recovery on robes.

### 37.5 For EQ-4

`--gear-swap <slot>=<piece id|none>` puts one piece on the subject, or nothing, after the judge has chosen; what the piece covers comes off; his offers, the other slots, the party and the fight stay. `--gear-report <class>` prints every offer and pick with its id. The world part of the ship line, and so every key made from it, names the file, k, the fitted table and the swap. The driver keys every result by the gear file and refuses a list without one.

## 38. What gear is worth, measured in fights (slice EQ-4, branch `feat/gear-round`, 2026-12-23)

Stage `gear` of `tune_driver.py`, code `tools/iaus_sim/gear_round.py`, first search stage of `rounds/worth.json` (`prep,gear,worth,joint,recalib,summary`). Lists only: the built-in world has no gear. It is a function of the result store, so a stopped round goes on with the same command.

### 38.1 The steps

1. **Marginal table.** Three followers without the classes add-on, three level bands (12-22, 23-33, 34-45), three lists. On the same fights: his own outfit, each slot emptied, and one piece in one slot, up to 8 pieces a slot. Every piece is one that everybody in the band may wear. The strongest of each effect comes first, then pieces spread over the rest.
2. **Fit.** The simulator says what the judge saw of every outfit (`--gear-facts`, one column a row of the judge's table, unit x column = the judge's worth). J is fitted to those columns within each set of shared fights, errors by set of fights. A row is fitted when its slope is 3 errors above 0. A slope 3 errors BELOW 0, or two followers with opposite clear signs, is held at its default and named. Everything else is "no signal" and keeps its default. It is never read as worth 0. One factor brings J to the judge's units: the fitted rows spread his worths as widely as their defaults did. The RATIOS between the fitted rows are the result, so no row is cut at the end of its range by itself: the factor is lowered for all of them until the largest fits. A row that is then under its lower end is held at its default and named. The report prints the factor, and for every row what the table then claims a unit is worth beside what was measured, because lowering the factor makes the rows that kept their default count for more.
3. **Blocking (MFO-B1122).** The stamina and armor rows with a signal are fitted again with hold 4 / ask 1, hold 1.5 / ask 0.5 and without the stamina refusal, on the same arms. A sign or an order that turns holds the row.
4. **Margin.** The smallest swap margin without a flip when his numbers move by 3% (`--gear-flip`, MODEL).
5. **Outfit oracle and regret**, on seeds no fit read. The best measured outfit is played whole, and every judge picks from the same measured pieces. A hood that takes a hooded robe off is charged for the hood alone: the columns that went missing with the robe are counted one by one, priced by the fit and given back, and the robe is paid in the body slot. The fit's word on a piece is read from the columns he really got, not from the listed ones (armor is capped). The best of many noisy means is mostly luck, so each gain is drawn towards what the fit says of the piece by its own noise (`steadied`).
6. **Does the fitted table go on?** Only when it beats the DEFAULT WEIGHTS with the same switches on the regret seeds by more than its error. Else the default weights go on and the verdict says why. A single row with a signal has nothing to be compared with, so its table is the default one.
7. **Second pass** around the outfits of the table that goes on, both passes fitted together. It replaces a fitted table only when it lowers the regret by more than its error. After a pass without a signal it stands on its own signals.
8. **Reports, never a gate:** regret at 2, 4 and 8 pieces a slot, joining level 10 and 25, the whole party by the table, the mage's dry time.
9. **Gate:** all 15 cells on the lists, both configurations, held-out places and seeds. No cell worse, the party rows, the three followers gain beyond 2 errors at the round's configuration, not worse than the same switches at default weights, the built-in world the same to the bit.

"Default" (the tuner's shared line) is no cell of the simulator. It is the mean of the three followers, and there is ONE table for everybody.

The table under test dresses the measured follower alone. His companions, the player among them, wear the shipped judge's pick in every arm (owner, 2026-12-23, MFO-B1144). The same holds for the values they decide by: companions play the base arm's table (39.3, MFO-B1156).

### 38.2 What is not fitted

`castingLead` is held at 1, it moves the magicka and school rows together (MFO-B1132). Carry weight, the other skills and disease resistance are read by no fight. A shield has no price from this round: no classless cell carries one.

### 38.3 Where the table goes

Nothing that searches or decides what ships plays it: `final_sets()` holds only what ships, so the potion search and the joint's cells, class card, held-out check and oracle gate all play the potions on followers the SHIPPED judge dresses, because that is what the game does until EQ-6. Potions and gear together are played once more on the held-out places as a report (`stages.joint.with_gear`). When no potion value is kept, nothing would ship and the joint plays nothing. `<round>/gear.txt` holds the table and the summary says why it is not live: no shipped game reads it before EQ-5 (loader) and EQ-6 (judge). `live/table.py` refuses a `gear.*` row, `rounds/worth.json` does not list it under `ships`.

When the gear table ships (EQ-6), the potions need a new search on followers dressed by it: a value found with gear that does not ship could cost every potion value at the joint (review-eq4-2 R1).

A round that moved a switch (`--ship-set`) or went on over a moved tree (`--ship-accept`) runs and reports and never ships (`wrong_mode`, `round_delta`).

### 38.4 The pilot (2026-12-23, no result; the regret numbers are from before the hood's columns were priced, 38.1 step 5)

LoreRim, levels 23 to 33, 120 pieces, 64 seeds, one pass, 30,560 seed runs. Slopes in J a unit of the judge's worth, error in brackets.

| Row | Slope | Errors above 0 | Verdict |
|---|---|---|---|
| armorWeight | +0.0027 (0.0006) | 4.4 | signal (fighter +0.0068, archer +0.0020) |
| unitSkill | +0.050 (0.020) | 2.6 | no signal yet |
| unitArmorRating | +0.0020 (0.0009) | 2.3 | no signal yet |
| unitStaminaRateMult | +0.0007 (0.0003) | 2.0 | no signal yet |
| unitMagicka | +0.022 (0.013) | 1.6 | no signal yet |
| the other nine measured | | below 1.4 | no signal |
| flat health, stamina and magicka rates | | | no piece there has them |

The full round has 18 times these fights, so errors about 4 times smaller: 1.6 becomes about 6.8 if the effect is real.

Regret, the best measured outfit ahead by: shipped judge 0.71 J (0.39), the ruled switches at default weights 0.50 (0.37). With one row fitted the table IS the default weights, because a single row has nothing to be compared with. So the pilot says nothing of what the fit adds. The switches over the shipped judge: +0.21 (0.28) on the measured pieces, +0.08 (0.28) on his own offers, joined at 25 +0.78 (0.28), at 10 +0.22 (0.29). The mage is out of magicka 7.0% of a fight with the shipped judge, 5.9% with the switches. Gate at 16 seeds: not passed (-0.06, 0.66).

Gear moves J by a few tenths. The gate sees a gain of about 0.2 J at its 288 seeds a follower. A smaller one does not ship, and the report says so.

Blocking: armorWeight keeps sign and order under all three other models (+0.0028, +0.0023, +0.0028), nothing held.

### 38.5 Cost

Printed by the driver at the start, or alone with `--estimate`. From timed runs of 2026-12-23. CPU hours: prep 18, gear 38.6 (marginal 7.3 a pass, blocking 14.6, regret 1.1 a pass, reports 3.1, gate 4.2), worth 25, joint 80 (its oracle gate, casters above all), recalib about 0. In all about 13.5 h on 12 cores and 23 h on 7. When no potion value is kept the joint costs nothing: about 7 h and 12 h. These are the figures of before section 39, where the player is a script; 39.4 has the present ones.

## 39. The player is one more follower (backlog B1148, branch `feat/player-as-follower`, 2026-12-23)

The owner, 2026-12-23: the player should not be treated "any differently to another follower for all purposes, they learn to fight together the same way they learn to fight with the player." Before, he was a script: weapons only, 80 arrows, four potions at 35% of his health, a guard rule of the lab's own, and foes who liked him 1.25 times better.

One ship switch, `playerFollower`: on under `--ship game` (MODEL), off in legacy, which is unchanged byte for byte. With it off, `--ship game` is the game mode of before. A second switch, `matesBase` (39.3), says whose table the companions play. Ship hash with both `68d9e8b29cc91841`.

### 39.1 What he is now

He is a classless follower mate, made by the followers' own code (`Setup.h` `MakeFollower`; `AddFollower` is that and a push). Same draws, same man: pools, skills, weapon, armor, spells, kit, potions, gate, style, attribute points and clothes (`ShipTest.h` compares them field by field). His family is drawn as before; melee, ranged and mage were all three in the draw already.

He runs the followers' brain (`Policy.h` `PlayerBrain`), their engine AI beneath it, and their guard. He casts what he knows. Foes pick him as they pick a mate: the factor 1.25 had no source.

His controller is the LAST of `Fight::ctl`. `Fight::Followers()` is the list without him. So `ctl[0]` stays the measured subject.

**His rhythm.** The game's scheduler serves one follower a tick (0.133 s) and never the player. So he takes no tick of theirs, and each follower waits exactly as long as in the game. His own turn comes every n + 1 ticks beside n followers, which is what a follower has in a party with one more in it. A turn each lap was built first: beside one follower he then decided each 0.133 s, twice as often as any second man in a party, and cost twice as much (39.4).

### 39.2 What stays his

Facts of the game only. The list with its places is at `Data.h` `g_playerFollower`.

| What | Why |
|---|---|
| the difficulty multipliers | the engine applies them to the player reference, both ways |
| the resistance cap | `fPlayerMaxResistance` reads a player target only |
| the stagger immunity | the posture mod has its own figure for the player |
| the price of his spells | the engine prices his casts on the player's skill curve; nothing is topped up afterwards |
| his death ends the fight | a player has no downed state. His brain knows it (`Snapshot::mortal`) |
| no leash | the leash is measured from the player |
| he is not counted as a follower | Dynamic Follower Scaling, a lap of the pump and the reports count the followers |
| some hazards hurt only him | the record's own flag |

In his own picture nobody is "the player": his mates are allies, like any others. That follows from the rule and costs nothing: he is never his own anchor.

### 39.3 The subject stays the subject

- J and its parts, downs, spent potions and gold, guard meters and the DAMAGE report count `Followers()`. He enters J where he did before: his death loses the fight.
- Only the subject plays the table under test. Everybody beside him, the player and the other followers alike, plays the BASE ARM's table in both arms (below).
- The oracle never controls him, by its turns or by its orders. He plays on with his brain inside its rollouts.
- Followers, foes and places of a seed are the same with the switch on or off (his extra draws have a stream of their own), so before and after are paired.
- His spells count in the party's strength as a mate's do, so a fight drawn to a strength ratio meets foes to match.

**The base arm's table** (backlog B1156, branch `feat/mates-base-table`, ship switch `matesBase`, on under `--ship game`, off in legacy). The base is what the round compares against: the live table as the round plays it, never the compiled defaults.

- *What it holds.* The shared `--set` values, the weights, the class curves and the T1 rows. A class package under search was the subject's alone before and still is; a mate has his class's own.
- *How it travels.* `--base-ends` on the simulator's command: what stands before it is the base, what follows is the candidate on top of it. The driver writes it in one place, at the end of the round's wrapper (`tune_driver.py` `wrapper_texts`), behind the live values. No command carries a second one. Without the marker the base is the compiled table.
- *In the simulator.* `sim.cpp` fills `BaseTuning()`, `g_baseCells` and the base weights. Three readers: `Policy.h` `TableFor` (a decision, also inside an oracle's rollout), `World.h` `TableOf` (a body's own times), `Setup.h` `MakeFollower` (class row, weights, rows).
- *In the key.* Every key holds `base:<hash>`, read off the wrapper's own command, so the key and what is played cannot part. It stands beside `bin:`, and verified reuse between two binaries never crosses it.
- *What is not per man*, so no candidate may hold one: `util.*` and `kit.*` (the world), `const.*` (one number a program), `loot.*` (the loot world has one table), the three windows of a party burst (B1158) and the movement pass (off in the rounds).
- With the same table in both places nothing moves. Measured on two worlds against the program of before: on the compiled table every number is the same to the bit; on the live table too, with the scripted player. The one difference is the player, who left the compiled table for the live one.

What each check of a round now compares:

| Check | One follower on the candidate, all others on the base |
|---|---|
| search, holdout, gates | A class value can move only its own class's cells, so a melee, ranged or mage row is gated on its own cell (`moved_cells`), not on all fifteen. Legacy keeps all |
| the oracle and its rollouts | The oracle plans for the subject, on top of the subject's table. Mates and player decide by the base table inside a rollout as in the fight |
| oracle gate | The oracle runs on each of the two tables; his companions are the same in both |
| class cards | Read the subject alone, start table against final table, same companions |
| shape gate | Read from the oracle gate's own runs, so the same rule. `ORACLE-OUT` now means the subject's table moved the oracle, not his mates' |
| the joint's cells and leave-one-out | The cells as above. Each T1 value is left out on the cell it can move. On all fifteen its effect would be divided by fifteen before it meets the bar's floor of 0.05 J |
| held-out checks | The same rule, on the held-out wrapper, which ends with the same base |
| `revalidate` | The live table is the candidate there, so the base is the compiled table: the subject plays the live values beside companions on the compiled ones |

**One report, never a gate:** `stages.joint.whole_party`. In the game every follower gets the values, so the final table is played once more on the held-out places with the whole party on it (`--mates same`). It is compared with the base arm, and no verdict reads it.

Staged scenes (`--spot-test`) keep the scripted player: there he is a prop on a mark. `--mode-*` fights use the switch; their "passive" player still hits for almost nothing.

### 39.4 Cost

CPU seconds, the same binary and commands with the switch off and on, run side by side.

| Run | Before | After | Factor |
|---|---|---|---|
| J runs, 15 cells on three worlds, 8 seeds of 48 fights each | 231 s | 269 s | 1.17 |
| of these: built-in / LoreRim / Vanilla | 67 / 80 / 84 s | 81 / 95 / 94 s | 1.20 / 1.19 / 1.12 |
| oracle gap runs, 15 pairs, three lists | | | 1.5 (90% range 1.2 to 1.9) |

A gap run's cost swings by a factor of two either way from seed to seed, because a handful of long fights carry it. Per rollout it is about 1.35.

Turning each lap instead of each n + 1 ticks cost 1.27 on the J runs and about 2 on the gap runs seen. A profile of the J runs put nearly all of it in his decisions: twice as many of them. That was the avoidable part and is gone. What is left is one more brain. He moves like a mate of his family (share of the time, distance to the nearest foe), so he does not roam for want of a leash.

For the round's estimate of 13.5 hours: about 82 of its 162 CPU hours are J runs and 80 the joint stage with its oracle gate. At 1.17 and 1.5 that is a factor of about 1.3, so about 18 hours; between 1.2 and 1.5 with the range above.

**With the base arm's table (39.3)**, the program and the commands of before against those of after, side by side:

| What | Factor |
|---|---|
| the switch alone: oracle runs with the same fights on both sides, 1024 s and 1023 s | 1.00 |
| J runs, 15 cells on four worlds, 119 pairs of 8 seeds | 1.00 (0.99 to 1.00) |
| oracle runs of one natural fight, 39 pairs on 39 different cell and seed draws, CPU a rollout | 0.96 (se 0.03) |
| the same runs, whole run, log mean | 0.90 (90% range 0.79 to 1.02) |

So it costs nothing. What changes the time of a single run is the player's other table, which plays other fights. Five full gap runs on one seed read 1.6, which was that seed.

Hours on 12 cores, as a range, because the joint's oracle gate (720 runs) decides them and its cost is not well known:

| Round | Low end | High end |
|---|---|---|
| `worth` (gear) with a kept potion value | 17 | 22 |
| `worth` without one (no joint) | 8 | 8 |
| `revalidate` | 11 | 16 |

The low end is 38.5's timed figures times section 39's measured factors, J 1.17 and oracle 1.39 (28 pairs, no caster among them). The high end rests on a tiny `revalidate` stopped at 58 of its 60 oracle runs: all 15 cells, two lists, one seed, 16,582 CPU seconds, so about 270 a run of two fights. A run of the real gate plays five, about 3.2 times as much on the cells measured both ways: 170 CPU hours for the gate instead of 111. Two single runs had passed 1,900 CPU seconds each, so a stage can wait long for its last run.

`revalidate` leaves its eleven T1 values out on one cell each: less than half a CPU hour, against about 21 on all fifteen. The report with the whole party is 360 runs without the oracle in either round, a matter of minutes.

### 39.5 Tests

`--ship-test` has 26 rows for him, checked by 30 planted faults, one a rule, each in its own copy of the tools: every one turns its own row red.

B1156 added ten rows there and one in `--gear-test`: his kit, the price of his spells once he is dressed, his stagger immunity, the difficulty multipliers, no class package on him, his decisions inside an oracle's rollout, and five for the base arm's table. `test_ship.py` checks the marker on the real program, `test_tune_driver.py` the one place, the key, the report and the leave-one-out. 24 more planted faults, each caught by its own row: seven for the player's facts, eight for who reads which table, six for the marker, and one each for the key, the report and the leave-one-out.

### 39.6 Before and after

The switch off against on, `--ship game`, the shipped live table, 128 paired seeds of 48 fights a cell. Difference with its standard error. "Default" is the mean of the three classless cells of a seed.

| List | Cell | J before | J after | J difference | wins (points) | player deaths (points) |
|---|---|---|---|---|---|---|
| LoreRim | default | 85.4 | 88.4 | +3.1 (0.5) | +1.6 (0.3) | -1.7 (0.3) |
| | ranged | 84.3 | 86.8 | +2.4 (0.8) | +1.2 (0.6) | -1.2 (0.6) |
| | melee | 90.7 | 97.3 | +6.6 (0.8) | +3.8 (0.6) | -4.0 (0.6) |
| | mage | 81.0 | 81.3 | +0.2 (0.8) | -0.1 (0.5) | 0.0 (0.5) |
| Tuxborn | default | 108.4 | 111.4 | +3.1 (0.5) | +1.5 (0.3) | -1.5 (0.3) |
| | ranged | 102.9 | 106.0 | +3.1 (0.8) | +1.5 (0.6) | -1.5 (0.6) |
| | melee | 111.4 | 116.5 | +5.1 (0.7) | +2.7 (0.5) | -2.8 (0.5) |
| | mage | 110.9 | 111.8 | +1.0 (0.8) | +0.2 (0.5) | -0.2 (0.5) |
| Vanilla | default | 127.2 | 128.0 | +0.8 (0.3) | 0.0 (0.2) | 0.0 (0.2) |
| | ranged | 125.3 | 126.2 | +0.9 (0.6) | +0.1 (0.4) | -0.1 (0.4) |
| | melee | 129.1 | 129.7 | +0.6 (0.5) | -0.2 (0.3) | +0.2 (0.3) |
| | mage | 127.3 | 128.1 | +0.8 (0.6) | +0.1 (0.4) | 0.0 (0.4) |

He is a better companion where fights are hard, most of all beside a melee follower. Other followers go down more often (LoreRim 0.08 to 0.20 a fight, Tuxborn 0.02 to 0.05): foes no longer prefer him. Nothing was tuned against this. A J from before this switch is not comparable with one after it.

## 40. A foe chooses his target as the game does (slice F1, branch `feat/foe-target`, 2026-12-23)

Switch `foeTarget`, `lab` or `engine`, `lab` in every mode. One later commit flips all foe rules together. The table, the addresses and the marks: `tools/iaus_sim/FoeAi.h`, printed by `--foe-rules`.

### 40.1 The rule, read on 1.6.1170 and 1.5.97

A foe scores everybody his group knows, about once a second, 3 s after a change. The best score wins.

| Term | Value | Mark |
|---|---|---|
| He sees him: line of sight on the last detection pass, under 2 s old | +1000 | READ |
| Not in sight now, but his current target and seen under 2 s ago | +1000 | READ |
| In his view cone | +100 | READ |
| His current target | +100 | READ |
| Both hold a melee weapon or nothing, or neither does: by the stance, before the first one by what they carry | +100 | READ |
| Nearness, nothing from 2048 units on | up to +1000 | READ |
| Others already attack him | a number nothing writes | INFERRED 0 |
| Outside his combat area, a sphere, for one without a bow or spell | -2000 | READ, NOT PLAYED: the simulator has no combat area |
| Fleeing | -500 | READ |

**Who hit him is not in it.** The record behind the first +1000 (`0x68F7A0`) was first taken for a hit record, and the plan was built on that. Two independent readings say otherwise. It is the detection state of the pair: `0x7B1AF0` (42760) fills it from the outputs of `CalculateDetection` (+0x15 line of sight, +0x14 view cone, +0x18 last in sight, +0x38 last pass), called by the detection job (`0x7B0DD3`), by `ForceDetect` (`0x68FB12`) and by `0x80CF30`. So in an open place, where he sees everybody, a foe goes for the nearest and leaves him only for one more than 205 units nearer. A blow draws nobody.

Not seen running. A Deck log of target changes with distance and age of the last hit settles it.

### 40.2 What stands in front of it

A taunt or an order names the target; the selector runs on underneath, so its own pick is back when the pin ends. Aversion works where Harbinger does it: when an ask lands on the claimant, the scorer's next best is taken, unless that one flees or cannot be reached. Then the claimant stays. `--disengage-dnd` makes the foe ask at once. A scenario that opens with the foes on the player puts them beside him, 90 units off, as they would be in the game with him for their current target. That moves every foe of such a scenario, archers, a dragon and the two dark interiors that open at 1100 units too, not blades only. The rule itself then keeps them there. Under `lab` they open where they did.

### 40.3 Stand-ins

Between two equal scores the engine keeps the first in its group's list, which grows at its end (READ, 0x803A10 (44704)): whom they noticed first. Here that is the nearer one (MODEL). Until 2026-12-30 it was the first in the fight, the player, for everybody past 2048 units (42.5). A foe whose group has lost everybody has no target, as before: how he searches is unread. The encounter zone test is not modelled.

Two gaps. The rule's clocks stop while he is busy, in a blow or a stagger, where the engine's run on. And a current target he has not seen for 2 s is dropped like anybody else, where the engine keeps looking for him.

### 40.4 Before and after

`lab` against `engine`, `--ship game`, the live table, seeds 9201 to 9328, 24 natural fights a seed and cell. The knight plays his three scenarios too, 48 fights each, and they are half of his J. Paired difference with its standard error. "Default" is the mean of the three classless cells of a seed.

| List | Cell | J lab | J engine | difference, 128 seeds | the first 16 | player deaths, points | other followers down a fight |
|---|---|---|---|---|---|---|---|
| LoreRim | default | 87.8 | 84.8 | -3.0 (0.4) | -4.0 (1.1) | +2.0 (0.3) | -0.03 (0.01) |
| | melee | 96.0 | 93.7 | -2.2 (0.7) | -2.4 (2.1) | +1.5 (0.5) | +0.01 (0.01) |
| | ranged | 86.4 | 82.6 | -3.8 (0.7) | -4.6 (1.9) | +2.5 (0.5) | -0.05 (0.01) |
| | mage | 81.1 | 77.9 | -3.2 (0.8) | -5.0 (1.7) | +2.1 (0.5) | -0.05 (0.01) |
| | knight | 48.4 | 43.9 | -4.5 (0.4) | -4.2 (1.1) | +4.1 (0.2) | +0.00 (0.00) |
| Tuxborn | default | 110.5 | 106.2 | -4.2 (0.5) | -3.7 (1.3) | +2.8 (0.3) | -0.00 (0.00) |
| | melee | 115.4 | 112.6 | -2.8 (0.7) | -0.4 (1.9) | +1.9 (0.5) | +0.01 (0.01) |
| | ranged | 106.2 | 100.6 | -5.6 (0.8) | -5.5 (2.0) | +3.8 (0.6) | -0.00 (0.01) |
| | mage | 109.8 | 105.5 | -4.3 (0.9) | -5.3 (3.0) | +2.8 (0.6) | -0.01 (0.00) |
| | knight | 61.3 | 60.7 | -0.6 (0.4) | -1.1 (1.0) | -0.1 (0.3) | -0.07 (0.00) |
| Vanilla | default | 127.6 | 126.0 | -1.6 (0.3) | -2.2 (0.9) | +1.0 (0.2) | +0.00 (0.00) |
| | melee | 130.1 | 129.1 | -1.0 (0.4) | -1.8 (1.6) | +0.6 (0.3) | -0.00 (0.00) |
| | ranged | 124.3 | 122.4 | -1.9 (0.6) | -2.6 (1.4) | +1.1 (0.4) | +0.00 (0.00) |
| | mage | 128.4 | 126.5 | -1.9 (0.5) | -2.1 (1.7) | +1.2 (0.4) | +0.01 (0.00) |
| | knight | 79.4 | 79.4 | -0.0 (0.4) | -0.3 (1.3) | -0.8 (0.4) | -0.03 (0.00) |

Whom the foes were on (`--foe-meter`, natural fights, the first 16 seeds, 40 fights each), lab to engine:

| List | Cell | target switches a minute | on the player, % | on the measured one, % | on another follower, % | on a summon, % | measured one down a fight |
|---|---|---|---|---|---|---|---|
| LoreRim | melee | 5.5 to 4.4 | 23 to 27 | 48 to 47 | 21 to 20 | 8 to 6 | 0.17 to 0.17 |
|  | ranged | 6.0 to 4.7 | 39 to 48 | 20 to 14 | 29 to 28 | 12 to 10 | 0.13 to 0.07 |
|  | mage | 5.7 to 4.6 | 43 to 54 | 17 to 9 | 31 to 27 | 9 to 9 | 0.25 to 0.12 |
|  | knight | 4.7 to 3.6 | 23 to 21 | 39 to 50 | 36 to 28 | 2 to 2 | 0.17 to 0.22 |
| Tuxborn | melee | 4.2 to 2.7 | 25 to 24 | 52 to 53 | 18 to 19 | 5 to 4 | 0.08 to 0.09 |
|  | ranged | 4.2 to 3.3 | 40 to 53 | 26 to 13 | 30 to 29 | 5 to 6 | 0.06 to 0.04 |
|  | mage | 4.2 to 3.4 | 42 to 53 | 21 to 8 | 29 to 30 | 8 to 8 | 0.08 to 0.05 |
|  | knight | 3.6 to 2.3 | 21 to 16 | 40 to 57 | 37 to 25 | 2 to 1 | 0.02 to 0.06 |
| Vanilla | melee | 3.6 to 2.8 | 23 to 25 | 55 to 54 | 18 to 19 | 5 to 3 | 0.03 to 0.04 |
|  | ranged | 3.9 to 2.9 | 41 to 53 | 26 to 15 | 27 to 26 | 6 to 5 | 0.03 to 0.02 |
|  | mage | 4.1 to 3.0 | 42 to 56 | 17 to 9 | 30 to 27 | 11 to 8 | 0.04 to 0.02 |
|  | knight | 3.7 to 2.3 | 18 to 16 | 41 to 55 | 38 to 26 | 3 to 2 | 0.02 to 0.03 |

- **Beside an archer or a mage** the foes stay on whoever is nearest, the player most of all. The measured follower has peace, the player dies more often, J falls by 1.9 to 5.6. Beside a man with a blade it falls by 1.0 to 2.8.
- **Beside a knight** nothing is gained: -4.5 on LoreRim, -0.6 and 0.0 on the other two. A first version of this table said +0.8, +12.8 and +24.6. That was the test, not the rule: the scenarios that start with the foes on a weak player started them far from him, so the rule sent them to the knight at their first choice. Now they start beside the player and stay there. What is left shows in one scenario (one seed): a far stronger foe on the player no longer drifts off him, and the player dies in 100, 94 and 98% of those fights (LoreRim, Tuxborn, Vanilla), before in 83, 88 and 69%.
- One foe changes his target a fifth to two fifths less often.

Not to be read as "foes got easier": nothing was tuned against this, and a J from before the flip is not comparable with one after it.

### 40.5 Cost

Measured before the scenarios with the foes on the player were moved (40.2), so the knight's and the mercenary's longer fights are partly theirs.

The J shape, 15 cells, 8 seeds, one thread, start-up taken off:

| List | engine against lab, all cells | without the knight and the mercenary | knight | mercenary |
|---|---|---|---|---|
| LoreRim | +1.2% | -4.7% | -1.9% | +88.8% |
| Vanilla | +11.0% | +3.5% | +90.5% | +31.2% |

The rule's own share, timed inside a copy of the program over six cells on two lists: 1.1 to 2.1% of a run. The rest is longer fights. The knight's take 2.1 times the steps on Vanilla and 1.5 on LoreRim, the mercenary's 1.4 and 1.8: the player lives longer. Rounds on those two classes get dearer by that much after the flip.

With the switch at `lab` against the simulator before this slice (`38ffdf55`), LoreRim, four runs each: +4.0% over the 15 cells, 0.5 to 3% on most of them, the evoker (half of the total) +7% with runs of one arm 13% apart.

### 40.6 Tests

`--ship-test` holds 34 rows for the rule (`FoeTest.h`), `test_ship.py` two, `run.sh` one. 22 planted faults, each in its own copy of the tools, every one turns a row red: a grudge for a hit, the two timers swapped, no reach term, no sight term, anybody seen lately counts, no stickiness, fleeing free, a bonus on the player, a draw from the fight's stream, the switch ignored, `--disengage-dnd` waiting its turn, a taunt stopping the selector, aversion ignored, "same arms" only for blades, all floors joined, a scenario's opening held, aversion that takes a fleeing second, no view cone, a follower's order that does not pin, no sight clock, everybody a blade before his first stance, a scenario that opens far off.

`proof.sh --base 38ffdf55`: `--ship legacy` plays every one of its 74 jobs as before, at 1 and at 8 threads, 0 differences.

## 41. When a foe strikes, with what, and when he bashes, as the game does (slice F2, branch `feat/foe-attack`, 2026-12-24)

Four switches beside `foeTarget`, each `lab` (`foeGroup`: `off`) in every mode until the one flip commit: `foeAttack`, `foeAttackPick`, `foeGroup`, `foeBash`. They act on those who fight by an actor's own style, foes and summons (`Fight::OwnAi`). A follower's own blows stay the lab's. Read on 1.6.1170, the four chances and the pick loop on 1.5.97 too. The block tree's order and the attack list builder were read on 1.6.1170 only. None of it was seen running.

### 41.1 The rules

| Switch | What it does | Mark |
|---|---|---|
| `foeAttack` | He asks every 0.25 s, and at once when a blow is over. The chance is 0.05 to 1 by his style's offense, not clamped. A staggered target raises it by the style's larger stagger mult. Up to half as much again over the 5 s since his last hit frame. Behind his own guard: 0 against one who swings, else 0.67 to 0.2 by his defense, uncut against one with a hostile spell in hand | READ. That the blow takes his guard down is INFERRED |
| | A blow lasts as long as its animation says (41.2). The lab's pause is gone with the lab's length, never one without the other | READ, the mean over an attack's clips is MODEL |
| | From the end of its window (`AttackWinEnd`) to its stop no blow and no bash starts. On all three lists that is 1.23 to 1.67 s for the plain blow of a greatsword and 1.33 to 1.5 s for the forward power attack of every one-handed weapon, where the second ask falls. A greatsword's power attack on the spot and the club's have one too. For most others no ask falls into it | READ, 2026-12-30: the three events' handlers and the test in front of a blow |
| `foeAttackPick` | He draws one attack by its weight, then rolls that same weight again. On a failure that attack is out and he draws once more. An attack made for a target at his side is out on one in front of him: his heading and the record's attack angle must meet the target within its strike angle x 0.67. A power attack weighs more on a staggered target and by the style's mult on one who guards and faces him. None without stamina. An attack with a recovery of its own waits for it | READ |
| `foeGroup` | Several foes on the PLAYER: each one's offense times the style's group mult to the power of (n - 1), at least 0.1. On a follower never, that is the engine's rule | READ |
| `foeBash` | Asked every 0.25 s. In the open by his offense (0 to 0.05), from behind his guard by his defense (0.025 to 0.2), times the style's bash. The first of these counts: the target recoils, is in a power swing, in a swing, guards and faces him (0). Then the draw of `foeAttackPick` over the race's bashes. A casting target draws none, unlike the lab's | READ |

The numbers above are the engine's defaults. Every one comes from the list's settings and styles.

**The rolls** are `Fight::EventUnit` by a count of his own, so no stream moves.

### 41.2 Where the attacks come from

`tools/list_balance/extract_attacks.py` writes `<list>.attacks.json` beside the `.sim.json`: per race and per pair of hands the attack records whose event the animation set has, with the attack angle, the hit frame and the moment the next attack may start (`AttackWinStart`, else `attackStop`, else the length), and since schema 3 the end of that window (`AttackWinEnd`) and the stop, and since schema 4 how far the clip carries him until the hit (44.6). The program reads it only while one of the first two or the bash plays, and refuses a list without it. The built-in world has three made-up attacks, labelled so.

**Whose records** (READ, `0x1CC4D0` (14098), `0x442F20` (27405), `0x3BAD70` (24720)). His template's where he uses its attack data and it has some that are not its race's. Else his own: with an attack race that race's, his own record in place of the one with the same event, without one his own alone. Else his race's. 117 of 5790 actors on Vanilla then have another table than their race, 357 of 8570 on Tuxborn, 127 of 7330 on LoreRim. A template that is a leveled list counts by its first actor, and only for a placement built on that actor's race; the others keep their race's table (MODEL).

**The left hand** (READ, `0x8A25B0` (49167), `0x8A3960` (49176), `0x812720` (44889)). The list is the left hand's attacks when what he strikes with sits in the left hand's slot, and bare hands have the slot their race names (`RACE UNES`). So the atronachs of flame and storm and the ash guardian do strike, with their left-hand attacks. The first version said they had none. The second blade of a man with two is not played: the world data does not say who holds one.

An actor without any melee attack strikes no melee blow, as in the game: seekers, dragon priests, a ballista. That is 31 actors on Vanilla, 85 on Tuxborn, 76 on LoreRim. A blow lasts, median (tenth to ninetieth percent of the actors), 1.26 s (0.88 to 2.49) on Vanilla, 1.44 (0.88 to 2.81) on Tuxborn, 1.15 (0.85 to 2.18) on LoreRim.

Not seen by the extractor: a mod that swaps the animation files themselves, or puts attack events inside them. On such a list the times are the old ones.

### 41.3 Not played

The travel of an attack and its prediction, a blow with several hits, the record's damage mult, a power bash as its own kind, the target's recoil state 2 as a stagger, the state of the group itself. The lab's reach gate stands for the first. He still raises his guard and steps back by the lab's rules, asked once a blow: that is slice F3.

### 41.4 Before and after

`lab` against F1 (`foeTarget` alone) against F1+F2 (all five switches), `--ship game`, the live table, seeds 9201 to 9328, paired, the difference with its standard error. "Default" is the mean of the three classless cells of a seed. Nothing was tuned against it.

| List | Cell | J lab | J F1 | J F1+F2 | F1+F2 less F1 | the first 16 seeds | F1+F2 less lab | player deaths, % |
|---|---|---|---|---|---|---|---|---|
| LoreRim | default | 87.8 | 84.8 | 83.0 | -1.8 (0.4) | -2.2 (1.0) | -4.9 (0.5) | 31 / 33 / 34 |
| | melee | 96.0 | 93.7 | 91.2 | -2.5 (0.6) | -4.8 (1.7) | -4.7 (0.8) | 25 / 27 / 29 |
| | ranged | 86.4 | 82.6 | 81.1 | -1.6 (0.6) | -3.5 (1.8) | -5.3 (0.8) | 31 / 34 / 35 |
| | mage | 81.1 | 77.9 | 76.6 | -1.3 (0.7) | +1.6 (2.1) | -4.5 (0.8) | 35 / 37 / 38 |
| | knight | 48.4 | 43.9 | 41.8 | -2.0 (0.3) | -2.2 (0.9) | -6.6 (0.4) | 82 / 86 / 87 |
| Tuxborn | default | 110.5 | 106.2 | 104.6 | -1.6 (0.4) | -1.0 (0.9) | -5.8 (0.4) | 16 / 19 / 20 |
| | melee | 115.4 | 112.6 | 110.8 | -1.7 (0.5) | -2.3 (1.9) | -4.5 (0.7) | 13 / 15 / 16 |
| | ranged | 106.2 | 100.6 | 99.7 | -0.9 (0.6) | +0.0 (1.6) | -6.5 (0.8) | 19 / 23 / 23 |
| | mage | 109.8 | 105.5 | 103.3 | -2.2 (0.7) | -0.9 (2.2) | -6.5 (0.9) | 17 / 20 / 21 |
| | knight | 61.3 | 60.7 | 57.2 | -3.5 (0.3) | -4.0 (0.8) | -4.1 (0.4) | 76 / 76 / 80 |
| Vanilla | default | 127.6 | 126.0 | 125.7 | -0.3 (0.3) | -1.3 (0.4) | -1.9 (0.3) | 6 / 7 / 7 |
| | melee | 130.1 | 129.1 | 128.5 | -0.6 (0.3) | -1.9 (0.9) | -1.6 (0.4) | 4 / 5 / 5 |
| | ranged | 124.3 | 122.4 | 122.4 | -0.0 (0.5) | -1.6 (1.0) | -1.9 (0.6) | 8 / 9 / 9 |
| | mage | 128.4 | 126.5 | 126.3 | -0.2 (0.5) | -0.3 (0.9) | -2.1 (0.6) | 5 / 7 / 7 |
| | knight | 79.4 | 79.4 | 72.5 | -6.9 (0.3) | -7.3 (0.9) | -7.0 (0.4) | 61 / 60 / 68 |

The foes' blows (natural fights, 16 seeds of 40 fights), lab / F1 / F1+F2:

| List | Cell | blows a foe-minute | the same, a minute in reach | power, % | bash, % | measured one down a fight | fight, s |
|---|---|---|---|---|---|---|---|
| LoreRim | melee | 15 / 16 / 18 | 32 / 32 / 35 | 17 / 18 / 30 | 2.7 / 2.5 / 6.9 | 0.17 / 0.17 / 0.18 | 16.6 / 15.8 / 15.1 |
| | ranged | 15 / 16 / 16 | 34 / 33 / 35 | 19 / 19 / 32 | 2.3 / 2.2 / 5.3 | 0.13 / 0.07 / 0.10 | 15.6 / 14.5 / 13.9 |
| | mage | 15 / 15 / 16 | 34 / 33 / 35 | 19 / 19 / 31 | 2.1 / 2.1 / 5.0 | 0.25 / 0.12 / 0.13 | 15.8 / 14.8 / 14.9 |
| | knight | 15 / 16 / 18 | 32 / 32 / 35 | 22 / 21 / 34 | 2.8 / 2.8 / 5.2 | 0.17 / 0.22 / 0.26 | 15.1 / 15.1 / 14.7 |
| Tuxborn | melee | 13 / 14 / 14 | 31 / 30 / 29 | 12 / 12 / 29 | 0.7 / 0.5 / 3.4 | 0.08 / 0.09 / 0.09 | 12.9 / 13.1 / 12.8 |
| | ranged | 14 / 14 / 13 | 33 / 32 / 30 | 11 / 11 / 29 | 0.3 / 0.6 / 3.1 | 0.06 / 0.04 / 0.04 | 13.2 / 12.0 / 12.0 |
| | mage | 13 / 13 / 13 | 34 / 33 / 31 | 12 / 13 / 31 | 0.5 / 0.4 / 3.8 | 0.08 / 0.05 / 0.04 | 12.2 / 11.4 / 11.3 |
| | knight | 14 / 16 / 15 | 31 / 30 / 29 | 14 / 14 / 33 | 0.6 / 0.7 / 3.7 | 0.02 / 0.06 / 0.07 | 12.5 / 13.2 / 13.0 |
| Vanilla | melee | 12 / 12 / 11 | 32 / 32 / 29 | 8 / 8 / 28 | 0.8 / 1.0 / 2.4 | 0.03 / 0.04 / 0.03 | 12.0 / 11.5 / 11.9 |
| | ranged | 12 / 13 / 11 | 34 / 33 / 29 | 8 / 9 / 27 | 0.7 / 0.9 / 2.3 | 0.03 / 0.02 / 0.02 | 12.3 / 11.9 / 11.8 |
| | mage | 12 / 12 / 11 | 34 / 33 / 28 | 7 / 7 / 28 | 0.8 / 0.7 / 2.0 | 0.04 / 0.02 / 0.03 | 13.5 / 13.6 / 13.1 |
| | knight | 13 / 14 / 13 | 31 / 31 / 30 | 9 / 11 / 29 | 1.3 / 1.1 / 2.5 | 0.02 / 0.03 / 0.03 | 11.9 / 12.2 / 11.9 |

- **How often they strike hardly changes, what they strike with does.** A third of the blows are now power attacks, where the lab had 7 to 22%, and bashes go from one in a hundred to two to seven. That, not the rhythm, is what costs the party.
- **The knight pays most**, 2.0 to 6.9 points against F1, the classless cells 0.3 to 1.8.
- **The party is not staggered twice as often**, though more power attacks land. Staggers by foes a foe-minute, lab / F1 / F1+F2: LoreRim 1.32 / 1.10 / 1.14 for the knight and 1.24 / 1.16 / 1.37 for the melee cell, Vanilla's knight 2.47 / 2.23 / 2.38 (a counting copy of the program, 16 seeds).

Beside the Deck (`spreads-1223.txt`: skeletons on Tuxborn, the sessions of 12-22 and 12-23, foes that never guard):

| | Deck | Simulator, F1+F2 |
|---|---|---|
| Blow start to next, sword / war axe / mace, runs without a stagger, a recoil or a knockdown in them | 2.70 / 2.49 / 2.85 s | the rule and the animations alone, nobody in the way, Tuxborn's skeletons: 2.0 / 2.2 / 2.5 s. In fights, all foes: 2.0 s of time in reach |
| Length of a blow, median | 2.04 s, a chain may count as one | 1.7 / 1.9 / 2.1 s by weapon |
| Power attacks among the blows that hit a follower | about a third (250 of 735) | 29 to 34% of the blows started |

The same log, all weapons, by what is inside a cycle:

| | all | with a stagger, recoil or knockdown | clean |
|---|---|---|---|
| cycles | 609 | 243 | 366 |
| median, s | 3.21 | 3.95 | 2.75 |

A first version of this section set 3.15 / 3.17 / 3.41 s beside the rule and called it a second too fast. Those cycles had staggers in them, and the rule alone has none. Against the clean ones 0.3 to 0.7 s are left. About 0.3 s of that is the attack state outlasting the clip, for every weapon. The pause between two blows fits (0.14 s median). Two blows without a gap count as one in the log (31 of 350 runs hold two or more hits), which makes the Deck's figure too long. So foes strike some 13 to 35% too often in reach. No factor is put in for it. The next Deck test measures it: one passive line a blow with the event, the start of the attack state and of the clip, the hit frame, the stop and the next start.

**The tables of this section were made before the attack angle, the actors' own records and the reset after a stagger came in** (review of 74a4eddb). Without the sideways attacks some animals strike more power attacks (a brown bear 68% of its draws, before 29), and a staggered foe is back sooner. Played again since: 42.5.

### 41.5 Cost

**Measured 2026-12-30, after the merge with main `6fdfe511`** (the knight, the evoker and the three "off" cells of LoreRim and Vanilla, 24 fights, one thread, best of 3, per fight second). Every rule at `lab` against main's simulator: -0.7% on LoreRim, +1.3% on Vanilla (cells -6 to +6%). `foeTarget=engine` against `lab`: +8.8% and +3.8%. All eight rules of sections 40 to 42 at `engine` against `lab`: **+19.7% on LoreRim** (cells +16 to +26%), -0.5% on Vanilla. The rule arms also carry the foes' meter.

**Per whole fight it is the other way round on LoreRim.** With all eight rules the fights end sooner there (the knight 21.31 s -> 16.71 s), so a second of fight costs more while a fight costs less. Summed over the five cells, lab -> all eight:

| List | CPU for the cells' fights, s | fight seconds, the five cells | per fight | per fight second |
|---|---|---|---|---|
| LoreRim | 45.9 -> 44.5 | 95.55 -> 77.25 | -3.2% | +19.7% |
| Vanilla | 34.6 -> 35.6 | 101.54 -> 104.85 | +2.8% | -0.5% |

A round plays a fixed number of fights, so its CPU follows the per-fight column. **The gate, under 5% a step, is a gate per fight second: it is NOT met on LoreRim with the rules on.**

### 41.6 Tests

`--ship-test` holds 23 rows for these rules, `test_ship.py` one and the mode line's, `run.sh` one. `--foe-golden <file>` runs the six formulas over 535 cases whose answers the engine's own code gave (an emulator over the 1.6.1170 image, slice F0): 0 differ. The file is not in the repository. 44 planted faults, the 22 of section 40 and 22 of these rules, each in its own copy of the tools: every one turns a row red.

**Ran 2026-12-30, merged with main `6fdfe511`:** `proof.sh` in `--ship legacy` against that main (74 jobs at 1 and at 8 threads, 0 differences, so `lab` plays as main does); 1 against 8 threads with all eight rules on, Tuxborn and LoreRim (knight): the metric sheets are equal; `test_mode_accept.py`, `test_gear_round.py`, `live/test_live.py` (1 skip), the harness; 44 of 44 planted faults of sections 40 and 41 red.

**The three suites that were red** (the command-line suite at its SG-4 check, `test_ship.py`, `test_tune_driver.py`: each runs `--ship-test`, and 2 rows of section 42 failed there) **are green since the fix of 42.4** (2026-12-30). The sections' 44 faults were planted again on `fix/foe-before-flip`: all red (42.4).

### 41.7 At the flip

- Put `<list>.attacks.json` (attacksSchema 3) into the shared list cache. `tune_driver.py` has it in its cache keys and in its check of the lists while a rule that reads it is on: a missing or old file stops before the round, a changed one makes the old results another key. The condition stands in the switch's row in `ship_rows.py` too.
- The tables of 41.4 were played again: 42.5.
- `tools/gpu` refuses any foe rule under `engine` already (`StepRec.h`, `FoeLine`).

## 42. When a foe shoots, casts and runs, as the game does (slice F4, branch `feat/foe-ranged`, 2026-12-24)

Three more switches of `FoeAi.h`, `lab` in every mode: `foeRanged`, `foeCast`, `foeFlee`. For foes and summons (`Fight::OwnAi`), never for a follower. **Played by the gates of 2026-12-30** (42.4); before and after: 42.5. `--foe-rules` prints every term with its mark.

### 42.1 The rules

| Switch | What it does | Mark |
|---|---|---|
| `foeRanged` | He asks at the end of a shot and 0.25 s after each miss. The chance is 0.05 to 1 by his style's offense (with `foeGroup`'s part), up to half as much again over the 10 s since his last shot left. He holds the drawn bow 0.1 s up to 1.5 (offense 0) or 0.25 (offense 1), nearer than 256 and both radii never over 0.25. The lab's pause and hold are gone with it | READ. That a crossbow is held too is INFERRED. Nock and draw are the lab's, MODEL |
| `foeCast` | A bolt: chance 0.05 to 0.75 by his offense, held 0.1 s up to 1.5 or 0.5. A stream: chance 0.25 to 1, 4 s up to 4 or 10, then that spell rests 0.5 s up to 2.5 or 0.5. No bonus for the time since his last cast. Heals are not rolled, their casters answer 1 | READ. A stream in whole parts of 2 s and its end when the target is out of sight or reach: MODEL. Which spell he takes stays the lab's (slice F5) |
| `foeFlee` | He runs while T(confidence + nerve) is over the ratio of his side's strength to the other's. T is 1000 / 0.375 / 0.15 / 0.0375 / 0 for coward to foolhardy, straight lines between. Nerve is one draw a fight, -0.25 to 1, none for the two ends. Strength is the damage a second of what he holds, a bow's x 0.2, times his health of the moment, over 1 less his armor. The ratio is asked every 5 s, and not again while he runs. It stays 100 for aggression 3 and for one whom nobody has hurt for 120 s | READ. "Hurt" is INFERRED from the only other reader of that time. A side as one group, fresh strengths, his best spell for the one in his hand: MODEL |
| | **Where it ends.** He runs until he is d + 4096 outside, d + 2048 inside, from where his target stood, d their distance when he set off. There he hides: he looks round after 1 s, then every 0.5 s. His target within 384 units in sight, within 128 out of sight, or a blow finds him. With no way left, or found, he is one step braver for the rest of the fight, and runs again only if he still wants to. So a cornered one turns and fights, a coward never. A summon's flight is the same | READ on 1.6.1170 (`0x88B4A0`, `0x88BAA0`, `0x841B80`). "In sight" is INFERRED. Which way he runs, what counts as no way (held up 0.5 s, or 3 s without getting any farther from where his target stood), hiding on the spot: MODEL |
| | **When his target falls** he gets the next one and runs on: the old way to its end, on the old ratio, then he compares with the new one | READ on 1.6.1170 (43.1) |

The settings above are the lists' own, Vanilla's too. The image's built-in defaults differ for the three middle confidences (2 / 1 / 0.5), the nerve (-0.5 to 0.5) and the armor (0.15). The golden cases use those.

**His side stands on top.** So health is no threshold. One of average confidence at 5% health runs when he stands alone against his equal (ratio 0.05 under T 0.15). With two sound friends of his strength the ratio is 2.05 and he stays. The plan's line "5% with a strong side: no flee" holds for that reason, not because health is left out. Two of average confidence with a nerve of -0.4 and 0.4 run below 0.24 and 0.105.

### 42.2 Not played

The 0.25 s wait for a free line with the bow drawn and its 10 s end. The strafe between shots. A dual cast. Bleeding out and children (a foe here dies at 0). Where he runs: the game first tries an ally, a door and cover, then a path round everybody; here he runs from the nearest one as in the lab, and a foe is out of the fight past 4096 units from the player.

### 42.3 What runs in every mode

Named because `--ship legacy` must stay as it was. Each is the old expression while the switches are 0: `CutShort` (asks the switch of what he holds, ends his window and his stream, both never set without a rule), its two new callers (a spoiled draw, a cast broken off by a control spell), `Hurt` (writes `hurtAt` only under `foeFlee`), `BrainCast`, the flee and bow blocks of `Brain`, and the reset of `c.fleeing` in `StepWorld` (`|| x.foeFled`, never true without the rule; a calm or a paralysis clears it). A cast that is not on himself writes `hitFrameAt`, which only the rules read. `kDrawSites` is 37 as before. New rolls are `EventUnit`, quantities 7 to 14.

### 42.4 Tests

- **Ran:** `--foe-golden`: 882 cases over 17 formulas whose answers the engine's own code gave, 0 differ, and 11 rows of the pure formulas behind them. `ship_table.py --check --bin`.
- **Ran 2026-12-30** (41.6 and 41.5 hold the shared gates and the cost). `--ship-test`: 190 rows, 0 failed, in lab and in game mode. The command-line suite, `test_ship.py`, `test_tune_driver.py`, `test_mode_accept.py`, `test_gear_round.py`, `live/test_live.py` (1 skip) and the harness pass.
- **Planted faults of this slice: 31 of 31 red**, no row left out of the count.
- **The 2 rows that failed after the merge with main were a fault of the test.** `loose()` ran under `foeTarget=lab`, whose retarget draws from the fight's streams: the +-15% draw of `PickTarget` and the time to the next pick (`Brain`). It runs under the game's selector now. Under `foeRanged=0` the archer's row still sees the streams move, by the lab's own hold and pause.
- **Two faults had no row** and have one each: the lab's health threshold left in beside `FoeFlees`, and a follower judged by `FoeFlees`.
- **`fix/foe-before-flip`, 2026-12-30** (flight, attack window, bands, the seven small points, the tie): `--ship-test` 202 rows and 0 failed in both modes, `--foe-golden` 882 cases and 0 differ, `proof.sh` against main `a2c4b49d` 74 jobs at 1 and 8 threads and 0 differences, `lab` in `--ship game` equal to main file by file (204 result files of 42.5), 1 against 8 threads with all eight rules, the suites and the harness. Planted faults 104 of 104 red: 44 of sections 40 and 41, 31 of this one, 29 new.
- **Open:** `tools/gpu` (not built).

### 42.5 Before and after, all rules

| List | Cell | Rules | J | party wins, % | player dead, % | fight, s | power attacks, % | on the player, % |
|---|---|---|---|---|---|---|---|---|
| LoreRim | default | lab | 88.2 (0.7) | 69.4 (0.5) | 30.3 (0.5) | 16.0 (0.4) | 18.4 (0.4) | 35.4 (1.3) |
| LoreRim | default | all, before | 82.7, -5.5 (0.4) | 65.8, -3.6 (0.3) | 33.9, +3.6 (0.3) | 13.9, -2.0 (0.3) | 31.5, +13.2 (1.1) | 43.1, +7.7 (1.0) |
| LoreRim | default | all, after | 82.5, -5.7 (0.4) | 65.7, -3.8 (0.3) | 34.0, +3.8 (0.3) | 14.0, -2.0 (0.3) | 31.6, +13.3 (1.1) | 42.6, +7.2 (0.9) |
| LoreRim | knight | lab | 47.4 (0.5) | 17.9 (0.2) | 82.0 (0.2) | 15.6 (0.7) | 20.0 (0.5) | 23.4 (0.8) |
| LoreRim | knight | all, before | 41.4, -6.0 (0.4) | 12.9, -5.0 (0.2) | 86.8, +4.8 (0.2) | 13.9, -1.7 (0.6) | 34.7, +14.7 (1.6) | 22.8, -0.6 (0.9) |
| LoreRim | knight | all, after | 41.5, -5.9 (0.4) | 13.0, -4.9 (0.2) | 86.8, +4.8 (0.2) | 13.8, -1.8 (0.6) | 34.8, +14.8 (1.5) | 23.6, +0.2 (0.9) |
| Tuxborn | default | lab | 109.4 (0.6) | 82.8 (0.4) | 17.0 (0.4) | 12.5 (0.3) | 11.6 (0.3) | 36.6 (1.5) |
| Tuxborn | default | all, before | 105.0, -4.4 (0.4) | 79.9, -2.8 (0.3) | 19.9, +2.9 (0.3) | 12.0, -0.5 (0.2) | 29.6, +18.0 (0.8) | 44.2, +7.6 (1.1) |
| Tuxborn | default | all, after | 104.8, -4.6 (0.4) | 79.8, -2.9 (0.3) | 20.0, +3.0 (0.3) | 12.0, -0.5 (0.2) | 29.6, +18.0 (0.8) | 44.0, +7.3 (1.1) |
| Tuxborn | knight | lab | 60.9 (0.4) | 23.5 (0.2) | 76.4 (0.2) | 12.1 (0.5) | 13.8 (0.6) | 22.0 (0.9) |
| Tuxborn | knight | all, before | 55.9, -5.0 (0.4) | 18.9, -4.6 (0.2) | 80.9, +4.5 (0.2) | 12.7, +0.7 (0.5) | 33.0, +19.3 (1.1) | 16.7, -5.3 (1.3) |
| Tuxborn | knight | all, after | 56.7, -4.3 (0.4) | 19.7, -3.8 (0.2) | 80.1, +3.7 (0.3) | 12.7, +0.6 (0.5) | 33.0, +19.2 (1.1) | 16.6, -5.4 (1.3) |
| Vanilla | default | lab | 127.4 (0.4) | 94.2 (0.2) | 5.8 (0.2) | 12.5 (0.3) | 7.3 (0.3) | 34.8 (1.3) |
| Vanilla | default | all, before | 126.2, -1.2 (0.3) | 93.4, -0.8 (0.2) | 6.6, +0.8 (0.2) | 12.7, +0.1 (0.3) | 27.8, +20.5 (0.8) | 44.9, +10.1 (1.2) |
| Vanilla | default | all, after | 126.3, -1.0 (0.3) | 93.5, -0.7 (0.2) | 6.5, +0.7 (0.2) | 12.6, +0.1 (0.4) | 27.7, +20.4 (0.8) | 44.6, +9.8 (1.1) |
| Vanilla | knight | lab | 78.6 (0.3) | 38.0 (0.3) | 61.4 (0.3) | 12.1 (0.5) | 9.1 (0.5) | 18.4 (1.4) |
| Vanilla | knight | all, before | 71.1, -7.6 (0.4) | 30.1, -7.8 (0.4) | 69.5, +8.1 (0.4) | 12.2, +0.1 (0.3) | 30.1, +21.0 (1.4) | 15.3, -3.1 (1.2) |
| Vanilla | knight | all, after | 72.1, -6.5 (0.4) | 31.2, -6.8 (0.4) | 68.4, +7.0 (0.4) | 12.0, -0.1 (0.3) | 30.2, +21.1 (1.4) | 15.8, -2.6 (1.4) |

`lab` against all eight rules, `--ship game`, the live table, 128 seeds of 48 fights for J, wins and deaths, 16 seeds of 40 natural fights for the rest. "Before" is main `a2c4b49d`, "after" is `fix/foe-before-flip`, both 2026-12-30 with the same seeds. The figure, then the paired difference from `lab`, each with its standard error. "Default" is the mean of the three classless cells. Nothing was tuned against it.

- **The rules cost the party 1 to 6.5 points of J**, by the player's death. A third of the blows are power attacks.
- **The three rules of this section alone change almost nothing:** J by 0.0 to -1.2 for them alone against `lab`.
- **The fixes change little, and most of that is the strength bands** (MFO-B1172), which pick other foes for the knight's scenarios. With the lab's bands put back the knight's J is 0.1, 0.6 and 0.8 lower (LoreRim, Tuxborn, Vanilla), of 0.1, 0.8 and 1.0 in all. The classless cells have no band and move by 0.2 at most.

### 42.6 Why the foes are on the player more, and what `foeGroup` costs

**With `foeTarget=engine` the foes spend 7 to 10 points more of their time on the player beside a classless follower. The likely cause is the engine's own nearness: one seed of 60 fights a cell, no errors.** The lab weighs distance too, but blurs every pick by 15% either way, and that spreads the foes. Share on the player in %, 60 fights a cell (one seed), a counting copy of the program:

| List | Cell | lab | lab without the blur | lab without x1.8 for the last attacker | `foeTarget=engine` | engine without +100 for the current target | engine without +100 for the same arms |
|---|---|---|---|---|---|---|---|
| LoreRim | ranged | 37.6 | 49.4 | 38.8 | 48.0 | 44.3 | 52.4 |
| | mage | 44.7 | 54.2 | 46.3 | 54.2 | 50.3 | 58.0 |
| | knight | 25.5 | 22.5 | 24.8 | 19.4 | 24.4 | 16.2 |
| Tuxborn | ranged | 43.3 | 52.6 | 42.5 | 51.2 | 46.1 | 51.8 |
| | mage | 43.5 | 53.0 | 44.3 | 51.4 | 48.8 | 53.3 |
| Vanilla | ranged | 41.8 | 50.8 | | 52.1 | 46.9 | |
| | mage | 44.4 | 56.6 | | 56.5 | 52.4 | |
| | knight | 19.8 | 16.4 | | 17.4 | 19.5 | |

- **Beside an archer or a mage the player is the nearest**, 41 to 48% of the time on LoreRim: they stand behind him. The engine takes him then in 75 to 79% of the time, the lab in 65 to 68%. A man with a blade stands in front, and there the share hardly moves.
- **The knight** is the nearest himself, and the +100 for the current target keeps them on him.
- **One input was wrong, and it was not the cause.** Past 2048 units all score alike, and the tie went to the first in the fight's list, the player. It goes to the nearer one now (40.3). That moves the share by half a point at most.
- **What it rests on:** where the player stands is the simulator's own model.

**`foeGroup`, the owner's choice (MFO-B1208).** The engine lowers a foe's offense by the number of others on his target for the player only. J with all other rules on, and the paired difference from `engine`:

| List | Cell | `engine` | `off` | the same for every companion |
|---|---|---|---|---|
| LoreRim | default | 82.5 | -0.2 (0.1) | -0.0 (0.1) |
| | knight | 41.5 | -0.1 (0.1) | +0.0 (0.1) |
| Tuxborn | default | 104.8 | -1.0 (0.2) | +0.8 (0.2) |
| | knight | 56.7 | -0.1 (0.1) | -0.1 (0.1) |
| Vanilla | default | 126.3 | -1.3 (0.2) | +0.4 (0.2) |
| | knight | 72.1 | -0.1 (0.1) | +0.3 (0.2) |

`off` and `engine` are the switch's two words. The third is built (`g_foeGroup` 2) and has a row in `--ship-test`, but no word of the switch reaches it yet.

## 43. The foes' flight put right, and a mix of behaviours (branch `feat/foe-mix`, 2026-12-30)

No table covers every mod that changes the combat AI, so training fights should not all meet the same enemy. `foeMix` draws once a fight how its foes behave. It is off, as every rule of the foes is.

### 43.1 His target falls: he runs on, and compares at the end (MFO-B1220)

Read on 1.6.1170 by disassembly, none of it seen running:

- The flee context sets `CombatState`+4 when it begins (`0x891C20` (48723)) and clears it when the tree leaves it (`0x8921A0` (48735)). It leaves when `0x841DE0` (46957) says no, or when the controller has no target.
- The selector (`0x559930` (33236)) writes the next target over the fallen one through `0x559630` (33235). There is no moment without a target between the two, so the context stays on.
- The handler of a target change (`0x8415D0` (46949)) resets neither the ratio nor its 5 s, nor +4. While +4 is set and he has a way, the timer keeps the old ratio (`0x840D70` (46941)).
- The way he runs was made from the old target's place (`0x893C90` (48796) looks at the path only).

So the ratio is not reset. He runs his old way to its end on the old ratio, however weak the next man is, and compares there. The simulator used to begin a new flight from the new target; that is gone.

### 43.2 No way out is no gain in distance (MFO-B1219)

He has no way left when he is held up for 0.5 s, or when for 3 s (`kFleeNoGain`, MODEL) he gets no farther from where his target stood. Before, the ground he covered counted, so a corridor with a corner made him a step braver. In the fixture `corridor-l`, his target behind him, he covers 2780 units to get 2206 away and is no braver.

### 43.3 The behaviours

One table, `FoeMix.h kFoeWays`; `--foe-rules` prints it. Three axes, drawn apart from each other. **Every share, and every value but the engine's, is a placeholder chosen for this slice, not measured and not the owner's.**

| Axis | Behaviour | Share | What it does |
|---|---|---|---|
| hold | `hold-engine` | 50 % | Several on the player hold back, on a follower nobody does |
| | `hold-none` | 25 % | Nobody holds back |
| | `hold-all` | 25 % | Several on anybody of the party hold back (`foeGroup` value 2) |
| pick | `pick-engine` | 50 % | The engine's score |
| | `pick-spread` | 50 % | Each score times 0.85 to 1.15, a new roll per candidate and ask: the lab's spread |
| | `pick-weakest` | held out | The one he can reach within 2048 units with the least health behind his armor, before everybody else. Nobody there: the engine's score |
| eager | `eager-engine` | 50 % | The engine's wait between two blows, arrows or hostile spells |
| | `eager-low` | 25 % | That wait divided by 0.75: a third longer |
| | `eager-high` | 25 % | That wait divided by 1.25: a fifth shorter |

- **Foes only.** A summon of the party keeps the engine's behaviour, and followers have their own AI.
- **Drawn from the fight's own seed by a hash**, no number of any stream (`Setup.h FoeWayOfFight`). Both arms of a comparison meet the same foes. The draw is kept in `Fight::foeWay`: an oracle's stream gives the fight other luck, not other foes. The digest names it.
- **`--foe-way <name>[,<name>]`** gives every foe of a run one behaviour, an axis not named plays the engine's, `engine` means all three. It is the only road to the held out one.
- **Refused loudly:** `foeMix=on` without `foeTarget`, `foeAttack` and `foeGroup` on `engine`; `--foe-way` without `foeMix=on`; an unknown name, or two of one axis.
- **The words:** the mode line says `foeMix:drawn` or `foeMix:<name>`, the label carries `foeMix=on` and `+foe-way=<name>`.
- `tools/gpu` refuses it by the check it has: it stops at any foe rule on `engine`, and `foeMix` needs three of them.

**To add a behaviour, add a row to `kFoeWays`.** A new kind of one needs its reader too (`FoeHold`, `FoeEager` in `FoeMix.h`, `FoePickScore`, `FoePace` and `FoeAskIn` in `FoeAi.h`). `--print-foe-ways` prints the table for a program, with a short hash of it; the tuning driver reads the behaviours there and nowhere else.

**Eagerness is a factor on the wait, not on the chance (MFO-B1242).** On LoreRim the chance of a blow is 1 or nearly 1, so a factor on it did nothing. `FoePace` divides all that lies between his hit frame and his next start: the rest of the animation, the window in which none may start, the asks he misses, the step back, how long he holds a drawn bow or a charged bolt, the rest behind a stream. The wind-up stays the engine's, so his target sees a blow coming for as long as ever. MODEL: an eager foe breaks his recovery off, as the attack-cancel mods let him. A bash and a heal are not paced.

### 43.4 The results by behaviour

A run with `foeMix=on` prints behind its headline `HOW THE FOES FOUGHT`: per behaviour the fights, J, party wins and player dead, each with its standard error over the fights. `--seeds` adds one `WAY` line a seed and behaviour, so two arms can be paired; a half without a fight has a dash there instead of a number. The table and the results file (`foe_ways`, only then) count scenarios and natural fights apart, because the J of an empty half is the other half's alone. The label carries `+foe-ways=<hash>`: two mixes never share a name. Every fight counts once in each axis, so the rows of two axes are the same fights cut twice. The rows of one axis are different fights: the difference between two of them is noisier than between two forced runs on the same seeds.

### 43.5 A small look

Played, 16 seeds (9401 to 9416) of 60 fights a list: natural fights with the three classless cells, all eight rules on `engine`, the command line of 41.4. Each arm forces one behaviour on every fight, `off` is the engine without `foeMix`, `drawn` is the mix. In brackets the difference from `off`, seed by seed, and its standard error.

| Arm | LoreRim: J | party wins % | Tuxborn: J | party wins % | Vanilla: J | party wins % |
|---|---|---|---|---|---|---|
| off | 80.1 | 64.1 | 106.2 | 80.5 | 125.1 | 92.8 |
| drawn | 82.4 [+2.3 (0.8)] | 65.5 [+1.5 (0.6)] | 108.6 [+2.4 (1.4)] | 82.2 [+1.7 (1.0)] | 126.4 [+1.3 (0.7)] | 93.5 [+0.7 (0.5)] |
| hold-none | 79.9 [-0.2 (0.3)] | 64.0 [-0.1 (0.2)] | 106.0 [-0.2 (0.4)] | 80.4 [-0.1 (0.3)] | 122.6 [-2.5 (0.8)] | 91.0 [-1.8 (0.5)] |
| hold-all | 80.4 [+0.3 (0.2)] | 64.3 [+0.2 (0.1)] | 107.0 [+0.8 (0.4)] | 81.0 [+0.5 (0.3)] | 126.1 [+1.0 (0.5)] | 93.4 [+0.6 (0.4)] |
| pick-spread | 85.6 [+5.5 (1.1)] | 67.8 [+3.8 (0.8)] | 109.9 [+3.7 (1.8)] | 83.1 [+2.6 (1.2)] | 126.7 [+1.6 (0.9)] | 93.7 [+0.9 (0.6)] |
| eager-low | 80.2 [+0.1 (0.6)] | 64.1 [-0.0 (0.5)] | 110.1 [+3.9 (1.1)] | 83.3 [+2.8 (0.7)] | 125.2 [+0.1 (0.6)] | 92.8 [-0.0 (0.5)] |
| eager-high | 80.4 [+0.3 (0.5)] | 64.2 [+0.1 (0.4)] | 106.2 [-0.0 (0.8)] | 80.6 [+0.1 (0.6)] | 124.6 [-0.5 (0.6)] | 92.5 [-0.3 (0.4)] |
| pick-weakest (held out) | 82.6 [+2.5 (1.0)] | 65.9 [+1.9 (0.8)] | 103.0 [-3.2 (1.6)] | 78.5 [-2.0 (1.1)] | 125.3 [+0.2 (1.1)] | 92.9 [+0.1 (0.8)] |

- **The spread target choice makes fights easier for the party** on LoreRim by five standard errors, on the other two by about two. The mix as a whole is a little easier than the engine's rules, on LoreRim by three.
- **Holding back and eagerness move little.** Two of twelve differences in J are past three standard errors: `hold-none` on Vanilla, `eager-low` on Tuxborn. Neither shows on the other lists.
- **The table inside one drawn run is far noisier than this one.** On LoreRim it puts `hold-all` 11 points over `hold-engine`; forced on the same seeds the difference is 0.3. Its rows are different fights. To compare two behaviours, force them.
- Not looked at: the classes, other seeds, what a tuned table would do.
- **The two eager rows are from before MFO-B1242**, when eagerness was a factor on the chance. Not played again.

### 43.6 Tests

- **Ran on the last code:** `--ship-test` 219 rows, 0 failed, in lab and in game mode (17 new). `--foe-golden` 0 differ. `proof.sh` against main `2ae3d3cc`: 74 jobs at 1 and 8 threads, 0 differences (every rule `lab`, `foeMix` off). It and the suites below ran one commit earlier, before a change of one test row.
- **Ran, `foeMix` on:** 1 against 8 threads on LoreRim and Tuxborn, the metric sheet, the seeds and the `WAY` lines equal. `--foe-way engine` equals the engine's rules without `foeMix` on all three lists, 5591 to 5607 metric lines.
- **Ran:** the command-line suite, `test_ship.py`, `test_tune_driver.py`, `test_mode_accept.py`, `test_gear_round.py`, `live/test_live.py` (1 skip), the harness.
- **Planted faults: 36 of 36 of this slice red, 29 of 29 of 42.4's flight, window and band faults still red.** The first run of the 36 showed three green ones and one that did not build: three plants were at fault (planted anew), and one row could not see a blow, because the next man stood out of reach (he stands beside him now).
- **`test_ship.py`: 5 more plants, 4 red.** The green one is `hold-engine` played as `hold-none`: the built-in fights of that test never show who holds back. The row in `--ship-test` asks for it.
- **Not built:** `tools/gpu`. Its refusal is read, not run.

### 43.7 A round is judged on its weakest behaviour too (MFO-B1240, branch `feat/round-judge`)

The search and every mean of a round meet the drawn mix. A table can win there and lose against one behaviour, so with `foeMix=on` the driver adds a last stage, `foeways`, to every round that has a joint gate.

- **What plays.** The final table and its base, each against every behaviour by `--foe-way`, in every world of the run, on the same seeds (12001 and up, train + hold = 128 of them, read by nothing else). `hold-engine`, `pick-engine` and `eager-engine` are one run, `engine`. Only the classes that the table can move play; all of them when it holds a shared value.
- **The rule** is the posture check's (`tune_driver.py posture_judge`), with three families of comparisons. A table is refused when one class (its lists pooled) loses against one behaviour by at least 0.15 J (`ACCEPT_MIN_J`) and beyond Holm at 0.05; or when all its classes and lists together lose against one behaviour by `worse()` (2 standard errors and 0.05 J) and beyond Holm; or when all its classes together lose against one behaviour on ONE list, by the same rule over every pair of behaviour and list (MFO-B1251: the first two see a loss on one list of four only in part, or not at all). The table shows each world.
- **Several comparisons at once:** Holm runs over every pair of behaviour and class, over the behaviours for the means, and over every pair of behaviour and list. A plain 2 standard errors would refuse an equal table far too often.
- **The held-out behaviour** plays only when the table has passed the others, under the same rule. The stage chooses nothing: it lets the whole table through or refuses it. A revalidation names no cells for it, and `run_round.py` says to pick no rows by it (MFO-B1252). Every look is kept in the result store (`foelook:` rows: date, table hash, behaviours hash, verdict) and in the summary, with the number of earlier looks at the same behaviours; a round with another `--store` does not see them.
- **Where it counts.** `ship_state()` ships nothing without a PASS on exactly this table, these shared values and this mix (its hash). A revalidation takes the same verdict, with the classes that lose. A one-stage run that changes the table needs the stage again.
- **The report** (`summary.md`, `summary.json stages.foeways`) has per behaviour base, final, difference and standard error, each world, the worst class and the weakest behaviour. It also says, as the log and the decision do, how small a loss each of the three comparisons sees in half the rounds. A PASS does not mean no loss.
- **Pause, resume.** Its runs are rows of the store like all others. An interrupted stage has the verdict `interrupted`, which ships nothing, and plays only what is missing when it runs again. Another binary's forced row is never served.
- **With `foeMix` off** nothing of it is there: no stage, no key, no line.

**What it adds to a round.** Classes x worlds x 2 tables x 128 seeds, for 6 behaviours, and one more when the table passes. Timed on 384 forced seed runs over the four worlds: 23 a second at 8 jobs, so the times below are computed, no round of this size has run.

| Round | Seed runs, with the held-out one | Time | Share of the round |
|---|---|---|---|
| Classless, 3 cells | 18 432, 21 504 | about 16 min | about 5 % of its seed runs (the search alone took about 138 000 a cell in `t1t2-1125`) |
| All 15 cells (a table with a shared value) | 92 160, 107 520 | about 80 min | 3.6 % of the seed runs and 1.3 % of the time of `t1t2-1125` |
| A revalidation, 15 cells | the same | about 80 min | about 27 % of `revalidate-1223` (MFO-B1250) |

It is not cut for the training rounds. With the standard errors of the last joint gates (0.4 to 1.1 J a class and world) it sees a loss of about 0.7 to 1.8 J of one class and of about 0.3 J of all classes together, in half the rounds. The 0.15 J of the rule is a floor, not what 128 seeds can show; the joint and the posture check see no better.

### 43.8 How often they strike (MFO-B1242)

Played: forced runs, one seed (21), 60 natural fights a class with the three classless cells and every scenario, all eight rules on `engine`. Blows a minute of a standing foe with a target in reach (`--foe-meter`, `foeBlow.near/min`, bashes included), and the ratio to `engine`: the mean of 18 paired rows (class by bracket) with its standard error over the rows.

| List | engine | eager-low | eager-high | hold-none | hold-all |
|---|---|---|---|---|---|
| LoreRim | 31.3 | x0.913 (0.011) | x1.098 (0.014) | x0.996 (0.004) | x1.000 (0.001) |
| Tuxborn | 31.6 | x0.900 (0.006) | x1.104 (0.006) | x1.046 (0.005) | x0.939 (0.004) |
| Vanilla | 26.5 | x0.894 (0.005) | x1.119 (0.004) | x1.143 (0.015) | x0.865 (0.013) |

- **Eagerness is now as strong on LoreRim as elsewhere.** As a factor on the chance it was computed at x1.000 and x0.958 there. It is a third and a fifth of the WAIT, and the wind-up and the walk between two blows stay, so a tenth of the blows is what is left of it.
- **Holding back does nothing on LoreRim.** The engine's own rule (offense times 0.1) leaves a chance of 0.865 there, and `hold-all` is that rule for everybody, `hold-none` its absence. All three are the same enemy on that list. They stay as they are: `hold-engine` is the game's rule.
- **Arrows and hostile spells** are measured in `--ship-test` only (43.9), not in fights on the lists.

### 43.9 Tests of 43.7 and 43.8

- **`--ship-test`**, 222 rows, 0 failed, in lab and in game mode. The new rows play two blows, arrows, bolts and streams on a list where every chance is 1, and again where asks miss: the wait is the engine's divided by 0.75 and by 1.25, by hand. The first run was red for streams: the recovery behind the last part was not paced. That was a fault of the code and is put right.
- **15 of 15 planted faults of the pace are red**, among them the old seat on the chance and a factor that does nothing. 5 of 5 in the label, the dash, the counts and the printed table; another value gives another hash.
- **The driver:** 29 of 29 planted faults red without a simulator (`FoeWays` in `test_tune_driver.py`).
- **End to end**, the real simulator and a scratch round of 8 seeds on the built-in world. A shim gave one knight value 3 J everywhere and took 3 J away against `pick-spread`: the search accepts it, the joint passes it, the stage refuses it by that name. Without the planted loss it passes. With the loss against `pick-weakest` only the held-out look refuses it. Stopped in the middle of the stage and started again, 16 of its 96 rows came from the store and the result was the same.
- **The third family and the looks (2026-12-31):** made-up rounds through `foe_play` and `foe_judge` (6 behaviours, 3 classes, 4 lists, 128 seeds, standard error 0.7 J a class and list). Every class 3 J down on one list and 1 J up on the others is refused in 60 of 60 rounds when it is against every behaviour and in 60 of 60 against one; the two earlier comparisons alone refused 12 % and 2 %. An equal table is refused in 10.0 % of 200 rounds and 13.4 % of 2000 (8.7 % with the two earlier comparisons alone): each family holds its own 5 %, the three together are not held to one. These figures are the six PLAYED behaviours only: with the held-out look after them the WHOLE stage refuses about one equal table in five (20.5 % of 20000 made-up rounds; 14.2 % with the two earlier comparisons), a table truly 0.2 J better everywhere in 4.2 %, one 0.5 J better in 0.3 % (the Opus review's own simulation). The noise of the made-up rounds is independent between behaviours. 48 of 48 planted faults of the check are red without a simulator.
- **With `foeMix` off** a scratch round of the base's driver and one of this driver, with an accepted value, joint, recalib and posture check, are equal: the keys, the rows, the texts (measured times blanked), `summary.json`, `summary.md`, the log. The first comparison found the stage's description in every round's `rule` text; it stands elsewhere now.
- **With `foeMix` on:** 1 against 8 threads equal on LoreRim and Tuxborn; `--foe-way engine` equals the engine's rules on all three lists.
- **`proof.sh` against the base `06c72012`:** 74 jobs at 1 and 8 threads, 0 differences (every rule `lab`, `foeMix` off). `--foe-golden` 0 failed. The command-line suite, `test_ship.py`, `test_tune_driver.py`, `test_mode_accept.py`, `test_gear_round.py`, `live/test_live.py` (1 skip) and the harness pass.
- **Not run:** a full round with `foeMix` on. Its length above is computed.

## 44. When a melee blow lands, and a run as an order (slice K2a, branch `feat/k2-model`, 2026-12-31)

Two switches, both off: with them off every output is main's (44.5). They are there so that a step aside or a run can make a blow miss for the reason it misses in the game. The step itself is K2b.

### 44.1 The hit rule (`hitRule=engine`, `HitRule.h`)

Source: `Docs/research/2026-12/melee-hit-and-aim.md` (1.6.1170, read by disassembly, not seen running). Where it and `movement-plan.md` 3.4 differ, the note is followed.

- **Once, at the hit frame, against the blow's own target, on live places:** the distance less both bodies' radii is inside the reach, and the blow's angle round his heading covers the target (strike angle, a half angle; 0 in the record = 35). Three dimensions; two once the heights differ by 48 and the bodies still overlap. Foe, follower, summon and player alike.
- **A failed test has a second chance:** the first body straight along his heading, inside the ray of his weapon's kind.
- **He turns until the blow is committed, then not at all,** at the rate of his kind of body, after a copy of the target's place that is renewed every 0.25 s. Before he may begin a blow the target is inside 0.67 of its angle: who has his man behind him turns on the spot first.
- **Reach, attack angle, strike angle and hit time** are the attack rows' (`AttackRow`), followers read their race's (`Data::PartyRows`). A race the file does not know at all, and the built-in world: straight ahead, 35 degrees. Whose records were read and hold no attack for what he holds strikes no blow (41.2, MFO-B1336).
- **The factor 1.2 is gone.** The engine has no slack. It stood for two things: the attacker who still follows, which is the turn now, and the clip that carries him forward, which is the lunge now: a movement before the test, from the rows a strict order had already (`lungeOut`, `lungeOutPower`, `lungeShare`). The bash's 1.1 and the bare hands' floor of 96 go with it.

Against the plan: `hitArcDeg` is no row, the angles are in the attack data. MODEL: the radii (35 and 95, what the flat 70 and its +60 held), he turns the middle of the blow onto the target, a wall still stops it. Left out: MFO-B1331.

### 44.2 Runs as orders (`runOrders=on`, `RunOrders.h`)

Hide, flee, back-off, step and regroup are carried by the strict executor on every `--position-road`, off included: its picks, its lags (a second order waits 1.1 s), its speeds. Facing his foe he backs away at 150 units a second, not at his full run. `--move-caps strict,disengage` lets him turn and run (H-M3).

- **The rows are the game's own** (`native/apmf/MoveOrderRules.h kRunRows`, read, not copied): hide, step and flee are a GoTo, the back-off a Kite; the radius he arrives at; how many blocks end the run. The plan's table had Disengage for the flee; the game's row is GoTo until H-M3.
- **His hands:** hide and step quiet, a flee without hostile acts (his heals and draughts land), from the filing on. A back-off denies nothing; a blade swings on, unless an order stood when it began, for then the run is an order too and his swings are refused on the way (`RunAsOrder`).
- **The place he had** is kept and filed again when the run ends, however it ends.
- **Regroup** is a GoTo to the point beside the anchor, no attack on the way, then the leashed Free: inside 300 units he fights as he likes, for 4 s after he got there or was last told to, past 300 he is walked back. The pass's own regroup orders (`kOrderLeashFree`) are read by the same lines.
- **Until an order is carried the engine moves him**, which can be toward the foe (MFO-B1330).

### 44.3 Placeholders

Until F3: `turnMan` 225, `turnBeast` 300, `turnLarge` 150, `swingTurnMan` 150, `swingTurnBeast` 300, `swingTurnLarge` 150 degrees a second, `commitMan`, `commitBeast`, `commitLarge` 0.5, and the older `lungeOut` 60, `lungeOutPower` 110, `lungeShare` 0.5, which now carry everybody. Until a search: `regroupFreeU` 300, `regroupFreeSec` 4 (MFO-B1329).

### 44.4 A look, on against off

Natural fights, 60 a bracket and cell, seeds 5, 6 and 7 (paired), lists' own worlds with `--ship game`. "J" here is U of those fights, J's natural half. A look with few seeds, not a judgement, and nothing was tuned on it.

`hitRule` alone:

| list | who | foe miss % (reach / angle, ray hits) | party miss % | win % | J | J by seed | CPU s |
|---|---|---|---|---|---|---|---|
| LoreRim | classless | 4.4 -> 9.1 (6.5 / 2.5, 0.4) | 7.0 -> 8.5 | 41.8 -> 41.6 | 45.5 -> 45.3 | -0.2 -0.2 -0.3 | 90.0 -> 93.3 |
| LoreRim | archer | 4.4 -> 8.6 (6.4 / 2.2, 0.4) | 7.5 -> 6.6 | 36.2 -> 36.7 | 37.1 -> 37.8 | +1.1 +0.8 +0.3 | 23.1 -> 24.0 |
| LoreRim | knight | 4.0 -> 8.7 (6.3 / 2.4, 0.5) | 6.5 -> 8.2 | 44.3 -> 44.0 | 50.0 -> 49.5 | -0.7 +0.1 -0.8 | 28.1 -> 29.4 |
| Tuxborn | classless | 4.2 -> 7.8 (5.6 / 2.2, 0.2) | 5.8 -> 7.3 | 49.3 -> 49.8 | 57.7 -> 58.6 | +1.1 +0.5 +0.9 | 168.2 -> 176.2 |
| Tuxborn | archer | 4.4 -> 7.6 (5.6 / 2.1, 0.2) | 6.2 -> 6.5 | 43.8 -> 44.5 | 49.3 -> 50.4 | +1.1 +0.8 +1.2 | 46.6 -> 47.6 |
| Tuxborn | knight | 4.3 -> 7.8 (5.8 / 2.0, 0.2) | 5.7 -> 7.6 | 56.0 -> 56.1 | 68.4 -> 68.6 | +1.3 +0.2 -1.0 | 63.1 -> 65.3 |
| Vanilla | classless | 5.7 -> 10.5 (7.8 / 2.7, 0.2) | 11.2 -> 10.3 | 64.4 -> 65.7 | 80.4 -> 82.2 | +2.2 +1.3 +2.0 | 136.1 -> 141.7 |
| Vanilla | archer | 5.1 -> 9.4 (7.1 / 2.3, 0.1) | 10.1 -> 8.5 | 57.1 -> 57.9 | 69.3 -> 70.6 | +1.2 +1.1 +1.6 | 33.9 -> 35.0 |
| Vanilla | knight | 5.2 -> 9.4 (6.9 / 2.4, 0.2) | 9.4 -> 10.8 | 70.1 -> 70.4 | 89.2 -> 89.6 | -1.4 +0.5 +2.0 | 45.6 -> 46.3 |

Both, where the runs are on (`hideRoad=on --regroup-road` on both sides):

| list | who | foe miss % (reach / angle, ray hits) | party miss % | win % | J | J by seed | CPU s |
|---|---|---|---|---|---|---|---|
| LoreRim | classless | 5.5 -> 12.0 (8.9 / 3.1, 0.5) | 6.3 -> 8.3 | 42.0 -> 42.1 | 46.0 -> 45.9 | +0.3 -0.8 +0.2 | 95.3 -> 99.1 |
| LoreRim | archer | 5.0 -> 10.9 (8.3 / 2.6, 0.4) | 7.2 -> 6.4 | 36.7 -> 36.8 | 37.8 -> 38.1 | +0.2 +0.6 -0.1 | 24.5 -> 24.0 |
| LoreRim | knight | 4.8 -> 11.3 (8.3 / 3.0, 0.6) | 6.3 -> 8.0 | 44.6 -> 43.7 | 50.4 -> 49.0 | -1.4 -1.2 -1.7 | 29.9 -> 28.3 |
| Tuxborn | classless | 5.2 -> 10.6 (8.1 / 2.5, 0.2) | 5.7 -> 7.5 | 50.4 -> 50.2 | 59.5 -> 59.2 | -0.2 -0.8 +0.1 | 177.2 -> 185.3 |
| Tuxborn | archer | 5.0 -> 9.9 (7.6 / 2.3, 0.2) | 6.2 -> 6.4 | 45.1 -> 45.5 | 51.3 -> 52.0 | +0.5 +1.2 +0.4 | 47.5 -> 48.1 |
| Tuxborn | knight | 5.1 -> 10.9 (8.6 / 2.3, 0.2) | 5.6 -> 7.6 | 56.4 -> 55.3 | 69.3 -> 67.5 | -2.2 -1.5 -1.9 | 65.3 -> 67.7 |
| Vanilla | classless | 6.6 -> 13.5 (10.6 / 2.9, 0.2) | 10.6 -> 10.0 | 66.0 -> 66.7 | 82.7 -> 83.7 | +0.7 +1.1 +1.1 | 142.9 -> 152.3 |
| Vanilla | archer | 5.5 -> 11.8 (9.3 / 2.4, 0.2) | 10.0 -> 8.4 | 58.5 -> 59.5 | 71.3 -> 72.7 | +0.6 +2.9 +0.9 | 34.3 -> 37.4 |
| Vanilla | knight | 5.8 -> 12.4 (9.7 / 2.7, 0.3) | 9.1 -> 10.9 | 71.5 -> 70.3 | 91.0 -> 89.4 | -1.3 -2.3 -1.3 | 46.4 -> 49.9 |

- **The blows that miss double, 4 to 6 % to 8 to 10 %,** three quarters for the distance. That is what the 1.2 held. The angle is 2 to 3 %, as nobody steps aside yet: what it catches is somebody who walks past him.
- **The ray** gives half a percent back on LoreRim, a fifth elsewhere.
- **A run costs what it costs in the game.** Classless on LoreRim: he goes down on 37 % of his runs instead of 25, a run takes 1.8 s instead of 1.4, a back-off gets there in 16 % instead of 29 (Vanilla 27 from 13, 1.7 from 1.2, 20 from 31).
- CPU for the same fights: the hit rule 2 to 5 % more, both together 5 % less to 9 % more (fights get shorter or longer, and the machine was not idle).
- **Where a boss or a pack is on the player it gets harder, and the lunge is why.** The headline J of the knight (two seeds, scenarios in it) falls by 9 to 14 on the three lists with `hitRule`, the archer's and the classless cells' moves by -3 to +5. Played again with 400 fights a scenario, knight: the player dies in `predictive-heal` in 66 % with the lab's rule, 79 % with the engine's, 66 % without the lunge (`--residue lungeShare=0`); `knight-boss` on Vanilla 68, 74, 65 %. Faster turning changes little. The lunge's rows are a guess of the strict orders' work (60 units, 110 for a power attack, every second blow), never measured on anybody (MFO-B1329).

### 44.5 Tests

- **`--ship-test`**, 267 rows, 0 failed, in lab and in game mode. 45 of them are new (`HitTest.h`, `RunTest.h`) and go through `Fight::StepWorld` and the policy's own functions.
- **50 of 50 planted faults red.** Three survived the first round and got a row, or a row that no longer reads its answer from the table under test. Each new row is red for one of them at least, but the plain "a man who stands is hit", which holds under both rules.
- **Switches off against main `dacb6d1f`:** `proof.sh`, 74 jobs at 1 and 8 threads, measured times left out. The first run found 10 differences, all with `--position-road point` or `pinned`: a line of `MoveBounds` had gone into a comment. Put right, 0 differences.
- **Both switches on:** 1 and 8 threads equal on LoreRim and Tuxborn.
- **Not run:** a training round. None may run on this tree (MFO-B1291).

### 44.6 How far a blow carries him, from the clips (branch `feat/k2-lunge`, 2026-12-31)

`extract_attacks.py` (attacksSchema 4) gives every attack row two more numbers, `AttackRow::forward` and `right`: the units from the start of the blow to its hit frame, off the way he faces when it starts. They are the motion block's in `animationdatasinglefile.txt`. **Nothing plays by them yet:** `HitRule.h BeginBlow` still draws `lungeOut`, `lungeOutPower` and `lungeShare` (MFO-B1329). `hitRule=engine` already refuses a file without them.

**Which clip.** The first one the event has in the animation set data, the one the hit time is from.

- Sprint, forward, side and back attacks have events and so clips of their own.
- **Walking and running cannot be told.** The event of a plain swing names its standing clips only. The walking and running twins are in no event: the behaviour graph plays them by his speed. Taken is the standing clip, for everybody (MFO-B1342).
- An NPC's own clip cannot be told either. It stands still too, but its hit frame is another (MFO-B1341).
- Three events have a later clip that carries him elsewhere than the first (fists left, the standing power attack, the giant's club). The extractor names them.
- A mirrored clip has the unmirrored motion in the file. Its side is turned round (INFERRED: a bear's blow to the right is its left one mirrored).
- No attack clip of the three lists lacks a motion. One that did would be null, counted by the extractor and read as standing.

**Two things about the file** (READ off the clips of one animation at several speeds). An event's time is the animation's, so the playback speed changes when the hit comes and not how far he goes. And the events count from the clip's crop start, the motion from the animation's start: the vampire lord's two power attacks go 60 and 47 units, 53 and 39 if one forgets it.

| body | stands | travels (forward / right) |
|---|---|---|
| man, one hand | swing, power in place, bash | power forward 263, left 0 / -90, right 0 / 108, back -87; sprint 185, sprint power 279 (chance 0: nobody draws them) |
| man, greatsword | the same | power forward 171, left 0 / -109, right 0 / 163, back -112 |
| wolf | both bites, standing power | power 313, short 77 |
| brown bear | both plain, standing power | power 425, short 171, side blows -50 / 85 to their side |
| giant | | forward power 322 / 19, stomp 126, club 42 and 44, bash 84 |
| draugr, sword | | forward power 200; the others 7 to 31 on Vanilla, 32 to 101 on LoreRim and Tuxborn |
| skeever | | plain 42 and 50, lunges 106 and 209, power 325 |
| frostbite spider | every chop and bite | lunge 247 |

The lists are in `_agentlogs/mfo/foe-ai-scripts/attacks-cache-1231`; every older column is as it was in `attacks-cache-1230`.
