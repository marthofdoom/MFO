"""Specialized vs generalized tuning sets (marth 2026-12-07: "Tooling switch, compare by hand").

A "specialized" round runs the driver with `--worlds <list> --train-world <list>` (train-world plan S1: every value trained and gated on the list) into
`<out>-spec-<list>` and leaves a manifest (MANIFEST) in the out dir. A round of the older kind (`--worlds <list>` without --train-world) was only
LIST-SCORED (LIST_SCORED_NOTE); which kind a run was is read from its summary.json config.train_world, never from the manifest. The manifest names the
mode, the list the user picked and the generalized round it is compared against. A specialized set may only be deployed to a target the user marked as
that list (Settings: lorerim_list / deck_list). Nothing here knows any list's data: a list is only a name the user picked from the Worlds checklist.
Which set sits where is remembered in DEPLOYED (settings dir), never in the game's MFO_Tuning dir (a loader glob must not see it)."""
import json
import os
import time

from . import settings

MANIFEST = "spec-manifest.json"
GENERALIZED, SPECIALIZED = "generalized", "specialized"


def list_choices(worlds):
    """The lists a specialized round can be for: the Worlds checklist's entries minus the built-in fixture world."""
    return [w for w in worlds if w != "builtin"]


def spec_out(out, lst):
    """`<out>-spec-<list>` (out without a trailing slash)."""
    return out.rstrip("/") + "-spec-" + lst


def worlds_for(mode, lst, with_builtin=False):
    """The --worlds value of a specialized round ([] = the driver's default, i.e. generalized). Builtin is kept only on request."""
    if mode != SPECIALIZED or not lst:
        return []
    return (["builtin"] if with_builtin else []) + [lst]


def write_manifest(out, mode, lst, source_round, worlds, train_world=""):
    """train_world: the --train-world the launch passed ('' = none: a generalized round, or a list-scored one of the older kind)."""
    trained = mode == SPECIALIZED and train_world == lst
    d = {"mode": mode, "list": lst if mode == SPECIALIZED else "", "source_round": source_round or "", "worlds": worlds,
         "note": (TRAINED_NOTE if trained else LIST_SCORED_NOTE) if mode == SPECIALIZED else "", "written": time.strftime("%Y-%m-%d %H:%M:%S")}
    if trained:
        d["train_world"] = train_world
    os.makedirs(out, exist_ok=True)
    tmp = os.path.join(out, MANIFEST + ".tmp")
    with open(tmp, "w") as f:
        json.dump(d, f, indent=1)
    os.replace(tmp, os.path.join(out, MANIFEST))
    return d


def read_manifest(d):
    """-> the manifest dict, or None when the dir has none (a round from before this tool is generalized)."""
    try:
        with open(os.path.join(d, MANIFEST)) as f:
            m = json.load(f)
        return m if isinstance(m, dict) and m.get("mode") in (GENERALIZED, SPECIALIZED) else None
    except (OSError, ValueError):
        return None


TRAINED_NOTE = ("list-trained (--train-world): every value is trained and gated on the list, on its own places and potion table; the card and potion "
                "limits gate on the list, the built-in reading is reported. Not specialized yet: the logistics and loot stages (train-world plan S4). "
                "Ship it on the list only after it beats the generalized table there (README, compare).")
LIST_SCORED_NOTE = ("list-scored, trained on the built-in world: a round without --train-world. The follow, gap and spells stages are scored on the "
                    "list; the class, edge, joint, worth, globals and consts values were trained and gated on the built-in world, and the list only "
                    "vetoed them through the cross-world and Knight-floor checks.")


def summary_worlds(s):
    """The worlds a run really ran, from its summary.json config (the driver's own truth), or None when absent."""
    w = ((s or {}).get("config") or {}).get("worlds")
    return [x for x in w if isinstance(x, str)] if isinstance(w, list) else None


def summary_train_world(s):
    """The run's train world, from its summary.json config (train-world plan S1): config.train_world, 'builtin' when a config has none (every
    round before S1, and every generalized one), None when the summary has no config."""
    c = (s or {}).get("config")
    if not isinstance(c, dict):
        return None
    t = c.get("train_world")
    return t if isinstance(t, str) and t else "builtin"


def resolve(m, worlds, train_world=None):
    """The manifest to trust for a run: cross-checks the manifest's mode label against summary.json config.worlds (`worlds`, or None if unknown).
    A single non-builtin world is a round for that list even if the manifest says generalized (list-trained or list-scored: train_world below). A manifest list that differs from the
    worlds, or a specialized manifest on a multi-list run, gets a "conflict" the deploy guard refuses on. No manifest and no worlds = unknown.
    train_world (summary_train_world): the result carries it as "train_world", from the summary ONLY (a manifest's own record is dropped), so
    describe() calls a set list-trained only when the driver itself says so. A summary trained on a list other than the resolved one is a conflict."""
    lists = list_choices(worlds) if worlds is not None else None
    if lists is None:
        r = dict(m) if m else {"mode": "unknown"}
        r.pop("train_world", None)
        if train_world:
            r["train_world"] = train_world
        return r
    if m and m.get("mode") == SPECIALIZED:
        r = dict(m)
        if lists != [m.get("list")]:
            r["conflict"] = "the manifest says specialized for %s but the run's summary.json worlds are %s" % (m.get("list"), ", ".join(worlds) or "(none)")
    else:
        r = dict(m) if m else {"mode": GENERALIZED, "list": "", "source_round": "", "derived": True}
        if len(lists) == 1:
            r["mode"], r["list"] = SPECIALIZED, lists[0]
            r["derived"] = True
    r.pop("train_world", None)
    if train_world:
        r["train_world"] = train_world
        if train_world != "builtin" and not r.get("conflict") and (r.get("mode") != SPECIALIZED or r.get("list") != train_world):
            r["conflict"] = "the run's summary.json says it was trained on %s, but the set resolves to %s" % (train_world, describe(r))
    return r


def describe(m):
    if not m or m.get("mode") not in (GENERALIZED, SPECIALIZED):
        return "unknown (not generated from a run here, or no manifest)"
    if m.get("conflict"):
        return "CONFLICT (%s)" % m["conflict"]
    if m.get("mode") != SPECIALIZED:
        return "generalized"
    vs = " (vs %s)" % m["source_round"] if m.get("source_round") else ""
    if m.get("train_world") and m.get("train_world") == m.get("list"):   # the driver's own record (summary.json config.train_world)
        return "specialized for %s (list-trained)" % m["list"] + vs
    return "list-scored for %s (follow, gap, spells), trained on the built-in world" % m.get("list", "?") + vs


def deploy_refusal(m, target_list):
    """None when the set may go to a target marked `target_list` ('' = unmarked); else the reason. A generalized or unknown set goes anywhere
    (unknown is labelled so in deployed.json); a conflicting set never does."""
    if m and m.get("conflict"):
        return "Refused: %s. Fix the manifest or the run before deploying." % m["conflict"]
    if not m or m.get("mode") != SPECIALIZED:
        return None
    if not target_list:
        return "This set is specialized for %s, but the target is not marked as a list (Settings)." % m.get("list")
    if target_list != m.get("list"):
        return "This set is specialized for %s; the target is marked %s." % (m.get("list"), target_list)
    return None


def _path():
    return os.path.join(settings.CONF_DIR, "deployed.json")


def deployed():
    try:
        with open(_path()) as f:
            d = json.load(f)
        return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def record_deploy(target, run_name, m):
    """target: 'LoreRim' | 'Deck'. Remembers what was last written there."""
    d = deployed()
    d[target] = {"run": run_name, "what": describe(m), "mode": (m or {}).get("mode", "unknown"), "list": (m or {}).get("list", ""), "when": time.strftime("%Y-%m-%d %H:%M:%S")}
    if (m or {}).get("train_world"):
        d[target]["train_world"] = m["train_world"]   # what the run's summary.json said (resolve): a set loaded back keeps its label
    os.makedirs(settings.CONF_DIR, exist_ok=True)
    tmp = _path() + ".tmp"
    with open(tmp, "w") as f:
        json.dump(d, f, indent=1)
    os.replace(tmp, _path())


def manifest_from_deployed(target):
    """The manifest a set loaded back from `target` ('LoreRim' | 'Deck') carries: what deployed.json last recorded there, else unknown."""
    e = deployed().get(target)
    if isinstance(e, dict) and e.get("mode") in (GENERALIZED, SPECIALIZED):
        r = {"mode": e["mode"], "list": e.get("list", ""), "source_round": e.get("run", "")}
        if e.get("train_world"):
            r["train_world"] = e["train_world"]
        return r
    return {"mode": "unknown"}


def deployed_text():
    d = deployed()
    if not d:
        return "Deployed by this app: (nothing recorded)"
    return "Deployed by this app: " + "; ".join("%s = %s [%s, %s]" % (k, v.get("run"), v.get("what"), v.get("when")) for k, v in sorted(d.items()))
