"""A finished round's result, per line: the verdict, what he does differently (sentences from the round's own numbers) and the two buttons.
"Use it in the game" is the live table's own road: run_round.round_delta (the gates), then table.apply with this line's values only."""
import json
import os

from . import prio, runreader


def _mod(profile, s, name):
    import sys
    live = profile.live_dir(s)
    if live not in sys.path:
        sys.path.insert(0, live)
    return prio._load_path(os.path.join(live, name + ".py"), "mfo_live_" + name)


def _specs_of(S, lt, fid):
    """Every value the round held for this line, shipped or not (for the sentences of a result that did not pass)."""
    st = S.get("stages") or {}
    specs = list((S.get("ship") or {}).get("table") or []) + list((S.get("ship") or {}).get("sets") or [])
    if not specs:
        specs = list((st.get("joint") or {}).get("table") or [])
        for c in (st.get("classes") or {}).values():
            specs += [x for x in c.get("kept", []) if x not in specs]
        specs += list((st.get("loot") or {}).get("kept") or [])
    out = []
    for x in specs:
        try:
            if lt.file_of(x.split("=", 1)[0]) == fid and x not in out:
                out.append(x)
        except lt.Refused:
            pass
    return out


def _old_values(S):
    old = {}
    st = S.get("stages") or {}
    for cls, c in (st.get("classes") or {}).items():
        for row in c.get("rows", []):
            if "shared" in row and row.get("knob"):
                old["%s:%s" % (cls, row["knob"])] = row["shared"]
    return old


def _how_much(old, new):
    if not old:
        return ""
    ratio = new / old if old > 0 else 0
    return " a lot" if ratio >= 1.8 or (0 < ratio <= 0.55) else " a little" if 0.85 <= ratio <= 1.18 else ""


def sentence(profile, names, spec, old=None):
    """One plain sentence for one changed value. old: the value the round started from (None = not recorded)."""
    knob, value = spec.split("=", 1)
    new = float(value)
    path = knob.split(":", 1)[-1].split(".")
    was = None if old is None else float(old)

    def act(i):
        f = names.FAMILIES[int(i)] if i.isdigit() else i
        return profile.acts.get(f, f.replace("_", " "))

    def reason(i):
        c = names.CONS[int(i)] if i.isdigit() else i
        return profile.reasons.get(c, c.replace("_", " "))

    nums = "" if was is None else " (%g to %g)" % (was, new)
    try:
        if path[0] == "family":
            base = 1.0 if was is None else was
            return "He %s %s%s readily%s." % (act(path[1]), _how_much(base, new).strip() + " " if was is not None and _how_much(base, new) else "",
                                              "more" if new > base else "less", nums)
        if len(path) == 3 and path[0] != "scalar":
            if path[2] == "w" and was is not None:
                return "When he decides whether he %s, %s counts for %s%s." % (act(path[0]), reason(path[1]), "more" if new > was else "less", nums)
            return "He judges differently when he %s, going by %s%s." % (act(path[0]), reason(path[1]), nums)
        if path[0] == "equip":
            return "He changes when he swaps weapons%s." % nums
    except (IndexError, ValueError):
        pass
    if knob.startswith("loot."):
        return "A looting choice changes%s." % nums
    if knob.startswith("worth."):
        return "What potions and gear are worth to him changes%s." % nums
    return "One finer setting of his timing changes%s." % nums


class Result:
    def __init__(self, fid, verdict, headline, why, changes, can_use, delta=()):
        self.id, self.verdict, self.headline, self.why, self.changes, self.can_use, self.delta = fid, verdict, headline, why, changes, can_use, list(delta)


def _stale(lt, table_path, S, round_name):
    """True when the table moved since the round measured, by anything but this round's own other lines."""
    base = (S.get("live") or {}).get("sha")
    try:
        t = lt.load(table_path)
    except lt.Refused:
        return True
    if lt.sha(t) == base:
        return False
    hist = t.get("history", [])
    after = [i for i, h in enumerate(hist) if h.get("base") == base and str(h.get("id", "")).startswith("app@%s#" % round_name)]
    return not after or any(not str(h.get("id", "")).startswith("app@%s#" % round_name) for h in hist[after[0]:])


def read(profile, s, round_dir, fid, names):
    lt, rr = _mod(profile, s, "table"), _mod(profile, s, "run_round")
    S = runreader.read_json(os.path.join(round_dir, "summary.json"))
    man = prio.read_json(round_dir, "manifest.json")
    if not isinstance(S, dict) or not man:
        return Result(fid, "blocked", "No result to read", "The round left no summary. Keep the old one.", [], False)
    old = _old_values(S)
    specs = _specs_of(S, lt, fid)
    changes = [sentence(profile, names, x, old.get(x.split("=", 1)[0])) for x in specs]
    joint = (S.get("stages") or {}).get("joint") or {}
    verdict = str(joint.get("verdict", ""))
    try:
        delta, _ = rr.round_delta(S, man, lt)
        refused = False
    except rr.Refused:
        delta, refused = [], True
    # a failed joint ships nothing (summary ship.table is empty); a refusal of round_delta is the same news
    if refused or verdict.upper().startswith("FAIL"):
        if not specs:
            return Result(fid, "same", "No clear change", "The round found nothing that does better. Keep the old one.", [], False)
        if fid in (joint.get("failing_cells") or []) or "value %s:" % fid in verdict:
            return Result(fid, "worse", "Worse", "Loses more of the practice fights than before. Keep the old one.", changes, False)
        return Result(fid, "blocked", "Did not pass the checks",
                      "The round as a whole failed its final checks, so none of it can be used. Keep the old one.", changes, False)
    mine = [x for x in delta if lt.file_of(x.split("=", 1)[0]) == fid]
    if not mine:
        return Result(fid, "same", "No clear change", "The new version and the old one do about equally well. Keeping the old one is the safe choice.",
                      [], False)
    cell = ((((S.get("stages") or {}).get("joint") or {}).get("cells")) or {}).get(fid + "/g3")
    if cell and cell[0] > 2 * cell[1]:
        why = "Does better in the practice fights, by more than chance would give."
    else:
        why = "Passed the checks: it does at least as well in the practice fights as before."
    changes = [sentence(profile, names, x, old.get(x.split("=", 1)[0])) for x in mine]
    if _stale(lt, profile.live_table(s), S, os.path.basename(round_dir)):
        return Result(fid, "better", "Better", "Another result went into the game after this round was measured, so it cannot be used now. Tune again.",
                      changes, False, mine)
    return Result(fid, "better", "Better", why, changes, True, mine)


def decide(round_dir, fid, what):
    p = os.path.join(round_dir, "decided.json")
    d = prio.read_json(round_dir, "decided.json")
    d[fid] = what
    with open(p + ".tmp", "w") as f:
        json.dump(d, f, indent=1)
    os.replace(p + ".tmp", p)


def use(profile, s, round_dir, fid, names):
    """Put this line's values into the live table (and its game files). -> the count of values. Raises ValueError with a plain reason; nothing
    is written then."""
    r = read(profile, s, round_dir, fid, names)
    if not r.can_use:
        raise ValueError(r.why)
    lt, rr = _mod(profile, s, "table"), _mod(profile, s, "run_round")
    with open(os.path.join(round_dir, "summary.json"), "rb") as f:
        raw = f.read()
    S = json.loads(raw)
    man = prio.read_json(round_dir, "manifest.json")
    if (S.get("config") or {}).get("smoke"):
        raise ValueError("This was a quick trial. Its numbers are not results.")
    if any(":" in x for x in r.delta) or (S.get("stages") or {}).get("classes"):   # gen_class_files' refusals stand, as in run_round.ship_round
        G = _mod(profile, s, "gen_class_files")
        try:
            G.plan(round_dir)
        except G.Refused as e:
            raise ValueError("The round's own checks refuse it: %s" % e)
    import hashlib
    table = profile.live_table(s)
    name = os.path.basename(round_dir)
    ev = {"summary": os.path.join(round_dir, "summary.json"), "summary_sha256_16": hashlib.sha256(raw).hexdigest()[:16], "out": round_dir,
          "bin_sha": (S.get("config") or {}).get("bin_sha"), "verdict": "used from the tune app"}
    try:
        base = lt.sha(lt.load(table))      # _stale() has just allowed this: the round's base, or it plus this round's own lines
        lt.apply(table, man["name"], "app@%s#%s" % (name, fid), r.delta, base, ev, oracle_gap=rr.round_record(S, r.delta), dest=lt.default_dest(table))
    except (lt.Refused, lt.FilesNotWritten) as e:
        raise ValueError(str(e))
    decide(round_dir, fid, "use")
    return len(r.delta)
