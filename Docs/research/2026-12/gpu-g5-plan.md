# GPU sim slice G5: rays, routes and the movement pass in the kernel subset (plan)

Fable plan, 2026-12-20, on main `f4244e89` (G0 to G4c2 merged). No production code here. A fresh Opus codes each slice, another Opus reviews
(tier A: shared decision code of the DLL). Parent plan: `gpu-sim-plan.md` (sections 4, 8.0, 10). Evidence for every count below was read
from the tree at that SHA; the numbers marked ESTIMATE are not measured.

Settled and not reopened: one text templated over the data type, the DLL keeps its real types with no copy; DLL behaviour identical and
sim bitwise identical until G7; HIP on gfx1101; unattended acceptance scripts with one VERDICT line.

## 0. The short version

- **G5 is three coder passes, not two: G5a rays and routes, G5b spots and the pass's leaves, G5c the pass itself.** The 13 files are
  3,149 lines (the row said 2,300), about 2,500 of them move, and the pass carries state that Generate never had.
- **The DLL compiles these files and calls none of them** (`native/CMakeLists.txt:117-121`; no caller outside `native/iaus`, checked by
  grep). So the DLL proof is: the movers are scripted and re-run, MSVC builds, an MSVC base-against-new fuzz of every moved function, CI.
  The sim is the real caller: E1 on the movement jobs is the behaviour proof.
- **Three seams, the same idiom as G4c2's `GenList`:** plain structs move verbatim; a type that owns containers stays host-side and gets
  a kernel twin with a contract; every list is `P::List<T, N>` (host `std::vector`, kernel a bounded list). Two small policies carry what
  cannot be one text: `Ops` (who answers a ray or a route) and `Memo` (the host's exact caches).
- **Capacities come from the job's input or from the code's own budgets, never from G0's maxima** (MFO-B1011). G0's numbers are quoted
  only as a floor. At a bound the list refuses the element, the entry point returns false, the slot world fails the job by name.
- **MFO-B1011 and MFO-B1012 close in G5a** (it creates the input-sized list they need). **MFO-B1002 closes in G5b.** MFO-B993 is not a
  G5 matter (section 8).

## 1. Inventory (measured, `wc -l` and line ranges at `f4244e89`)

| File | Lines | Moves to the kernel | Stays host-side |
|---|---|---|---|
| `iaus/EnvQuery.h` | 210 | the plain types, about 135: `Vec3` `:36`, `Edge` / `kLinkKinds` `:39-48`, `TriFlag`, `Tri` `:52`, `DoorState`, `Door` `:63`, `WallKind`, `Wall` `:71`, `Walker` `:94`, `PathTuning` `:104`, `SightTuning` `:120`, `Corner`, `PathPoint` `:134`, `Walk` `:178`, `Blocker`, `Sight` `:191` | `Grid` `:74` (vectors), `View` `:80` (`std::span`, `const Grid*`), `Path` `:136`, `PathQuery` `:149` (`std::span avoid`), `Scratch` `:152`; the builders' declarations `:204-208` |
| `iaus/EnvQuery.cpp` | 386 | about 270: helpers `:14-49`, `SegTri` `:63`, `WalkCells` `:80`, `CellOf` `:116`, `HeightAt` `:143`, `Centroid` `:148`, `OutsideBy` `:153`, `TriAt` `:161`, `NearestTri` `:174`, `OntoTri` + `WalkLine` `:205-250`, `LeafCrossed` `:252`, `CastRay` `:282-339` | the builders, about 95: `Rows` `:52`, `FloorsAt` `:101`, `BuildGrid` `:123`, `IndexWalls` `:137`, `Invalid` `:260`, `BuildWalls` `:341`, `LabelComponents` `:369` (they allocate, run once a place, and never run in a rollout) |
| `iaus/PathSearch.cpp` | 210 | all of it, about 190: heap `:28-35`, `ClosestIn` `:37`, `Funnel` `:53`, `FindPath` `:75-208` | the out-of-line `Env::FindPath` wrapper |
| `iaus/Light.h` | 147 | about 110: `Sample`, `Read`, `Add` `:31`, `Decay` `:39`, `At` `:43`, `DetectGmst` `:66`, `DetectIn` / `DetectOut`, `DetectLightTerm`, `DetectLevel` `:113` | `Field` `:29` (a vector), `CastTier` `:61` (reads `Facts`, Decide's), `EachFormulaNumber` (dump) |
| `iaus/EnvTrust.h/.cpp` | 119 + 155 | about 230: the tables, `Mark` / `Refusal` / `Trail`, `RegionOf` `:36`, `Of` `:42` / `:60`, `RouteLevel` `:65`, `Refused` `:79`, `Note` `:83`, `Leg` `:98`, `Walked` `:122`, `Forget`, `Decay` (the holder's writers too: a rollout world calls them, so G6a needs them in the subset) | `Table` (vectors), `Line` / `said` / `log`, `Name`, `Text` (strings) |
| `iaus/PartyPicture.h` | 229 | the plain rows, about 150: `SpotKey` helpers, `Need`, `RoadCaps`, `Spot`, `PairFact`, `RayAsk`, `RayAnswer`, `MoveMode`, `MoveOrder`, `Mark`, `Commit`, `Member`, `Foe`, `Area`, `LightAt`, `MoveBudget`, `MoveCounts`, `PathFact`, `PathKey`, `SpotPoint`, `Assignment`, `Work`'s rows (`Hit`, `Offer`, `GenUnit`, `PathUnit`, `Pair`) | `PartyPicture` `:181`, `Work` `:153`, `Work::Flood`, `MeshFacts` `:148`, `ExitMemo` `:149`, `Still`, `ExitFloods` (maps, vectors, `shared_ptr`) |
| `iaus/Spots.h/.cpp` | 95 + 469 | about 535: `Flood` `:45`, `Points` `:99`, `DoorwayOf` `:117`, `PortalsAt` `:127`, `OpenOctants` `:152`, `ExitsOf` `:166`, `GeomSees` `:177`, the 10 generators and 3 checks `:182-314`, `KeptHolds`, `IsMove`, `HoldPoint`, `HoldOffered`, `AllowedKinds` `:343`, `SpotKindsFor` `:357`, `ScoreSpot` `:373-468`, the kind table's data | `FactsOf` `:85` and `WallVerts` `:110` (builders), the kind NAMES, the exit-flood cache inside `CheckExit` `:277-291` |
| `iaus/MovePass.h/.cpp` | 33 + 920 | about 870: everything except the next cell | the wall clock in `Phase1` `:733-734`, the caches `StillOf` / `WalkOf` / `OwnExits` / `SpotExits` `:317-351` (as the host `Memo`), the public wrappers |
| `iaus/MoveOrder.h` | 42 | `OrderRow`, `kOrderRows`, `OrderRowOf`, `OrderOf` (`MovePass.cpp:898`) | nothing |
| `iaus/MoveDump.h` | 134 | nothing | all (text I/O) |
| `iaus/Core.h` | (2 structs) | `SpotFacts` `:289`, `RankedAction` `:303` to `kernel/KTypes.h`, verbatim | `Tuning`, `Profile` |
| **Total** | **3,149** | **about 2,500** | |

Also host-side and untouched: `iaus/ReachBook.h` (learners with an `unordered_map`, the published map behind a mutex), `Decide.cpp`'s
`TopRanked` (it takes the host `Candidate`; a decide over `CandidateCore` lists is G6b's), everything under `tools/iaus_sim`.

## 2. How the kernel sees the environment

**What is one text.** Every query is `template <EnvContract V>` in `kernel/KEnvQuery.h` / `KPath.h`, in namespace `MFO::Iaus::Env` as
today. The host instantiates it with `Env::View` (its spans and its `Grid`, no copy). The kernel instantiates it with `Env::ViewK`.

**`Env::ViewK`** (new, `kernel/KEnv.h`): `KSpan<const Vec3> verts`, `KSpan<const Tri> tris`, `KSpan<const Door> doors`,
`KSpan<const Wall> walls`, `KSpan<const std::uint32_t> weak, walk`, a flat `GridK grid` (`x0 y0 cell nx ny` and four `KSpan`s; the
accessor `GridOf(v)` returns `const Grid*` for `View` and `const GridK*` for `ViewK`, null when there is none), `interior`,
`portalsOpen`, `stamp`, and the per-place facts of section 3: `KSpan<const Vec3> cen`, `KSpan<const float[3]> in, out`,
`KSpan<const std::uint8_t> wallVert`, and the two input-derived bounds `crossCap` and `triCount`.

**Who builds it and how long it lives.**

| Part | Built by | Lifetime | Changes inside a fight |
|---|---|---|---|
| the mesh pool: verts, tris, walls, grid rows, `walk` / `weak` labels, the centres and edge lengths (`FactsOf`), `wallVert`, `crossCap` | the HOST, once a place, with today's builders (`tools/iaus_sim/Env.h:247-274`, `Spots.cpp:85`, `:110`). A place has two meshes where it has `planTris` (the planner's and the truth): two packs | the process (`g_envPool`: a pooled place is never edited). On the device from the first upload to the pool's teardown (G8) | never. `Env::Invalid` must have returned null before a pack is admitted: the queries do not check bounds |
| doors | the place's `doors0` rows, copied into the fight | the fight (slot) | only `Door::state`. `View::stamp` is the fight's door stamp, so a door change drops the picture's facts as today (`MovePass.cpp:630-632`) |
| spot lists (pool, hits, offers, pairs, facts, paths, asks) | the pass | the picture (slot); `Work` one window | written only by the pass |
| the reach book | host only | host only | the kernel never reads it: it sees its numbers as snapshot scalars (`meleeReach`, `comboEdge`, already in `SnapView`), `Foe::reach` (filled by the holder) and the pure `ReachBook::CentreReach` (`kernel/KReach.h`, G4c1) |

Not poolable in the first GPU version: a fight with a mesh edit (`Fight::meshEdit`, the S3 trust scenarios). Its geometry is its own, it
already has memo id 0, and it stays on the CPU backend. G6a lists it under "out of the pool" (plan 3.4).

## 3. Memos: what sits in front of which call

**G1's memos (`tools/iaus_sim/RayMemo.h`) are in front of sim-side calls only, and G5 does not touch them.**

| Memo | Call sites (all in `tools/iaus_sim`) | Native call behind it |
|---|---|---|
| `GeomMemo::CastRay` | `EnvWorld.h:70`, `:106`; `MoveWorld.h:141` (the pass's ray answers) | `Env::CastRay` |
| `GeomMemo::NearestTri` | `EnvWorld.h:218`, `:223` | `Env::NearestTri` |
| `GeomMemo::TriAt` | `EnvWorld.h:81`, `:87`, `:215` | `Env::TriAt` |
| `GeomMemo::WalkLine` | `EnvWorld.h:95`, `:159`, `:171`, `:181`, `:204`, `:258`, `:285`; `MoveWorld.h:274` | `Env::WalkLine` |

They stay host-only by construction: they call the OUT-OF-LINE `Env::` functions, which keep their exact signatures and mangled names
(the SIM_PROF `--wrap` list in `run.sh:69-72` and `Prof.h:121-125` needs them too). The kernel templates know nothing of them.
Not memoized today, called direct from native: `MovePass.cpp:36-37` (`Locate`: `TriAt`, `HeightAt`, `NearestTri`), `:268` (`FindPath`),
`Spots.cpp:178` (`GeomSees`: `CastRay`). On the GPU nothing is memoized: the device computes the ray (a repeat is G9's ray queue).

**The `Ops` policy** keeps those native-to-native calls where they are. The pass's text asks `O::CastRay(v, ...)`, `O::TriAt`,
`O::NearestTri`, `O::HeightAt`, `O::FindPath`. `HostOps` forwards to the out-of-line `Env::` functions (so the profile build still counts
them and the DLL's call structure is today's). `KernelOps` calls the templates.

**The pass's own caches (S3) go behind the `Memo` policy.** `PartyPicture.h:146` states they change no result.

| Cache | Today | Host `Memo` | Kernel `Memo` |
|---|---|---|---|
| `pic.mesh` (`MeshFacts`) | `shared_ptr`, rebuilt by `Freeze` when the stamp moves | unchanged | read from `ViewK::cen / in / out` (the host built them with the pack) |
| `pic.wallVert` | vector, `WallVerts` in `Freeze` | unchanged | `ViewK::wallVert` |
| `pic.still` (a body that did not move: its flood, its open octants) | `StillOf` / `WalkOf` / `OwnExits` | moved verbatim | none: computed fresh into the window scratch |
| `pic.exitMemo` (open octants a spot point) | `SpotExits`, copy on write | moved verbatim, including the `use_count() > 1` copy | none |
| `pic.exitFlood` (`CheckExit`'s flood) | map of `shared_ptr`, copy on write, cleared at 256 | moved verbatim | none |
| a member's candidate points (`Work::points`) | one vector a member for the window | unchanged | one buffer, refilled when the member changes (the gen units are member-major, `MovePass.cpp:707-713`) |

**NOT caches: `pic.facts` and `pic.paths`.** A fact or a path is reused while its ends moved less than `spotFactMoveU` (128) and it is
younger than `spotFactMaxAgeSec` (5 s), so dropping one changes a result (`MoveDump.h` says the same of the path cache). They are picture
STATE in both types.

## 4. Allocations, containers, sorts, function pointers: the bounded replacement for each

No recursion and no `std::function` in these paths (checked). Function pointers: three.

| Today | Where | Replacement in the one text |
|---|---|---|
| `SpotGen` / `SpotCheck` pointers in `kSpotKinds` | `Spots.h:21-22`, `:48-63`; called `MovePass.cpp:420`, `:434`, `:495-500` | a kernel row `{ kind, bool gen, CheckId check, families, needs }` and two `switch` dispatchers `GenOf` / `CheckOf`. The host's `kSpotKinds` (`name` is read by `TuningFile.cpp:123`, `sim.cpp:202`, `:895`, `Tune.h:114`, `MoveWorld.h:40`) is built `constexpr` from the kernel rows plus a names array, so families and needs have one source. Nothing outside these files reads `.gen` / `.check` (grep) |
| `ClassProfiles` (`const Profile& (*)(std::uint8_t)`) | `MovePass.h:20` | a template parameter `PF`, called as `ProfOf(profiles, classId)` returning `Kernel::ScoreProfile` (host: `ProfileView(profiles(id))`). `ScoreProfile` gains `const float* spot, hold` at its end |
| `std::vector<Term>*` out of `ScoreSpot` | `Spots.cpp:433` | an `InlineVec<Term, 32>*` in the kernel body, copied out by the host wrapper (the way `Score` does it, G3) |
| `thread_local` scratch | `Spots.cpp:49`, `:52`, `:154`; `MovePass.cpp:418`; the `static const Flood none` at `PartyPicture.h:157` | one `Scr&` scratch object threaded through the text. The host wrappers own a `thread_local` instance (same thread rule as today) |
| `std::chrono` slice clock | `MovePass.cpp:733-734` | `Phase1` becomes `Phase1Units(..., int maxUnits)` in the text; the host wrapper loops it under the clock exactly as today. "The clock only decides where to pause" is already the contract |

**Lists.** `template <class T, int N> using List = typename P::template List<T, N>` for every member and local list. Host types say
`std::vector` (unbounded, today's behaviour). Kernel types say one of two bounded lists in a new `kernel/KList.h`:

- `CapVec<T, N>`: G4c2's `GenVec` moved there (KGenerate keeps the name as an alias). For a bound that is a constant of the code.
- `SpanVec<T>`: the vector's spelling over caller storage (`KSpan<T>` + count + sticky overflow). For a bound that depends on the job.

`KMap<K, V>` / `KSet<K>` (G5b): a sorted `SpanVec` with `std::map`'s spelling (`find`, `end`, `count`, `try_emplace`, `operator[]`,
ordered iteration). Iteration order equals `std::map`'s, so nothing downstream moves. `std::erase_if` becomes `Kern::EraseIf` (forwards
to `std::erase_if` for a standard container).

**Sorts and heaps.** `kernel/KList.h` gets `Kern::Sort` (insertion to 16, then heap sort: no recursion, no allocation),
`Kern::StableSort` (insertion), `Kern::StablePartition` (with a scratch span), `Kern::LowerBound`, `Kern::HeapPush` / `HeapPop`, used by
all three compilers. Why the result cannot move: every comparator below is a total order over distinct elements, or orders elements that
are indistinguishable, so any correct sort gives the same array.

| Sort | Site | Key | Total because |
|---|---|---|---|
| party / foes | `MovePass.cpp:625-626` | id, STABLE then `unique` | stable sort kept |
| threats, foe floods, triple budget | `:679`, `:722`, `:823` | pair (quantised distance, index or id) | index / id unique |
| pool | `:470`, `:700` | key | one row a key |
| generator's found list | `:423`, `:426` | (q, key) | a key is one point |
| selected hits | `:466` | (rank, key) | one row a key after merge |
| path units | `:525`, `:528` | (near, spot); (round, near, member) | one unit a member a round |
| pairs, ask ranks | `:557`, `:584`, `:587` | (member, spot); (q, spot); (round, q, member, spot) | one pair a (member, spot) |
| wanted asks | `:601` | `stable_partition` | stable kept |
| flood result, flood heap | `Spots.cpp:82`, `:50`, `:59` | (tri, d); (d, tri) | a triangle is pushed again only with a smaller d |
| path heap | `PathSearch.cpp:28-35` | (f, tri) | equal nodes are the same node |
| wall crossings | `EnvQuery.cpp:317` | (t, leaving first) | equal rows are identical |

The coder adds a debug-only check in the fuzz build that asserts "no two adjacent elements compare equal unless bitwise equal" at each
site, so the table above is tested and not only argued. `klint` gets a rule `std-algo` (no `std::sort` / `stable_sort` / `partial_sort`
/ `stable_partition` / `push_heap` / `pop_heap` / `nth_element` in a kernel file).

**Capacities (MFO-B1011: G0 is a floor).** One function `MoveCaps CapsFor(P, F, T, W, D, t)` in `kernel/KMoveTypes.h` is the single
place (P party bodies, F foes, T triangles, W wall rows, D doors of the job's place; `t` the tuning). Budgets are `kMoveBudget`
(`PartyPicture.h:115-129`).

| List | Bound | Source | G0 floor |
|---|---|---|---|
| party, foes, doors | P, F, D | job input (Freeze removes, never adds) | 6 members, 12 bodies, 66 doors |
| areas, `light` rows | job input (the holder's lists) | job input | 1 area |
| light field samples | 256 | `Light::kFieldSamples`, enforced by `Add` | |
| trust marks, trail, refusals | `rules.marks`, `rules.trail`, `rules.refused` (96, 48, 32 shipped) | the job's `Trust::Rules`: each writer drops the oldest first (`EnvTrust.cpp:92`, `:102`, `:126`) | |
| pool | 64 + P | `budget.spots` + commits (`MovePass.cpp:467`, `:697`) | 28 |
| gen units; hits | 33 P; 99 P | P x 3 actions x 11 kinds with a generator; x `perGen` 3 | |
| a member's points; found | min(8192, 4 T) | 4 points a triangle (`Spots.cpp:103-107`) x `gatherTris` 2048 | |
| a flood's rows | min(maxTris, T) | 2048 member / foe, 256 exit, 96 octant | |
| flood and path heap; `best`, `g`, `parent`, `state`, `mark`, `entry`; corridor, portals | 3 T + 1; T; T | one push per relaxed edge, each triangle closed once | |
| path points | 2 T + 2 | a corner a portal plus drops | |
| wall crossings a ray | `crossCap` = min(W rows indexed, (nx + ny + 4) x the largest cell row) | computed by the pack's builder (`WalkCells`' guard, `EnvQuery.cpp:91`) | 64 never overflowed |
| member floods; foe floods | P; 8 | `budget.foeFloods` | |
| offers; path units; pairs | 3 P (64 + P); P (64 + P); P (64 + P) | pool x members x 3 actions | |
| reach, narrow | 3 P | one a (member, target of a top action) | |
| asked; wanted; carried; late | 32; 3 P + 3 P (64 + P); the same; 64 + 32 | `factsPerWindow`, `lateAsks`; the loop at `:589-599` | 31 asks |
| triples | 6 P + 3 P (64 + P) | `:807-820` (the 1920 budget marks rows dead, it does not shrink the table) | |
| **facts** | 96 x (ceil(`spotFactMaxAgeSec` / 0.5) + 1) = 1056 at the shipped 5 s | 32 + 64 new facts a window at most, none older than the age, windows no faster than `kMoveDecisionFloorSec` | |
| **paths** | P x (min(8192, 4 T) + F) is the only structural ceiling, and it is too large to give every slot | see below | |

`paths` has no small structural bound: a member who stands still keeps every path he was ever given from there. G5 does not change that
rule (behaviour is frozen until G7). The kernel capacity is a job parameter, default 2 x P x (64 + P + F), never above the ceiling;
G5c's shadow run (section 7) measures the real fill on every E1 job and prints the headroom.

**At a bound, always the same:** the list refuses the element and sets its sticky flag; the entry point returns `false`
(`[[nodiscard]]`); the slot world poisons that rollout and FAILS THE JOB naming the list, its capacity and the root. Never a truncation,
never a CPU retry (plan traps 4 and 10). The host types are unbounded, so the game and the legacy sim never meet one.

## 5. Conflicts and traps (each is a line in a coder's brief)

1. **Threads.** No DLL thread reaches this code today. In the sim, rollouts on 8 threads COPY pictures that share `mesh`, `exitMemo`
   and `exitFlood`; the copy-on-write lines (`MovePass.cpp:347`, `Spots.cpp:288-289`) are what keeps that safe. They move verbatim into
   the host `Memo` or a race appears that E1 may not catch. Review names them; plants cover both.
2. **Symbols the profile build wraps.** `Env::NearestTri`, `TriAt`, `WalkLine`, `CastRay`, `FindPath` stay out-of-line with the same
   mangled names. So the moved types keep namespace `MFO::Iaus::Env` and their names: a `using Vec3 = Kernel::Vec3` would rename the
   symbols. The acceptance script builds with `SIM_PROF=1` and checks the five symbols with `nm`.
3. **`Light.h` -> `EnvQuery.h`.** `kernel/KLight.h` must stay free of the environment (Generate includes it). The field and the
   detection formula go to a NEW `kernel/KLightField.h` that includes `KEnv.h` (types only). `Light.h` keeps both of its includes, so
   `Decide.cpp` and `tools/iaus_sim/Detect.h` see what they see today.
4. **Build lists.** G5 adds NO `.cpp` and no directory. New headers are flat in `native/iaus/kernel/`: `run.sh:56` and
   `const_probe.sh:19` copy only `iaus/*.h`, `iaus/*.cpp` and `iaus/kernel/*.h`, and six build lists name the `.cpp` files (`run.sh:101`,
   `const_probe.sh:37`, `tools/iaus_harness/run.sh:17`, `native/CMakeLists.txt:117-121`, `tools/gpu/dllequiv/build.sh`,
   `tools/gpu/accept/g0.sh:57`). None of the eight knob constants lives in a G5 file; the `knob` step of the acceptance script still runs.
5. **Nothing co-saved, two things frozen.** The picture is in no save. `MoveMode`'s values are asserted equal to Harbinger's
   `kMove_*` (`native/apmf/MoveOrder.cpp:50-53`, which includes `PartyPicture.h`): moved verbatim, never renumbered, that include keeps
   working. `SpotKind` is append only and its names are INI and class-file keys.
6. **Helper names collide once the files are headers.** `Cross2` (two shapes), `Dist` (three), `Finite` (three), `Cross`, `Mid`,
   `Before`, `R`, `U`, `Plan`, `Triple` are file-local today. Each kernel header puts its helpers in its own named namespace
   (`Env::q`, `Env::path`, `Move::spots`, `MovePass::pass`). No anonymous namespace in a header.
7. **Overloads.** The kernel bodies take a constrained template parameter; the out-of-line host functions keep their names. The text
   never calls a query unqualified: it goes through `Ops`, so no call can bind to the other form by accident.
8. **Math.** `K::` has no `Floor`, `Ceil`, `Trunc`, `Acos`, and no `IsFinite` for a double. G5a adds `K::Floor` / `Ceil` (EnvQuery),
   G5b `K::Trunc` / `Acos` (`Light.h:135`, `MovePass.cpp:132`) and `K::IsFiniteD` (`MovePass.cpp:764`). Under `MFO_K_STD` each forwards
   to `std::`, so the sim and the DLL do not move. Each new one joins G0's probe (b) (1e8 inputs, device against host, 0 differences).
   `std::hypot` -> `K::Hypot`, `std::sqrt` -> `K::Sqrt`, `std::pow` -> `K::Pow`, `std::clamp` -> `Prune::ClampStd` (float) or a new
   integer clamp, `std::fabs` -> `K::Abs`.
9. **fp contraction.** The geometry is cross products (`a * b - c * d`): one fused multiply-add flips a ray. Every build of these
   files is `-ffp-contract=off` (kcheck and run.sh already are). The ray check's self-test builds the device side with contraction ON
   and must see differences; if it sees none the ray set is blind and the step fails.
10. **`<array>` and `<utility>`.** The plain rows use `std::array` and `std::pair`, and `klint` refuses `<array>`. Decision: allow both
    includes in the kernel (a `std::array` of a trivially copyable type is plain data with `constexpr` members). Checked here: hipcc 5.7
    compiles `std::array`, `std::pair`, a templated callable, `std::floor` / `ceil` / `trunc` in device code. This lets the rows move
    VERBATIM, with no twin and no second copy of a default (the MFO-B1002 class). `klint`'s self-test gets the twin rows.
11. **Device stack.** No local array over 1 KB in an `MFO_HD` function: the triple table, the plans and the found list live in `Scr`.
12. **`list-size`.** `klint` refuses `.size()` in a contract template. Indexed arrays of the view are read through `Kern::Len(list)`
    (an `int`) and `operator[]`.
13. **MSVC.** The DLL instantiates every template with the host types at `/W4 /WX`. Local MSVC build and a green native CI run on the
    last native SHA, every slice.
14. **Scripted movers.** As G4c1 / G4c2: the kernel headers are produced by re-runnable scripts from the base files plus a logged
    substitution list (`_agentlogs/mfo/gpu-g5x-scripts/`), and the acceptance script's `regen` step re-runs them on a clone at BASE.

## 6. The GPU-against-host ray check returns in G5a

`tools/gpu/raycheck/` (new; the ray-set generator and the place loader are recovered from `git show 58161c58:tools/gpu/probe/`).
It includes the REAL `kernel/KEnvQuery.h` and `KPath.h`: no copy (MFO-B979).

- Inputs: the same sampled set as G0's probe (d), every place in `tools/iaus_sim/envs` (54 `.mfoenv` files) plus the 3 extracted places, plan and
  truth mesh where a place has both: rays (eye +120 to a mesh point within 3000, end margin 0 or 48), `NearestTri` and `TriAt` points,
  `WalkLine` segments, 20,000 `FindPath` queries a place with every `Walker` bit and a non-empty `avoid` on a quarter of them.
- Three sides, compared bit for bit (verdict, blocker, `t`; triangle and point; every `Walk` field; `Path` length, flags and points):
  (1) the host type through the out-of-line functions, (2) `ViewK` on the host, (3) `ViewK` on gfx1101. Gate: 0 differences.
- Sides 2 and 3 are built with the portable `K::` (no `MFO_K_STD`). The check also counts portable against `MFO_K_STD` on the host and
  PRINTS it (G2 expects 0 now that `K::Hypot` is glibc's; a non-zero count is G7's input, not a G5 failure).
- Launches stay under 20 ms; the device step takes `--gpu off` for a run with no GPU and then the verdict says SKIPPED, which is a FAIL
  for acceptance.

## 7. The slices

Common to all three: branch off main, disk log `_agentlogs/mfo/gpu-g5<x>.md` with a HANDOFF, one Opus coder pass, WIP pushes, tier A
review, MAP.md's kernel and movement entries updated in the same change, `tools/gpu/accept/g5<x>.sh` copied from `g4c2.sh` (steps
`scope regen klint kcheck plant harness build knob e1 compare dllequiv msvc timing` plus the slice's own), launched detached to
`_tuning/gpu-plan/g5<x>/<sha8>`, CPU steps `taskset -c 0-7 nice -n 19`. E1 is `g4c2.sh`'s job list x {1, 8} threads x {default, fast}; most of
its jobs run the v4 world, the point and strict roads and the mode oracle (`g4c2.sh:159-173`).

Common STOP-and-report conditions: an E1 difference; `golden_move.txt` would change; a file outside the slice's list must be edited; a
`klint` rule must be weakened beyond what this plan names; hipcc refuses a construct with no fallback named here; native lines moved
exceed the slice's figure by more than 30%; a new kernel header passes 1,500 lines; the informational timing step shows any E1 job more
than 5% slower (then `Kern::Sort` forwards to `std::sort` off the device and the brief's author is told).

### G5a: rays and routes (about 1,900 lines touched, ESTIMATE: 600 moved, 400 new native, 900 tools)

**DONE 2026-12-20 (`feat/gpu-g5a`), MEASURED:** native +1,242 / -591 lines, tools +1,170 lines (`g5a.sh` and `raycheck/` are the largest parts). New headers:
`KList.h` 207, `KEnv.h` 264, `KEnvQuery.h` 292, `KPath.h` 234 lines; `KGenerate.h` grew from 1,407 to 1,504, so its next brief proposes a split (the
output type and its capacities are one concern). Ray check: 57 places x 2 meshes, 42.2M queries, 0 differences on three sides, 0 refusals, portable
`K::` against the sim's math 0. Time a query, host (g++, one thread) / gfx1101: ray 1,274 / 21 ns, point 12,657 / 179 ns, walk 569 / 8 ns, route
20,950 / 4,622 ns: a ROUTE gains only x4.5, so G5c and G6 should not count on routes being cheap on the device. Largest mesh 1,506
triangles, 1,416 possible crossings; the hardest route on it takes about 12 ms alone (64 queries cost the same), the longest
launch 14 to 16 ms: a launch cannot be split below one route, so a mesh about twice as hard passes 20 ms. The desktop's own work can land inside a
launch (87 ms once, then 12 three times), so the check repeats a launch over 20 ms and judges the middle time.
Generate's lists: `v4list`, an E1 job, has 132 book entries and 475 actions, so G0's maximum (47) was a floor by a factor of ten.
Host time, base against new, the v4 strict road (four classes, two seeds, 4 interleaved runs): mean 8.76 / 8.84 s, best 8.57 / 8.57 s.
Beside the plan: `K::Min` and `K::ToInt` in `KCore.h` (hipcc's `std::min` differs on a tie or NaN, MFO-B1016; float to int out of range differs),
`KSpan`'s index is `size_t`, `plant.sh` takes `PAR` and `ONLY`. G5b needs: `K::Min` for `std::min`, `KMap` / `KSet` / `EraseIf` in
`KList.h`, `K::Trunc` / `Acos` / the double `IsFinite`, and the `ViewK` arrays its generators read (below).

- **Native.** `kernel/KList.h` (`CapVec`, `SpanVec`, sorts, heap, `LowerBound`, `Len`); `kernel/KEnv.h` (the moved types, `GridK`,
  `ViewK`, `EnvContract`, the scratch contract and `ScratchK` over spans, `PathQueryK`, `PathK`); `kernel/KEnvQuery.h`; `kernel/KPath.h`;
  `KCore.h` (`K::Floor`, `K::Ceil`); `EnvQuery.h/.cpp` and `PathSearch.cpp` thinned to the host types, the builders and one-line
  wrappers. `Env::Scratch` keeps its vectors: the template grows them through `P::List`.
- **MFO-B1011 / B1012 (its own commit, last).** `GeneratedK`'s lists become `SpanVec` over caller storage; `GenCaps CapsFor(...)`
  derives each capacity by counting the push sites of `KGenerate.h` per loop nest (book entries x kept foes, allies, potions, the fixed
  rows); `GenerateInto`'s kernel entry returns `[[nodiscard]] bool` and resets `out`. MFO-B1013 and B1014 fall out of the same edit
  (foes and party sized by `CapsFor`; the fuzz draws up to 16 allies). Proof: the fuzz draws boards up to the largest book and party
  of the E1 jobs x 2 and never overflows at `CapsFor`; the review's three boards (65 and 135 actions, 9 move-only) are named cases.
- **Tools.** `tools/gpu/raycheck/` (section 6); `dllequiv` gains an env probe (random small meshes through every query, base against
  new on g++ and msvc-wine); kcheck unit `kg5a_use`; plants on every moved body and both policies' forwarders; `klint` rules
  (`std-algo`, `<array>` / `<utility>` allowed); probe (b) for `Floor` / `Ceil`.
- **Acceptance (`g5a.sh`) adds:** `raycheck` 0 differences on three sides with the contraction self-test caught; `prof` (the five
  wrapped symbols link); `caps` (0 overflows, the three review boards pass).
- **Own STOP:** a query needs a list whose bound is not in section 4's table.

### G5b: spots, light, trust and the picture's types (about 1,800 touched, ESTIMATE: 1,050 moved, 300 new native, 450 tools)

**DONE 2026-12-21 (`feat/gpu-g5b`), MEASURED:** native +1,797 / -998 lines (about 960 moved, 840 new: the ESTIMATE of 300 new was low, the rest is the
twins with their layout, the contracts, `KMap` / `KSet`, the kernel entries and the host's one-line forms), tools +977 / -47. New headers: `KSpots.h` 606,
`KMoveTypes.h` 406, `KTrust.h` 259, `KLightField.h` 135 lines; `KList.h` is 303. The movers' 225 substitutions are counted. Fuzz, host types against
kernel twins: about 155 comparisons a case, 0 mismatches, 0 refusals at `CapsFor`. The movement job in instructions 38,837 M -> 36,402 M (-6.3%):
`Kern::Sort` in the flood costs 30% more than `std::sort` there and the inlined portal scan wins more back, so nothing forwards. `K::Acos` is within
1 ulp of glibc, `K::Trunc` exact, both equal on the device.
A picture at 5 members, 12 foes, 1,506 triangles (`CapsFor`): pool 69, points 6,024, offers 1,035, facts 1,056, paths 810, asks wanted 1,050: 1.0 MB,
the scratch 0.2 MB. `PartyPictureK` itself is 1.7 KB (its headers): a kernel keeps it in the slot's block, never on a lane's stack.
Beside the plan: a spot kind's row is split (`kSpotRules` in the kernel, name and function addresses in `Spots.h`); `std::pair` keys and flood rows became
`Kern::KPair` on both sides (`std::pair` is not trivially copyable); `CapsFor`'s generator lists count the 11 kinds that have one. G5c needs:
the rows of `memberFlood` / `foeFlood` are laid out by `CarvePicture` (set `count`, never push a fresh row over them); every `Try*` entry drops the flags
first, so ask each; the capacities only the pass fills are unproven until the shadow run.

- **First commit: MFO-B1002.** A harness row compares every X-list default (snapshot views, `TuningView`) with the host struct's, so
  every local gate runs it; MAP.md's Snapshot entry says so. The move tuning list below is born under it.
- **Native.** `KList.h` (+ `KMap`, `KSet`, `EraseIf`); `kernel/KLightField.h`; `kernel/KTrust.h` (`TrustContract`, `TableK`);
  `kernel/KMoveTypes.h` (the moved rows, `PicContract`, `WorkK`, `PartyPictureK`, `MoveCaps` / `CapsFor`, the `Scr` scratch, the
  `Ops` and `Memo` policies' declarations); `kernel/KSpots.h` (everything of section 1's Spots row; generators templated over the
  picture); `KTypes.h` (+ `SpotFacts`, `RankedAction`); `KScore.h` (`ScoreProfile` + `spot`, `hold`); `KTuning.h` (a second X-list,
  the 27 scalars the pass, the spots and the light field read: `spot*` 16, `order*` 5, `light*` 6, and the curve table);
  `KCore.h` (`K::Trunc`, `K::Acos`, `K::IsFiniteD`). `Light.h`, `EnvTrust.h/.cpp`, `PartyPicture.h`, `Spots.h/.cpp`, `MoveOrder.h`,
  `Core.h` thinned. `MovePass.cpp` is NOT moved here: it keeps compiling against the host wrappers.
- **Tools.** `dllequiv` probe 5b: `ScoreSpot` over random facts and profiles; `Light::Add` / `Decay` / `At` / `DetectLevel`; random
  sequences of the trust writers then every reader; `Flood`, `Points`, `PortalsAt`, `OpenOctants`, `ExitsOf` and every generator and
  check on random meshes and pictures. Base against new (g++, MSVC) and host types against kernel types (0 mismatches). kcheck unit
  `kg5b_use`; plants; probe (b) for `Trunc` / `Acos`.
- **Own STOP:** a row that cannot move verbatim; a generator that reads a picture member `PicContract` cannot state.

### G5c: the pass (about 1,700 touched, ESTIMATE: 870 moved, 250 new native, 600 tools)

**DONE 2026-12-21 (`feat/gpu-g5c`), MEASURED:** native +1,298 / -869 lines (`KMovePass.h` 1,108, `MovePass.cpp` 920 -> 124), tools about +2,000. The mover's 187
substitutions are counted. Shadow pass, all 23 movement jobs: 38.8M calls, 6,156,050 windows, 0 differences, 0 refused lists. Fuzz (whole windows): host types
against kernel twins 0 mismatches, 203 plants. Device replay: 2,042 recorded and golden windows on gfx1101, 0 differences, longest launch 15 ms.
Instructions on the host: modetest +1.2%, strict +2.6% (seconds +0% to +3%, inside the scatter).

**Repaired 2026-12-21 (`feat/gpu-g5c-r2`), before any merge.** The acceptance of `1e286bd3` ended FAIL and was wrong in the other direction too: `plant.sh` ran a
planted fuzz under `timeout 300` and took any other output for a catch, so 42 rows killed by the clock and 6 that crashed counted as caught. Now a row counts
only when its run ended and differs, or died of a signal the row names (`dies`); the limit is CPU time; `plant.sh --selftest` proves a hang, a crash and an
early exit do not count. Row `g5c-walkto` was a real hole: at the shipped `spotSplitArea` no small mesh of probe 5c offers a point beside a triangle's centre, so the
rule's term was 0. Probe 5c has one more case a round, on its own stream, where triangles are split. `movecheck` failed on `--measure` alone (no memory for an information row): that part now
takes what is free at the moment or prints `not measured, memory`, and every launch is timed by its own start and stop events, on a warmed card.

**Found while the short steps ran again (2026-12-22).** `raycheck` timed a launch by events recorded around it and on an idle clock: at a load of 80 two of 30 groups failed on
repeated launches with 0 differences. It now uses the launch's own events on a warm card, as `movecheck` does (longest launch 13.57 ms, none repeated), two places a run. The local MSVC
step failed with C1090 when another unit's end took the shared `mspdbsrv.exe` with it: `g5c.sh` asks for a server of its own.

Beside the plan: the `Ops` and `Memo` policies are ONE object (`HostSide` / `KernelSide`); a `Generate` unit can be cut between two checks on the kernel side
(64 checks of a 256-triangle walk held one lane for 60 ms: the host's memo hides that cost); hipcc 5.7 miscompiles a table walk, so every device build has
`-mllvm -disable-lsr` and `tools/gpu/smemcheck.sh` behind it (MFO-B1040).

**Fills** (highest share of `CapsFor` over the 23 jobs; a list sized exactly to its input reads 100% and is left out):

| list | most | of | share |
|---|---|---|---|
| paths | 186 | 568 | 32.7% |
| light field | 200 | 256 | 78.1% (its own ring, never refuses) |
| foe floods | 5 | 8 | 62.5% |
| gen units | 63 | 132 | 47.7% |
| pool | 27 | 68 | 39.7% |
| corridor, portals | 93 | 986 | 33% |
| points, found | 985 | 3,944 | 25% |
| pairs, path units | 52 | 272 | 19% |
| hits | 63 | 396 | 15.9% |
| triples | 126 | 840 | 15.0% |
| offers | 108 | 816 | 13.9% |
| facts | 146 | 1,056 | 13.8% |
| late | 12 | 96 | 12.5% |
| wanted | 47 | 612 | 8.2% |

`paths` keeps 2 P (pool + F): its only structural ceiling is P x (points + F), because a member who stands still drops no path. A smaller stated bound needs a
rule that evicts, which changes the game's decisions too (section 9). An overflow is a loud refusal. A lane is 0.67 MB on the average and 2.68 MB at most, so
12.9 GB hold about 17,000 of them, not 65,536. `KMap` inserts moved about 2 path rows a window, 1,836 in the worst call: no cost worth a change (B1028).

**Speed: ONE WINDOW A LANE IS SLOWER THAN ONE HOST THREAD** (`movecheck --measure`, RX 7700 XT, 2,042 windows of the strict job, no digests; host 64 to 74 us
a window on one thread of the loaded machine; the lighter modetest job, 39 us a window, spans x0.16 to x1.4):

| lanes | one lane a wave | up to 8 | up to 32 |
|---|---|---|---|
| 1,024 | x0.32 | x0.31 | x0.28 |
| 4,096 | x0.27 | x0.26 | x0.26 |
| 16,384 | x0.35 to 0.52 | x0.58 to 0.66 | x0.69 to 0.73 |

- **Divergence is a large part of it, and mixed windows cannot escape it.** The SAME window in every lane: the median window of the strict job gives x13.9
  when its launches can stay 29 lanes wide, against x0.7 for the best mixed row. Where the 20 ms limit forces the coherent waves down to 3 to 10 lanes
  the gain falls to x0.8 to x3.0, and the heaviest windows stay at x0.6 to x1.7. So read a coherent row with its "got" width beside it: it is a
  ceiling only where that is near 32. The windows are picked by measured host time, so a rerun may pick others and its numbers move.
- **One lane a wave is slow on its own:** the same window at one lane a wave takes x1.0 to x2.9 the time one host thread takes, with about 1,000 waves busy.
  The rest (lists 0.67 MB from the neighbour's, launches kept short) was not separated from it.
- **Cut by item it is another machine.** One geometry check a lane, 32 a wave, sorted by check, the picture only read, answers equal to the host's: a sight
  check 335 to 393 ns on the host and 6 to 9 on the card (x40 to x66), a cover check x54 to x92, an exit walk (256 triangles) 6.7 to 9.4 us and 0.45 to 0.48 (x14 to x21).
- **Where the time is** (share of the host's window): Generate 30% (Firing 11, Cover 6, RetreatExit 7, HealReach 3), Freeze 17% (with the recorded picture
  read in), Place 17% (octant walks), Flood 15%, Close 7%, Offer and Paths 4% each, Asks 3.5%. The checks alone are 11% of a window, so they are the proof of the shape and not the gain: Flood, Place and the
  generators' scan (about 190 points a unit) need the same cut, and Freeze and Close (24%) have not been measured by item.
- For G6d / G8 (MFO-B1041): keep these entries as the CPU backend and the oracle, and give the device lists of walks, checks, offers and triples over many windows.

- **Native.** `kernel/KMovePass.h`: `Freeze`, `Phase1Units`, `Answer`, `File`, `Phase3`, `Adopt`, `Orders`, `Quant`, templated over
  the picture, the view, the tuning, `PF`, `Ops`, `Memo`; each kernel entry `[[nodiscard]] bool`. `MovePass.cpp` keeps the public
  functions as wrappers, the clock loop and the host `Memo`.
- **Tools.**
  - `tools/iaus_sim/ShadowPass.h` and `run.sh`'s `SIM_SHADOW_PASS=1` (off by default: the default binary is the E1 binary). At every
    entry of the pass in `MoveWorld.h` and `Oracle.h:666` the host picture is copied into a `PartyPictureK` sized by `CapsFor`, the
    kernel instantiation runs the same call, and the two results are compared field by field (the caches of section 3 excluded). A
    difference aborts with both. It prints, per list, the largest fill against its capacity.
  - `tools/gpu/movecheck/`: the 42 golden cases and the first 2,000 windows a shadow job records, replayed on gfx1101 and compared
    with the host kernel run.
  - `dllequiv` probe 5c (random pictures through a whole window, base against new on g++ and MSVC); kcheck unit `kg5c_use` (every
    entry from a `__global__` kernel); plants on every moved body, the host `Memo`'s copy-on-write lines and `CapsFor`.
- **Acceptance (`g5c.sh`) adds:** `golden` (`git diff --exit-code tools/iaus_harness/golden_move.txt` and `move_rows --write` writes
  the same bytes); `shadow` (every E1 job that runs the pass: 0 differences, 0 overflows, the fill table in the verdict's detail); `movecheck`
  (0 differences on the device).
- **Own STOP:** any list overflows at `CapsFor` in the shadow run (report the fill table; do not raise a capacity by hand).

## 8. MFO-B993 and MFO-B1002

- **MFO-B1002 (two copies of the snapshot defaults): lands in G5b, first commit.** It is due before G6a anyway, and G5b is where the
  next X-list of defaults would otherwise be born unchecked.
- **MFO-B993 (Decide's Hold path reads `stepFor(-1)`): not in G5, and G5 does not need it.** No G5 slice edits `Decide.cpp`, and
  Generate's output is unchanged, so its reach is what it was. Its two deadlines are the next release cut and G6b (a GPU decide makes an
  out-of-range read a device fault). It is a one-line guard plus a harness row, tier B, its own change between two G5 slices.

## 9. What G5 leaves for later slices

- G6a: the rollout world's holder code (`MoveWorld.h`, `StrictWorld.h`, `EnvWorld.h`) in the subset; `ReachBook`'s learner
  (`unordered_map`) as a slot type; mesh-edit fights out of the pool.
- G6b: `TopRanked` and Decide over `CandidateCore` lists; the phase queues that run `Phase1Units` across lanes.
- G7 or earlier, a decision with numbers from G5c's fill table: whether `paths` gets a budget row in the one text (a rule change for
  the game too, so an E2 step) or the slots simply carry the measured size.
