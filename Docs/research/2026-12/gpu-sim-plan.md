# The tuning simulator on the GPU: a batched rollout engine, one source with the game

Plan only. No production code is in this change. Author: Opus 5.5 (planner, standing in for Fable until 12-20 per marth 12-15), 2026-12-15,
against `origin/main` `6940b6b6`. A fresh Opus codes each slice, another Opus reviews it. Work log: `_agentlogs/mfo/plan-gpu-sim.md`.

marth, 2026-12-15, verbatim: "restructure it for GPU, update the app, and start it, same pause resume. Keep in mnd what we are doing is
essentially training an AI, so its possible our whole structure is wrong, and thats why its so inefficient. the progression of time within
our sims is sequential, but everything occuring can be parralellizes, so the 18 fps sim could run in MASSIVE time compression if built
right". Earlier: "we NEED it to run on the gpu's cores via ROCm, you can even use cuda with ZLUDA, vulkan compute etc".

Standing rules this plan keeps: the oracle has unlimited tries, only the class's abilities, and its picks outrank rulings (oracle over
rulings). The sim shares its decision code with the DLL (iaus-sim-v4.md 8.2) and must never drift from it. Principle 7: nothing masks a
failure. Principle 12: every tunable in one table. Principle 13 and the vision: IAUS is actor-generic and must later run for every NPC.

## 0. The short version

1. **Where the time goes (measured, section 1).** 100% of an oracle fight is rollouts: plain IAUS fights played forward from a decision
   state, about 150,000 of them a fight, about 12.6 ms of CPU each. Inside a rollout: the movement pass 39%, IAUS's own decision (snapshot,
   generate, score) 38%, the rest of the world 24% (sight 8%, foe brains 7%), rays 11% wherever called, allocation 6%. The oracle's own logic, the real fight and the copies
   are under 1%.
2. **The structure is mostly right, its budget is not (section 2).** Oracle plus fit is approximate policy iteration (expert iteration):
   a search labels states, the weights learn the labels. That is the right shape for "training an AI". The waste is elsewhere: (a) every
   rollout is serial on 16 CPU threads although all of them are independent, (b) 84 to 97% of the order races' rollouts (measured on the
   142 dumped order decisions) go to races that end at the ceiling still tied, (c) the rollouts are thrown away instead of feeding the
   rewind records. The rewind plan fixes the tuning loop, this plan fixes the rollout cost, and they multiply.
3. **Architecture (section 3).** The GPU runs ONE thing: a pool of rollouts in structure-of-arrays slots, all advanced tick by tick in
   lockstep (time sequential, everything inside a tick parallel). The CPU keeps the oracle: the race statistics (`RunRace`, `Choose`),
   the real fight, the records, the store, all UNCHANGED code. The race asks "roll these (state, option, stream) cells" and gets
   utilities back. Divergence is handled by phase queues (wavefront style), not by one giant branchy kernel.
4. **One source (section 4).** The decision code the DLL ships is rewritten, function by function, into a KERNEL SUBSET of C++ (no heap,
   no strings, no virtual calls, views instead of containers, `MFO_HD` = `__host__ __device__` under hipcc and nothing under MSVC). MSVC
   compiles it into the DLL, g++ into the CPU sim, hipcc into the GPU sim: the same functions, never a copy.
5. **Toolchain: HIP on ROCm (section 5).** The only option that compiles the DLL's own C++ headers for the GPU. Vulkan compute (a second
   shader-language copy of the logic) and ZLUDA (a CUDA translation layer over the same ROCm) are rejected.
6. **Proof (section 6).** Three gates: E1 a refactor is bitwise identical on the CPU, E2 a planned numeric change is statistically
   equivalent (the S1b 18-vs-30 Hz study is the template), E3 the GPU build is bitwise identical to the CPU kernel build, and every GPU round
   re-runs 1% of its rollouts on the CPU and stops on one mismatch.
7. **Pause and resume (section 7).** No GPU state is ever serialized. A job checkpoints per FIGHT (fights are seeded and independent), the
   round resumes per job from the store as today, Pause stays the cgroup freeze. The app gains a backend choice and a GPU column.
8. **Speed (section 9), ESTIMATES until G0 and G8 measure.** Exact CPU cuts 1.15 to 1.5x. A first GPU engine 2 to 6x over today's 16
   threads, after the divergence pass 5 to 20x. The S5-F check (about 34,000 CPU h) goes from about 89 days of this machine to 4 to 18 days.
9. **Slices G0 to G11 (section 8).** The first runnable GPU round is the S5-F archer + knight pilot arm after G8 and G10, about 4 to 5 weeks
   of slices. The S5-F check should NOT wait for it (decision 1). Every build, check, benchmark and round runs as a detached, resumable
   script with a one-line PASS / FAIL verdict file that agents read instead of watching output (section 8.0).

## 1. Where the 750 s go (measured 2026-12-15)

**Method.** `perf` is blocked on this host (`perf_event_paranoid` 4, no passwordless sudo). The profile is a stack sampler: the frozen
`_tuning/s5-f/sim4/sim` (bc1e4823, -O2, not stripped) run with an `LD_PRELOAD` shim that calls `prctl(PR_SET_PTRACER_ANY)`, and `gdb -p`
attaching to dump every thread's stack. The script is durable and unattended: `_tuning/gpu-plan/prof/prof.sh` (launched by
`systemd-run --user`, resumable per tag, writes `results/<tag>.VERDICT`; the samples, the summary and the verdict of this run are
`results/oracle-1215.*`). Job: the residue arms' oracle shape, `--mode-test --mode-source gen --mode-family design --mode-oracle
--mode-class archer --mode-n 1 --mode-fights 2 --move-caps strict --mode-cal sim4/calib/gen.txt --mode-lines` with the cuts
(`--oracle-prune target --oracle-pair 0.10 --oracle-nmin 4 --oracle-order-pair 0`), `--threads 1`, `MFO_SIM_ENV_DIR=sim4/envs`,
`taskset -c 0-3 nice -n 19`, 600 s, 681 worker stacks (about +-2 points at 50%).

| Scope (inclusive share of the worker thread) | Share |
|---|---|
| `OraclePolicy::RunRace` (the race's rollouts) | 90.5% |
| `Choose` / `FreshOf` (the strict road's fresh confirmation streams, also rollouts) | 9.5% |
| the real fight, the race's statistics, `Fight` copies (`Stream`), the oracle's bookkeeping | under 1% |
| **inside the rollouts:** `MoveStep`, the movement pass (`MoveOpen` 27.5%, `MoveClose` 10.1%; `MovePass` Phase1 spot generation 21.4%, Phase3 scoring 9.8%) | 38.8% |
| `IausPolicy::Serve` outside the pass: `MakeSnapshot` 14.1%, `Decide` 10.7% (`detail::Score` 9.0%), `Generate` 8.2% | 37.6% |
| the rest of `StepWorld`: `Sees` 7.9%, `Brain` 6.8%, `SampleBursts` 3.8%, `Feet` 2.5% | 23.6% |
| `Env::CastRay` wherever called (7.3% for sight, 3.2% in the pass) | 10.7% |
| `malloc` / `free` / `new` | 6.2% |

Cross-check with the S1b profile (`_agentlogs/mfo/s1b-core.md`, SIM_PROF build, unmerged branch `feat/sim-s1b`): CastRay 33 to 47% of a
gap-oracle run, MakeSnapshot 14 to 24%, Decide 10 to 15%, Generate 8 to 13%, FindPath under 1%. Same picture: rays, the snapshot and the
two decision passes. Route search is NOT a cost.

**The volume.** From the S5-F timing runs (`_tuning/s5-f/timing/*.out`, ORCSTOP / ORCORDER lines): the archer's 3 fights made 913 action
decisions at 363 rollouts each and 241 order windows at 569, about 156,000 rollouts a fight. The 12 blade fights ran about 564,000 rollouts
in 7,114 CPU s: **about 12.6 ms of CPU a rollout**. A rollout runs to the fight's end at 30 steps a second, so a rollout is a few hundred to
a few thousand world steps: roughly 10 to 20 microseconds a step for a whole fight (every body, every decision layer).

**The near ties.** Replaying the tune's race rule (pair 0, nmin 4) on the 142 dumped ORDER decisions of S5-F
(`_tuning/s5-f/dumps/*.jsonl`, `oracle_replay.py`'s own `race` and `play`): the races that reach the ceiling of 128 streams still unresolved
hold **84% (archer), 96% (evoker), 94% (knight), 97% (warrior) of the rollouts**, and in 100 / 64 / 48 / 44% of them the default is what
gets played. The ORCSTOP lines say the same for action races (44% of the archer's and 61% of the evoker's decisions end at the ceiling).
That money is not wasted by definition: `oracle_replay.py`'s table shows the full race's own loss is 1.08 U a decision, and a ceiling of 64
adds 0.27 U (se 0.13), a ceiling of 32 adds 0.61 U. So the ceiling does work. It is simply where the budget goes.

## 2. "Maybe our whole structure is wrong": the training-an-AI view

What the lab does, in learning terms:

| Lab piece | Learning name | Verdict |
|---|---|---|
| IAUS with a weight table | the policy, a parametric scorer | right |
| the oracle: at a decision, race every class-allowed option by rollouts under IAUS, keep the best | one step of policy improvement by Monte-Carlo rollouts (Bertsekas' rollout algorithm), the "expert" of expert iteration (Anthony et al. 2017, the AlphaZero family) | right, and the strongest honest label there is under "the oracle has unlimited tries" |
| the tune / the rewind fit: move weights so IAUS picks what the oracle picks, weighted by regret | imitation of the expert, cost-sensitive (the rewind plan's regret in U) | right. The old whole-fight search per knob was the inefficient shape, and the rewind plan already replaces it |
| re-collect under the fitted table (rewind plan section 4) | DAgger | right |
| paired streams for every option | common random numbers | right |
| `RunRace`: doubling looks, retire on a paired t test | sequential ranking and selection | right |

So the loop is not wrong. What is wasteful is how much each label costs and how little of it is kept:

1. **Serial rollouts.** Every rollout of every look of every decision of every fight is independent of the others once its start state is
   known, yet they run one after another on 16 threads, a whole (scenario, class) job serial per thread (review of S5-F arms, R5). This is
   what the GPU fixes. Within a look, N options x S streams rollouts start from ONE state at ONE clock, so they tick in lockstep by
   construction: the pump, the movement windows and the world step fall on the same ticks for all of them. That is the "massive time
   compression": not a faster tick, thousands of ticks at once.
2. **Rollouts thrown away.** A rollout is a sample of the return from a state. Today only its final utility enters the race and then it is
   gone. The rewind plan R1 keeps the race's verdicts per decision. This plan adds: the GPU pool writes every rollout's (decision id,
   option, stream, utility, fight-end time) to the R1 record at no cost, so a later fit can re-read any race without re-running it.
3. **Near ties eat the budget** (section 1). Under "the oracle has unlimited tries" the answer is not to stop early by default but to make
   the rollouts cheap. An indifference-zone stop (stop when the paired lead's interval is inside +-delta U) is offered as decision 3, with
   its loss measured exactly on the dumps by `oracle_replay.py` before anyone uses it.
4. **What a learned value function may and may not do.** A critic V(state) trained on the logged rollouts is the RL reflex. Under the
   rulings it may NOT replace rollouts in a label or in the oracle gate (a truncated rollout plus V is a biased label, and the oracle would
   then be only as good as the critic). It MAY: order which decisions a collection races first (allocation only, every decision is still
   raced), screen candidate tables inside the search before the gate, and point at "fact" regret (where IAUS's own estimate disagrees with
   V). Decision 4 asks whether truncated rollouts may be used in SCREENING stages only. This plan does not need it.
5. **Shared prefixes.** Checked and mostly not worth it: the N options of one stream diverge at the first tick (the option IS the first
   difference), and consecutive decisions use fresh stream seeds by design, so a rollout's path cannot be reused for the next decision
   without changing what a stream means. The real shared prefix is the start STATE: a look uploads its decision state once and every slot
   copies it on the device (section 3.2), which replaces 150,000 host `Fight` deep copies a fight.

## 3. The architecture

### 3.1 What runs where

| Part | Where | Why |
|---|---|---|
| the real fight (one per oracle job), its oracle (`OraclePolicy::Serve`), the race statistics (`RunRace`'s look logic, `Lead`, `TCrit`, `Choose`), the regret ledger, records, dumps, output lines | CPU, UNCHANGED code | under 1% of the time, deeply branchy, and keeping it byte for byte is what keeps the oracle's meaning |
| the rollouts: a plain IAUS fight from a given state with option i applied for follower ci on stream k, to the fight's end (or `--oracle-h`), returning `Utility` | GPU pool (CPU backend of the same code as reference and fallback) | 100% of the time, perfectly independent |
| IAUS fights that are not rollouts (the J battery, cards, metrics runs) | phase 2 (G11+): the same pool can run whole fights. Not needed for the oracle win | they are already cheap (milliseconds) |

The oracle code changes in ONE place: `roll(G, i)` + `Utility(G)` inside `RunRace` and `FreshOf` (`tools/iaus_sim/Oracle.h:578`, `:620`)
become a request to the pool and a wait for its answers. Because a stream's seed does not depend on which options stand (the property
`oracle_replay.py` is built on), the pool may compute a look's cells in any order and the race sees exactly the numbers it would have.

### 3.2 The rollout pool

> **Corrected 2026-12-21 by `gpu-g6-plan.md`** (measured on main `c75b3cfb`). Three things below are no longer the plan: (1) the slot is ONE
> block a rollout, copied with `memcpy`, and arrays by field are a G9 lever for fields measured hot. (2) There is no lockstep: a slot advances
> by its own ticks inside a launch's work budget. (3) B is some thousands to tens of thousands of slots (a slot at structural capacities is
> ESTIMATED at 110 KB to 1 MB), and the pool is filled by 90 to 130 fights in flight for 16,000 lanes, MEASURED on three S5-F-shaped oracle units
> (a fight keeps only 120 to 180 rollouts alive on average).

- **Slots, structure of arrays.** B slots (B from 16k to 128k, set by VRAM: 12 GB on the 7700 XT; G0 measures the state size). Every field
  of the rollout state is an array indexed by slot (`hp[slot][body]` laid out as `hp[body * B + slot]`), so neighbouring lanes read
  neighbouring words. Read-only data is shared, never per slot: the environment (navmesh triangles, occluders, the ray acceleration grid),
  actor specs, spell tables, the class gates (`ClassTable.cpp` rows as POD), the weight table under test.
- **Roots.** A look sends one ROOT: the decision state, written once to device memory by the CPU (the real fight's state converted to the
  slot layout, `ToSlot`), plus the list of (option, stream) cells. Admission copies the root into free slots on the device, applies the
  option and seeds the stream. 150,000 host deep copies a fight become a few hundred root uploads.
- **Lockstep advance.** One launch advances every live slot by T ticks (T about 15 to 30, one launch kept under about 20 ms so the desktop
  this GPU also drives stays smooth). Slots of one root share their clock, so their pump and movement windows coincide. Slots of different
  roots have different clocks: the phase queues below absorb that.
- **Retirement.** A slot whose fight ended (or reached the horizon) writes its utility into the root's answer table and returns to the free
  list. A compaction pass keeps the live slots dense when more than a quarter are free.
- **Feeding.** Many oracle jobs run concurrently on the CPU (one thread or coroutine per fight, 32 to 256 fights in flight), each blocked on
  its current look. The pool is full whenever enough looks are pending. This also removes the S5-F arms' "a job plays its fights serially"
  idle-core problem (review R5): the unit of parallelism becomes the rollout, not the job.

### 3.3 Divergence, explicitly

> **Corrected 2026-12-21 by `gpu-g6-plan.md` 3.1:** G6 and G8 run one lane a slot through the legacy tick in the legacy order (the text
> cannot be suspended in the middle of a tick without being rewritten). The phases below are G9 levers, each one a pure part moved to
> its own kernel at a seam the text already has (the pump, the pass's asks and path units), ranked by G8a's counters. Time stays
> `now += dt` in double (G7 no longer changes it).

A rollout's step is branchy: who swings, who casts, who is down, who decides this tick. One kernel that does everything per lane would run
every branch for every lane of a wave. The plan uses the wavefront shape of GPU path tracers (Laine, Karras, Aila 2013, "Megakernels
considered harmful"): split a tick into phases, and give each phase only the slots that need it.

| Phase | Mapping | Divergence handling |
|---|---|---|
| P1 time and bookkeeping (effects expire, regen, cooldowns, bursts) | one lane per slot, every slot | uniform loops over fixed capacities with a mask (`InlineVec` count), no early exits |
| P2 pump due? (`G.now >= G.nextPump`, round robin `rr`) | one lane per slot builds the DECIDE queue (slot, ctl) | sorting by phase: only due slots enter the queue |
| P3 decide: snapshot view, `Generate`, then `Decide` | `Generate`: one lane per queued (slot, ctl). Scoring: a FLAT index space (slot, ctl, candidate, consideration), a segmented product per candidate, a segmented argmax per decision with IAUS's own tie rule | flattening the nested loops is the uniform-control-flow rewrite: every lane does one consideration, no lane waits for a long candidate list |
| P4 movement pass at a window edge (`MoveOpen` / `MoveClose`) | queue of (slot) at a window edge, spot generation one lane per (slot, member), spot scoring flat (slot, member, spot) | the window cadence is shared by a root's slots, so the queue is mostly all-or-nothing per root |
| P5 rays (`CastRay`, sight for `Sees`, the pass's checks) | every phase PUSHES ray queries to a ray queue instead of tracing inline. One lane per ray against the shared grid and occluders. Results land before the phase that asked resumes (two-pass: ask, trace, read) | the ray loop is the most divergent inner loop. A queue makes it uniform. RDNA3's ray accelerators (HIP RT) are an option for G9 only after the plain kernel is measured |
| P6 world step (feet, swings, hits, projectiles, areas, deaths) | one lane per slot, events into per-slot fixed rings | masks per body state. The rare heavy events (a death, a summon) go to a small side queue |
| P7 end test, utility, retirement | one lane per slot | compaction when sparse |

Rules for the kernel code that make this work: fixed capacities sized from measured maxima (G0 measures them on every fixture and scenario
family) and a LOUD refusal of the rollout on overflow (the job stops, principle 7: never truncate a list silently), no recursion, bounded
loops, no device `malloc`, double only where the legacy sim accumulates (utility, damage tallies). RDNA3 runs fp64 at about 1/32 of fp32,
so the hot loops are float as the native scorer already is. Time becomes an integer tick count (`now` = tick x dt computed one way on both
sides), a planned numeric change proven by E2 (section 6).

### 3.4 What is out of the pool in its first version

Loot in the fight world (`--loot-*`), town and logistics labs, the spot test, the env test, `--world v2/v3`. A job whose flags need any of
these runs on the CPU backend and says so in its header (`backend=cpu reason=<flag>`): a documented contract, not a fallback after a
failure. A GPU failure at run time (device lost, overflow, a cross-check mismatch) STOPS the job loudly, it never retries on the CPU.

## 4. One predicate for game and sim

Today the sim compiles `native/iaus/*.cpp` and `native/classes/ClassTable.cpp` with host stand-ins (`tools/iaus_sim/run.sh`, `stub/`), so the
game's `Disengage::FleeWanted`, `Estimate`, the class table, `AttackMixRule` and the scorer are literally the sim's. That property must
survive the GPU. Options considered:

| Option | Verdict |
|---|---|
| A. Shared headers in a KERNEL SUBSET of C++, compiled by MSVC (DLL), g++ (CPU sim) and hipcc (GPU sim) | **RECOMMENDED.** One text. HIP is clang C++17/20 on the device: templates, constexpr, classes and lambdas all work. What does not work on the device is the heap and the standard containers, so the subset forbids exactly those |
| B. A second, GPU-only copy (HLSL / GLSL / Slang for Vulkan) kept in step by tests | rejected: two texts drift. That is the exact failure the one-source rule exists for |
| C. Codegen from a table or DSL into C++ and shader code | rejected for the decision logic (it is code, not data). Principle 12 tables (curves, tunables) ARE uploaded as data, which is the codegen-free version of this |
| D. Run the unmodified legacy sim on the GPU (LLVM "direct GPU compilation", one fight per thread with device malloc) | rejected: experimental, and device malloc + pointer chasing would likely run slower than the CPU |

**The subset** (`native/iaus/kernel/KCore.h`, new, G2):

- `MFO_HD` = `__host__ __device__` when `__HIPCC__` is defined, empty otherwise (MSVC and g++ see plain C++).
- `KSpan<T>` (pointer + count) for every input list, `InlineVec<T, N>` (fixed capacity, count, loud overflow flag) for every output list,
  ids instead of strings and `string_view` names, a sorted small array instead of `std::map`, enum dispatch instead of `std::function` and
  virtual calls, no exceptions, no RTTI, no mutable statics (a mutable static is a data race across lanes).
- `K::` math: `K::Sqrt`, `K::Hypot`, `K::Exp`, `K::Log`, `K::Pow`, `K::Sin`, `K::Cos`, `K::Atan2`. Under MSVC they forward to `std::`, so
  the DLL's numbers do not move. In the sim (host and device) they are our own portable implementations, the same operations in the same
  order, so the CPU kernel build and the GPU build agree bit for bit. (DLL vs sim already differ at the last bit today: MSVC's libm is not
  glibc's. That is not new and is not a drift of logic.)
- The DLL keeps its containers. A kernel function takes VIEWS (`KSpan` over a `std::vector`'s data) and writes into an `InlineVec` or a
  caller span. The game's call sites get a thin adapter, the sim's SoA builds views over slot arrays. So `Snapshot` does not have to become
  fixed-size in the DLL: what becomes subset-clean is the hot FUNCTIONS and the POD element types they read.
- A lint (`tools/gpu/klint.py`, G2) refuses forbidden constructs inside `native/iaus/kernel/` and in any function marked `MFO_HD`, and a
  compile check (`tools/gpu/kcheck.sh`) builds every kernel header with hipcc for gfx1101 and with g++. Both run in the local gate of every
  slice that touches `native/iaus`.

**Which code moves into the subset**, in profile order: the scorer (`Score`, `Input`, `Eval`, curves), `Decide`'s pick and tie rule, the
movement pass's spot generation and scoring (`MovePass`, `Spots`, `EnvQuery` rays, `CastRay`, `NearestTri`, `TriAt`, `WalkLine`, `FindPath`, and with them `EnvTrust` and `Light`'s field: G5, `gpu-g5-plan.md`), then
`Generate` and the candidate catalogue, `Estimate` / burst sampling, `Disengage` (G4), `FillEstimate` (the sim's, it reads the `Fight` world: G6a), and the snapshot fill as a VIEW of the slot
state (in the game, of the engine snapshot). The sim's world (`World.h`, `MoveWorld.h`, `EnvWorld.h`, `StrictWorld.h`, `Policy.h`'s
rollout path) moves into `tools/iaus_sim/k/` in the same subset: host-only code, so no DLL risk, but the same rules so it compiles for both
backends.

Why this is also the vision's road: a pure, view-based, batched IAUS decision is what "IAUS for every NPC" needs in the game (hundreds of
actors scored per pump on worker threads, one day perhaps on the GPU there too). Nothing in the subset reads "is a follower": the follower
layer (rapport, orders, gambits) stays outside the kernel functions, as principle 13 asks.

## 5. Toolchain, install, determinism

**Host facts (checked 2026-12-15):** AMD Ryzen 7 5800X, 8 cores / 16 threads, Zen 3 (AVX2, no AVX-512), 62 GB. GPU AMD Radeon RX 7700 XT
(Navi 32, gfx1101, 54 CUs, 12 GB), Mesa RADV 26.1.6 working (`vulkaninfo`). The OS is **Debian 13 (trixie)** with apt (not CachyOS: the
kernel is `7.0.14-32-cachy-pve`). `/dev/kfd` exists (the kernel's amdgpu KFD is loaded) and the user is in `video` and `render`. No ROCm
userspace is installed (no `hipcc`, `rocminfo`, `/opt/rocm`).

| Choice | Verdict |
|---|---|
| **HIP on ROCm** | **RECOMMENDED.** Native on AMD, clang-based, compiles the shared C++ (section 4). gfx1101 is a ROCm target (RX 7800 XT / 7700 XT). The CPU backend needs no HIP at all, so the sim still builds and runs anywhere |
| Vulkan compute (works today) | rejected as the engine: shaders cannot include the DLL's C++, so it means a second copy of the logic. Kept in mind only for a display-side tool |
| ZLUDA (CUDA on AMD) | rejected: a translation layer for CUDA binaries on top of the same ROCm. It buys nothing over writing HIP, and adds a moving part |
| SYCL (AdaptiveCpp) | viable one-source alternative, not chosen: a from-source toolchain on Debian with less gfx1101 mileage than HIP |

**Install (marth runs these, they need sudo. G0 verifies every name and version before anything is built on it):**

1. Debian's own ROCm packages first: `apt-cache search rocm hip | sort` to see what trixie ships, then
   `sudo apt install hipcc rocminfo rocm-smi libamdhip64-dev` (plus the device-library package apt pulls in). Accept if the HIP version is
   6.0 or newer and `hipcc --offload-arch=gfx1101` builds and runs the G0 probe.
2. If Debian's HIP is too old or lacks gfx1101 code objects: AMD's userspace packages without the kernel module,
   `amdgpu-install --usecase=hiplibsdk --no-dkms` from AMD's Ubuntu 24.04 repository (Debian is not on AMD's support list: a known risk, the
   in-kernel amdgpu driver stays). Building inside a `rocm/dev-ubuntu-24.04` podman container (`--device /dev/kfd --device /dev/dri`) is the
   no-host-change way to compile, but rounds run natively (the systemd scope and cgroup freeze must hold the real process).
3. Verify: `rocminfo | grep gfx1101`, `rocm-smi`, the G0 probe. If the runtime lists gfx1101 but its code objects fail,
   `HSA_OVERRIDE_GFX_VERSION=11.0.0` runs gfx1100 code on it: a documented degrade, written into the job header if used.

**Float and determinism rules (both backends, enforced by flags and by `klint`):** `-ffp-contract=off` (S1b.5 already sets it for the sim),
no `-ffast-math`, f32 denormals kept on the device (`-fno-gpu-flush-denormals-to-zero`), correctly rounded f32 divide and sqrt (hipcc's
`-fhip-fp32-correctly-rounded-divide-sqrt`, the default), `K::` math for every transcendental, no float atomics, every reduction in a fixed
order (a segmented reduction's order is defined by index, not by thread timing), no result may depend on which slot or batch a rollout ran
in. RNG: a counter-based generator (Philox 4x32-10) keyed by (stream seed, body, draw site, counter), which maps onto the sim's existing
per-site streams (`Fight::xs`, "[body index x kDrawSites + site]"). It replaces `std::` engines and distributions, whose outputs are
library-defined and not reproducible on the device.

## 6. Proof that the GPU sim means the same

Three gates, each with its own tool, in the order the slices meet them. No tuning result may rely on a GPU number before E3 passes on the
binary that made it.

**E1, refactor gate (bitwise, CPU).** Every slice that moves code into the subset without meaning to change a number: the legacy sim and the
refactored sim give byte-equal output (`store.norm_output`) on `compare.py`'s 14 command shapes at 1 and 8 threads (iaus-sim-v4.md 30.2),
the `--baseline` metric tables, and an `--oracle-dump` of a seeded oracle fight per class (every rollout's utility equal). The game side of
a `native/iaus` slice: `tools/iaus_harness/run.sh` green, local MSVC build green. Because the sim compiles the very files the DLL compiles,
E1 on the sim is also the proof that the refactor kept the DLL's logic.

**E2, numerics gate (statistical, CPU).** The planned numeric changes (Philox in place of the `std::` engines, integer time, float in
place of double in hot loops, fixed capacities) cannot be bitwise. They land together in ONE slice (G7) and are judged as the S1b 18-vs-30 Hz
study was (`_agentlogs/mfo/s1b-core.md`): the card metrics of 15 cells x 12 seeds x 48 fights, J over 16 seeds, per cell and metric a z
score of the paired difference, Holm over the rows, and a pre-registered equivalence margin per gate metric (TOST at the noise band the
driver already uses). Plus an oracle-level check: on the decision states of rewind R1 records, the new sim's race picks the same option as the
legacy race as often as the legacy race agrees with itself on fresh streams. Any SYSTEMATIC difference (the 18 Hz study found one: dps and
caster movement) stops the slice and goes to marth as a decision, never "within noise" by fiat.

**E3, device gate (bitwise, CPU kernel build vs GPU).** `tools/gpu/gpucheck` (new, G8, the splitcheck of this work): for N rollouts (at least
100,000, every class cell, every fixture, every scenario family) the GPU and the CPU backend give the same utility AND the same end-state
hash (every slot field). Its self-test plants defects (one f32 ulp in a curve, a swapped tie rule, a denormal flush, FMA contraction on)
and must catch each, as `tools/splitcheck/selftest.py` does. In production, every GPU job re-runs a fixed 1% of its rollouts on the CPU
backend (the first 64 of a job always) and compares bitwise. One mismatch POISONS the binary pair in the store and stops the round, exactly
like `store.py`'s verified reuse (iaus-sim-v4.md 26.3).

## 7. Pause, resume, the app and run_round

- **Round level: unchanged.** A job is one simulator invocation and its result is one store row. `run_round.py` + the SQLite store resume a
  round by running the jobs that have no row. The app's UNFINISHED detection, Resume button and INTERRUPTED / STOPPED rows stay as they are
  (`tools/tune_app/README.md`, "Unfinished rounds and Resume").
- **Job level: per-fight checkpoints.** GPU jobs are bigger than CPU jobs (one job may be a whole mode-test unit). A job gets
  `--ckpt <file>`: each finished FIGHT appends its result line (scenario, class, arm, luck, everything the job prints for it) with the
  binary and argument hash. A restarted job skips the fights it finds and re-runs the rest. Fights are seeded and independent, so the output
  is the same as an uninterrupted run (tested: kill at random points, compare `norm_output`). Nothing on the GPU is serialized, as the
  rewind plan's "regenerate, never serialize" rule asks. A kill loses only the fights in flight.
- **Pause.** The cgroup freeze (`live/priority.py pause`) stays the mechanism. A frozen CPU thread stops issuing looks, the in-flight launch
  (under about 20 ms) finishes and the GPU idles. VRAM stays held while paused (12 GB card): the app shows "PAUSED, holds N GB VRAM".
  Stop: SIGTERM, the job finishes its launch, flushes the checkpoint, exits.
- **Priority.** `live/priority.py` gets one GPU row in its `LEVELS` table: the share of launches the pool may issue per second (idle =
  small, full = no cap), read live from `<out>/gpu-share` like the cgroup weights, so marth can turn it down while he uses the desktop
  without a restart.
- **The app.** Launch tab: a `Backend` drop-down (cpu / gpu / auto), shown in the exact command. Current runs: a GPU column (busy %, VRAM,
  from `rocm-smi`), the job header's `backend=` and any `reason=`, and the 1% cross-check counter (checked / mismatched). Build...: builds
  both backends.
- **run_round / tune_driver / residue_arms.** One reader of the backend (`sim_backend_args`, principle 12), added to every command the
  same way `oracle_cut_args` is. The backend is part of the provenance and of the store key's binary identity (a GPU binary is its own
  `bin:`), so a resume never mixes backends silently.

## 8. Slices

Each slice: its own branch off main, a disk log under `_agentlogs/mfo/`, a fresh Opus coder in one pass, an Opus review, the gates named,
MAP.md updated in the same change. Slices that touch `native/iaus` are TIER A (shared decision code of the DLL): full adversarial review,
local MSVC build, `tools/iaus_harness/run.sh`. Sizes are ESTIMATES.

### 8.0 Everything long runs unattended (marth 2026-12-15: "id obviously have it script as much as it can to avoid active token usage for testing")

Builds, profiles, equivalence checks, benchmarks and rounds are SCRIPTS, never a watched terminal. Every slice ships its acceptance check
as ONE script under `tools/gpu/accept/<slice>.sh` with this contract, and the coder's brief says so:

- Launched detached: `systemd-run --user --unit=mfo-gpu-<slice>-<sha8> --collect -p CPUQuota=<n>% <script> --out <durable dir>`, never in
  `/tmp` (it is wiped on reboot), never on cores 4 to 15 while a tuning round owns them (`taskset -c 0-3` unless the brief frees more).
- Resumable: each step writes `<out>/steps/<step>.done` with its inputs' hashes, and a re-launch skips the steps already done with the same
  hashes (a rebuilt binary re-runs what depends on it).
- One verdict: `<out>/VERDICT` holds a single first line `PASS <slice> <sha8>: <one-line numbers>` or `FAIL <slice> <sha8>: <first failing
  step and why>`, then at most 20 lines of detail. The full logs stay beside it for a reviewer who needs them.
- The agent launches the script, waits with a detached waiter (`systemd-run --user` on a loop that tests for `VERDICT`, or the Monitor
  tool) and reads ONLY the verdict. It never tails the output. On FAIL it reads the named step's log, nothing else.
- The reviewer re-runs the same script on the branch's SHA and reads its verdict: one command reproduces the evidence.

| Slice | Acceptance script | Its PASS line carries |
|---|---|---|
| G0 | `accept/g0.sh` | ROCm version, gfx1101 seen, `K::` bitwise 0 differences, rays/s GPU and CPU, state maxima |
| G1 | `accept/g1.sh` | E1 on the 14 shapes x {1, 8} threads: 0 differences; measured speed-up per run kind |
| G2 | `accept/g2.sh` | `klint` 0 findings, `kcheck` built on g++ and hipcc (MSVC is the local Windows gate, its result file read by the script) |
| G3 to G5 | `accept/g3.sh`, `g4.sh` (G4a), `g4b.sh`, `g4c1.sh`, `g4c2.sh`, `g5a.sh`, `g5b.sh`, `g5c.sh` | E1 0 differences, harness PASS, MSVC result PASS; `g5a.sh` also the ray check's three-sided 0 and the capacity check, `g5c.sh` the shadow pass's 0 differences / 0 overflows and the device replay |
| G6 (`gpu-g6-plan.md` 7) | `accept/g6n.sh`, `p1.sh`, `g6s.sh`, `g6a.sh`, `g6b.sh`, `g6c.sh`, `g6d.sh`, `g6e.sh`, `g6f.sh`, `g6g.sh` | E1 0 differences each. P1: R_bound against its threshold. G6a2: round trip 0 differences. G6f: rollouts compared, 0 differences. G6g: E1 with `--roll-backend kernel` |
| G7 | `accept/g7.sh` | the study's rows over the margin: 0, systematic rows listed for marth |
| G8 | `accept/g8a.sh` (gate 2), `g8b.sh`, `g8.sh` | G8a: E3 0 differences, R against its threshold. G8b: batch lines equal, kill-and-resume equal. G8c: `gpucheck` 0 mismatches over N rollouts, self-test caught every planted defect, measured speed-up |
| G9 | `accept/g9.sh` | `gpucheck` 0 mismatches, speed-up per change |
| G10 | `accept/g10.sh` | driver, live and app self-tests PASS, kill-and-resume output equal |
| G11 | the round itself through `run_round.py` (already detached and resumable) plus `accept/g11.sh` | fights done / planned, live cross-check checked / mismatched, wall so far |

The section 1 profiler already follows this contract: `_tuning/gpu-plan/prof/prof.sh` (verdict `results/oracle-1215.VERDICT`).

| Slice | What | Gate | Size | Waits for |
|---|---|---|---|---|
| **G0** toolchain and probes | ROCm installed and verified (section 5). `tools/gpu/probe/`: (a) hipcc hello on gfx1101, (b) `K::` math CPU vs GPU bitwise on 1e8 inputs a function, (c) fp64 and launch-latency numbers, (d) `CastRay` + `NearestTri` copied into a probe kernel over a real `.mfoenv`, rays per second GPU vs 16 CPU threads, (e) the state size: the maxima of bodies, effects, spells, candidates, spots over every fixture and scenario family (a sim-side counter, no behaviour change). Writes the measured numbers into this doc's section 9 | the probes' own checks | 400 lines C++, probes only | marth's install |
| **G1** exact CPU cuts | rebase and land S1b (`feat/sim-s1b`: Prof.h, RayMemo exact memos, lean rollouts, build flags; NOT `--step-hz 18`, which is not outcome-equivalent), plus an arena for the rollout's per-step vectors | E1 | S1b exists; 150 lines more | nothing. Can run beside G0 |
| **G2** the subset's foundation | `native/iaus/kernel/KCore.h` (`MFO_HD`, `KSpan`, `InlineVec`, `K::` math, Philox), `tools/gpu/klint.py`, `tools/gpu/kcheck.sh`. Nothing calls it yet | lint + kcheck on g++, MSVC, hipcc. G2 deletes `tools/gpu/probe/RayK.h` (G0's probe copy of `CastRay`/`NearestTri`; KCore.h replaces it, so the two never live on as twins) and RERUNS G0's `K::` bitwise probe (b) on the new `K::`, since KMath.h's Pow and Hypot are rewritten for host speed and G0's 0-difference result does not carry over | 500 lines | G0 |
| **G3** the scorer into the subset | `Score`, `Input`, `Eval`, curves, `Decide`'s pick and tie rule as view-based `MFO_HD` functions, DLL and sim call sites through adapters | E1, harness, MSVC | 600 lines touched | G2 |
| **G4a** the sets, the foe cut, Decide's pick (DONE 2026-12-16, `90a430da`, merged `dc600cc5`) | the consideration sets as one compile-time table (`kernel/KCatalogue.h`), `Prune::TopFoes` + `FoeRelevance` / `SafeRatio` / `Finite` (`kernel/KPrune.h`), `Decide`'s commitment window, eligibility, pick and `DecidePosture`'s fold (`KPick.h`) | E1, harness, MSVC, dllequiv fuzz + plant | 1,095 lines touched (MEASURED: +848 / -247 over native and tools, 675 of them in native) | G3 |
| **G4b** the estimates, the flee questions, the class gate, the snapshot view | `Estimate` (all of `iaus/Estimate.h`: `Dps`, `ThreatOn`, `IncomingOn`, `Ttl`, `HitsToDown`, `LapGross`, `BurstReads`, the line of fire, `SpellOn`, the C1-C5 rules) and `Disengage` (all of `iaus/Disengage.h`) as templates over the snapshot type (`kernel/KEstimate.h`, `KDisengage.h`); `ClassGate` as plain data (`schoolBump` a `float[5]`, like G3's `Curve::px`); the snapshot VIEW types and their contract (`kernel/KSnap.h`: `CombatantView`, `SpellEntryView`, `FxKeyView`, `SnapView` over `KSpan`s with the member names of `Combatant` / `SpellEntry` / `FxKey` / `Snapshot`, and one concept a type, which the DLL's own structs must satisfy too). `FillEstimate` is NOT here: it is the SIM's fill (`tools/iaus_sim/Policy.h`) and reads the `Fight` world (`Rules`, `ActorSpec`, string-keyed game settings), so it moves with that world in G6a | E1, harness, MSVC, dllequiv fuzz (real type vs view on the same data too) + plant, kcheck view unit | about 1,300 lines touched | G4a |
| **G4c** `Generate` and its callees | `Generate.cpp` (1,239 lines) and what it calls: `Reposition.h` (354), `AreaCensus.h` (167), `ConsumableWorth.h` (193), `SpellWorth.h/.cpp` (412), `PotionBuff.h`'s readers, the `Light.h` readers Generate calls (`WantsDark`, `WantsLightEnded`, `MayEnd`, `InParty`, `RecipientRank`: none of them reads `EnvQuery`, so they move without G5; `Light.h`'s field and `DetectLevel` stay for G5), `FxReplaces` / `FxAllReplaced`; and the view's G4c members (`Kit`, `PerkRead`, `BuffRoles`, `PotionBuff` as kernel POD, `SnapView::book.kit`, `perks`, `buffRoles`). About 3,000 lines touched: likely two rounds, G4c1 (the callees, each a template over the snapshot type) then G4c2 (`Generate` itself, its candidate lists as `InlineVec` with a loud overflow). G4c1 MEASURED (`feat/gpu-g4c1`): the callees moved as planned (about 1,300 native lines into `kernel/KReposition.h`, `KAreaCensus.h`, `KSpellWorth.h`, `KWorth.h`, `KBuff.h`, `KLight.h`, `KSnap.h` section 4), plus two small ones the row did not name: `ReachBook.h`'s pure `CentreReach` / `Use` / `kRefRadius` (`KReach.h`, Reposition calls it) and the member-function helpers (MFO-B1003). Left for G4c2, because only `Generate` calls them: `Prune::Affordable` / `Hurt` / `kHealFull` / `FamilyOf` and `detail::IsHeal` (reads `Candidate`). G4c2 MEASURED (`feat/gpu-g4c2`): `Generate` itself moved as planned into `kernel/KGenerate.h` (1,407 lines: the old anonymous namespace and Generate's body, about 1,180, plus the lists and the head), `GenK::GenerateInto` templated over the snapshot, the tuning and the output type; the new `kernel/KTuning.h` (73: `TuningView`, `TuningContract`, `EmergencyLevelOf`); `Prune::Affordable` / `Hurt` / `kHealFull` / `FamilyOf` (`KPrune.h`), `detail::IsHeal` (`KTypes.h`), and one small item the row did not name: `Reach::kGate` (`KReach.h`, `SwingReach` reads it). 1,566 native lines inserted / 1,236 removed (mostly the move), 325 tool lines. The DLL keeps `std::vector` lists (`Generated::List`); a GPU caller uses `Kernel::GeneratedK`, GenVec lists that refuse loudly past kGenActions 64 / kGenPostures 4 / kGenMoveOnly 8 / kGenPairs 64 (G0 maxima 47 / 2 / 2) and scratch lists of 16 | E1, harness, MSVC, dllequiv fuzz + plant | about 3,000 lines touched (ESTIMATE, from the files' sizes) | G4b |
| **G5** rays, routes and the movement pass (RE-PLANNED 2026-12-20: `gpu-g5-plan.md`, which is the briefs' source) | Three coder passes. **G5a** rays and routes: the `Env` types, `CastRay`, `NearestTri`, `TriAt`, `WalkLine`, `FindPath` as templates over the view (`kernel/KEnv.h`, `KEnvQuery.h`, `KPath.h`), the bounded lists, sorts and heap (`kernel/KList.h`), and MFO-B1011 / B1012 (Generate's lists sized from the job's input, a `[[nodiscard]]` entry). **G5b** the pass's leaves: `Spots` (generators, floods, `ScoreSpot`), `Light`'s field and the detection formula, `EnvTrust`, the picture's plain rows and its kernel twin, the move tuning view; MFO-B1002 first. **G5c** `MovePass` itself (`kernel/KMovePass.h`), templated over the picture, with an `Ops` policy (who answers a ray or a route) and a `Memo` policy (the host's exact caches stay host-only). The builders (`BuildGrid`, `BuildWalls`, `IndexWalls`, `LabelComponents`, `FactsOf`, `WallVerts`) stay on the host. The DLL compiles these files and calls none of them | E1, harness, MSVC, dllequiv fuzz + plant, kcheck; G5a: the GPU-vs-host ray check (G0 probe (d)'s shape over the REAL kernel headers: host type, kernel view on the host, kernel view on gfx1101, 0 differences, with a contraction self-test); G5c: the shadow pass (the kernel picture run beside the host one at every entry of the pass on the E1 jobs, 0 differences, 0 overflows, the fill of every list printed) and the device replay of the golden windows | MEASURED 2026-12-20: the 13 files are 3,149 lines, about 2,500 move (the 2,300 of 12-16 left out `EnvTrust` 274, `MoveOrder` and the rest of `Light.h`). ESTIMATE touched: G5a 1,900, G5b 1,800, G5c 1,700. **G5a DONE 2026-12-20 (`feat/gpu-g5a`), MEASURED:** native +1,242 / -591 lines, tools +1,170 lines; ray check 42.2M queries, 0 differences on three sides; GPU over one host thread: ray x60, point x70, walk x70, route x4.5. **G5b DONE 2026-12-21 (`feat/gpu-g5b`), MEASURED:** native +1,797 / -998 lines, tools about +980; the movement job -6% in instructions; MFO-B1002, B1016, B1017, B1018, B1021 closed. **G5c DONE 2026-12-21 (`feat/gpu-g5c`), MEASURED:** native +1,298 / -869 lines, tools about +2,000; shadow pass 6.16M windows, 0 differences; 2,042 windows on the card, 0 differences; one window a lane is x0.25 to x0.7 of ONE host thread, one geometry check a lane x14 to x92 (`gpu-g5-plan.md` G5c, MFO-B1041); MFO-B1025 to B1029 closed | G4c (G1's memos are sim-side, in front of the out-of-line `Env::` functions, and are not touched) |
| **G6** the rollout world in the kernel subset, CPU backend (RE-PLANNED 2026-12-21: `gpu-g6-plan.md`, which is the briefs' source and replaces the old G6a / G6b rows) | MEASURED: what a rollout executes in `tools/iaus_sim` is about 4,000 lines, 437 KB, 4,800 statements (all of G5 was 240 KB in three passes). Twelve coder passes and one probe: **G6n** native `Decide` + the `ReachBook` learner into the subset, MFO-B1016 (tier A). **P1** probe 1, a STOP gate: the decision code and the movement pass timed on the device on recorded boards and windows. **G6s** the global switches into one table. **G6a1** the world's headers compiled twice (namespace `Sim` with today's types, `SimK` with bounded lists) and the types. **G6a2** the slot: ONE block a rollout (not a structure of arrays), `CapsFor`, `Carve` / `Recarve`, `ToSlot` / `FromSlot`, one member enumeration, the round-trip check. **G6b1 / b2 / b3** `World.h`'s methods. **G6c** `EnvWorld`, `StrictWorld`, the route table. **G6d** the movement holder over G5c. **G6e** `Policy.h` (`FillEstimate`, MFO-B1001, the snapshot, `Fire`, the serve). **G6f** the rollout (`Stream`, `RunFor`, `Apply`, `Utility`) and `rollcheck`. **G6g** `roll` / `FreshOf` as batched requests on a CPU backend. One lane a slot runs the legacy tick in the legacy order. The phases P1 to P7 of 3.3 are NOT built here (they are G9 levers). No RNG adapter is needed: a split rollout draws from per (body, site) splitmix streams | each pass: E1 on the 23 jobs x {1, 8} threads. G6a2: the round trip. G6f: `rollcheck`, every checked rollout's utility, status, step count and end state equal to legacy, at least 200,000. G6g: E1 with `--roll-backend kernel`, `rollouts` counts included | about 4,000 lines moved + about 2,900 new (ESTIMATE for the new part) | G5c (G6n and P1 run beside G5b / G5c) |
| **G7** the numeric switch (NARROWED 2026-12-21, `gpu-g6-plan.md` 8) | only the math: the sim's kernel backend is built without `MFO_K_STD` (portable `K::` instead of glibc), the world's 21 inexact calls and the three-argument `hypot` included. Philox and integer ticks are DROPPED (nothing in a split rollout draws from an engine, and `now += dt` is the same text on both sides). Float timers are a G9 lever if measured. Capacities come from the job's input (done in G5a / G6a2). **G7a** the study on the legacy sim can start now. **G7b** the switch, after G6g | E2 (pre-registered margins), marth signs off any systematic delta | the study + under 100 lines | G7a: nothing. G7b: G6g |
| **G8** the HIP backend and the pool (three passes, `gpu-g6-plan.md` 5.4 and 8) | **G8a = gate 2**: the kernel rollout built for gfx1101, recorded roots, E3 against the CPU kernel build, slot-ticks a second at 1,024 to 32,768 lanes. Under the registered threshold the device work STOPS here. **G8b** the pool: a root's cells in contiguous slots, a work budget a launch (no lockstep), retirement, concurrent fights as host threads blocked on the pool (MEASURED need: 90 to 130 fights in flight for 16,000 lanes), the batch job (one process owns the device), per-fight checkpoints, the route table on the device, and **CPU threads that draw whole rollouts from the same pool** (small requests first, then the tail of large ones. Every doubly run cell is a free cross-check). **G8c** `gpucheck` + its self-test, the 1% live cross-check, the measured speed-up | E3. G8b: a batch job's lines equal the CPU kernel backend's at three pool sizes, workers on and off, and across a kill. G8c MEASURES the speed-up on the S5-F archer + knight units against the 16-thread CPU kernel backend and against legacy | 2,500 lines (ESTIMATE) | G7b |
| **G9** the levers, in the order G8a's counters rank them | streams 0 to 15 of a race in one request, the decision as its own kernels at the pump (the old P2 / P3), the pass's ray asks and path units answered between ticks (P4 / P5), a lane-local exact ray memo, the route ask-ahead, hot fields as arrays (the old SoA), waves sorted by next phase, float timers (own E2), optionally HIP RT | E3 unchanged, MEASURED speed-up per change | one pass a lever | G8 |
| **G10** driver and app | **G10a** (can start on G6g's CPU backend): `--roll-backend`, the BATCH job (a GPU job is many units in one process), `--ckpt`, `sim_backend_args`, provenance, `priority.py` GPU row. **G10b** (after G8b): the app's Backend control, GPU column, cross-check counter, fights in flight, pool occupancy, the CPU workers' share, kill-and-resume test | `test_tune_driver.py`, `live/test_live.py`, `tools/tune_app/selftest.py`, the resume test | 600 lines Python | G6g (G10a), G8b (G10b) |
| **G11** the first GPU round | the S5-F pilot arm (archer + knight, 120 scenarios, one arm) on the GPU as one batch, every fight's line compared with a CPU KERNEL backend run of 5% of the scenarios (bit for bit), then the S5-F arms if marth says go | E3 live counter at 0 mismatches | runs | G8 + G10 |

**G4 re-sliced (marth 2026-12-16, option A of the G4a stop-and-report, `_agentlogs/mfo/gpu-g4.md`).** The plan's G4 row said 900 lines and named
none of Generate's callees; moving `Generate` is about 3,000 lines (its callees `Reposition`, `Light`, `AreaCensus`, `ConsumableWorth`, `SpellWorth`,
`Estimate`) and `Snapshot` nests containers three deep (`SpellEntry::fx` -> `FxKey::keywords`; `Combatant::liveFx`, `lights`, `resists`, `name`).
The ruling: the code `Generate` needs is written ONCE, templated over the snapshot type. The DLL instantiates it with its real `Snapshot` /
`Combatant` / `SpellEntry` (no copy, no per-decision cost, the DLL's text is the old code path); the GPU instantiates it with a flat view over
`KSpan`s that has the SAME member names (a nested container becomes a span, a `std::string` name is left out: a kernel never reads it). A concept
per type states the contract (the members, and their types, a templated kernel may read); the DLL's structs are `static_assert`ed against it,
so a member changed on one side and not the other is a compile error. Rejected: (B) a deep POD copy of the snapshot built per call (a per-decision
cost in the game and a second text of every field), (C) re-slicing alone (it does not answer the nesting). G4 became G4a (done), G4b, G4c.

Rewind plan link: R1 / R2 build on the CPU oracle exactly as planned (they do not wait for the GPU). G6b's batched `roll` keeps R1's
recorder hooks at the same call sites, and the pool writes R1's per-rollout rows for free. When G8 lands, R1's collection arms run on the GPU
without further work. Recommendation: R1 and R2 first on the CPU, in parallel with G0 to G5, because the rewind is the bigger win for the
TUNE and needs no new hardware path.

## 9. Speed-up, honestly

Every row is an ESTIMATE until the slice named measures it.

| Step | Estimate over today's 16 CPU threads | Basis | Measured by |
|---|---|---|---|
| G1 exact cuts | 1.15 to 1.5x | `CastRay` 10.7% of the oracle profile with 93% exact repeats (S1b's archer count 2.51M to 166k calls), plus S1b's `NearestTri` / `TriAt` / `WalkLine` memos inside the pass, allocation 6.2%, lean rollouts 2 to 4% | G1: MEASURED 1.28x (default build) / 1.35x (`SIM_OPT=fast`) on S1b's timing set + the mode oracle, 1 thread, median of 3: j15 1.07, gap knight 1.26, archer 2.03, healer 1.35, mage 1.26, mode oracle archer 1.24; the arena's share about 0.04 (no-arena build 1.24x). E1 0 differences (`tools/gpu/accept/g1.sh`, VERDICT `_tuning/gpu-plan/g1/40e8f0fb`) |
| G8 first GPU engine | 2 to 6x | peak scalar throughput ratio about 80x (54 CUs x 64 lanes x about 2.5 GHz against 8 Zen 3 cores x about 4.5 GHz x 3 instructions a clock), branchy agent code reaching 3 to 8% of GPU peak | G8 |
| G9 after the divergence pass | 5 to 20x | phase queues and flat scoring move most of the 75% that is decision and movement work into uniform kernels | G9 |
| decision 3 (indifference-zone stop), if taken | another 2 to 4x on order races | 84 to 97% of order-race rollouts sit in unresolved ceiling races. Its loss is measured on the dumps BEFORE it is offered as a default | `oracle_replay.py`, a new rule row |

**G0 MEASURED (2026-12-16, `tools/gpu/accept/g0.sh` on 58161c58, verdict `_tuning/gpu-plan/g0/58161c58/VERDICT`: PASS).** CPU numbers are
from cores 0-3 at nice 19 while a tuning round held cores 4-15, so "16 threads" is an extrapolation (host4 x 2.5; host1 x 10 gives about 1.6x
more CPU, so the GPU ratios below run from that figure down to 0.6 of it).

| Probe | Measured |
|---|---|
| toolchain | Debian 13 `hipcc` 5.7.1 (HIP 5.7.31921, clang 17.0.6), `rocminfo` 6.1.2 lists gfx1101. Native gfx1101 code objects build and run: no `HSA_OVERRIDE_GFX_VERSION`, no AMD repository needed. The runtime reports 27 "compute units" (the WGP count of the 54 CUs), 12.87 GB |
| `K::` bitwise | 0 differences, GPU against host (g++), over 1e8 inputs for each of Sqrt, Hypot, Exp, Log, Pow, Sin, Cos, Atan2, Atan and divide (a quarter of them raw bit patterns: NaN, inf, denormals). Within 2 ulp of glibc (Atan2 2, the rest 0 or 1). The device's own libm differs from glibc on 6% (Exp) to 55% (Log) of inputs, which is why `K::` exists |
| `K::` trap found | `__builtin_sqrtf` on the device is NOT correctly rounded under hipcc 5.7 (13% of inputs differed); HIP's `::sqrtf` is (0 differences). `K::Sqrt` must call `::sqrtf` on the device. G2 carries this |
| `K::` cost | GPU: 25 to 64 G evals/s for the float functions, 3.2 (Pow) and 4.1 to 4.3 (Sin, Cos) for the double-internal ones. HOST: Pow 31 ns against glibc's 13, Hypot 13 against 6.7, the rest within 25% of glibc or faster. G2 must make Pow and Hypot cheaper on the host (section 12, fourth point) |
| fp64, launches | fp32 FMA 13.3 TFLOPS, fp64 549 GFLOPS (1/24, not 1/32). Launch plus sync 19.8 us mean, 24.7 us p99 |
| desktop | 1400 back-to-back launches of a 15 ms kernel over 20 s (GPU 99.7% busy, DP-1 connected and driving the desktop): p50 14.2, p99 15.3, max 16.6 ms, no failed launch. The kernel log is not readable without `adm` (no amdgpu reset could be checked from the probe); whether the screen stutters is for marth's eyes |
| rays, the oracle's world (28 mode-* and gen-* fixtures, 7.3M rays) | `CastRay` host1 1.93M/s, host4 4.82M/s, GPU 238M/s: **about 20x the 16-thread estimate** (12x on host1 x 10). `NearestTri` GPU 87M/s, about 49x. The GPU copy equals its host copy bit for bit, no crossing list overflowed (64), and the copy gives the original's `CastRay` verdicts and hit distances on every ray (0 differences, now gated at 0). **`NearestTri` is NOT identical:** the copy's projected points differ from the original's on 1321 queries (fixtures; 60 more on the 3 extracted places), the triangle id never. The cause is `K::Hypot` replacing `std::hypot`. So switching the sim to `K::Hypot` moves `NearestTri` points (spot positions): that switch is an E2 numeric change (G7), never an E1 refactor |
| rays, extracted places (3 Vanilla: a large multilevel interior, a wide exterior, a narrow interior, 393k rays) | host4 2.85M/s, GPU 87M/s: about 12x. The large interior (1506 triangles, 1161 walls) is the weak case: 21.7x host4, about 9x the 16-thread estimate |
| slot state (9 families, every thread one family, 600 s bound, 309k rollout copies) | maxima: bodies 12, followers 3, effects 22 a body (23 all bodies), spell timers 16 a body, burst samples 61 a body, shots 7, areas 1, commanded 2, doors 66, streams 494, candidates 47 actions / 2 postures / 2 move-only, spots 28, movement members 6, ray asks a window 31. A rollout's copy: `sizeof(Fight)` 15.7 KB plus 10.7 to 49.4 KB of heap = **26 to 65 KB a slot** today (inside the 32 to 128 KB assumed). At 64 to 100 KB with fixed capacities and headroom, 100k to 150k slots fit in about 10 GB: VRAM does not bind B |

**What G0 changes in the estimates.** The ray kernel, the most divergent inner loop, reaches 12 to 20x over 16 threads as a plain one-lane-a-ray
kernel with no queue or sorting, and about 9x on the worst real place. That is consistent with the G8 row (2 to 6x for the whole engine, whose
decision and movement code is branchier than rays) and the G9 row (5 to 20x): neither row moves, and the rays give no reason to stop before G2.
Two numbers feed G2 and G7: the fp64 rate is 1/24 (the double-internal Pow, Sin and Cos cost 6 to 15x a float function on the device), and
`K::Pow` / `K::Hypot` must get faster on the host before the sim switches to them.

**G2 MEASURED (2026-12-16, `tools/gpu/accept/g2.sh` on 8ef5bf4c, verdict `_tuning/gpu-plan/g2/8ef5bf4c/VERDICT`: PASS).** `native/iaus/kernel/KCore.h`
is the only file the branch adds under `native/` (nothing calls it). klint 0 findings (selftest: 15 rules, each fires on its planted defect);
kcheck PASS on g++ 14.2, hipcc 5.7 (gfx1101) and MSVC (msvc-wine `cl`, `/std:c++latest /W4 /WX`). G0's probe (b) RERUN on the new `K::`:
0 GPU-vs-host differences over 1e8 inputs for each of the 10 functions; within 2 ulp of glibc (Sqrt and Hypot 0, Atan2 2, the rest 1). The two
host rewrites: `K::Hypot` is glibc 2.35+'s algorithm (double sum, double sqrt, one rounding), bit for bit glibc 2.41's `hypotf` on every
in-domain input, 3.3 ns against glibc's 6.5 (G0: 13 against 6.7); `K::Pow` is table log2 (64 rows) + table exp2 (32 rows) in double with no
division, 13.7 ns against 12.7 (x1.09; G0: 31 against 13), and on the GPU 4.8 G evals/s (G0: 3.2). The host speed gate (1.5x glibc) is in
the probe. Philox 4x32-10: Random123's known answers on host and device (and static_asserted on all three compilers), 67M counters device ==
host, 23 G blocks/s on the GPU. Because `K::Hypot` now equals glibc's `hypotf` on this host, G0's `NearestTri` point differences (from the old
float `K::Hypot`) should not recur; switching the sim to `K::` is still planned as an E2 step (G7), and G7's study will show whether it moves.

**G4a MEASURED (2026-12-16, `tools/gpu/accept/g4.sh` on 90a430da, verdict `_tuning/gpu-plan/g4/90a430da/VERDICT`: PASS; merged as dc600cc5).** No speed
is claimed for G3 / G4: they move code into the subset and must change nothing. E1: the 23 jobs x {1, 8} threads x {new, fast} against base, 0 value
differences, 0 missing, 0 order-only. The DLL's compiler (msvc-wine `cl` /O2 /MT, base against branch, plus a g++ twin): 8 runs of 50,000 random boards
the same, bit for bit (1.03M candidates, 97k evaluated). The fuzz's self-test caught 13 of 13 planted defects (one a moved function, three `TuneView`
swaps). Harness 0 failed, klint 0 findings, kcheck g++ / hipcc gfx1101 / MSVC PASS, the local MSVC DLL built. Informational timing (1 thread, base /
new user seconds): mage oracle 102.4 / 100.5, archer 2.6 / 2.8 (noise). Size: +848 / -247 lines over native and tools. What it did NOT move (the stop
that led to the re-slice above): `Generate`, `Estimate`, `Disengage`, the class gate, the snapshot view.

**Re-based 2026-12-21 (`gpu-g6-plan.md` 5).** The G8 and G9 rows above are still guesses. Measured since: the device's gain over ONE host
thread is 60 to 70 on rays, points and walks and 4.5 on routes, and "16 threads" is about 10 thread-equivalents, so speed-up over 16
threads = R / 10 with R the device's throughput in host threads (plus 1 with the CPU workers of G8b). MEASURED mix of a rollout after G1: the movement step 32 to 38%, the decision 25 to 35%, real rays 13 to 17%, real route
searches 2 to 3%. R for the decision code and the
movement pass is measured by probe 1 before the world moves, and R for the whole rollout by G8a (gate 2) before the pool is built. Both
have registered thresholds (STOP under 15, marth decides from 15 to 30). G6 is twelve passes, not two, so the slice estimate below
("G6 to G7 about 1.5 weeks") is low by about three times.

The 30 Hz tick stays. `--step-hz 18` was measured NOT outcome-equivalent (S1b), so the time compression comes from parallel rollouts, not a
coarser tick. GPU rollouts also make "unlimited tries" cheaper to honour: a higher ceiling for the unresolved races becomes affordable,
which RAISES the oracle's quality instead of cutting it.

**The S5-F check (about 34,000 CPU h, review of the S5-F arms R2).** On this machine at 16 threads: about 2,125 h, about 89 days. After G1:
59 to 77 days. After G8: 15 to 44 days. After G9: 4 to 18 days. With decision 3 as well: 1.5 to 9 days. The GPU path is about 4 to 5 weeks
of slices to G11 (G0 a day once ROCm is in, G1 to G5 about 1.5 weeks as first planned, more now that G4 and G5 measure about 2.5x their rows: G4b about a day, G4c two rounds, G5 three (`gpu-g5-plan.md`), G6 to G7 about 1.5 weeks, G8 to G10 about 1 week), all ESTIMATE.

## 10. Traps (each one is a line in the coder's brief)

1. A `std::` distribution or engine left in the kernel path: silently different on the device. `klint` refuses them.
2. FMA contraction or fast-math on one side only: one ulp drifts, then a tie flips, then a fight diverges. Both flag sets are checked by
   `gpucheck`'s planted defect.
3. A tie rule that depends on iteration order ("the first of equal means stands", `Oracle.h RunRace`, and IAUS's own tie in `Decide`): a
   parallel argmax must reproduce it by index, never by which lane finished first.
4. A capacity too small for one rare scenario: overflow must refuse the rollout loudly. A silent truncation is a behaviour change that no
   gate will see on common fights.
5. `Fight::Stream`'s side effects (the aversion window reset on the strict road, `Oracle.h:573`) must happen in `ToSlot` / admission exactly
   as on the CPU. G6a's per-rollout bitwise check exists to catch this class.
6. The movement pass runs per window for the whole party, not per tick: queue membership must follow `MoveState` exactly, or the cadence
   changes (the 18 Hz study showed cadence differences move caster metrics).
7. Double in hot device loops: 1/32 rate on RDNA3. Use float where the legacy sim's own math is float; keep double where it accumulates.
8. A long kernel on the desktop GPU: freezes the screen and can trip the amdgpu job timeout. Launches stay under about 20 ms.
9. The store's binary identity: a GPU build and a CPU build of one commit are DIFFERENT binaries for reuse until E3 proves them equal.
10. A GPU error retried on the CPU: forbidden (principle 7). Stop, poison, report.
11. `native/iaus` refactors change the DLL. E1 on the sim, the harness and the MSVC build are the proof, every slice, no exceptions.
12. Add-ons own their code: class logic stays in `native/classes` (data to the kernel as POD), never pulled into `native/iaus/kernel`.

## 11. Decisions for marth

1. **The S5-F check does not wait for the GPU.** Options: (a) run it on the CPU now in a cut form (the S5-F review's own options: the accept
   instrument, fewer arms or scenarios), (b) move the question to rewind R7 (orders) once R1 / R2 exist, (c) wait 4 to 5 weeks for G11.
   RECOMMENDED (b) with (a)'s smallest pilot meanwhile: the rewind records answer the residue question per decision, and the GPU then makes
   the confirmation fights cheap.
2. **Order of work.** (a) G0 + G1 now, rewind R1 / R2 beside them, G2 onward after G0's numbers. (b) GPU first, rewind after.
   RECOMMENDED (a): G0's measured ray throughput decides whether G2 to G9 is worth its weeks before anything in `native/iaus` is touched.
3. **An indifference-zone stop for unresolved races.** (a) Never: unlimited tries means the race runs to its ceiling (today's rule).
   (b) Offer it as a switch, measured on dumps, used only in screening stages. (c) Make it the default at a delta marth picks.
   RECOMMENDED (b): it keeps the oracle's labels and gate unchanged and buys speed where precision is not the point.
4. **A learned value function.** (a) Only for allocation and diagnosis (no label ever depends on it). (b) Also truncated rollouts in
   screening stages. RECOMMENDED (a) now, (b) revisited after G11 with measured bias.
5. **The install.** (a) Debian's ROCm packages, AMD's repository only if they fall short. (b) AMD's repository directly. (c) A container for
   building. RECOMMENDED (a), it changes the least on the host.

## 12. Not verified (G0 checks these first and reports before anything is built on them)

G0 (2026-12-16, section 9 "G0 MEASURED") answered the first four: the packages work natively on gfx1101 (HIP 5.7, not the 6.0 the
install step asked for, and every probe passes on it); launches of 15 ms ran with no failure while the GPU drove the desktop (stutter not
measurable by a probe); a slot is 26 to 65 KB today; `K::Pow` and `K::Hypot` are 2 to 2.4x glibc on the host (G2 fixes before G7 switches).
The speed-up rows stay estimates until G1 and G8.

- Debian 13's ROCm package names, versions and whether they ship gfx1101 code objects.
- That this kernel's KFD runs HIP compute on the 7700 XT while it drives the desktop, with launches near 20 ms and no visible stutter.
- The rollout state's size per slot (assumed 32 to 128 KB) and so B, the slots that fit in 12 GB.
- That `K::` implementations are fast enough on the CPU side not to undo G1's gain (they replace glibc's tuned libm in the sim only).
- Every speed-up row of section 9.
