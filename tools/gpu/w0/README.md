# tools/gpu/w0: the device tests before the GPU batch world

Results: `Docs/research/2026-12/gpu-w0-results.md`. Nothing here ships and nothing here is linked by the sim or the DLL.

| File | What it is |
|---|---|
| `hip.sh <5\|7> ...` | hipcc 5.7 (system) or the unpacked ROCm 7.2.4 (`_tools/rocm-7.2.4`), same flags |
| `build.sh p1\|w0 <out> [5\|7]` | builds a bench. `P1_TREE=<tree with slice G6n>` for p1. `W0_FIX=<opt>` fixes W0's options at build time (use it for timings). `LSR_ON=1`, `EXTRA="..."` for flag trials |
| `scratch.sh <binary>` | private memory, registers and spills of every kernel. A kernel with private memory above 0 is a slow kernel |
| `guard.sh <log> <cmd>` / `Sensors.h` | the card's sensors: stops above 85 C hotspot or memory, or when they cannot be read |
| `P1.h p1_dev.hip p1_host.cpp patch_gen.py BoardFile.h` | question B, a decision as items |
| `World.h W0Dev.h world_dev.hip world_host.cpp WorldFile.h` | questions C and E, the world as stages |
| `charge_check.cpp` | host only, no card: his AI's price (`SpellR::cost`) and what the cast takes (`SpellR::charge`) are two numbers; with a recorded worlds file and `same` or `apart` it reads the file's own |

## Recording the inputs

The recorder is `tools/iaus_sim/GpuRec.h`, compiled only with `-DSIM_GPU_REC`:

    SIM_CXXFLAGS=-DSIM_GPU_REC SIM_OUT=$W/sim/rec tools/iaus_sim/run.sh --help
    SIM_REC_BOARDS=$W/boards.bin SIM_REC_WORLDS=$W/worlds.bin SIM_REC_EVERY=19 $W/sim/rec --world v4 --list <list>.sim.json --potion-worth legacy \
      --env-set Tuxborn --env-hold train --books field --classes knight,archer,evoker,healer,warrior,thief,mage --seeds 1,2,3 --threads 8

The files hold game data: keep them out of git (`_tuning/gpu-plan/w0/`).

## Running

    P1_TREE=<g6n tree> tools/gpu/w0/build.sh p1 $W/p1 7
    $W/p1/p1_7 $W/boards.bin --sizes 1024,4096,16384
    W0_FIX=511 tools/gpu/w0/build.sh w0 $W/w0f511 7
    $W/w0f511/w0_7 $W/worlds.bin $W/cache --opt 511 --spread 4                       # the table, host and card, by stage
    ... --mode same  --worlds 4096 --ticks 2400      # host against card, fight by fight
    ... --mode first --worlds 1600 --ticks 800       # the first tick and field on which a world differs
    ... --mode spots                                  # the slow spots alone, the CPU's method and the card's
    ... --mode dedup --worlds 640                     # how many rays sibling rollouts share
    ... --mode duty  --worlds 16384 --duty 50,75,100 --sec 150
    ... --mode info                                   # launch and copy times
    ... --mode long | trace                           # what a fight does

Options are bits (`Opt` in World.h): 1 event mask, 2 sight table, 4 keep the last ray while nobody moved, 8 lists and queues, 16 step inside one triangle, 32 flat ray,
64 flat walk, 128 exit table, 256 two-bit next hop. 0 = the CPU's methods as they are. `spots`, `same` and `first` work with any build, timings want `W0_FIX`.

## What W0 covers

In: regeneration, down and get up, damage and heal over time, swings, power blows, bash, guard and recoil, armor, poise or power stagger, bow and spell with cast time, cost, recovery,
flight time and area, misses, target choice, flee, stand-off and back-off, line of sight, melee reach over the mesh, route, step with wall slide and body circles, win, loss, the next fight in the freed world.

Out: IAUS decisions (that is P1), snapshot, movement windows, detection and stealth, doors, hazards and standing areas, summons, concentration streams, flight, control effects other than
stagger, follower potions, leash, delivery claims, tallies, `SampleBursts`. Followers fight with the engine's own brain here.
