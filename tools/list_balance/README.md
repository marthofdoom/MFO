# tools/list_balance

Reads an installed list's winning records into test input for the combat simulator (`tools/iaus_sim`). Read only on the list.
Nothing in `native/` reads these files, and they are never committed. How each file is made is in the head of its script.

| File | Written by | What it holds | To extend |
|---|---|---|---|
| `<World>.gear.json` | `compile_world.py`, from the `gear` rows of `extract_world.py` | per gear slot (0 head, 1 body, 2 hands, 3 feet, 4 ring, 5 amulet, 6 shield) the pieces a leveled list reaches, each with the level it opens at (`level`) and the leveled lists' own (`listLevel`), rating, type, weight, value, biped slots, gem host and effects (`fx`); and what the pieces of the foes do; pieces another beats or equals on every field are left out | a field: `extract_world.py` (`gear.append`), then `gear_table` AND `gear_beats` in `compile_world.py`. A slot: `GEAR_SLOTS`. An effect kind: `AV_KIND` (or `fortifies`) |
| `<World>.attacks.json` | `extract_attacks.py` (the plugins and the two animation text files) | per race and pair of hands: each attack's event, flags, chance, damage mult, stagger, strike angle, recovery, stamina mult, hit time, time until the next, attack angle, the end of the window and the stop, and how far the clip carries him until the hit, forward and to his right (which clip, and what cannot be told: the head of the script); the same for the actors whose own records differ from their race's | a field: the row in `extract_attacks.py` AND `AttackBook::For` in `tools/iaus_sim/Load.h` |

Notes on `gear.json`:
- `listLevel` is the lowest entry level on any way into the piece. Chance none, list globals and "highest level only" are not read.
- `level` is a MODEL, not a game fact, because a de-levelled list hands nearly everything out through level 1 entries:
  `max(listLevel, 1 + 49 x highest rank)` over the piece's gold value (among its slot and armor type) and each effect's magnitude
  (among the same kind in its slot), ranked 0 to 1 over all reached pieces before pruning. Ties share a rank, a group with one number
  ranks 0, drains are not ranked. A rated piece worth no gold is ranked by its rating instead of its price. The numbers are `GEAR_LEVEL` in `compile_world.py`, the rule is `set_levels`.
- `fx` school kinds: the record's school field is not read (`fortifies`), because plain health or resist enchantment effects can carry
  one (nearly all on the vanilla records, rarely on the other lists read so far). Native `EffectBoostSchool` reads it only where the
  effect has no primary actor value.
- `Other` and conditioned (`cond`) effects have no known direction: pruning only drops a piece for one that holds the same amount.
- A piece can have more than 8 effects.
- A rating far outside its slot and armor type (`GEAR_OUTLIER`: above 2 x the group's 95th percentile, groups of 20 or more) is left out and printed (`outliers`).

Schema 2 adds what the simulator needs to play the effects (`GEAR_SCHEMA`; the simulator refuses an older file):
- `av`: effect id -> `[archetype, actor value, second actor value]`. A `SkillFortify` row does not say which of a skill's three values it raises, this does.
- `readers`: every perk entry that reads a skill's Modifier (96 to 113) or PowerModifier (135 to 152) value (`reader_rows`): the entry point, the skill or
  school it holds for (`on`), `per` (times 1 + value x per) or `times`, the value range (`lo`, `hi`), and `partial` when it asks for more than the row says.
- `followerReads`: the readers a follower carries. MODEL: a perk at least half (`FOLLOWER_HOLDS`) of the list's NPC records with a playable race hold.
- `worn` and `summonWorn`: per actor of the world file's `specs` / `summonSpecs` that wears something enchanted: its place and name there, the effects, and the
  readers its own perks hold. Actors alike in every number of the world file share one row, the first one's (counted in the output).

Test: `python3 tools/list_balance/test_gear.py` (made-up records, no list needed).
