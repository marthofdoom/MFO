#!/usr/bin/env python3
"""tools/iaus_sim/ship_config.py -- WHICH GAME THE DRIVERS PLAY: the one place that states a configuration's simulator switches and the ship
mode (--ship legacy | game | target). Plan: Docs/research/2026-12/sim-matches-game-plan.md 2.2, 3.6, 3.7 and trap T1. HOST-ONLY.

Readers: tune_driver.py, edge_search.py, proof.sh (it calls this file), tools/gpu/dense/rec.py (through tune_driver.sim_cmd and world_flags).
Never type a configuration's switches, or its NAME, anywhere else: train() is the arm a value is searched and confirmed in, gates() are the arms it may not lose in.

  ship_config.py --print-config <name> [--ship <mode>]   the switches of one configuration, on one line

  --ship legacy   g3 (trains), off, shipped: the lab before the ship table, byte for byte
  --ship game     shipped (trains: the game as it ships), target (a gate that may lose nothing: the roads that wait for their field test, on)
  --ship target   the same two games, target trains

TO ADD A CONFIGURATION: one line in LEGACY or SHIPPED below, and its part in ROLES.
"""
import argparse
import hashlib
import json
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "shipped"))
import ship_table  # noqa: E402

MODES = ("legacy", "game", "target")
# The lab of today. "shipped" is NOT what ships (bIausFillSwing and the four estimate fills ship ON since 11-17b): it stays as it was until slice SG-5.
LEGACY = {"g3": [], "off": ["--stealth", "off"], "shipped": ["--stealth", "off", "--no-fill-swing", "--no-estimates"]}
# Under --ship game | target a configuration IS a mode (the simulator takes the last --ship of its command line; a --ship-set stands on top of either).
SHIPPED = {"shipped": ["--ship", "game"], "target": ["--ship", "target"]}
# mode -> (the arm that trains, the arms a value may not lose in, the ONE of those that is confirmed on fresh seeds too). The training arm is the mode's own game,
# so every command that names no configuration (the gap, card, rating and floor runs) plays it.
ROLES = {"legacy": ("g3", ("off", "shipped"), "shipped"), "game": ("shipped", ("target",), "target"), "target": ("target", ("shipped",), "shipped")}

STATE = {"mode": "legacy", "set": "", "hash": "-", "off": [], "values": {}, "one": False}   # what this process plays; set once by use() / start(). off: the switches the simulator says are off. values: every switch as it says it. one: its game and its target are the same switches

# WEIGHTS THAT ONLY ONE ROAD OF THE GAME READS (plan 3.1, trap T10): with that switch off a search over them would fit noise. They are left out of every search, keep
# the value of the table the round starts from, and are listed as "not trained this round". A knob matches by its whole name or its dotted beginning.
# TO FREEZE KNOBS WITH A SWITCH: one row (switch, the reason printed, the knobs).
FROZEN = (("taunt", "taunt off", ("taunt", "family.taunt", "t.tauntCd", "block.guard_line", "guardLine.boost")),)   # the Taunt family with all it reads (survive, mortal, taunt_chance, taunted, self_hp, range), and BoostGuardLine


def use(mode="legacy", sets="", ship_hash="-", off=(), one=False, values=None):
    if mode not in MODES:
        raise SystemExit("--ship %s: %s" % (mode, " | ".join(MODES)))
    STATE.update(mode=mode, set=sets or "", hash=ship_hash, off=list(off), one=bool(one), values=dict(values or {}))


def is_on(switch):
    """Does the game this process plays have that switch on (as the simulator itself says, --print-shipped)?"""
    return switch not in STATE["off"]


# The foes' rules that read <list>.attacks.json (tools/iaus_sim/Load.h AttackBook::Open). TO ADD ONE: its switch here and there.
ATTACK_RULES = ("foeAttack", "foeAttackPick", "foeBash", "hitRule")


def _values(cfg):
    """The switches of the game this process plays, or of the arm `cfg` (`shipped+foeAttack=engine`)."""
    return dict(STATE["values"], **dict(x.split("=", 1) for x in (cfg or "").partition("+")[2].split(",") if "=" in x))


def attacks_schema(cfg=None):
    """The least attacksSchema the attack file must have: the hit rule reads the clips' movement (Load.h AttackBook asks the same)."""
    return 4 if _values(cfg).get("hitRule") == "engine" else 3


def reads_attacks(cfg=None):
    """Does the game this process plays (or the arm `cfg`, `shipped+foeAttack=engine`) read a list's attack file?"""
    v = _values(cfg)
    return any(v.get(r) == "engine" for r in ATTACK_RULES)


def frozen(knob):
    """Why this knob (a scalar's name, or family.consideration[.suffix]) is not trained, or ''."""
    for switch, why, names in FROZEN:
        if not is_on(switch) and any(knob == n or knob.startswith(n + ".") for n in names):
            return why
    return ""


def names(mode=None):
    """The configurations of the mode in force, the training arm first."""
    t, g, _ = ROLES[mode or STATE["mode"]]
    return (t,) + g


def train():
    """The configuration a value is searched, held out and confirmed in."""
    return ROLES[STATE["mode"]][0]


def gates():
    """The configurations a value may not lose in."""
    return ROLES[STATE["mode"]][1]


def pair():
    """(the training arm, the gate arm the fresh-seed confirm and the Knight floor read too)."""
    return ROLES[STATE["mode"]][0], ROLES[STATE["mode"]][2]


def config_flags(name, mode=None):
    """THE switches of a configuration (on top of the ship mode's). A target that is the game itself is the game's command, so it runs once (same_as)."""
    m = mode or STATE["mode"]
    name, _, extra = name.partition("+")   # with_set
    if extra:
        return config_flags(name, m) + ["--ship-set", extra]
    if name not in names(m):
        raise SystemExit("unknown configuration %r under --ship %s (%s)" % (name, m, ", ".join(names(m))))
    return list(LEGACY[name] if m == "legacy" else SHIPPED["shipped" if STATE["one"] else name])


def with_set(name, sets):
    """A configuration with one of the simulator's switches moved on top (`shipped+posture=off`): the name of a check's arm, never of a round's."""
    return "%s+%s" % (name, sets)


def same_as(name):
    """The first configuration with the same switches as `name` in the mode in force. Equal switches are ONE command: it is run once and filed
    under that name (the store key), and its result counts for every name."""
    name, plus, extra = name.partition("+")
    mine = config_flags(name)
    return next(n for n in names() if config_flags(n) == mine) + plus + extra


def shared_names():
    """{name: the configuration it is run and filed as} for the names that have no run of their own in this mode ({} in legacy)."""
    return {n: same_as(n) for n in names() if same_as(n) != n}


class Configs:
    """CONFIGS[name] / for name in CONFIGS, as the drivers read them: always config_flags' answer for the mode in force."""
    def __getitem__(self, name):
        return config_flags(name)

    def __iter__(self):
        return iter(names())

    def __len__(self):
        return len(names())


CONFIGS = Configs()


def ship_args():
    """The mode's own switches, ALWAYS said (never the binary's default): slice SG-5 flips that default."""
    return ["--ship", STATE["mode"]] + (["--ship-set", STATE["set"]] if STATE["set"] else [])


def identity():
    """The mode for a store key, a label or a resumed round: 'ship:<hash>:<mode>[<sets>]'."""
    return "ship:%s:%s%s" % (STATE["hash"], STATE["mode"], "[%s]" % STATE["set"] if STATE["set"] else "")


def config_ident(cfg):
    """The configuration's expanded switches for a store key (trap T2: the key otherwise holds only its NAME)."""
    return "cfg:" + hashlib.sha256(json.dumps(config_flags(cfg)).encode()).hexdigest()[:12]


def configs_hash():
    return hashlib.sha256(json.dumps([[n, config_flags(n)] for n in names()]).encode()).hexdigest()[:12]


def start(binary, mode, sets, accept=None, say=print, root=ship_table.ROOT):
    """The driver's start: the binary and the tree must agree on what the game ships, or nothing runs. Sets STATE. Returns the record for the
    summary {mode, set, hash, values, accepted, unmodelled}. accept: the hash of a binary to go on with although the tree has moved
    (a round begun before a merge): said, recorded, never silent."""
    fails = ship_table.check(root, binary)
    args = ["--ship", mode] + (["--ship-set", sets] if sets else [])
    use(mode, sets)
    try:
        got = ship_table.ask(binary, args)
    except ship_table.ShipError as e:
        raise SystemExit("the ship check: %s" % e)
    if fails:
        for f in fails:
            say("SHIP CHECK FAILED: %s" % f)
        if accept != got["hash"]:
            raise SystemExit("the simulator does not play the game this tree ships (%d failure(s), the first: %s). Fix the table (tools/iaus_sim/shipped/ship_rows.py), "
                             "run ship_table.py --write and build the simulator again. Only to go on with a round that began on this binary: --ship-accept %s (a run_round.py resume also needs --new-args); refused before any work"
                             % (len(fails), fails[0], got["hash"]))
        say("SHIP CHECK: going on with the binary's game %s (--ship-accept)" % accept)
    elif accept and accept != got["hash"]:
        raise SystemExit("--ship-accept %s: the binary's hash is %s; refused before any work" % (accept, got["hash"]))
    dead = [s for s, v in got["values"].items() if v == ship_table.UNPLAYABLE]
    if dead:
        raise SystemExit("--ship %s: the simulator cannot play %s yet; refused before any work" % (mode, ", ".join(dead)))
    one = False
    if mode != "legacy":   # the gate arm must be playable too, or the round would stop hours in
        try:
            other = ship_table.ask(binary, ["--ship", "target" if mode == "game" else "game"] + args[2:])["values"]
        except ship_table.ShipError as e:
            raise SystemExit("the ship check: %s" % e)
        dead = [s for s, v in other.items() if v == ship_table.UNPLAYABLE]
        if dead:
            raise SystemExit("the gate configuration `%s`: the simulator cannot play %s yet; refused before any work" % (pair()[1], ", ".join(dead)))
        one = other == got["values"]
    use(mode, sets, got["hash"], [s for s, v in got["values"].items() if v == "off"], one, got["values"])
    try:
        t = ship_table.Table(root)
        un = [{"key": x.key, "game": t.values.get(x.key), "note": x.note, "since": x.since} for x in t.unmodelled]
    except ship_table.ShipError:
        un = []
    rec = {"mode": mode, "set": sets or "", "hash": got["hash"], "values": got["values"], "accepted": fails, "unmodelled": un}
    if shared_names():   # ONLY then: two names, one game
        rec["same_run"] = shared_names()
    return rec


def same_game(old, new):
    """May a round in this folder go on? old = its summary's record (None: a round before the ship table = legacy). '' = yes, else why not."""
    old = old or {"mode": "legacy", "set": "", "hash": None}
    if (old["mode"], old["set"]) != (new["mode"], new["set"]):
        return "it was played under --ship %s%s, this command says --ship %s%s" % (old["mode"], old["set"] and " --ship-set " + old["set"], new["mode"], new["set"] and " --ship-set " + new["set"])
    if new["mode"] != "legacy" and old["hash"] != new["hash"]:
        return "the game's switches moved since (%s, now %s)" % (old["hash"], new["hash"])
    return ""


def summary_lines(rec):
    """The summary.md section of start()'s record: which game this round played, and what of the game the simulator does not model."""
    if not rec:
        return []
    L = ["## The game this round played", "", "`--ship %s`%s, hash `%s`: %s" % (rec["mode"], rec["set"] and " `--ship-set %s`" % rec["set"], rec["hash"], ", ".join("%s %s" % kv for kv in sorted(rec["values"].items()))), ""]
    if rec["mode"] != "legacy":
        L += ["Configurations: `%s` trains and is confirmed; `%s` may lose nothing. The rule text below was written for the older names: read its default roads (g3) as `%s`, its off / as shipped as `%s`."
              % (ROLES[rec["mode"]][0], ROLES[rec["mode"]][2], ROLES[rec["mode"]][0], ROLES[rec["mode"]][2]), ""]
    if rec.get("same_run"):
        L += ["Configurations that are the same command in this mode run ONCE and the result counts for each name; the store keys carry the first name: %s."
              % ", ".join("`%s` is `%s`" % kv for kv in sorted(rec["same_run"].items())), ""]
    if rec["accepted"]:
        L += ["**The tree had moved from this binary's game when the round ran (--ship-accept):**", ""] + ["- %s" % f for f in rec["accepted"]] + [""]
    if rec["unmodelled"]:
        L += ["Fight switches of the game with no switch in the simulator (tools/iaus_sim/shipped/ship_rows.py):", ""] + ["- `%s` (the game: %s): %s" % (x["key"], x["game"], x["note"]) for x in rec["unmodelled"]] + [""]
    return L


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--print-config", required=True, choices=sorted(set(LEGACY) | set(SHIPPED)))
    ap.add_argument("--ship", default="legacy", choices=MODES)
    a = ap.parse_args()
    f = config_flags(a.print_config, a.ship)
    print(" ".join(f if f[:1] == ["--ship"] else ["--ship", a.ship] + f))
    return 0


if __name__ == "__main__":
    sys.exit(main())
