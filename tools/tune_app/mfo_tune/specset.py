"""Specialized vs generalized tuning sets (marth 2026-12-07: "Tooling switch, compare by hand").

A specialized round runs the driver with `--worlds <list>` into `<out>-spec-<list>` and leaves a manifest (MANIFEST) in the out dir. The manifest names the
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


def write_manifest(out, mode, lst, source_round, worlds):
    d = {"mode": mode, "list": lst if mode == SPECIALIZED else "", "source_round": source_round or "", "worlds": worlds, "written": time.strftime("%Y-%m-%d %H:%M:%S")}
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


def describe(m):
    if not m or m.get("mode") != SPECIALIZED:
        return "generalized"
    return "specialized for %s" % m.get("list", "?") + (" (vs %s)" % m["source_round"] if m.get("source_round") else "")


def deploy_refusal(m, target_list):
    """None when the set may go to a target marked `target_list` ('' = unmarked); else the reason. A generalized set (or no manifest) goes anywhere."""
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
    d[target] = {"run": run_name, "what": describe(m), "when": time.strftime("%Y-%m-%d %H:%M:%S")}
    os.makedirs(settings.CONF_DIR, exist_ok=True)
    tmp = _path() + ".tmp"
    with open(tmp, "w") as f:
        json.dump(d, f, indent=1)
    os.replace(tmp, _path())


def deployed_text():
    d = deployed()
    if not d:
        return "Deployed by this app: (nothing recorded)"
    return "Deployed by this app: " + "; ".join("%s = %s [%s, %s]" % (k, v.get("run"), v.get("what"), v.get("when")) for k, v in sorted(d.items()))
