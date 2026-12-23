"""Readers for a tune_driver --out directory: progress.log, phases.txt, summary.json, gap-run.json. Read-only, tolerant of a run that is still
writing (partial / missing / truncated files return empty values, never raise)."""
import json
import os
import re
import time

LINE_RE = re.compile(r"^(\d\d)-(\d\d) (\d\d):(\d\d):(\d\d)\s\s(.*)$")
ROW_RE = re.compile(r"^(classes|edge|gap)\s+(\S+)\s+pass\s+(\d+)\s+(\S+)\s+(\S+)\s+->\s+(\S+)\s+train\s+([+-][\d.]+)\s+\(se\s+([\d.]+)\)\s+(.*)$")
# the rows the other searching stages log (tune_driver.py): follow, spells and the shared-value stages worth and loot. Same dict as a classes row.
FOLLOW_ROW_RE = re.compile(r"^(follow)\s+(\S+)\s+(\S+)\s+->\s+(\S+)\s+d\s+([+-][\d.]+)\s+\(se\s+([\d.]+)\)\s+(.*)$")
SPELLS_ROW_RE = re.compile(r"^(spells)\s+round\s+(\d+)\s+(\S+)\s+(\S+)\s+->\s+(\S+)\s+screen\s+([+-][\d.]+)\s+\(se\s+([\d.]+)\)\s+(.*)$")
SHARED_ROW_RE = re.compile(r"^(worth|loot|gear)\s+pass\s+(\d+)\s+(\S+)\s+(\S+)\s+->\s+(\S+)\s+train\s+(?:\[([+-]?[\d.]+),\s*([\d.]+)\]|None)\s+(.*)$")
STAGE_DONE_RE = re.compile(r"^STAGE (\S+) done(?: \((\d+) s)?")
# the gear stage's own progress line and the driver's cost lines (tools/iaus_sim/gear_round.py Progress.run and estimate_lines)
GEAR_PROGRESS_RE = re.compile(r"^gear\s+(.+?)\s\s(\d+)/(\d+) seed runs, (\d+)% of the stage, (?:about (\d+) min left|all from the store so far)$")
ESTIMATE_RE = re.compile(r"^ESTIMATE (\S+) ([\d.]+) CPU hours")
ESTIMATE_TOTAL_RE = re.compile(r"^ESTIMATE total ([\d.]+) h on 12 cores \(75%\), ([\d.]+) h on 7 \(45%\)")


_JSON_CACHE = {}


def read_json(path):
    """Memoised on (mtime, size): the tabs re-read the same big summary.json on every timer tick."""
    try:
        st = os.stat(path)
        key = (st.st_mtime_ns, st.st_size)
        c = _JSON_CACHE.get(path)
        if c and c[0] == key:
            return c[1]
        with open(path) as f:
            v = json.load(f)
        _JSON_CACHE[path] = (key, v)
        return v
    except (OSError, ValueError):
        return None


def read_text(path, limit=None):
    try:
        with open(path, errors="replace") as f:
            t = f.read()
        return t if limit is None else t[-limit:]
    except OSError:
        return ""


def parse_log(path, year=None):
    """-> list of dicts {t (epoch), raw, msg, kind, cls, knob, old, new, d, se, verdict, accepted}"""
    year = year or time.localtime().tm_year
    out = []
    prev = 0
    for raw in read_text(path).splitlines():
        m = LINE_RE.match(raw)
        if not m:
            if out:                     # a continuation line (rare): attach to the previous message
                out[-1]["msg"] += " " + raw.strip()
            continue
        mo, dd, hh, mi, ss, msg = m.groups()
        try:
            t = time.mktime((year, int(mo), int(dd), int(hh), int(mi), int(ss), 0, 0, -1))
        except (ValueError, OverflowError):
            t = prev
        if t < prev - 86400 * 200:      # year rollover
            t = time.mktime((year + 1, int(mo), int(dd), int(hh), int(mi), int(ss), 0, 0, -1))
        prev = t
        e = {"t": t, "raw": raw, "msg": msg, "kind": "info", "cls": "", "stage": ""}
        r, fr, sr, hr = ROW_RE.match(msg), FOLLOW_ROW_RE.match(msg), SPELLS_ROW_RE.match(msg), SHARED_ROW_RE.match(msg)
        if r:
            st, cls, ps, knob, old, new, d, se, verdict = r.groups()
            e.update(kind="row", stage=st, cls=cls, knob=knob, old=old, new=new, d=float(d), se=float(se), verdict=verdict.strip(),
                     accepted=verdict.strip().startswith("ACCEPTED"), **{"pass": int(ps)})
        elif fr:
            st, cls, knob, new, d, se, verdict = fr.groups()
            e.update(kind="row", stage=st, cls=cls, knob=knob, old="", new=new, d=float(d), se=float(se), verdict=verdict.strip(),
                     accepted=verdict.strip().startswith("ACCEPTED"), **{"pass": 1})
        elif sr:
            st, rnd, knob, old, new, d, se, verdict = sr.groups()
            e.update(kind="row", stage=st, cls="", knob=knob, old=old, new=new, d=float(d), se=float(se), verdict=verdict.strip(),
                     accepted=verdict.strip().startswith("ACCEPTED"), **{"pass": int(rnd)})
        elif hr:
            st, ps, knob, old, new, d, se, verdict = hr.groups()
            e.update(kind="row", stage=st, cls="", knob=knob, old=old, new=new, d=float(d) if d else 0.0, se=float(se) if se else 0.0, verdict=verdict.strip(),
                     accepted=verdict.strip().startswith("ACCEPTED"), **{"pass": int(ps)})
        elif msg.startswith("STAGE"):
            e["kind"] = "stage"
            sm = STAGE_DONE_RE.match(msg)
            if sm:
                e["stage"], e["secs"] = sm.group(1), int(sm.group(2) or 0)
        elif msg.startswith("START"):
            e["kind"] = "start"
        elif msg.startswith("OPEN DECISION"):
            e["kind"] = "decision"
        else:
            m2 = re.match(r"^(classes|edge|gap|rejudge|follow|spells|worth|loot|gear)\s+(\S+)", msg)
            if m2:
                e["stage"] = m2.group(1)
                e["cls"] = m2.group(2).rstrip(":")
        out.append(e)
    return out


def parse_phases(path):
    """phases.txt lines: 'A rc=0 1234 s' (round.sh convention) plus free text. -> [(name, rc, secs)]"""
    res = []
    for ln in read_text(path).splitlines():
        m = re.match(r"^(\S+) rc=(\d+) (\d+) s", ln)
        if m:
            res.append((m.group(1), int(m.group(2)), int(m.group(3))))
    return res


def pauses(run_dir):
    """run_round.py's <out>/pauses.jsonl -> [(start, end)]; a pause still open has end = infinity."""
    out, start = [], None
    for ln in read_text(os.path.join(run_dir, "pauses.jsonl")).splitlines():
        try:
            d = json.loads(ln)
        except ValueError:
            continue
        if "start" in d:    # a newer start replaces one still open: its end was never written (a power cut during the pause)
            start = d["start"]
        elif "end" in d and start is not None:
            out.append((start, d["end"]))
            start = None
    if start is not None:
        out.append((start, float("inf")))
    return out


def paused_within(paused, a, b):
    return sum(max(0.0, min(b, e) - max(a, s)) for s, e in paused)


def live_pauses(paused, since):
    """Pauses without one still open from before `since` (the last START): the round runs again, so that one is over."""
    return [(a, b) for a, b in paused if a >= since or b != float("inf")]


def attempts(entries):
    """The log cut at its START lines: the entries of each time the round was started or continued."""
    at = [i for i, e in enumerate(entries) if e["kind"] == "start"]
    return [entries[a:b] for a, b in zip(at, at[1:] + [len(entries)])]


_HEADER_LINES = ("SHIP ", "LIVE ", "ESTIMATE ", "RESUME", "STORE", "REUSE")   # what a start says about itself: no work


def redoing(entries):
    """A continued round first replays, from the store, what was done before. True until the newest attempt's log holds work that no earlier
    attempt logged: a new line, a stage finished for the first time, or a gear batch that was really played (it has a time left)."""
    runs = attempts(entries)
    if len(runs) < 2:
        return False
    before = [e for r in runs[:-1] for e in r]
    seen = {e["msg"] for e in before}
    ended = {e["stage"] for e in before if e["kind"] == "stage" and "secs" in e}
    for e in runs[-1]:
        if e["kind"] == "stage":
            if "secs" in e and e["stage"] not in ended:
                return False
        elif m := GEAR_PROGRESS_RE.match(e["msg"]):
            if m.group(5) is not None:
                return False
        elif e["kind"] != "start" and not e["msg"].startswith(_HEADER_LINES) and e["msg"] not in seen:
            return False
    return True


def stage_timings(entries, paused=()):
    """STAGE ... done lines -> {stage: secs}: the LONGEST occurrence (a resumed round replays finished work in seconds)."""
    d = {}
    for e in entries:
        if e["kind"] == "stage" and "secs" in e:
            secs = e["secs"] - paused_within(paused, e["t"] - e["secs"], e["t"])
            d[e["stage"]] = max(d.get(e["stage"], 0), secs)
    return d


def last_start(entries):
    s = [e for e in entries if e["kind"] == "start"]
    return s[-1] if s else None


def start_stages(entry):
    if not entry:
        return []
    m = re.search(r"stages=(\S+)", entry["msg"])
    return m.group(1).split(",") if m else []


def gear_progress(entries, since=0):
    """The newest progress line of the gear stage since `since`: {step, done, planned, percent, left (seconds or None)}, or None."""
    for e in reversed(entries):
        if e["t"] >= since and (m := GEAR_PROGRESS_RE.match(e["msg"])):
            step, done, planned, pct, left = m.groups()
            return {"step": step, "done": int(done), "planned": int(planned), "percent": min(100, int(pct)), "left": None if left is None else int(left) * 60}
    return None


def estimates(lines):
    """The driver's ESTIMATE lines -> {"cpu": {stage: CPU hours}, "hours75": h or None, "hours45": h or None}."""
    out = {"cpu": {}, "hours75": None, "hours45": None}
    for ln in lines:
        if m := ESTIMATE_TOTAL_RE.match(ln):
            out["hours75"], out["hours45"] = float(m.group(1)), float(m.group(2))
        elif m := ESTIMATE_RE.match(ln):
            out["cpu"][m.group(1)] = float(m.group(2))
    return out


def current_activity(entries):
    """What the run is doing now: (stage, class, pass, last-line age implied by caller)."""
    for e in reversed(entries):
        if e["kind"] in ("row", "info") and e["stage"]:
            return e["stage"], e["cls"], e.get("pass")
        if e["kind"] == "stage":
            continue
    return "", "", None


def class_spans(entries, start_t=0):
    """Per class of the 'classes' stage: [first t, last t] of its rows, in first-seen order (since start_t)."""
    spans = {}
    for e in entries:
        if e["t"] >= start_t and e["stage"] == "classes" and e["cls"]:
            sp = spans.setdefault(e["cls"], [e["t"], e["t"]])
            sp[1] = e["t"]
    return spans


def eta(entries, planned_classes=0, now=None, paused=()):
    """Rough seconds left. Stages of the START line not yet done cost their longest measured time in this log; the 'classes' stage is
    estimated from the classes already finished in this round: (classes still to do) x (mean span of finished classes longer than a minute),
    minus what the class in progress has already used. -> (seconds or None, explanation)"""
    now = now or time.time()
    start = last_start(entries)
    planned = start_stages(start)
    if not planned:
        return None, "no START line"
    st = start["t"]
    paused = live_pauses(paused, st)
    done_now = {e["stage"] for e in entries if e["t"] >= st and e["kind"] == "stage" and "secs" in e}
    hist = stage_timings(entries, paused)
    left = [s for s in planned if s not in done_now and s != "summary"]
    if not left:
        return 0, "all planned stages done"
    total, notes = 0, []
    for s in left:
        if s == "classes":
            sp = class_spans(entries, st)
            order = list(sp)
            ran = lambda c: sp[c][1] - sp[c][0] - paused_within(paused, sp[c][0], sp[c][1])
            fin = [ran(c) for c in order[:-1] if ran(c) > 60]
            if fin and planned_classes:
                mean = sum(fin) / len(fin)
                cur = ran(order[-1]) if order else 0
                todo = max(0, planned_classes - len(order))
                total += todo * mean + max(0.0, mean - cur)
                notes.append("classes: %d left x %.0f min (mean of %d finished)" % (todo, mean / 60, len(fin)))
            else:
                notes.append("classes: no finished class to time yet")
        elif s in hist and hist[s] > 5:
            total += hist[s]
            notes.append("%s %.0f min (earlier timing)" % (s, hist[s] / 60))
        else:
            notes.append("%s: no timing" % s)
    return (total or None), "; ".join(notes)


def summary(run_dir):
    return read_json(os.path.join(run_dir, "summary.json")) or {}


def gap_run(run_dir):
    return read_json(os.path.join(run_dir, "gap-run.json")) or {}


def verdict_class(row):
    """Collapse a classes row into: accepted / raced out / noise / holdout / gates / cross-world / knight / other."""
    if row.get("accepted"):
        return "accepted"
    if row.get("raced_out"):
        return "raced out"
    why = (row.get("why") or "").lower()
    for key, name in (("noise", "noise"), ("holdout", "holdout"), ("gate", "gates"), ("cross-world", "cross-world"), ("knight", "knight"),
                      ("raced", "raced out")):
        if key in why:
            return name
    return "other"


def class_rows(summ, cls):
    c = (summ.get("stages", {}).get("classes", {}) or {}).get(cls) or {}
    return c.get("rows", [])


def classes_of(summ):
    return list((summ.get("stages", {}).get("classes", {}) or {}).keys())


def covered_classes(summ):
    """Classes of the 'classes' stage whose search finished (complete=True): only these may be written or cleared by a generated file."""
    return [c for c, v in (summ.get("stages", {}).get("classes", {}) or {}).items() if isinstance(v, dict) and v.get("complete")]


def _incomplete(summ):
    return {c for c, v in (summ.get("stages", {}).get("classes", {}) or {}).items() if not (isinstance(v, dict) and v.get("complete"))}


def _spec_class(spec):
    return spec.split(":", 1)[0]


def recalib_dropped(summ):
    """Specs the recalib stage measured as NOT holding under the re-measured potion worth (the driver says: do not write them; open decisions)."""
    rc = summ.get("stages", {}).get("recalib")
    rows = rc.get("rows", []) if isinstance(rc, dict) else []
    return [r["spec"] for r in rows if isinstance(r, dict) and r.get("holds") is False and r.get("spec")]


def final_table(summ):
    """The table tune_driver.py would ship (final_curves(), :712), restricted to finished classes:
    recalib.accepted when the recalib stage ran, else joint.table when the joint verdict passed, else every finished class's kept list + accepted
    rejudge specs + the gap stage's kept values. Specs of an unfinished class are never included."""
    st = summ.get("stages", {})
    rc, j = st.get("recalib"), st.get("joint")
    if isinstance(rc, dict) and "accepted" in rc:
        base = list(rc["accepted"] or [])
    elif isinstance(j, dict) and j.get("table") and str(j.get("verdict", "")).upper().startswith("PASS"):
        base = list(j["table"])
    else:
        base = []
        done = set(covered_classes(summ))
        for cls, c in (st.get("classes", {}) or {}).items():
            if cls in done:
                base += c.get("kept", [])
        for r in st.get("rejudge", []) or []:
            if isinstance(r, dict) and r.get("accepted") and r.get("spec") and r["spec"] not in base:
                base.append(r["spec"])
        gap = st.get("gap", {})
        for v in (gap.get("kept", {}) if isinstance(gap, dict) else {}).values():
            base += [k for k in v if k not in base]
    inc = _incomplete(summ)
    return [s for s in base if _spec_class(s) not in inc]


def kept_specs(summ):
    """The table this run SHIPS. A finished run says it itself: summary.json `ship` (tune_driver.ship_state) holds the table only when the joint gate
    PASSED on exactly it with exactly the accepted shared values, and is EMPTY when it failed, did not run, or graded another table or other shared
    values (review E3 of 2d6948a4: the Files tab used to write the per-class values of a FAILED joint, and class rows without joint.sets). A summary
    without `ship` (a run still writing, or an older driver): joint.verdict FAIL offers nothing; else final_table (the table the driver would ship)
    without the values recalib says do not hold."""
    ship = summ.get("ship")
    if isinstance(ship, dict):
        return list(ship.get("table") or [])
    j = summ.get("stages", {}).get("joint")
    if isinstance(j, dict) and str(j.get("verdict", "")).upper().startswith("FAIL"):
        return []
    drop = set(recalib_dropped(summ))
    return [s for s in final_table(summ) if s not in drop]


def accepted_sets(summ):
    """--set specs the globals stage says to write: verdict 'PASSES RULE'. (KEPT / REJECTED / 'BEATS NOISE, NOT APPLIED' are not written; the
    driver files the PASSES and BEATS rows as open decisions, a shared default being a design value, and this app writes only the PASSES.)
    Other shared stage lists (worth, loot) are read the same way when a driver version emits them as [{set, verdict}]."""
    out = []
    for stage in ("globals", "worth", "loot"):
        v = summ.get("stages", {}).get(stage)
        if isinstance(v, list):
            for it in v:
                if isinstance(it, dict) and it.get("set") and str(it.get("verdict", "")).upper().startswith("PASSES"):
                    out.append(it["set"])
    return out


def run_state(run_dir, procs=()):
    """-> dict for a run list row: name, dir, mtime, running (pid list), stages, last line."""
    entries = parse_log(os.path.join(run_dir, "progress.log"))
    pid = read_text(os.path.join(run_dir, "pid")).strip()
    running = [p for p in procs if p.get("out") and os.path.abspath(p["out"]) == os.path.abspath(run_dir) and p.get("is_driver")]
    mt = 0
    for fn in ("progress.log", "summary.json"):
        try:
            mt = max(mt, os.path.getmtime(os.path.join(run_dir, fn)))
        except OSError:
            pass
    return {"dir": run_dir, "name": os.path.basename(run_dir.rstrip("/")), "mtime": mt, "running": running, "entries": entries, "pidfile": pid}


def discover_runs(roots):
    """Directories directly under each root (and the roots themselves) holding progress.log or summary.json."""
    found = []
    seen = set()
    for r in roots:
        if not r or not os.path.isdir(r):
            continue
        cands = [r] + [os.path.join(r, n) for n in sorted(os.listdir(r))]
        for c in cands:
            if os.path.isdir(c) and c not in seen and (os.path.exists(os.path.join(c, "progress.log")) or os.path.exists(os.path.join(c, "summary.json"))):
                seen.add(c)
                found.append(c)
    return found
