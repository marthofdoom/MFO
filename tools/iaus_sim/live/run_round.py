#!/usr/bin/env python3
"""iaus_sim/live/run_round.py -- one tune round, start to tuning files, STOP / RESUME SAFE, at idle priority by default.

usage: run_round.py --out <round dir> [--priority idle|low|normal|high] [--bin <sim>] [--dest <dir>] [--label <text>] [--no-generate]
                    [--unshipped] [--accept-log-mismatch] [--smoke-ok] [--new-args] [--new-bin] [--] <tune_driver.py arguments, without --bin and --out>

  example   run_round.py --out /mnt/.../tune-rounds/r3 -- --cells 15 --worlds builtin,LoreRim,Tuxborn,Vanilla
  A ROUND   run_round.py --round <name> --out <dir> [--table <table.json>] [--ignore-needs] [--ignore-blocked] [-- <extra driver arguments>]
            (CA-1) tools/iaus_sim/rounds/<name>.json gives the driver arguments; --live <table> is added (default <parent of --out>/live/table.json,
            live/table.py). It refuses a manifest marked blocked and one whose `needs` are not in the table's history, and prints the round's
            gate. When the driver ends with 0, step 5 is: round_delta() (the ONE reader of what a round ships), live/table.py apply (REFUSED on
            any other base than the one the round measured on), and every game file written from the table to --dest (default
            <table dir>/MFO_Tuning) under the table's lock. A revalidation that did not pass records nothing and exits 4.
            REFUSED before any work: a --out whose live-base.json is no longer the table (table.py check_copy: use a NEW --out), and
            --decisions ask (an open decision is a gate the runner does not take, so nothing could ship; review F3).
  STOP      SIGTERM or Ctrl-C to this process (or `systemctl --user stop $(cat <out>/unit)`, after `priority.py <out> --resume` if the round is paused): the whole round stops, the simulators too.
  RESUME    run THE SAME COMMAND again. Every simulator result the stopped round finished is in the machine's result store (tune_driver
            --store, default <parent of --out>/store/results.sqlite; one transaction per finished job) and is not run again;
            the result is the one an uninterrupted round gives (test_live.py proves it on a small round).

WHAT IT DOES, IN ORDER
  0. ONE RUNNER PER ROUND. <out>/round.lock is held (flock) for the life of this process. A second run_round.py on the same --out exits
     at once with code 3 and touches NOTHING: not round.json, not round-status.json, not the unit. This holds with and without systemd.
  1. <out>/round.json holds the round's ORIGINAL driver arguments and the simulator's sha256. A resume with OTHER arguments than the ones in
     force is refused (a round is one question): use a new --out, or --new-args to say the change is meant. The accepted arguments are then
     the ones in force ("driver_args_now": the same command resumes without the flag), the original stays in "driver_args", and every
     accepted change is a "history" row.
     "runner_args" records this command's OWN arguments as given (everything before the `--`: --out, --bin, --round, --table, --dest, --label,
     --no-generate, ...; NOT the one-shot --priority / --new-args / --new-bin), with "runner_driver_args" (the driver arguments as given, which
     --round extends with the manifest's; "runner_driver_args_now" follows an accepted --new-args) and "runner_cwd" (the directory it was started
     from: relative paths in the arguments mean that one). Written when round.json is created, or added (only those keys) when a resume finds an older round.json
     without them; a later resume with other runner arguments keeps the first-recorded ones and prints a note. The tune app resumes from them.
     A resume with ANOTHER SIMULATOR BINARY is refused too (--new-bin to mean it): the store's keys carry the binary's hash, so a result
     of the stopped round is served to the new binary only through VERIFIED REUSE (a cell whose behaviour id is equal on both binaries,
     its results re-run and compared on a sample; iaus-sim-v4.md 26), and the old summary is carried over only when every cell's
     behaviour id is equal (tune_driver.carry_over).
  2. The simulator: --bin, or <out>/bin/sim, built ONCE by tools/iaus_sim/run.sh (delete <out>/bin to rebuild on purpose).
  3. A cache.jsonl (a round of the driver before the result store) that a kill cut off mid-line gets its newline, so the import of it
     into the store reads every whole line.
  4. The driver and every simulator it starts run inside ONE systemd user scope, `mfo-tune-<out name>-<6 hex of its path>`, whose name is
     written to <out>/unit. Its priority is a LEVEL of priority.py (the one table): chosen by --priority, else the level remembered in
     <out>/priority, else idle. It can be changed while the round runs: `priority.py <out> <level>` (the tune app's drop-down calls the
     same function). Nothing sets nice, chrt or ionice. The same scope carries the CORES the round may use (<out>/cores, "all" when none: top CPUs
     first, priority.cpu_list) and can be PAUSED (cgroup freezer): `priority.py <out> --cores N|all | --pause | --resume`. A resume applies the
     remembered cores. A paused round is thawed before it is stopped (systemd refuses to stop a frozen unit).
     NO SYSTEMD USER MANAGER: the round runs at nice 19 in its own process group and says loudly that live change is off (<out>/unit = none).
  5. When the driver ends with 0: gen_class_files.py writes <dest> (default <out>/MFO_Tuning). Its refusals are this command's exit code 2.
  6. <out>/round-status.json: state (running / stopped / failed / done / refused), the unit, the level, times, the driver's exit code,
     paused_by ("hand" / "game" / "") and run_seconds (time actually running). PAUSE WHILE I PLAY and the pause by hand are held here
     (playpause.py), so they work with the tune app closed.
     A round stopped from outside (`systemctl --user stop <unit>`, a kill of the driver) is recorded as stopped, like a signal to this process.

Exit codes: 0 done, 2 the generator refused, 3 another runner holds this round, 130 / 143 stopped, else the driver's.
"""
import fcntl
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SIM_DIR = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import priority as P  # noqa: E402
import playpause  # noqa: E402


def say(msg):
    print("run_round: %s" % msg, flush=True)


def unit_name(out):
    full = os.path.abspath(out)
    safe = re.sub(r"[^A-Za-z0-9_.-]", "_", os.path.basename(full))[:60] or "round"
    return "mfo-tune-%s-%s.scope" % (safe, hashlib.sha256(full.encode()).hexdigest()[:6])


def write_json(path, obj):
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(obj, f, indent=1)
    os.replace(tmp, path)


def status(out, **kw):
    p = os.path.join(out, "round-status.json")
    try:
        st = json.load(open(p))
    except (OSError, ValueError):
        st = {}
    st.update(kw)
    st["updated"] = time.strftime("%Y-%m-%d %H:%M:%S")
    write_json(p, st)


def split_args(argv):
    """(own arguments, driver arguments): everything after a bare `--`, or after the last own option, is the driver's."""
    if "--" in argv:
        i = argv.index("--")
        return argv[:i], argv[i + 1:]
    own, i, takes = [], 0, {"--out", "--priority", "--bin", "--dest", "--label", "--round", "--table"}
    flags = {"--no-generate", "--unshipped", "--new-args", "--new-bin", "--accept-log-mismatch", "--smoke-ok", "--ignore-needs", "--ignore-blocked"}
    while i < len(argv):
        if argv[i] in takes and i + 1 < len(argv):
            own += argv[i:i + 2]
            i += 2
        elif argv[i] in flags:
            own.append(argv[i])
            i += 1
        else:
            break
    return own, argv[i:]


def fix_cache_tail(out):
    p = os.path.join(out, "cache.jsonl")
    if os.path.exists(p) and os.path.getsize(p) > 0:
        with open(p, "rb+") as f:
            f.seek(-1, os.SEEK_END)
            if f.read(1) != b"\n":
                f.write(b"\n")
                say("cache.jsonl ended mid-line (a kill): closed the line; that one result runs again")


def ensure_bin(out, given):
    if given:
        if not os.access(given, os.X_OK):
            raise SystemExit("run_round: --bin %s is not an executable" % given)
        return os.path.abspath(given)
    b = os.path.join(os.path.abspath(out), "bin", "sim")
    if not os.access(b, os.X_OK):
        say("building the simulator once -> %s" % b)
        os.makedirs(os.path.dirname(b), exist_ok=True)
        env = dict(os.environ, SIM_OUT=b)
        r = subprocess.run([os.path.join(SIM_DIR, "run.sh"), "--print-classes"], env=env, stdout=subprocess.DEVNULL)
        if r.returncode != 0 or not os.access(b, os.X_OK):
            raise SystemExit("run_round: the simulator did not build (tools/iaus_sim/run.sh, exit %d)" % r.returncode)
    return b


ROUNDS_DIR = os.path.join(SIM_DIR, "rounds")
SHIP_MODE = "game"   # the one mode whose numbers may ship (MFO-B1103): the fights play every switch as the game ships it
EXIT_GATE = 4   # --round: the round's own gate did not pass (revalidate FAIL), nothing recorded


class Refused(Exception):
    pass


def livetab():
    import importlib.util
    spec = importlib.util.spec_from_file_location("mfo_live_table", os.path.join(HERE, "table.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def ship_mode(args):
    """The --ship mode a driver argument list names (the last one stands, as in argparse), "" when it names none."""
    got = ""
    for i, x in enumerate(args):
        if x == "--ship" and i + 1 < len(args):
            got = args[i + 1]
        elif x.startswith("--ship="):
            got = x.split("=", 1)[1]
    return got


def load_manifest(name):
    """tools/iaus_sim/rounds/<name>.json (or a path to one): the round's area, driver arguments, needs, ships, gate sentence, knob table."""
    p = name if name.endswith(".json") else os.path.join(ROUNDS_DIR, name + ".json")
    try:
        m = json.load(open(p))
    except (OSError, ValueError) as e:
        raise SystemExit("run_round: no round manifest %s (%s)" % (p, e))
    for k in ("name", "driver_args", "needs", "ships", "gate"):
        if k not in m:
            raise SystemExit("run_round: manifest %s has no %r" % (p, k))
    if any(x in ("--live", "--bin", "--out") or x.startswith(("--live=", "--bin=", "--out=")) for x in m["driver_args"]):
        raise SystemExit("run_round: manifest %s may not name --live, --bin or --out (this command owns them)" % p)
    # MFO-B1103: a round says which game its fights play. The project's own manifests must; the app's own (another path) are refused by the driver at its
    # start (--live needs --ship game), so nothing runs for hours to be refused at the end.
    mode = ship_mode(m["driver_args"])
    if mode != SHIP_MODE and (mode or os.path.dirname(os.path.realpath(p)) == os.path.realpath(ROUNDS_DIR)):
        raise SystemExit("run_round: manifest %s names %s: a round's values ship only from fights played as the game ships them (--ship %s in driver_args, MFO-B1103)"
                         % (p, "--ship " + mode if mode else "no --ship mode", SHIP_MODE))
    return m


def loot_rejected(S):
    """Why the loot stage's final checks rejected its table, or "" (tune_driver.py loot_reject and loot_world.rejected)."""
    st = S.get("stages") or {}
    return (st.get("loot_world") or {}).get("rejected") or (st.get("loot") or {}).get("rejected") or ""


def round_delta(S, man, lt):
    """THE ONE READER of what a finished round ships (CA-1). -> (delta specs, verdict text). Raises Refused when the round may not ship at all.
    The delta is ship.table + ship.sets (non-empty only when the joint gate PASSED on exactly them; with --oracle-gate that includes the oracle
    gate) plus stages.loot.kept when the loot stage is complete and its final checks did not reject it. Refused: a round run without --live
    (its base is not the record), a combat value from a round run without the oracle gate (marth 12-15: every round is against the oracle
    where there is one), a value in a file the manifest does not ship, a revalidation that did not pass or holds no passing oracle line
    (review F7), a summary with OPEN DECISIONS (review F3: under --decisions ask the gold fence, the held-out loss and worth's edge check
    become open decisions; the runner never takes them), a round whose fights did not play the shipped game (MFO-B1103): another --ship, a switch
    moved by --ship-set, or a tree that had moved from the simulator's game (--ship-accept), and a round whose joint PASSED while a later check
    refused it (ship.needs_joint_rerun, MFO-B1255: an empty delta of such a round must not be recorded as passed). The same for a round whose joint
    FAILED (MFO-B1271), and for one whose loot table was rejected and that ships no combat value (MFO-B1272; with combat values it goes on, the
    loot table left out: the joint gated them in fights, and no fight reads the loot table)."""
    live = S.get("live")
    if not live or not live.get("sha"):
        raise Refused("the round ran without --live: its base is not the live table, so nothing it found may be applied onto it")
    # MFO-B1103: the mode the fights WERE played in. The driver has written config.ship since the ship table; a driver's summary (it names its binary)
    # without one is from before it, so it played the lab's own switches.
    cfg = S.get("config") or {}
    mode = (cfg.get("ship") or {}).get("mode") or ("legacy" if cfg.get("bin_sha") or ship_mode(man["driver_args"]) else SHIP_MODE)
    if mode != SHIP_MODE:
        raise Refused("the round was played under --ship %s: only values from fights played as the game ships them go onto the live table (--ship %s, MFO-B1103)" % (mode, SHIP_MODE))
    moved = cfg.get("ship") or {}
    if moved.get("set"):
        raise Refused("the round moved switches of the game (--ship-set %s): it is a report, nothing it found goes onto the live table (MFO-B1103)" % moved["set"])
    if moved.get("accepted"):
        raise Refused("the round went on although the tree had moved from its simulator's game (--ship-accept; %s): it is a report, nothing it found goes onto the live table (MFO-B1103)" % moved["accepted"][0])
    ship, st = S.get("ship") or {}, S.get("stages") or {}
    if S.get("open_decisions"):
        raise Refused("the round has %d OPEN DECISION(S) (%s): a gate the runner does not take, so nothing ships; run it with --decisions auto"
                      % (len(S["open_decisions"]), "; ".join(str(d.get("what")) for d in S["open_decisions"][:3])))
    need = ship.get("needs_joint_rerun")
    if need and ship.get("joint") == "PASS" and not (live.get("revalidate") and (ship.get("revalidate") or {}).get("verdict") != "PASS"):   # MFO-B1255 (a failed revalidation says it below)
        raise Refused("the joint gate passed but the round did not pass its checks (%s): nothing ships and nothing is recorded" % need)
    if live.get("revalidate"):
        rv = ship.get("revalidate") or {}
        if rv.get("whole_table"):   # MFO-B1252
            raise Refused("REVALIDATION FAILED (%s). The WHOLE live table is refused: a held-out behaviour, or only a comparison of all classes together, lost. Pick NO rows to take out by this result: "
                          "no class is named by a comparison of all classes together, and a held-out behaviour that chooses rows is held out no longer. Nothing is recorded" % (rv.get("verdict") or "no verdict"))
        if rv.get("verdict") != "PASS" and not rv.get("failing_cells"):   # no cell to act on ("not run", "interrupted", no cell plays the table)
            raise Refused("REVALIDATION FAILED (%s). No cell is named: pick NO rows to take out by this result. Fix what it says and run it again in a NEW --out" % (rv.get("verdict") or "no verdict"))
        if rv.get("verdict") != "PASS":
            raise Refused("REVALIDATION FAILED (%s). Failing cells: %s. Take their rows out (table.py remove --file <cells> --base %s --why revalidate) and run it again in a NEW --out"
                          % (rv.get("verdict") or "no verdict", ", ".join(rv["failing_cells"]), live["sha"]))
        if not live.get("oracle_gate") or not ((st.get("joint") or {}).get("oracle") or {}).get("ok"):
            raise Refused("a revalidation PASS without a passing oracle line (stages.joint.oracle, --oracle-gate): not recorded (marth 12-15)")
        return [], "revalidate PASS"
    if str(ship.get("joint") or "").startswith("FAIL"):   # MFO-B1271
        raise Refused("the joint gate failed (%s): nothing ships and nothing is recorded" % ship["joint"])
    delta = list(ship.get("table") or []) + list(ship.get("sets") or [])
    combat = list(delta)
    L, LW = st.get("loot") or {}, st.get("loot_world")
    if L.get("kept") and L.get("complete") and isinstance(LW, dict) and not LW.get("rejected"):
        delta += list(L["kept"])
    if loot_rejected(S) and not combat:   # MFO-B1272
        raise Refused("the looting table was rejected by its final checks (%s): nothing ships and nothing is recorded" % loot_rejected(S))
    if combat and not live.get("oracle_gate"):
        raise Refused("combat values (%s) from a round run without --oracle-gate: never shipped (marth 12-15)" % " ".join(combat[:4]))
    if combat and not ((st.get("joint") or {}).get("oracle") or {}).get("ok"):
        raise Refused("combat values (%s) whose joint gate holds no passing oracle line (stages.joint.oracle): never shipped (marth 12-15)" % " ".join(combat[:4]))
    allowed = set(man["ships"])
    for spec in delta:
        knob, _ = lt.check_spec(spec)
        if lt.file_of(knob) not in allowed:
            raise Refused("%s belongs in %s.txt, which the %s round does not ship (ships: %s)" % (spec, lt.file_of(knob), man["name"], ", ".join(sorted(allowed)) or "nothing"))
    return delta, "joint: %s" % (ship.get("joint") or "not run")


def round_record(S, delta):
    """THE RATCHET (marth 12-15, review F5): the round's oracle gap, pooled and per cell, for its history entry, so the trend toward the
    oracle is visible across rounds. A RECORD, never a gate against an old round (no round reads it). "after" is the arm that IS the table
    after this round: the joint's table (b) when it ships a delta or is a revalidation (the live table graded), else its base (a, the live
    table, unchanged). None when the round has no oracle line (a loot round: no oracle)."""
    og = ((S.get("stages") or {}).get("joint") or {}).get("oracle") or {}
    lv = og.get("level")
    if not lv:
        return None
    arm = "table" if (delta or (S.get("live") or {}).get("revalidate")) else "base"
    # the shape gate's verdicts (sim batch T2, review F8 of 709a7a4e): per cell and table the verdict, pers.O, shape.I and its se (the per-band sheet stays
    # in the round's summary.json), and the cells it failed
    shape = {c: {t: {k: (v.get(t) or {}).get(k) for k in ("verdict", "pers_o", "shape_i", "shape_i_se")} for t in ("base", "table")} for c, v in (og.get("shape") or {}).items()}
    return {"after": lv[arm], "after_arm": arm, "base": lv["base"], "table": lv["table"], "gate": {k: og.get(k) for k in ("ok", "pooled", "bad", "rule", "seeds")},
            "shape": shape, "shape_bad": list(og.get("shape_bad") or []), "shape_gate": og.get("shape_gate"),
            "note": "oracle gap G = oracle U - IAUS U per fight (lower is nearer the oracle); a record of the trend, never a gate"}


def ship_round(out, man, table, dest, smoke_ok=False, unshipped=False, accept_log_mismatch=False):
    """After a --round run ended with 0: its delta onto the live table (table.py apply: refused on any other base) and the game files written
    from the table. -> exit code (0 shipped / recorded, 2 refused, EXIT_GATE the round's gate failed)."""
    lt = livetab()
    p = os.path.join(out, "summary.json")
    try:
        raw = open(p, "rb").read()
        S = json.loads(raw)
    except (OSError, ValueError) as e:
        say("REFUSED: no readable summary.json in %s (%s)" % (out, e))
        return 2
    if (S.get("config") or {}).get("smoke") and not smoke_ok:
        say("REFUSED: a SMOKE round (its numbers are not results) never reaches the live table (--smoke-ok is for the tests)")
        return 2
    try:
        delta, verdict = round_delta(S, man, lt)
        if any(":" in s for s in delta) or (S.get("stages") or {}).get("classes"):   # class rows: gen_class_files' refusals stand (one reader: its plan())
            import gen_class_files as G
            try:
                G.plan(out, unshipped, accept_log_mismatch, smoke_ok)
            except G.Refused as e:
                raise Refused("gen_class_files: %s" % e)
        rid = "%s@%s" % (man["name"], os.path.basename(os.path.abspath(out)))
        ev = {"summary": p, "summary_sha256_16": hashlib.sha256(raw).hexdigest()[:16], "out": out, "bin_sha": (S.get("config") or {}).get("bin_sha"),
              "verdict": verdict, "smoke": bool((S.get("config") or {}).get("smoke"))}
        ship = (S.get("config") or {}).get("ship")
        if ship:   # which game the round's fights played (ship_config.py); a summary from before the ship table has none
            ev["ship"] = {k: ship.get(k) for k in ("mode", "set", "hash")}
        t = lt.apply(table, man["name"], rid, delta, S["live"]["sha"], ev, oracle_gap=round_record(S, delta), dest=dest)   # the files under the same lock (F10)
    except Refused as e:
        say("NOTHING SHIPPED: %s" % e)
        return EXIT_GATE if "REVALIDATION FAILED" in str(e) else 2
    except lt.FilesNotWritten as e:   # the table moved (review R2 of bb72865a): never "nothing shipped"
        say("TABLE APPLIED, GAME FILES NOT WRITTEN: %s" % e)
        return 2
    except lt.Refused as e:
        say("NOTHING SHIPPED (live table): %s" % e)
        return 2
    say("SHIPPED %d value(s) onto the live table (%s -> %s, round %s): %s" % (len(delta), S["live"]["sha"], lt.sha(t), rid, " ".join(delta) or "(none: recorded)"))
    man_w = json.load(open(os.path.join(dest, "MANIFEST.json")))
    say("game files -> %s (%d files, live %s%s)" % (dest, len(man_w["files"]), man_w["live_sha"], ("; removed " + " ".join(man_w["removed"])) if man_w.get("removed") else ""))
    return 0


def runner_args_of(own):
    """The runner's OWN arguments as given, minus the one-shot ones (--priority <level>, --new-args, --new-bin): what round.json "runner_args" records
    so a resume (the tune app's button) can rebuild the command."""
    keep, i = [], 0
    while i < len(own):
        a = own[i]
        if a == "--priority":
            i += 2
        elif a.startswith("--priority=") or a in ("--new-args", "--new-bin"):
            i += 1
        else:
            keep.append(a)
            i += 1
    return keep


def wait_child(out, child, unit, stopped, poll=4.0):
    """child.wait(), holding the pause rules (playpause.Keeper) on the way and counting the seconds the round really ran. No unit (no systemd):
    nothing to freeze, no pause. -> the child's exit code."""
    keeper = playpause.Keeper(out, unit) if unit else None
    ran = read_status(out).get("run_seconds") or 0
    status(out, pause_aware=bool(keeper), paused_by="")
    said, last, written = "", time.time(), time.time()
    while True:
        why = said
        if keeper and not stopped["sig"]:
            try:
                why = keeper.step()
            except (RuntimeError, OSError, subprocess.SubprocessError) as e:
                say("COULD NOT PAUSE OR RESUME: %s" % e)
        now = time.time()
        if not said:
            ran += now - last
        last = now
        if why != said or now - written > 60:
            if bool(why) != bool(said):
                note_pause(out, "start" if why else "end", now)
            if why != said:
                say("paused (%s)" % ("by hand" if why == "hand" else "a game is running") if why else "goes on")
            status(out, paused_by=why, run_seconds=round(ran))
            said, written = why, now
        try:
            rc = child.wait(timeout=poll)
            status(out, paused_by="", run_seconds=round(ran + (0 if said else time.time() - last)))
            if said:
                note_pause(out, "end", time.time())
            return rc
        except subprocess.TimeoutExpired:
            pass


def note_pause(out, what, at):
    """<out>/pauses.jsonl, one {"start": t} / {"end": t} a line: the time-left estimate takes the paused hours out (tune_app runreader.py)."""
    try:
        with open(os.path.join(out, "pauses.jsonl"), "a") as f:
            f.write(json.dumps({what: round(at)}) + "\n")
    except OSError as e:
        say("could not note the pause: %s" % e)


def read_status(out):
    try:
        with open(os.path.join(out, "round-status.json")) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def main(argv):
    own, drv = split_args(argv[1:])
    user_drv = list(drv)   # as given (with --round, drv below gets the manifest's arguments in front)
    import argparse
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--priority", choices=P.ORDER)
    ap.add_argument("--bin")
    ap.add_argument("--dest")
    ap.add_argument("--label", default="")
    ap.add_argument("--no-generate", action="store_true")
    ap.add_argument("--unshipped", action="store_true")
    ap.add_argument("--accept-log-mismatch", action="store_true")
    ap.add_argument("--new-args", action="store_true", help="this resume changes the driver arguments on purpose")
    ap.add_argument("--new-bin", action="store_true", help="this resume changes the simulator binary on purpose (nothing of the earlier run is reused)")
    ap.add_argument("--smoke-ok", action="store_true", help="tests only: let the generator write files from a --smoke round, marked SMOKE")
    ap.add_argument("--round", help="CA-1: a round manifest (tools/iaus_sim/rounds/<name>.json): its driver arguments + --live <table>, then its delta onto the live table and the game files")
    ap.add_argument("--table", help="--round: the live table (default <parent of --out>/live/table.json)")
    ap.add_argument("--ignore-needs", action="store_true", help="--round: run although a round the manifest needs is not in the table's history")
    ap.add_argument("--ignore-blocked", action="store_true", help="--round: run a manifest marked blocked (its numbers cannot ship as the manifest says)")
    a = ap.parse_args(own)
    if any(x in ("--bin", "--out", "--live") or x.startswith(("--bin=", "--out=", "--live=")) for x in drv):
        raise SystemExit("run_round: the driver arguments may not name --bin, --out or --live (this command owns them)")
    man, table = None, None
    if a.round:
        man = load_manifest(a.round)
        table = os.path.abspath(a.table or os.path.join(os.path.dirname(os.path.abspath(a.out)), "live", "table.json"))
        lt = livetab()
        try:
            t = lt.load(table)
        except lt.Refused as e:
            raise SystemExit("run_round: %s" % e)
        if man.get("blocked") and not a.ignore_blocked:
            raise SystemExit("run_round: the %s round is BLOCKED: %s (--ignore-blocked to run it anyway)" % (man["name"], man["blocked"]))
        try:
            lt.check_copy(table, os.path.join(os.path.abspath(a.out), "live-base.json"))   # review F2: one --out, one base
        except lt.Refused as e:
            raise SystemExit("run_round: %s" % e)
        if any(x == "--decisions=ask" or (x == "--decisions" and i + 1 < len(drv) and drv[i + 1] == "ask") for i, x in enumerate(drv)) or "ask" in \
                [man["driver_args"][i + 1] for i, x in enumerate(man["driver_args"][:-1]) if x == "--decisions"]:
            raise SystemExit("run_round: --round with --decisions ask: an open decision is a gate the runner does not take, so nothing could ship (review F3); use --decisions auto")
        have = lt.ran_rounds(t)
        missing = [n for n in man["needs"] if n not in have]
        if missing and not a.ignore_needs:
            raise SystemExit("run_round: the %s round needs %s in the live table's history (has: %s); --ignore-needs to mean it" % (man["name"], ", ".join(missing), ", ".join(sorted(have))))
        drv = list(man["driver_args"]) + ["--live", table] + drv
        if ship_mode(drv) not in ("", SHIP_MODE):   # the arguments after -- stand last
            raise SystemExit("run_round: --ship %s after the manifest's: a round's values ship only from --ship %s (MFO-B1103)" % (ship_mode(drv), SHIP_MODE))
        say("ROUND %s on the live table %s (%s): %s" % (man["name"], lt.sha(t), table, man.get("area", "")))
        say("GATE: %s" % man["gate"])
        if any(x.split("=", 1)[0] in ("--ship-set", "--ship-accept") for x in drv):   # said now, not after the hours it takes
            say("A REPORT ONLY: this round moves the game's switches (--ship-set) or goes on over a moved tree (--ship-accept), so nothing it finds will ship (MFO-B1103)")
    elif a.table or a.ignore_needs or a.ignore_blocked:
        raise SystemExit("run_round: --table, --ignore-needs and --ignore-blocked go with --round")
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)

    # 0. one runner per round: the lock is taken BEFORE anything is read or written, and kept until this process ends
    lock = open(os.path.join(out, "round.lock"), "a+")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        print("run_round: another run_round.py holds this round (%s). Nothing was changed. Stop that one first (SIGTERM to it)." % out, file=sys.stderr)
        return 3
    lock.seek(0)
    lock.truncate()
    lock.write("%d\n" % os.getpid())
    lock.flush()

    unit = unit_name(out)
    if P.unit_active(P.unit_of(out)) or P.unit_active(unit):
        raise SystemExit("run_round: this round's unit is still running with no runner (unit %s). Stop it first: systemctl --user stop %s" % (unit, unit))

    binary = ensure_bin(out, a.bin)
    bin_sha = hashlib.sha256(open(binary, "rb").read()).hexdigest()[:16]

    # 1. one round = one set of driver arguments and one simulator binary; the ORIGINAL arguments are kept
    rj = os.path.join(out, "round.json")
    rec = {}
    if os.path.exists(rj):
        try:
            rec = json.load(open(rj))
        except ValueError:
            rec = {}
    old, old_sha = rec.get("driver_args"), rec.get("bin_sha")
    # The arguments IN FORCE: the original ones, or the ones a --new-args resume was accepted with (driver_args_now). A resume is compared with
    # these, so the command that --new-args accepted resumes afterwards without the flag, and going back to the original needs the flag again.
    # round.json "driver_args" stays the ORIGINAL (the round's first question); every accepted change is a "history" row.
    cur = rec.get("driver_args_now", old)
    if old is not None and cur != drv and not a.new_args:
        raise SystemExit("run_round: %s runs with other driver arguments:\n  then: %s\n  now:  %s\nResume with the same command, use a new --out, or pass --new-args."
                         % (out, " ".join(cur), " ".join(drv)))
    if old_sha and old_sha != bin_sha and not a.new_bin:
        raise SystemExit("run_round: %s was started with another simulator binary (sha256 %s, now %s). Its cached results cannot be reused. "
                         "Resume with the same binary, use a new --out, or pass --new-bin." % (out, old_sha, bin_sha))
    now = time.strftime("%Y-%m-%d %H:%M:%S")
    hist = rec.get("history", [])
    rargs = runner_args_of(own)
    if old is None:
        rec = {"driver_args": drv, "bin_sha": bin_sha, "started": now, "history": hist, "runner_args": rargs, "runner_driver_args": user_drv,
               "runner_cwd": os.getcwd()}
    else:
        if cur != drv or (old_sha and old_sha != bin_sha):
            hist.append({"at": now, "driver_args": drv, "bin_sha": bin_sha, "why": "--new-args" if cur != drv else "--new-bin"})
        rec.update({"history": hist, "last_resumed": now, "bin_sha_now": bin_sha, "driver_args_now": drv, "runner_driver_args_now": user_drv})   # the user part follows an accepted --new-args too
        rec.setdefault("bin_sha", bin_sha)
        if "runner_args" not in rec:      # a round.json from before runner_args: add only those keys
            rec["runner_args"], rec["runner_driver_args"], rec["runner_cwd"] = rargs, user_drv, os.getcwd()
        elif rec["runner_args"] != rargs:
            say("round %s: runner arguments differ from the recorded ones (kept: %s)" % (out, " ".join(rec["runner_args"])))
    write_json(rj, rec)

    fix_cache_tail(out)

    # 4. the level: asked, else remembered, else the default
    level = a.priority or P.get(out)["level"]
    # MFO_LIVE_TEST_DRIVER: test_live.py's stand-in for the driver (the lock, stop and bookkeeping tests need no simulator)
    cmd = [sys.executable, os.environ.get("MFO_LIVE_TEST_DRIVER") or os.path.join(SIM_DIR, "tune_driver.py"), "--bin", binary, "--out", out] + drv
    use_systemd = P.have_systemd()
    P.record_launch_cpus(out)      # the CPU set this round starts with (a taskset shows here): the cores setting chooses from it
    if use_systemd:
        with open(os.path.join(out, "unit"), "w") as f:
            f.write(unit + "\n")
        P.set_level(out, level)   # remembered; the unit is not up yet, the -p flags below apply it
        full = ["systemd-run", "--user", "--scope", "--quiet", "--collect", "--unit=" + unit, "--description=MFO tune round " + out]
        for p in P.props(level) + P.cores_props(P.read_cores(out), out):   # the remembered cores, like the level (a resume re-applies both)
            full += ["-p", p]
        full += cmd
        child = subprocess.Popen(full)
        say("round %s: unit %s, priority %s (%s); cores %s; change it live with: %s %s <%s> | --cores N|all | --pause | --resume" % (out, unit, level, " ".join(P.props(level)), P.read_cores(out), os.path.join(HERE, "priority.py"), out, "|".join(P.ORDER)))
    else:
        with open(os.path.join(out, "unit"), "w") as f:
            f.write("none\n")
        with open(os.path.join(out, "priority"), "w") as f:
            f.write(level + "\n")
        say("=" * 100)
        say("NO SYSTEMD USER MANAGER: the round runs at nice 19 and its PRIORITY CANNOT BE CHANGED LIVE (the level %r is only remembered)." % level)
        say("=" * 100)
        child = subprocess.Popen(cmd, start_new_session=True, preexec_fn=lambda: os.nice(19))
    status(out, state="running", unit=unit if use_systemd else "none", priority=level, pid=child.pid, started=time.strftime("%Y-%m-%d %H:%M:%S"), driver_exit=None, driver_args=drv, bin=binary)

    stopped = {"sig": 0}

    def stop(sig, _frame):
        if stopped["sig"]:
            return
        stopped["sig"] = sig
        say("signal %d: stopping the round (every simulator of it)" % sig)
        if use_systemd:
            try:
                if P.thaw(unit):   # a PAUSED round refuses `systemctl stop`: thaw it first
                    say("the round was paused: thawed it to stop it")
            except (RuntimeError, OSError, subprocess.SubprocessError) as e:
                say("COULD NOT THAW the paused round (%s): the stop below may be refused; run: systemctl --user thaw %s" % (e, unit))
            if subprocess.run(["systemctl", "--user", "stop", unit], capture_output=True).returncode != 0:
                try:                  # the runner's own freeze may have landed between the thaw and the stop: once more
                    P.thaw(unit)
                except (RuntimeError, OSError, subprocess.SubprocessError) as e:
                    say("COULD NOT THAW the paused round (%s)" % e)
                subprocess.run(["systemctl", "--user", "stop", unit], capture_output=True)
        else:
            try:
                os.killpg(child.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass

    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    rc = wait_child(out, child, unit if use_systemd else None, stopped)
    if stopped["sig"]:
        status(out, state="stopped", driver_exit=rc, stopped=time.strftime("%Y-%m-%d %H:%M:%S"))
        say("STOPPED. Resume with the same command.")
        return 128 + stopped["sig"]
    if rc in (-signal.SIGTERM, -signal.SIGINT, -signal.SIGKILL, 128 + signal.SIGTERM, 128 + signal.SIGINT, 128 + signal.SIGKILL):
        # stopped from OUTSIDE this process: `systemctl --user stop <unit>` or a kill of the driver. A stop, not a failure.
        status(out, state="stopped", driver_exit=rc, stopped=time.strftime("%Y-%m-%d %H:%M:%S"), stopped_by="outside (systemctl stop or a kill of the driver)")
        say("STOPPED from outside (the unit was stopped or the driver was killed). Resume with the same command.")
        return 128 + signal.SIGTERM
    if rc != 0:
        status(out, state="failed", driver_exit=rc)
        say("the driver ended with exit %d (its message is above; <out>/progress.log has the last stage). Fix the cause and run the same command: finished results are kept." % rc)
        return rc
    if a.no_generate:
        status(out, state="done", driver_exit=0, generated=None)
        say("DONE (no tuning files asked: --no-generate)")
        return 0
    if man is not None:   # CA-1: the delta onto the live table, the game files from the table (gen_class_files' refusals inside)
        dest = a.dest or livetab().default_dest(table)
        r = ship_round(out, man, table, dest, a.smoke_ok, a.unshipped, a.accept_log_mismatch)
        status(out, state="done" if r == 0 else "refused", driver_exit=0, generated=dest if r == 0 else None, generator_exit=r, round=man["name"], table=table)
        return r
    gen = [sys.executable, os.path.join(HERE, "gen_class_files.py"), "--out", out] + (["--dest", a.dest] if a.dest else []) + (["--label", a.label] if a.label else []) \
        + (["--unshipped"] if a.unshipped else []) + (["--accept-log-mismatch"] if a.accept_log_mismatch else []) + (["--smoke-ok"] if a.smoke_ok else [])
    g = subprocess.run(gen)
    status(out, state="done" if g.returncode == 0 else "refused", driver_exit=0, generated=a.dest or os.path.join(out, "MFO_Tuning") if g.returncode == 0 else None, generator_exit=g.returncode)
    say("DONE" if g.returncode == 0 else "the round finished and the generator REFUSED to write tuning files (its reason is above)")
    return g.returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv))
