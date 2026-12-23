# tools/list_balance

Reads an installed list's winning records into test input for the combat simulator (`tools/iaus_sim`). Read only on the list.
Nothing in `native/` reads these files, and they are never committed. How each file is made is in the head of its script.

| File | Written by | What it holds | To extend |
|---|---|---|---|
| `<World>.gear.json` | `compile_world.py`, from the `gear` rows of `extract_world.py` | per gear slot (0 head, 1 body, 2 hands, 3 feet, 4 ring, 5 amulet, 6 shield) the pieces a leveled list reaches, each with the level it opens at (`level`) and the leveled lists' own (`listLevel`), rating, type, weight, value, biped slots, gem host and effects (`fx`); pieces another beats or equals on every field are left out | a field: `extract_world.py` (`gear.append`), then `gear_table` AND `gear_beats` in `compile_world.py`. A slot: `GEAR_SLOTS`. An effect kind: `AV_KIND` (or `fortifies`) |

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

Test: `python3 tools/list_balance/test_gear.py` (made-up records, no list needed).
