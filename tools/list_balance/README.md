# tools/list_balance

Reads an installed list's winning records into test input for the combat simulator (`tools/iaus_sim`). Read only on the list.
Nothing in `native/` reads these files, and they are never committed. How each file is made is in the head of its script.

| File | Written by | What it holds | To extend |
|---|---|---|---|
| `<World>.gear.json` | `compile_world.py`, from the `gear` rows of `extract_world.py` | per gear slot (0 head, 1 body, 2 hands, 3 feet, 4 ring, 5 amulet, 6 shield) the pieces a leveled list reaches, each with the level it opens at, rating, type, weight, value, biped slots, gem host and effects (`fx`); pieces another beats or equals on every field are left out | a field: `extract_world.py` (`gear.append`), then `gear_table` AND `gear_beats` in `compile_world.py`. A slot: `GEAR_SLOTS`. An effect kind: `AV_KIND` (or `fortifies`) |

Notes on `gear.json`:
- `level` is the lowest entry level on any way into the piece. Chance none, list globals and "highest level only" are not read, and a
  unique handed out through a level 1 list counts as level 1.
- `fx` school kinds differ from native on purpose: the record's school field is not read (`fortifies`). Native `EffectBoostSchool`
  reads it, and enchantment effects such as plain health or resists carry one.
- `Other` and conditioned (`cond`) effects have no known direction: pruning only drops a piece for one that holds the same amount.
- A piece can have more than 8 effects.

Test: `python3 tools/list_balance/test_gear.py` (made-up records, no list needed).
