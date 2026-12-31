"""A finished round's result, per line: the verdict, what he does differently (sentences from the round's own numbers) and the two buttons.
"Use this version" is the live table's own road: run_round.round_delta (the gates), then table.apply. WHAT GOES IN TOGETHER is bundle(), the one
place: a line's values alone, or the round's whole delta when it moves values the other lines were tested with. Undo takes the newest use back."""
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
        specs += [x for x in str((st.get("joint") or {}).get("sets") or "").split(",") if x and x not in specs]   # the shared values it graded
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
    for row in (st.get("worth") or {}).get("rows", []):
        if "shipped" in row and row.get("knob"):
            old[row["knob"]] = row["shipped"]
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
        c = names.CONS[int(i)] if i.isdigit() else names.cons_token(i)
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
        name = getattr(profile, "potion_rules", {}).get(knob[len("worth."):])
        if not name:
            return "A rule for how much a potion is worth changes%s." % nums
        return "Potion rule changed: %s%s%s." % (name[0].lower(), name[1:], nums)
    if knob.startswith("gear."):
        return "How much one kind of gear bonus counts changes%s. Your game gets it with its next version." % nums
    return "One finer setting of his timing changes%s." % nums


USED = "Saved as the version to use. Your game gets it when you copy the tuning files to it (Expert tools)."


class PartlyDone(Exception):
    """Something WAS saved, and something after it failed: never to be reported as "nothing was changed"."""


class Result:
    def __init__(self, fid, verdict, headline, why, changes, can_use, delta=(), lines=(), together=(), passed=False):
        self.id, self.verdict, self.headline, self.why, self.changes, self.can_use, self.delta = fid, verdict, headline, why, changes, can_use, list(delta)
        self.lines = list(lines) or [fid]       # the lines one decision here settles
        self.together = list(together)          # more than this line's own values go in: whose (empty = this line alone)
        self.passed = passed                    # the round's checks passed (only then does keeping the old one count as tuned)


def bundle(profile, lt, delta, fid):
    """The values that go in together with this line's. The T1 class rows are the companions in every other class's fights and the base of their
    search, and the shared values are in everybody's: a delta holding one of them was tested as a whole and goes in as a whole."""
    f = lambda x: lt.file_of(x.split("=", 1)[0])
    moves_others = set(profile.class_round_base) | {"shared"}
    if any(f(x) in moves_others for x in delta):
        return list(delta)
    return [x for x in delta if f(x) == fid]


def _names(profile, s, ids):
    by = {x.id: x.name for x in profile.followers(s)}
    return ", ".join(by.get(i, i) for i in ids)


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
    need = (S.get("ship") or {}).get("needs_joint_rerun")
    if refused and need and verdict == "PASS":   # MFO-B1255: a later check refused a round whose joint passed, with or without a value of this line
        return Result(fid, "blocked", "Did not pass the checks",
                      "The round did not pass its final checks, so none of it can be used. Keep the old one. The reason: %s" % need, changes, False)
    rejected = rr.loot_rejected(S)
    if rejected and not verdict.upper().startswith("FAIL") and (refused or fid == "looting"):   # MFO-B1272 (also when the round's combat values ship)
        return Result(fid, "blocked", "Did not pass the checks",
                      "The looting table did not pass its final checks, so nothing of it can be used. Keep the old one. The reason: %s" % rejected, changes, False)
    # a failed joint ships nothing (summary ship.table is empty); a refusal of round_delta is the same news
    if refused or verdict.upper().startswith("FAIL"):
        if not specs:
            return Result(fid, "same", "No clear change", "The round found nothing that does better. Keep the old one.", [], False)
        fails = verdict.split(":", 1)[-1].strip().split("; ")
        if fid in (joint.get("failing_cells") or []) or any(x.startswith(fid + "/") for x in fails):
            return Result(fid, "worse", "Worse", "Loses more of the practice fights than before. Keep the old one.", changes, False)
        return Result(fid, "blocked", "Did not pass the checks",
                      "The round as a whole failed its final checks, so none of it can be used. Keep the old one.", changes, False)
    lines = list(man.get("ships") or [fid])
    if rejected:    # a decision on another line never counts for the looting line of a rejected table
        lines = [x for x in lines if x != "looting"]
    mine = bundle(profile, lt, delta, fid)
    # tested together with other lines: one decision settles all of them
    grouped = len(lines) > 1 and any(lt.file_of(x.split("=", 1)[0]) in set(profile.class_round_base) | {"shared"} for x in mine)
    if not mine:
        return Result(fid, "same", "No clear change", "The new version and the old one do about equally well. Keeping the old one is the safe choice.",
                      [], False, passed=True)
    cells = (((S.get("stages") or {}).get("joint") or {}).get("cells")) or {}
    cell = cells.get(fid + "/shipped") or cells.get(fid + "/g3")   # the name of the configuration a round judges by (--ship game, legacy)
    if cell and cell[0] > 2 * cell[1]:
        head, why = "Better", "Does better in the practice fights, by more than chance would give."
    else:
        head, why = "Passed", "As good or a little better: it passed the checks in the practice fights."
    files = list(dict.fromkeys(lt.file_of(x.split("=", 1)[0]) for x in mine))
    changes, together = [], []
    for x in mine:
        t = sentence(profile, names, x, old.get(x.split("=", 1)[0]))
        changes.append("%s: %s" % (_names(profile, s, [lt.file_of(x.split("=", 1)[0])]), t) if grouped else t)
    if grouped:
        together = files
        why += (" These were tested together, so they go in together: %s." if len(files) > 1
                else " This was tested together with a change to %s, which goes in with it.") % _names(profile, s, files)
    kw = dict(delta=mine, lines=lines if grouped else [fid], together=together, passed=True)
    if _stale(lt, profile.live_table(s), S, os.path.basename(round_dir)):
        return Result(fid, "better", head, "Another result went into use after this round was measured, so it cannot be used now. Tune again.",
                      changes, False, **kw)
    return Result(fid, "better", head, why, changes, True, **kw)


def decide(round_dir, fid, what):
    d = prio.read_json(round_dir, "decided.json")
    d[fid] = what
    _write_decided(round_dir, d)


def _write_decided(round_dir, d):
    p = os.path.join(round_dir, "decided.json")
    with open(p + ".tmp", "w") as f:
        json.dump(d, f, indent=1)
    os.replace(p + ".tmp", p)


def use(profile, s, round_dir, fid, names):
    """Put this line's version (bundle()) into the live table and its tuning files. -> the count of values. Raises ValueError with a plain
    reason, nothing written then; PartlyDone when the table was saved and something after it failed."""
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
    saved = None
    try:
        base = lt.sha(lt.load(table))      # _stale() has just allowed this: the round's base, or it plus this round's own lines
        lt.apply(table, man["name"], "app@%s#%s" % (name, "all" if r.together else fid), r.delta, base, ev, oracle_gap=rr.round_record(S, r.delta),
                 dest=lt.default_dest(table))
    except lt.FilesNotWritten as e:      # the table IS saved (table.py _commit)
        saved = "The result is saved, but its files could not be written: %s. Expert tools, or table.py write, writes them again." % e
    except (lt.Refused, RuntimeError) as e:
        raise ValueError(str(e))
    try:
        for i in r.lines:
            decide(round_dir, i, "use")
    except OSError as e:
        saved = saved or "The result is saved, but the round could not be marked as decided: %s" % e
    if saved:
        raise PartlyDone(saved)
    return len(r.delta)


def keep(profile, s, round_dir, fid, names):
    """Keep the old version. A passed round that found no change is also recorded in the table's history (an empty apply): a later round that
    needs this one (the looting round needs "worth") then knows it ran."""
    r = read(profile, s, round_dir, fid, names)
    for i in r.lines:
        decide(round_dir, i, {"what": "keep", "verdict": r.verdict, "passed": r.passed})
    if not r.passed or r.delta:
        return
    lt = _mod(profile, s, "table")
    S = runreader.read_json(os.path.join(round_dir, "summary.json"))
    man = prio.read_json(round_dir, "manifest.json")
    table = profile.live_table(s)
    try:
        t = lt.load(table)
        if (S.get("config") or {}).get("smoke") or man["name"] in lt.ran_rounds(t) or lt.sha(t) != (S.get("live") or {}).get("sha"):
            return
        lt.apply(table, man["name"], "app@%s#%s" % (os.path.basename(round_dir), fid), [], lt.sha(t), {"out": round_dir, "verdict": "no change, kept"})
    except lt.Refused as e:
        raise ValueError(str(e))


def last_use(profile, s):
    """What Undo would take back: the table's newest entry when this window's "Use this version" made it. None otherwise."""
    lt = _mod(profile, s, "table")
    try:
        h = lt.load(profile.live_table(s))["history"][-1]
        if not str(h.get("id", "")).startswith("app@") or not h.get("replaced"):
            return None
        files = list(dict.fromkeys(lt.file_of(x["knob"]) for x in h["replaced"]))
    except (lt.Refused, IndexError, KeyError):
        return None
    n = len(h["replaced"])
    return {"id": h["id"], "out": (h.get("evidence") or {}).get("out"),
            "text": "Undo takes back the last use: %s (%d value%s)." % (_names(profile, s, files), n, "" if n == 1 else "s")}


def undo(profile, s, last):
    """table.py drop of that entry, and its result waits for a decision again."""
    lt = _mod(profile, s, "table")
    table = profile.live_table(s)
    saved = None
    try:
        lt.drop(table, last["id"], dest=lt.default_dest(table))
    except lt.FilesNotWritten as e:
        saved = "The last use is taken back, but the files could not be written: %s. Expert tools, or table.py write, writes them again." % e
    except (lt.Refused, RuntimeError) as e:
        raise ValueError(str(e))
    out, rid = last["out"], last["id"].rsplit("#", 1)[-1]
    if out and os.path.isdir(out):
        d = prio.read_json(out, "decided.json")
        for k in [k for k, v in d.items() if (v == "use" if rid == "all" else k == rid)]:
            del d[k]
        _write_decided(out, d)
    if saved:
        raise PartlyDone(saved)
