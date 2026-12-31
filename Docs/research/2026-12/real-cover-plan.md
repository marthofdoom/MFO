# Real cover and sight, simulator and game (plan, 2026-12-22)

Plan only. Fable plans, a fresh Opus codes each slice, another Opus reviews. Slice names here: RC-S* (simulator), RC-G* (game), RC-P* (proof).
HARD GATE: round 2 (Default, Ranged, Melee, Mage) does not start before the simulator half passes (section 5, "minimum").

Owner, 12-22: "If there isnt cover in this location, cover is not in the game period." / "It should also consider ducking behind cover, and yes
partial cover [...] within 4000u theres a literal fortress wall one could be on the outside of" / "for the training to work MFO has to pull it
properly" / "definitely needs a full proper fix or the movement round will fail".

Marks: [V] = read in the code or measured for this plan. [M] = measured earlier, taken from the brief. [?] = not verified, the slice verifies it first.

## 0. What is wrong today (checked)

Simulator:
- [V] No placed object takes part in sight. `EQ::BuildWalls` (`native/iaus/EnvQuery.cpp:112`) makes 280 u walls from navmesh edges. `q::CastRay`
  (`native/iaus/kernel/KEnvQuery.h:225-281`) tests doors, those walls, and the navmesh's own triangles as "terrain". Off-mesh gaps under
  `gapExteriorU = 256` (`KEnv.h:90`, marked ASSUMPTION) are ignored outdoors.
- [M] Fort walls block 65% of the rays that cross them (83% with gap 0), smaller objects 36%.
- [V] The export already holds what is needed to do better: `Ref.modelOff` (the model path of every ref) and the LAND section (33 x 33 heights
  per cell, 128 u apart) are in the file (`tools/envextract/envfile.h:27-33`). The README says so: "REFS carry `modelOff` and the base bounds so a
  later step can fetch them. Until then occlusion is the OBND box" (`tools/envextract/README.md:263-264`). This plan is that later step.
- [V] `refs.py:12 DEFAULT_MIN_STATIC = 256` drops smaller statics and trees from REFS.

Game:
- [V] The hide search (`native/Concealment.cpp:340-400`) takes points from `NavWalk::WalkPoints` only. Those are barycentric samples of each
  triangle (`NavWalk.cpp:91-100`, at most 8 per edge, one per 60 u cell). So on a large open triangle the points are sparse and nowhere near its
  rim, and the rim is where the objects are (an object is a hole in the navmesh).
- [V] Before any ray: under 160 u of walk out, within 250 u of a foe out, thinned to one per 100 u, walk limit 700 u, leash. Then three heights
  (`Sightline.cpp:394-398`), all must be hidden, FIRST hidden point wins.
- [V] Deck 12-22: every search read "hidden 0, seen N" with only 10 to 23 triangles walked and 13 to 37 places tested (`_evidence-deck/1222c/MFO.log`).
- [V] A SECOND cover judge exists and uses no engine ray at all: the move pass's `SpotKind::Cover` (`kernel/KSpots.h:44`, `CheckCover :253`) asks
  `o.CastRay`, which in the game is `Env::CastRay` over navmesh walls (`native/iaus/Spots.cpp:58`). No `Sightline::` call exists in
  `native/iaus/` outside `Candidates.cpp`. So the game's cover spots are judged by the same 65% geometry. `EnvQuery.h:14` says the engine's rays
  are the authority in the game. For cover spots that is not true today.
- OPEN: 1 hidden place in about 290 against the box estimate (46% / 75%). Either the candidate positions or the ray judgement. RC-G1 settles it
  with a log, before anything is built on either reading (principle 5). The boxes over-read (an OBND box of a wall piece with an arch is solid).

## 1. Simulator sight from the real objects

### 1.1 Source of the shapes: the collision in the NIF files
The engine's ray (`bhkWorld::PickObject`, `Sightline.cpp:417`) meets Havok shapes. Those shapes are the `bhk*` blocks of each ref's NIF.
Oriented boxes stay only as the labelled test of today (`pairs.txt`), never as the model: they cannot show an arch, a stair, a crenel or a gap.

Parser: none at hand. [V] No NIF or BSA code in `tools/`, `pyffi` and `pynifly` are not installed, `lz4` is.
- Libraries: nifly / PyNifly are GPL-3 [?], PyFFI is BSD but old and weak on Skyrim SE collision [?]. Licences from memory: RC-S1 checks them
  before choosing. The project rule is no GPL in our trees. Recommendation: write our own reader. It is small because of one property of the format:
  NIF 20.2.0.7 carries a block-size table in its header, so every block we do not need is skipped by size.
- What our reader must decode (about 700 lines of Python, `tools/envextract/nifcol.py`):
  header (version, user version 12, stream 83 = LE or 100 = SE, block types, block sizes, strings), `NiNode` family only as far as transform,
  children and the collision link, `bhkCollisionObject` (and `bhkSPCollisionObject`: skipped, it is a phantom), `bhkRigidBody` / `bhkRigidBodyT`
  (LAYER from the Havok filter, own transform), and the shapes: `bhkBoxShape`, `bhkSphereShape`, `bhkCapsuleShape`, `bhkConvexVerticesShape`,
  `bhkListShape`, `bhkTransformShape` / `bhkConvexTransformShape`, `bhkMoppBvTreeShape` (only its child link), `bhkCompressedMeshShape` with
  `bhkCompressedMeshShapeData` (big triangles and quantised chunks: most architecture), `bhkNiTriStripsShape` / `bhkPackedNiTriStripsShape` (rare).
  An unknown shape type is COUNTED AND NAMED in the export report, never silently dropped (principle 7). Havok to game units: the value
  `bhkWorld::GetWorldScale()` inverts, read from the game once in RC-G1's log and written as a named constant [?].
- Archives (`tools/envextract/bsa.py`, about 150 lines): BSA v104 (zlib) and v105 (LZ4 frame). Resolution order is the game's: loose files by MO2
  priority (the list `lists.py:35` already builds), then the BSAs of the active plugins in load order, later wins. One function `open_model(path)`.
- Output per model: a triangle soup in model space. Boxes 12 triangles, capsules an 8-sided prism with caps, spheres 20 faces, convex shapes
  their hull (hull by an own small quickhull or `scipy` if present [?]). ONE representation, triangles, so the kernel has ONE ray test.
- Alternative weighed and refused as the source: dumping live Havok shapes from the game. It is the truth, but it needs the game at each of the
  125 library places. It IS used, as the proof (section 4).

### 1.2 Which kinds, which layers, what size
- The LAYER decides, not the record kind (one reader, principle 12). Reference: `Sightline.cpp:341-344 kCover` = Static, AnimStatic, Trees,
  Props, Terrain, Ground. The exporter keeps a triangle only if its body's layer is on that list. The list lives in ONE table in
  `nifcol.py` with a comment naming `Sightline.cpp:341`, and RC-P1 fails if the two differ (section 4, planted defect 6).
- Kinds read for refs: STAT, MSTT, SCOL, FURN (the smithing stations), CONT, ACTI, TREE (trunks: leaves have no collision, in the game too),
  FLOR. SCOL: use the merged model's own collision if it has one, else its parts (ONAM / DATA placements) [?]. DOOR: NOT in this section, the
  door rows with their open state stay the one authority for doors. Actors never.
- Terrain: the LAND heights already in the file, two triangles per quad, layer Terrain. Diagonal convention of the engine's height field [?]
  (error is a few units on smooth ground, RC-P1 shows it).
- Refs taken: every enabled ref of the place's cells and of a ring around them wide enough for a 4000 u ray (the place's bounds + 4096 u, at
  least the 8 neighbour cells), by the existing `start_disabled` rule.
- Size limit: a solid is kept if its collision's world box is at least 24 u high and 24 u in one horizontal extent (a crouched man's lowest
  sample is 16 u up, `Sightline.cpp:395`), OR at least 24 u in BOTH horizontal extents (floors and ceilings are 4 to 12 u thick). `--min-solid`,
  default 24, sets both; ONE named table (`solids.SIZE`). `DEFAULT_MIN_STATIC = 256` is NOT changed: REFS stays
  byte for byte, so loot, features and the library's selection do not move.

### 1.3 Storage: four appended sections (format stays version 2)
| tag | record | what |
|---|---|---|
| SOLM | 32 | one row per distinct model shape: `modelOff` (STRS), first vertex, vertex count, first triangle, triangle count, flags (bit 0: unknown shape types were skipped) |
| SOLV | 12 | model-space vertices, float x 3 |
| SOLT | 16 | `u32 v[3]`, `u8 layer`, `u8 part` (0 body, 1 terrain), `u16 pad` |
| SOLI | 64 | one row per instance: ref id, base id, model row, position, rotation, scale, world box (min, max) |
LAND triangles are not stored twice: the loader makes them from LAND. Models are stored once per file and instanced, so a fort built from 30
kit pieces stays small. Readers ignore unknown tags (`README.md:48`), `envfile.h` gains the four optional sections and their checks (every index
in range, the test suite's truncation and corruption runs cover them). A file without them reports 0 rows. META gains `solidsVersion`, the
min-solid limit and the count of skipped shapes. Game data: never in git, tests build synthetic NIF bytes themselves.

### 1.4 The ray structure and its cost
- Host, at load (`tools/iaus_sim/Env.h` LoadEnv, builder in `native/iaus/EnvQuery.cpp` beside `BuildWalls`): instance every model to world space,
  add the LAND triangles, build ONE bounding volume tree over all triangles. Flat arrays only: nodes of 32 bytes (box min, box max, child or
  first triangle, count), binary, leaves of at most 4 triangles, split at the median of the longest axis. Deterministic: same input, same tree.
- Kernel, per ray (`native/iaus/kernel/KSolids.h`, new): slab test and an explicit stack of 48 entries in the scratch. A stack overflow sets
  the scratch's `Overflowed` flag like the crossing list does (`TryCastRay`, `KEnvQuery.h:287`), never a wrong answer. Triangle test: the
  existing `SegTri`. The answer is the NEAREST hit (the minimum t), so it does not depend on traversal order.
- Why a tree and not the existing 2D grid (`WalkCells`): a 4000 u ray over a fort crosses about 20 grid cells with whole wall columns in each,
  thousands of triangle tests. A tree visits on the order of 50 to 150 nodes. The grid stays for the navmesh queries.
- Cost. Estimate, NOT measured: 1 to 3 microseconds per ray on the processor. The slice measures with `Prof.h` (`SIM_PROF_DRY=1`) on a J run before
  and after. Acceptance: whole-run time under `--ship game` rises by at most 25% on the 15 Tuxborn places. Kept cheap by: the exact ray memo
  (`RayMemo.h`, 61% to 92% repeats today), whose key must take the solids' identity and the new table bit, early exit for "any hit" callers
  (a `clear` only question stops at the first hit inside `tEnd`), and partial-cover grades asked only for pairs that interact (section 2).

- AS BUILT (RC-S3, 2026-12-30), where it differs from the lines above: the builder cuts by SURFACE AREA (16 slices an axis), not at the median (the median
  tree gives the same answers and costs about twice as much a ray); a node is 32 B (`lo, at, hi, count`), a row 40 B with its instance; a hit must lie in its row's
  own box grown by 0.5 u, which makes the tree equal a loop over all rows bit for bit; past the target's margin only a floor met from below counts
  (`CastRay`'s old rule, kept); animated shapes stop a look (AnimStatic is in the game's own list). MEASURED on 14 places (one thread, -O2,
  quiet machine): nearest 0.7 to 3.6 microseconds a ray (about 1.6 times today's mesh ray), any hit 0.5 to 2.4 (about 1.2 times) (RC-S4 took that old rule out again: no end margin against the shapes, MFO-B1228); card 35 against 41 ns
  (`tools/gpu/raycheck`, the shapes' looks in a kernel of their own; the card's world with the solids ON is not measured). The
  largest place: 906,000 rows, 55.5 MB, built in 0.7 s; deepest tree 36 levels of 48. FORECAST for a whole run, not measured: rays are 13 to 17 % of it, so
  about +10 % with the nearest hit; RC-S4 measures. FIRST LOOK, no verdict (RC-P1's): 2994 of the game's own 3000 census rays at Fort Greymoor agree (one exterior place, end margin 0; 1930 of the 3000 are clear, so "always clear" scores 64.3 % and the mesh alone 82.2 %; of the 1070 the game blocks, the shapes find 1067, the mesh 845; with the simulator's 48 u margin 2975: MFO-B1228).

### 1.5 Navmesh walls, `gapExteriorU`, terrain
New switch `SightTuning::solids` (`KEnv.h:88`, default false). With `solids` on AND a view that has solids:
- doors: unchanged. Navmesh walls: OFF for sight. Navmesh-as-terrain: OFF. `gapU`, `gapExteriorU`, `wallH`: not read. The real shapes and LAND
  are the whole truth, indoors too (dungeon kit pieces are statics with collision, floors and ceilings included).
- `Blocker` gains `Solid` (appended, `KEnv.h:109`). A LAND hit reports the existing `Terrain`.
- A real place WITHOUT solids under `--ship game` is REFUSED at load with the file named (principle 7). No silent fall back to navmesh walls.
  The synthetic fixtures (`Env.h:335 kFixtureNames`) are the documented exception: their navmesh walls are their geometry, by construction.
- Legacy: `--ship legacy` keeps `solids` off, the loader does not build the tree, every committed baseline stays byte for byte. Under
  `--ship game` (`tools/iaus_sim/Ship.h:4`) `solids` is one more bound switch and part of `kShipHash`, so the store's keys change with it.

### 1.6 The kernel headers are shared: what that means
`KEnv.h` / `KEnvQuery.h` are one text for the DLL, the simulator and the graphics card code. So RC-S3 is TIER A:
- `EnvContract` (`KEnv.h:199`) gains a `SolidsOf(v)` accessor (null = none), like `GridOf`. THREE views must meet it: the host `View`, `ViewK`
  (`KEnv.h:232`), and the card's flat rows (`tools/gpu/w0/World.h:76`, `tools/gpu/b3/Place.h:42`, which carries its OWN copy of the ray over
  flat rows and must get the solids too, or `tools/gpu/raycheck` disagrees).
- The DLL: its view has no solids and `kSightTuning.solids` is false, so its behaviour is unchanged. Its CODE changes (one branch in
  `q::CastRay`), so `tools/gpu/dllequiv`, `klint.py` and `kcheck.sh` must pass again and the review is tier 3.
- No heap, no recursion, no virtual call, fixed stack: the card's rules. `MFO_HD` on every function.
- The world file layout of the card code (`tools/gpu/w0/WorldFile.h`) grows by the solids rows. `sim-matches-game-plan.md:213` already plans ONE
  layout change (SG-3's `SpellR`): do both in the same layout bump. GPU-R1's fingerprint hashes the kernel headers, so RC-S3 lands BEFORE SG-5
  and GPU-R1, or the fingerprint is written twice.

### 1.7 Re-export, and how the library's selection is kept
- [V] 125 places: Vanilla 45 + 30 held out, LoreRim 15 + 10, Tuxborn 15 + 10 (`~/.cache/mfo-env/index.json`). All need the sections, plus
  Fort Greymoor (`_tuning/places/greymoor/make.py`).
- New command `envextract.py solids --set NAME`: reads `index.json`, re-exports EXACTLY the listed places (same keys, same window, same seed
  data), and appends the sections. It does NOT run reject, split or pick. Proof in the slice: every older section of every file is byte
  identical before and after (a section-wise hash, printed), and `index.json` differs only by the new fields.
- `library` and `sample` write the sections too from now on. The coverage tags (`coverage.py`) keep reading REFS, so no pick changes. A later
  round may add a tag from real shapes ("partial cover present"): not now.

## 2. Partial cover in the simulator

ONE table in the kernel (`KSolids.h`, `kBodyParts`), shared with the game's judge (section 3):
| pose | sample heights (h = body height) | weight |
|---|---|---|
| standing | 16 u (legs), 0.45 h (hips), 0.70 h (chest), 0.92 h (head) | 0.30, 0.25, 0.30, 0.15 |
| crouched | 16 u, 0.35 h, 0.65 h (the game's three today, `Sightline.cpp:394-398`) | 0.30, 0.40, 0.30 |
`CoverGrade Grade(viewer point, target, pose)` = one ray per part, giving `exposed` (weighted share in view, 0 to 1) and a bit per part.
Two viewer points, never mixed: the EYE (0.90 h, `Env.h:70 eyeFrac`) for seeing, the MUZZLE (0.75 h standing, 0.50 h crouched, [?] against the
engine's arrow origin) for shooting. The weights are placeholders for the sim to fit (sim-derives-numbers rule), the heights are geometry.

What it does:
- Arrows and aimed bolts: the shot is good only as far as the parts are open to the MUZZLE: hit chance x `exposed(muzzle)`. A blocked shot
  ends at the cover (an area spell bursts THERE: its splash reaches him only if he is inside the radius and one part is open from the burst point).
  When SG-4's chaos brings per-shot spread, the share is replaced by one ray per shot along the spread line. Same table, no second model.
- Streams (flames, sparks) and touch spells: need the chest line open, inside range.
- Detection (`tools/iaus_sim/Detect.h`): the sight term holds only while `exposed(eye) > 0`. ANY part in view is seen. This is the game's own
  strict rule ("a head over a rock is not hidden"). Sound and light terms unchanged.
- His own shots over it: he may fire from a place if the muzzle line to the target's chest is clear in the pose he fires in. A place with
  crouched `exposed = 0` and a clear standing muzzle line is a DUCK-AND-RISE place: he stands for draw and release (or the cast), and is down
  for reload, cooldown, drinking, healing. The simulator charges his exposure by the share of time he is up. That is what a person does at a wall.
- Melee: cover does nothing at contact. A solid in the way is a walk around (the path model, unchanged).
- Foes: the SAME physics (their parts are graded, shots at them stop at their cover, they see by the same rays). Whether foes SEEK cover is a
  behaviour question, not physics: vanilla foes rarely do. Not modelled until measured from Deck logs (question 2).
- Pose changes cost time (the crouch and rise animation, a named value, placeholder until measured in RC-G1's log).
- Cost: grades are asked when a pair interacts (a shot, a detection tick, a spot check), 3 or 4 rays, through the memo.

## 3. The game search, as a person does it

A person does not test a grid of floor points. He looks at what stands around, and asks how to get it between the foe and himself.

### 3.1 First the open question (RC-G1, before RC-G2 is written)
Every tested place logs: the point, each height's verdict, and for a ray that hit: layer, hit fraction, the hit ref's form id and base
(`RE::TESHavokUtilities::FindCollidableRef`, [V] declared in the fork, signature against the binary [?] per principle 6), the pass count. The
left-out places are rayed too in the dev build (count only). One line per search sums: hidden at 0, 1, 2, 3 heights. This tells apart "no cover
at these points" from "the ray reads through cover" from "always the head". The ray body becomes ONE function `Sightline::SolidRayNow(from, to,
filter)` that `PointSeenNow`, `GroundAtNow` and the census (section 4) all call, so the proof tests the very code the search uses.

### 3.2 Candidates: from the things, not from the floor
Three generators, all read the navmesh the search already walks, all bounded:
1. HERE. His own spot, crouched. No minimum distance: `kHideMinWalk` and `kMinMove` (`Concealment.cpp:71, :82`) do not apply to it. Costs 3 rays
   per foe. If ducking where he stands hides him, that is the answer a person takes first.
2. SHADOW EDGES. A navmesh edge with no neighbour is the rim of something solid (a wall, a rock, a forge, a stair side). If the off-mesh side
   of the edge faces the foe (dot of the outward normal with foe minus edge middle > 0), the thing is between them. Candidate = the point one
   body radius (`kClearance` 40 u) inside the edge, and one more 60 u further in. The engine's own cover marks rank these first (3.6).
3. THE FIELD. Today's `WalkPoints` samples, for cover that is not a hole in the mesh: a ridge, a dip, a slope. Coarse.
Near fine, far coarse: within 700 u of walk every shadow edge of at least 48 u, 700 to 4000 u only edges of at least 192 u (walls, big rocks,
buildings) and field points one per 400 u. `NavWalk`'s caps (`maxTris 4000`, `maxPoints 1500`, `NavWalk.cpp:21-26`) bound it. The 4000 u walk
needs loaded cells only: an unloaded cell has no navmesh to walk and no collision to ray, so it is not offered (the log says how far the walk got).

### 3.3 Judge, then choose: best, not first
- RAY BEFORE THINNING. Thinning to 100 u is applied to the JUDGED list (so two hidden points beside each other count once), never before the ray.
- Each candidate gets a `CoverGrade` per foe from the engine's rays (crouched parts, and standing parts where he would fight from it).
- Three kinds of answer, scored together, the best wins:
  a. DUCK: crouched `exposed = 0` to every threat, at or near his spot.
  b. FIGHT FROM COVER: crouched hidden (or `exposed` under a tuned limit) AND a clear muzzle line to his target in the firing pose. Ranged and casters.
  c. GET BEHIND SOMETHING BIG: fully hidden standing, up to 4000 u of walk. For healing, drinking, breaking contact, a spent mage.
- Prices, not bans (ONE table `CoverTuning`, principle 12): walk length, time in the open on the way (the share of the path in a threat's view,
  sampled at 3 points), nearness to each foe (a rising price below 250 u, not a cut: `kMinFoeDist` stays a ban only inside melee reach), nearness
  of another party member's claimed place, a foe who is already running at him (his arrival time against the foe's).
- Bans that stay: water over a crouched head, no real ground under the point (`GroundAtNow`), a ray answer `Unavailable` is never read as hidden.
- The price weights are the kernel's, tuned in round 2. The bans and the geometry are computed.

### 3.4 Cost and threads
- Rays on the main thread only, as today (`MainThread::Post` chain, `Concealment.cpp:337, :397`). The worker never rays.
- One budget table: rays per frame (today 108, `kHideRaysPerFrame`), rays per search, frames per search. A search spreads over frames, cheapest
  first: HERE (one frame), near shadow edges, then far. It stops early when a candidate's score cannot be beaten by anything further out
  (walk price alone exceeds the best score). A search that hits its budget takes the best so far and LOGS that it was cut (principle 7).
- Size the budget from the measured `Probes::RayTimer` cost (RC-G1 prints the mean and the worst), not from a guess (principle 9).
- Results are valid only while the foes stand roughly where they were: a foe that moved more than 150 u re-judges the chosen place (one grade).

### 3.5 Leash
Inside the leash: always allowed. Past it: only when his life depends on it. Proposed reading, computed and not tuned: the mortal estimate says
he dies if he stays (the `fillMortal` / loss estimate road) OR he is below a health line with a foe on him, and no place inside the leash is
hidden. Then the leash is a PRICE up to 4000 u, he comes back inside when the threat is gone, and the log names it. A direct player order
(Stand, GoTo) still wins (free-order ruling 12-08: move orders refuse engine flee). For all-NPC use later the leash is simply absent, so the
rule is a follower layer on top of an actor-generic search (principle 13).

### 3.6 Does the engine's own cover data help
- NVNM cover bits: YES, as a hint. [V] The bits are in the game's triangles (`BSNavmeshTriangle::traversalFlags`, quarter / half / three quarter
  / full, left / right, fork `BSNavmesh.h:79`) and in the export (`Tri.cover`, "unused so far", `README.md:95`). [V] At Fort Greymoor 2,127 of
  11,014 triangles carry some. They say "this edge has cover of about this height": exactly the partial cover question. Use: rank marked shadow
  edges first and seed the expected pose (half = crouch). Never a verdict: modded navmeshes often lack or mis-set them, the rays decide. The
  simulator reads the same bits from the file, so both sides rank alike.
- `BSNavmesh::coverArray` (`BSNavmesh.h:165`): the same data as edges. Same use. Its `data` field's meaning [?].
- The engine's combat cover search (`CombatCoverSearch`, `CombatCoverLocation`, [V] present in the fork's RTTI list only): not used. Nobody has
  observed it running for a follower (principle 5), it has no declared layout, and it would be a new engine seat. If RC-G1's log shows the engine
  already finds good places, it becomes a Harbinger research card. It is not on the road to round 2.

### 3.7 How IAUS weighs it
- ONE cover judge for both existing users: the hide run (`Concealment.cpp`, road M1, `bIausHideRoad`) and the move pass's `SpotKind::Cover`
  (`KSpots.h:44`). Candidate rules, grade and prices live in the kernel (`kernel/KCover.h`, new) and are called through the ops object `o`
  (`KSpots.h:8`): the simulator answers with `CastRay` over the solids, the game with the engine's rays. Same text, different ray source.
- In the game the move pass's cover and firing checks must stop trusting navmesh-wall geometry (section 0). The geometry ray becomes an ORDER
  (which candidates to ask first), the engine ray the verdict, asked on the main thread for the best few per unit and cached by
  (candidate cell, foe cell) for a time sized from the pass's real refresh cadence (principle 9).
- Families that pair with cover already: Retreat, Disengage, the three drinks, CastHeal, CastBuff, CastSummon, CastWard (`KSpots.h:44`). ADD for
  kind b: Attack (ranged) and CastOffense / CastControl, as a new spot kind `FiringCover` (a table row in `kSpotRules`, checks Cover AND Sight).
- Considerations: `BoostSpotCover`, `HoldCover` exist (`KSpots.h:433, :437, :462, :478`) and read a yes / no. They become graded: new facts
  `coverExposed` (0 to 1), `coverFireLine` (bool), `coverOpenWalk` (share of the way in view), `coverBeyondLeash`.
- Tuned in round 2: the price weights of 3.3, the exposure limit for kind b, the body part weights, the response curves of the considerations.
  Computed, never tuned: the rays, the grades, the bans, the leash rule.
- Stance: crouching behind cover uses the existing Harbinger sneak stance claim (`APMFBridge::ReleaseSneakHide` is its release,
  `Concealment.cpp:534`). A missing "crouch without sneaking" verb would be a Harbinger ask, not a limit (question 1).

## 4. Proof that both sides agree

RC-P1, the ray census (dev self-test `dev.ray_census`, DEV build only, location free: it runs wherever the save is loaded):
- The owner loads the Greymoor save. Nothing else. The test takes navmesh points to 4000 u of walk around the player, builds about 3,000
  deterministic pairs (seeded by the cell and the point order): eye height to each part height, a third of them long (over 1500 u), a third
  under 400 u. It rays them with `SolidRayNow`, about 100 per frame (bounded, about 30 frames, never loops, no combat, no actor moved).
- Log line per ray: from, to, clear or blocked, hit fraction, layer, hit ref id and base id, pass count. Header: worldspace, cell grid, the
  world scale, the DLL sha, ray time mean and worst.
- Replay: `tools/iaus_sim` `--ray-replay LOG ENV` casts the same pairs through the kernel ray with `solids` on and prints agreement by class
  (the game's hit layer: static, tree, terrain, props, none) and the worst models by base id (the list of what to fix in the reader).
- Pass mark: same verdict on at least 97% of all rays and at least 95% in every class with 50 rays or more, and on rays both block, hit
  distance within 32 u for 90%. Rays whose game hit is a ref the export cannot know (enabled by a script, a moved prop) are set aside and
  listed, but more than 5% set aside FAILS: no passing by exclusion.
- The old labelled set stays as a second check: `pairs.txt` relabelled once from the real shapes, run by `sight.cpp` in the sim's test list.

RC-P2, the hide test at pass mark (extends the existing hide self-tests, same rules: bounded, only test actions, any follower):
- 20 tries from different navmesh starts near the player, a lent foe 300 to 700 u away. For each try the DEV build also runs an EXHAUSTIVE
  reference (every candidate of 3.2 rayed, no budget, no thinning).
- Pass: the shipped search finds a place in at least 90% of the tries where the reference finds one, its place scores within 15% of the
  reference's best, and on arrival the foe's rays confirm the grade it was chosen for in at least 90%. At Fort Greymoor the reference itself
  must find a place in most tries (at least 60%): if not, the owner's sentence says the SEARCH is wrong, not the fort, and the test fails.
- The simulator replays the same 20 starts on the export and must agree with the reference's found / not found in at least 85% of tries.

Planted defects, each must turn a pass into a fail (run in the slice, results pasted in the report):
1. the simulator replays with `solids` off (navmesh walls): must fail (known 65% on walls). This proves the mark can fail.
2. the instances of the most used wall model removed from the export. 3. ref rotation ignored. 4. LAND dropped.
5. `--min-solid 256`. 6. the layer list widened by one layer the game does not count (and narrowed by Props).
7. world scale off by 10%. 8. game side: thinning moved back before the ray (RC-P2 must fail against the reference).
9. game side: "first hidden wins" restored (the 15% score mark must fail).

- AS BUILT (RC-S4, 2026-12-30). THE REPLAY (`--ray-replay`, the game's own 3000 rays at Fort Greymoor, through the fights' look, margin and memo): 2994 agree (99.80 %);
  of the 1070 the game blocks 1067 (99.72 %), of the 1930 it lets by 1927 (99.84 %); of the 1067 both block, 1063 end within 32 u of the same spot, 1062 on the same layer, 1059
  on the same object. Beside it: "always clear" 64.33 % (0 % of the blocked), the mesh alone 82.90 % (82.34 % of the blocked). Five of the six misses flip when an end
  moves by the log's own rounding; the stubborn one is pair 574 h1, ref 00051719 (base 000349A8, static). One exterior place: no interior has been replayed.
  DEFECTS (`ray_plant.py`, faults made in the place's file): 1, 2, 5 and 7 fail the mark (82.90 %, 93.83 % of the blocked, 95.05 % of the blocked, 76.30 %); 3 and 4 are refused before the
  replay by the floor share (MFO-B1214). 6 stays GREEN at Greymoor in both directions, since no ray there meets such a shape: `solid_plant.sh` layer-too-many and
  layer-missing-props catch it on other places. 8 and 9 are the game side's. Closed doors keep the old 48 u margin; the shapes have none (MFO-B1228).
  A look of a fight reads `clear` alone, so it ends at the first shape it meets (`SightTuning::anyHit`; the DLL's default is off).
  COST of a run, switch on against off, the load of the places included (CPU seconds, turn about in one slot, classless cells, a busy machine): Tuxborn +5 to +10 % (4 pairs), LoreRim
  +4 to +5 % (2 pairs); the limit was +25 %. With the nearest hit asked instead of any hit the one pair measured was +36 % (not a clean pair).
  A SMALL LOOK, no verdict (16 seeds x 40 fights, off -> on): J Tuxborn 108.6 -> 111.4 (+2.7, se 0.9), LoreRim 87.1 -> 88.8 (+1.7, se 0.8), Vanilla 126.3 -> 125.9 (-0.4, se 0.8);
  party wins within 0.6 points in every cell (200 fights a cell, one seed). NOBODY HIDES in these cells, off or on: it is not offered there (hideRoad=0, and the hide asks for a sneak class; MFO-B1233). Spells that find no line of sight get a little RARER (1.1 to 6.8 of 100 become
  0.7 to 6.0), arrows hit 1.8 to 2.7 points more: the navmesh's borders stopped more looks than the real shapes do.

## 5. Slices

| slice | what | files | tier | size | needs |
|---|---|---|---|---|---|
| RC-G1 | per-place ray log, `SolidRayNow` as the one ray body, `dev.ray_census` | `native/Sightline.cpp/.h`, `native/Concealment.cpp` (log only), `native/selftest/` | B (main-thread rays in an existing pattern), review focused | about 250 lines | nothing. FIRST: it needs one Deck load and settles the open question |
| RC-S1 | NIF collision reader, BSA reader, tests with synthetic bytes | `tools/envextract/nifcol.py`, `bsa.py`, `tests/` | B | about 900 lines | nothing, runs beside RC-G1 |
| RC-S2 | sections SOLM / SOLV / SOLT / SOLI, command `solids`, `envfile.h` reader, README, byte-identity proof of the old sections | `tools/envextract/{export,refs,envextract,fmt}.py`, `envfile.h`, `README.md` | B (format is append-only, but a shared reader: full review) | about 400 | RC-S1 |
| RC-S3 | `KSolids.h`, tree builder, `SolidsOf` in the contract, the `CastRay` branch, `Blocker::Solid`, `SightTuning::solids`, card views | `native/iaus/kernel/{KEnv,KEnvQuery,KSolids}.h`, `native/iaus/EnvQuery.cpp/.h`, `tools/gpu/{w0,b3,raycheck,dllequiv}` | A | about 500 | RC-S2 (a file to test on) |
| RC-S4 | loader, `--ship game` binding and `kShipHash`, ray memo key, refuse rule, profile numbers, `--ray-replay`, re-export of the 125 + Greymoor | `tools/iaus_sim/{Env,EnvWorld,RayMemo,Ship,sim}.h/.cpp`, `ship_config.py` | sim (Fable plan, Opus codes) | about 350 | RC-S3 |
| RC-P1 | census run on the Deck, replay, the nine planted defects | no new code beyond G1 + S4, a report | C | a session | RC-G1, RC-S4 |
| RC-S5 | partial cover: `kBodyParts`, `CoverGrade`, shots, splash, detection, duck-and-rise, pose time | `kernel/KSolids.h`, `tools/iaus_sim/{MoveWorld,EnvWorld,Detect,World}.h` | A (kernel) + sim | about 500 | RC-S3 |
| RC-S6 | `kernel/KCover.h`: candidates, prices, the three answers, `FiringCover` row, graded considerations. The simulator's hide pick uses it (closes MFO-B1087) | `kernel/{KCover,KSpots,KMoveTypes}.h`, `tools/iaus_sim/Policy.h` | A (kernel) | about 600 | RC-S5, after SG-4 and K1 (same files) |
| RC-G2 | the game search on `KCover.h` with engine rays, budgets, leash rule, logs. New subsystem folder `native/cover/` (`Cover.h` public, `CoverSearch.cpp`), `Concealment.cpp` calls it | those, `MAP.md` | B, new mechanism: full adversarial review | about 700 | RC-G1's finding, RC-S6 |
| RC-G3 | the move pass asks engine rays for cover and firing verdicts (cache, cadence) | `native/iaus/{Spots,MovePass}.cpp` | A (threading) | about 300 | RC-G2 |
| RC-P2 | hide test at pass mark, exhaustive reference, simulator replay of the starts | `native/selftest/`, `tools/iaus_sim` | B | about 250 | RC-G2 |

Order: RC-G1 and RC-S1 at once (two agents, the cap). Then S2, S3, S4, P1. Then S5, S6. Game G2, G3, P2 follow S6.

MINIMUM BEFORE ROUND 2: RC-G1, RC-S1 to RC-S4, RC-P1 passed, RC-S5, RC-S6. That is real sight, proven against the game's own rays at
Fort Greymoor, partial cover, and the search the round will tune.
MAY RUN DURING ROUND 2, MUST BE MERGED BEFORE ITS VALUES SHIP: RC-G2, RC-G3, RC-P2. The risk of tuning a search the game does not have yet is
held by `KCover.h` being the one text. If RC-P2 then fails, the round's cover weights are not adopted until it passes.
CAN WAIT: foes seeking cover, a coverage tag from real shapes, the engine's cover search (research card), dynamic props that move in a fight.

Conflicts:
- SG-4 (posture, lunge, chaos, the roads): it moves the hide roads out of `if (g_stealth > 0)` (`Policy.h:244`). RC-S6 edits the same pick:
  RC-S6 AFTER SG-4. Chaos replaces the exposed share by a ray per shot (section 2): written so that it is one switch, not a rewrite.
- K1 (movement plan) edits `KSpots.h` and the move types: RC-S6 after K1, or one agent does both in sequence. Never two agents in those files.
- SG-5 (the ONE re-record, default flips to `game`): every RC-S slice lands BEFORE it. `solids` is in `kShipHash`. If RC-S4 misses SG-5, the
  re-record is done twice. Tree: `SG-4 -> K1 -> RC-S5 -> RC-S6 -> SG-5`, with RC-S1 to RC-S4 and RC-P1 anywhere before RC-S5.
- Graphics card code: the layout bump of `WorldFile.h` is shared with SG-3 (1.6). GPU-R1's fingerprint after RC-S6. The first base round runs
  on the processor (ruling 12-22), so the card's ray only has to compile and pass `raycheck`, not be fast yet.
- Equipment slices: no shared file expected [?]. If one adds a consideration to `KGenerate.h` or `KScore.h`, order it before RC-S6.
- MFO-B1087 is closed by RC-S6. Cross-reference this plan from MAP.md's Concealment and Sightline entries when RC-G1 merges.

## 6. Traps

1. The ray that judges in the game is a character-controller-layer ray with an allow list. The engine's DETECTION uses its own sight test.
   The two are not proven equal. The simulator uses one set of shapes for both. RC-G1 logs, per place, the engine's detection verdict beside
   ours where a foe is present, so the gap is at least measured.
2. `FindCollidableRef` and anything else new on the ray path: signature against the binary, not the header (principle 6). The census is a
   probe and must be fully passive: no hotkey, no actor moved, reads under the world read lock as `PointSeenNow` does.
3. Havok scale and LE / SE NIF differences (stream 83 against 100 changes field sizes in `bhkRigidBody` and the compressed mesh). Both occur
   in one list. The reader branches on the stream version and the tests carry one synthetic file of each.
4. Wrong models: a ref with a `XMSP` / model swap, a SCOL, a base overridden by a later plugin, a mesh replaced by a loose file. Resolution
   must be the game's order (1.1). RC-P1's "worst models by base id" list is how such a miss shows up.
5. Refs outside the place's cells block rays into it (the fort wall seen from the tundra). Hence the ring in 1.2. A ray that leaves the
   exported ring reads clear there: the replay counts such rays apart.
6. Things the export cannot know: refs enabled by quests, doors, moved props, actors. Doors keep their rows. Props are on the allow list in
   the game and can be knocked away in a fight: the simulator treats them as fixed (flagged compromise, principle 10, measured by the 5% rule).
7. Do not let the game's geometric ray ban a candidate any more (3.7). A hidden place the navmesh walls call "seen" is the very bug.
8. Budgets: a 4000 u search can ask thousands of rays. The stop rule of 3.4 and the per-frame cap are part of RC-G2's acceptance, with the
   measured frame cost in the report. A cut search logs that it was cut.
9. "Any part seen = seen" for hiding, but "exposed share" for being shot. Two questions, one table. Mixing them (hiding at 20% exposed) would
   make followers "hide" with their heads out, which the owner has already seen as wrong.
10. File size and load time: measured in RC-S2 (report the largest place). If a place passes 50 MB, the fix is clipping the ring, not raising
    `--min-solid`.
11. Legacy must stay bit-identical: prove with the committed baselines (`baseline_builtin.txt`, `_v3`, `_v4`) under `--ship legacy` after
    RC-S3, RC-S4, RC-S5 and RC-S6 each, and with `dllequiv` for the DLL.
12. Scratch and searches: `TMPDIR=/mnt/scratch/mfo/<task>`, no search rooted at `/`, `/mnt` or `/home`, game data never in git, in every brief.

## 7. Questions for the owner (at most 2)

1. Crouching behind cover in the open: the only crouch the engine gives an NPC today is the sneak stance, so a follower who ducks will look
   like he sneaks, classless ones too. Recommendation: YES, use it (a person ducks, and it is the same body pose), and file a Harbinger ask for a
   plain "crouch" facet only if it reads wrong on the Deck.
2. Foes and cover in the simulator: they get the same physics in any case. Should they also SEEK cover? Recommendation: NOT YET. Vanilla foes
   rarely do, and a simulator foe smarter than the game's would train followers for fights that do not happen. RC-G1 logs how often a foe ends
   a fight behind something. If that is common on the Deck, it joins the chaos slice as a measured spread.

## Owner's rulings 2026-12-23 (they answer section 7)
1. Ducking uses the sneak pose. A Harbinger crouch facet only if it reads wrong on the Deck.
2. Enemies: "No, MFO doesnt touch enemies, and its doubtful they exhibit ideal behaviour. But you can catch them for the sim". No steering of enemies in the game and no ideal cover seeking in the simulator. RC-G1 logs how often and how a foe ends up behind something, and the simulator copies the measured spread.
