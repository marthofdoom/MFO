# Why spot-melee-ranged-1215 failed its joint gate (2026-12-20)

Read and measure only. No game code and no driver code was changed. Measured on main 11a3ef64 with a build that adds
passive counters (its fights are identical to the plain build's). Files: `/mnt/gaming/modlists/Projects/_tuning/diag-contact-1220/`.
A number in brackets is a standard error. "Base" is the compiled table, "tuned" is the live table.

## The short version

1. The round searched nothing. It ran `--revalidate`: the live table (53 rows, the 11-18 tuning that shipped in 2.11.8)
   against the compiled one. The large gains are the gains of a table that is already released.
2. Its contact gate no longer exists. It read raw contact. Since sim batch T2, about six hours after the round's binary was built,
   main reads **chosen** contact inside one persona score. That is the re-judge that was queued. It was also built earlier, on
   `rejudge/t1t2-1125`, which was never merged.
3. **Archer: the old gate was wrong, the play is fine.** The oracle is in contact about as much.
4. **Ranged with classes off: the play is wrong, the band is right.** He fights with a blade in hand for half the fight. The oracle does not.
   With 3 card seeds the new screen misses this. With 24 it fails.
5. `melee:0.67.w` failed on noise or close to it. The rule that failed it fails some harmless table about one time in four.

## 1. Contact by cause

Built-in world, natural fights, 24 seeds, percent of the time he is up.

| | archer base | archer tuned | change | ranged-off base | ranged-off tuned | change |
|---|---|---|---|---|---|---|
| contact, all | 28.7 | 33.5 | +4.8 (0.5) | 46.3 | 53.7 | +7.4 (0.4) |
| **chosen** | 14.5 | 17.9 | **+3.4 (0.4)** | 28.6 | 35.5 | **+7.0 (0.4)** |
| rushed | 13.3 | 14.8 | +1.4 (0.4) | 15.7 | 14.5 | -1.2 (0.4) |
| cornered | 0.4 | 0.4 | 0 | 0.5 | 0.1 | -0.4 |
| opener unknown | 0.4 | 0.4 | 0 | 1.6 | 3.6 | +2.0 (0.3) |

A second cut of the same time, which overlaps the causes above:

| | archer | ranged-off |
|---|---|---|
| no room to step away | 6.4 to 5.7 | 2.6 to 1.8 |
| rushed, with room | 8.2 to 10.1 | 13.8 to 13.1 |
| chosen, the foe is busy with somebody else | 10.1 to 12.0 | 13.9 to 18.4 |
| chosen, blade in hand, the foe is on him | 1.9 to 2.7 | 14.2 to 16.7 |
| stuck | 0.1 to 0.2 | 0.3 to 0.7 |
| order older than 3 s | 0 to 0 | 2.2 to 0.0 |

So chosen contact grew in both. Stuck, stale orders and lack of room are not the cause.

**By world (chosen).** Archer: built-in +3.4 (0.4), Tuxborn +3.4 (0.6), Vanilla +2.5 (0.5), LoreRim +0.1 (1.0). Ranged-off: built-in +7.0
(0.4), Tuxborn +8.2 (0.8), Vanilla +7.3 (0.8), LoreRim +6.4 (0.9). Eight seeds in the three lists.

**By fight.** The rise is there in every strength bracket (archer +2.2 to +3.4, ranged-off +3.9 to +7.7). By place, the archer rises most in
narrow interiors (+8.4, 2.8), small multilevel interiors (+6.1, 1.7) and tall sloped interiors (+4.8, 0.7). Ranged-off
rises almost everywhere, most in narrow interiors (+13.3, 3.5). Alone against one foe the archer does not change (+0.5, 1.2).

## 2. The oracle in the same fights

The stored oracle results hold only the score, not contact, so a new run was needed. It uses the round's own gap seeds and settings,
and reproduces the stored scores for archer seed 7801. Natural fights, tuned table.

76 fights per class, from 19 paired runs in four worlds:

| percent of up time | archer IAUS | archer oracle | ranged-off IAUS | ranged-off oracle |
|---|---|---|---|---|
| contact, all | 25.7 (5.4) | 38.0 (5.7) | 52.3 (5.2) | 30.1 (4.8) |
| **chosen** | 12.6 (5.0) | **19.6 (4.7)** | 37.7 (5.9) | **19.5 (3.8)** |
| blade in hand | 4.7 (2.0) | 24.2 (4.8) | **53.1 (5.5)** | 25.0 (3.9) |
| damage dealt per s | 20.1 (1.5) | 19.4 (1.2) | 15.2 (1.5) | 23.0 (1.8) |
| fights won | 76 (5) | 87 (4) | 71 (5) | 84 (4) |

These are the oracle's fights, not the card's, so compare across a row, not with section 1.

- **Archer.** The oracle is in contact at least as much as IAUS (12.4 points more, 6.5). Its chosen contact sits right at the card's 20.
  A raw contact limit of 20 was wrong: the oracle itself breaks it.
- **Ranged-off.** The oracle's chosen contact is under the card's 25. IAUS is 18 points (5.9) over the oracle. The band is right and the
  behaviour is wrong. The gap comes with the blade: IAUS has it out 28 points (5.9) more than the oracle and deals less.

**The shape gate on main** (closeness to the oracle, 70 is the line): archer 90.8 (3.6) over 18 runs, passes. Ranged-off 65.5 (8.4) over
19 runs, out of shape. The gate would still let ranged-off through, because the compiled table is further out: on 11 paired runs 48.4 against 76.8,
better by 28 (11). On the same 11 runs his score gap to the oracle grew by 17.3 (7.9). The round had +3.3 (5.5) on its older binary.
So the evidence on his three values is mixed: a better score and a closer overall shape, but more blade, more contact and perhaps a wider gap.

**Less contact is not better by itself.** I tried a step-off for a bow user in a private build, on the back-off move mages and the Mercenary
already have. 12 seeds, tuned archer:

| he steps off | contact | damage taken per s | player deaths, points | score |
|---|---|---|---|---|
| any foe within 260 units | 33.7 to 23.8 | -0.53 (0.09) | **+1.0 (0.3)** | **-1.5 (0.4)** |
| only a foe that is on him | 33.7 to 31.9 | -0.16 (0.04) | -0.35 (0.20) | +0.45 (0.26) |

Stepping away from everyone saves him and costs the player. A capable archer keeps shooting the bandit that is hitting the player, even at
two paces. The second row is a small gain that is not proven. The model is crude: he runs to a hide-type point, it is not a sidestep.
For ranged-off the step-off never wins against his Attack weight of 4, so nothing changed.

## 3. Which values move it

16 seeds, tuned table with one value removed. The number is what the value adds.

| value | chosen contact | score | other |
|---|---|---|---|
| archer, all own values | +3.0 (0.4) | +5.0 (0.4) | |
| `archer:family.24=0.35` (drinks buffs less) | **+2.4 (0.6)** | +3.6 (0.3) | player deaths +0.6 (0.2) points |
| `archer:0.1.b=1.36` (spell range curve) | +0.5 (0.1) | +0.3 (0.2) | |
| `archer:0.3.b=0.5` (foe threat) | +0.4 (0.2) | -0.2 (0.2) | |
| `archer:0.56.*`, potion worth | 0 | 0 | |
| ranged-off, all own values | +6.7 (0.5) | +6.3 (0.6) | blade time +8.0 (0.4), own downs +0.05 (0.01) a fight |
| `ranged-off:family.0=4.0` (Attack weight) | **+2.7 (0.5)** | +4.1 (0.6) | blade time +3.3 (0.4), damage +2.4 (0.2) |
| `ranged-off:0.2.w=0.5` (line of sight) | +1.3 (0.4) | +1.8 (0.6) | blade time +1.8 (0.4) |
| `ranged-off:0.3.b=0.5` | -0.4 (0.2) | -0.4 (0.2) | |

The archer's change is mostly time. He used to spend 7.5 percent of it on buff potions, now none, and fights instead.
Ranged-off's three values add up to 3.7 of the 6.7. The rest is the values acting together.

**The worst fights** (most chosen contact seconds):

- Ranged-off, small multilevel interior, 3 foes: 41 s of chosen contact, blade out 79 percent, takes 9.3 a second, deals 5. The oracle: blade
  45 percent, takes 0, deals 9.
- Ranged-off, same kind of place, 8 foes: blade out 77 percent, deals 8, the fight is lost. The oracle: blade 41 percent, deals 27, won.
- Archer, tall sloped interior, 3 foes on the healer: 30 s, blade out 53 percent, takes 7.4 a second. The oracle: blade 7 percent, takes 1.5.

A capable archer there keeps the bow out while a companion holds the foe, and draws the blade only when a foe is on them with no room.

## 4. `melee:0.67.w=0.5`

**It did not pass a search under today's rules.** It came from the 11-18 tuning, under the older score and simulator. The 11-25 round
searched the same knob again and got -0.02 (0.27), not accepted.

**The joint result does not hold up.**

| what the value adds, 15-cell mean | the round, 128 seeds | fresh seeds, 144 |
|---|---|---|
| `melee:0.67.w=0.5` | -0.087 (0.040) | **-0.043 (0.036)** |
| `melee:0.2.py0=0.5` | -0.023 (0.019) | **-0.082 (0.020)** |

- On fresh seeds the loss is half the size and inside noise. The round's half that was used for training showed -0.005, the other -0.170.
  A small real loss is still possible.
- The value next to it, `melee:0.2.py0` (line of sight), passed the round and is the one that is really harmful on fresh seeds. Nearly all
  of it is in the melee cell (-0.61).

- The rule tests 13 values in 3 configs at 2 standard errors each, with no correction. Playing it with 13 harmless values on the round's own
  seeds, it fails a table **28 percent** of the time.
- With the driver's own correction for many tests (`holm`), nothing in the round's leave-one-out list fails.

**Dropping it is safe but not enough by itself.** It removes the one leave-one-out failure. The contact failures are separate. Drop
`melee:0.2.py0` as well.

**The runner has no sound way to drop one value.** The leave-one-out check adds a failure and stops. The failing-cell list does not name the
value. `table.py remove` takes out a whole class file. A `--withhold` option exists only on the unmerged re-judge branch.

## 5. What to change

None of this changes the game DLL.

| # | change | where | size | needs |
|---|---|---|---|---|
| 1 | Correct the leave-one-out for the number of tests, then confirm a suspect value on fresh seeds before failing | `tune_driver.py:2157-2164`, reuse `holm()` | about 40 lines and a test | re-judge |
| 2 | Name the failing value. Drop a confirmed one, re-judge the smaller table once, record it. Must work with `--revalidate` | `tune_driver.py:2125-2190`, port `--withhold` from `rejudge/t1t2-1125` | about 80 lines and tests | re-judge |
| 3 | Remove one value from the live table | `live/table.py:333`, `live/run_round.py:189-193` | about 30 lines and a test | nothing |
| 4 | Do not reuse old card texts across binaries unless the card output is the same | `store.py:43`, a `card` witness level | about 15 lines and a test | re-judge |
| 5 | Give the persona screen enough seeds: 24, not 3 | `tune_driver.py:186` | one number and run time | re-judge |
| 6 | Lift the stale block on the base-off round | `rounds/base-off.json:8` | one line | nothing |
| 7 | Take the three ranged-off rows, `melee:0.67.w` and `melee:0.2.py0` out of the live table. Base-off searches ranged-off again | `table.py remove --file ranged-off`, and fix 3 for the melee values | commands | re-judge, then base-off |

Fixes 1 and 2 keep this from coming back. The smallest set that unblocks the chain is 3, 4, 6 and 7. Later, and not needed for
this: a sidestep for archers, with the Harbinger kite work. That one changes the game DLL and needs its own round.

**On 4.** Proven on a copy of the store: today's binary has the same behaviour id for archer as the round's, so the driver would serve the
old card texts. They have no chosen contact in them, and the band would vanish from the screen with no message. The six
class-on cells I checked still behave as in the round. The three classes-off cells do not. The classless flee change landed in between and is the likely reason.

**On 5 and 7.** Ranged-off persona, 3 seeds: 51.8 to 40.2, tolerance 21.9, passes. 24 seeds: 46.5 (2.5) to 32.6 (2.2), limit 10, **fails**. With his
three rows removed it is 48.8 to 47.9 and passes (16 seeds). Archer (87.4 to 91.6) and ranged with classes (100 to 100) pass at 24.
The screen was written as a loose check for searches that run no oracle. Where the joint has the shape gate, that gate should decide and the screen
should only report (`tune_driver.py:2168-2172`). This follows marth's ruling that the oracle beats card numbers.

**What can ship.** Nothing new. The table is the released one. A pass only records it and opens the chain: worth, then base-off and loot.

## Proven and inferred

Proven by measurement: the cause split, the oracle comparison, the single-value effects, the 28 percent, the card reuse fault, the persona
results at 24 seeds. Weak: the shape and gap change of ranged-off (11 pairs). Inferred: that a re-judge with fixes 1 to 7 passes. The whole joint was not run again.
Not measured: spot orders and kiting, since the round runs with move orders off.
