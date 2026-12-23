"""Current runs: every known run dir + running driver processes; live progress log with filters, stage timings, ETA, CPU, Stop."""
import os
import subprocess
import time

from PySide6.QtCore import Qt, QTimer
from PySide6.QtWidgets import (QCheckBox, QComboBox, QHBoxLayout, QLabel, QLineEdit, QMessageBox, QPlainTextEdit, QPushButton, QSplitter,
                               QVBoxLayout, QWidget)

from .. import commands, prio, procs, resume, runreader
from . import bg, widgets


class CurrentTab(QWidget):
    def __init__(self, ctx):
        super().__init__()
        self.ctx = ctx
        self.sel = None
        self._prio_seq = self._prio_pending = 0
        self._prio_busy = False
        self._paused = {}                 # run dir -> True while its unit is frozen (from the last unit read)
        self._cache = {}                  # run dir -> ((mtime, size), entries)
        self._resumed = {}                # run dir -> (Popen, driver.out size before): a resume this tab started, watched for an early exit
        lay = QVBoxLayout(self)
        self.banner = QLabel("")          # "N unfinished round(s)": shown only while there are some; never resumes by itself
        self.banner.setWordWrap(True)
        self.banner.setStyleSheet("QLabel { background: #a35f00; color: white; padding: 4px; }")
        self.banner.setVisible(False)
        lay.addWidget(self.banner)
        sp = QSplitter(Qt.Vertical)
        lay.addWidget(sp)
        self.runs = widgets.table(["Run", "State", "Stage", "Class", "Cores", "Elapsed", "ETA", "Last line", "Dir"], sortable=False)
        self.runs.itemSelectionChanged.connect(self._select)
        sp.addWidget(self.runs)

        low = QWidget()
        lv = QVBoxLayout(low)
        top = QHBoxLayout()
        self.head = QLabel("Select a run")
        self.head.setWordWrap(True)
        top.addWidget(self.head, 1)
        top.addWidget(QLabel("Priority"))
        self.prio = widgets.FocusCombo()             # the levels of live/priority.py ORDER, filled by _prio_levels()
        self.prio.activated.connect(self.change_priority)   # `activated` = the user picked one; a refresh setting the box does not fire it
        top.addWidget(self.prio)
        top.addWidget(QLabel("Cores"))
        self.cores = widgets.FocusCombo()            # All, then 1..nproc: AllowedCPUs of the round's scope, from the top CPU down (live/priority.py cpu_list)
        self.cores.setToolTip("How many CPU cores the round may use, applied live. The top cores are used, so the low ones stay free. The driver's --jobs does "
                              "not change: its jobs share the cores.")
        self.cores.activated.connect(self.change_cores)
        top.addWidget(self.cores)
        self.pause = QPushButton("Pause")
        self.pause.setToolTip("Freeze every process of the round (nothing runs, memory stays). Resume continues exactly where it was.")
        self.pause.clicked.connect(self.toggle_pause)
        top.addWidget(self.pause)
        self.prio_note = QLabel("")
        self.prio_note.setWordWrap(True)
        top.addWidget(self.prio_note, 1)
        self.stop = QPushButton("Stop run…")
        self.stop.clicked.connect(self.stop_run)
        top.addWidget(self.stop)
        self.resume = QPushButton("Resume…")
        self.resume.setToolTip("Re-launch this unfinished round with the arguments in force (round.json) and the runner arguments the Launch tab recorded, at its "
                               "remembered priority and cores. Never changes arguments or binary.")
        self.resume.clicked.connect(self.resume_run)
        self.resume.setEnabled(False)
        top.addWidget(self.resume)
        lv.addLayout(top)
        self.stages = widgets.table(["Stage", "Seconds", "Detail"], sortable=False)
        self.stages.setMaximumHeight(130)
        lv.addWidget(self.stages)
        flt = QHBoxLayout()
        self.acc = QCheckBox("accepted only")
        self.cls = QComboBox()
        self.cls.addItem("all classes")
        self.cls.setMinimumWidth(130)
        self.text = QLineEdit()
        self.text.setPlaceholderText("filter text")
        self.tail = QCheckBox("follow")
        self.tail.setChecked(True)
        flt.addWidget(self.acc)
        flt.addWidget(self.cls)
        flt.addWidget(self.text, 1)
        flt.addWidget(self.tail)
        lv.addLayout(flt)
        self.log = QPlainTextEdit()
        self.log.setReadOnly(True)
        self.log.setFont(widgets.mono())
        self.log.setLineWrapMode(QPlainTextEdit.NoWrap)
        lv.addWidget(self.log, 1)
        sp.addWidget(low)
        sp.setSizes([220, 520])
        for w in (self.acc,):
            w.toggled.connect(self.render_log)
        self.cls.currentIndexChanged.connect(self.render_log)
        self.text.textChanged.connect(self.render_log)
        ctx.changed.connect(self.refresh)
        self.refresh()

    def entries(self, d):
        p = os.path.join(d, "progress.log")
        try:
            st = os.stat(p)
            key = (st.st_mtime, st.st_size)
        except OSError:
            return []
        c = self._cache.get(d)
        if c and c[0] == key:
            return c[1]
        e = runreader.parse_log(p)
        self._cache[d] = (key, e)
        return e

    def planned(self, d):
        """Classes the run will search: its --classes, else the driver's gap_order (15 cells by default)."""
        for p in self.ctx.driver_procs_for(d):
            args = p["cmd"].split()
            if "--for-class" in args:      # the new-class workflow searches exactly one class
                return 1
            if "--classes" in args and args.index("--classes") + 1 < len(args):
                return len(args[args.index("--classes") + 1].split(","))
        go = runreader.summary(d).get("stages", {}).get("gap_order")
        return len(go) if go else 15

    def select_dir(self, d):
        self.sel = d
        for r in range(self.runs.rowCount()):
            if self.runs.item(r, 8).text() == d:
                self.runs.selectRow(r)

    def _select(self):
        r = self.runs.currentRow()
        if r >= 0 and self.runs.item(r, 8):
            self.sel = self.runs.item(r, 8).text()
            self.cls.blockSignals(True)
            self.cls.clear()
            self.cls.addItem("all classes")
            cs = sorted({e["cls"] for e in self.entries(self.sel) if e["cls"]})
            self.cls.addItems(cs)
            self.cls.blockSignals(False)
            self.detail()

    def refresh(self):
        rows = []
        now = time.time()
        for d in self.ctx.run_dirs:
            ents = self.entries(d)
            running = self.ctx.round_procs_for(d)
            act = runreader.current_activity(ents)
            e, _ = runreader.eta(ents, self.planned(d), paused=runreader.pauses(d))
            cores = sum(self.ctx.cpu_rate.get(g, 0) for g in {p["pgid"] for p in running})
            st = runreader.last_start(ents)
            last = ents[-1]["t"] if ents else 0
            el = (now - st["t"]) if st and running else None
            unf = None if running else self.ctx.unfinished(d)
            rows.append([os.path.basename(d.rstrip("/")), ("PAUSED" if self._paused.get(d) else "RUNNING") if running else (unf["kind"].upper() if unf else "idle"), act[0], act[1] + (" p%s" % act[2] if act[2] else ""),
                         "%.1f" % cores if running else "", widgets.age(el) if el is not None else "", widgets.age(e) if e and running else "",
                         widgets.age(now - last) + " ago" if last else "", d])
        rows.sort(key=lambda r: 0 if r[1] in ("RUNNING", "PAUSED") else (1 if r[1] in ("INTERRUPTED", "STOPPED") else 2))   # stable: running, then unfinished, the rest newest first
        nunf = sum(1 for r in rows if r[1] == "INTERRUPTED")      # a deliberate Stop is resumable but does not nag
        self.banner.setVisible(bool(nunf))
        self.banner.setText("%d interrupted round(s) (no process; killed or power cut): select one and press Resume (nothing resumes by itself)." % nunf)
        keep = self.sel
        self.runs.blockSignals(True)
        widgets.fill(self.runs, rows)
        self.runs.blockSignals(False)
        for r in range(self.runs.rowCount()):
            if self.runs.item(r, 1).text() in ("RUNNING", "PAUSED", "INTERRUPTED", "STOPPED"):
                f = self.runs.item(r, 1).font()
                f.setBold(True)
                self.runs.item(r, 1).setFont(f)
            if keep and self.runs.item(r, 8).text() == keep:
                self.runs.blockSignals(True)
                self.runs.selectRow(r)
                self.runs.blockSignals(False)
        if not self.sel and rows:
            self.select_dir(rows[0][8])
        if self.sel:
            self.detail()

    def detail(self):
        d = self.sel
        if not d:
            return
        ents = self.entries(d)
        running = self.ctx.round_procs_for(d)
        e, note = runreader.eta(ents, self.planned(d), paused=runreader.pauses(d))
        st = runreader.last_start(ents)
        self.head.setText("<b>%s</b>  %s<br>%s<br>%s" % (os.path.basename(d), ("PAUSED (frozen), pid %s" if self._paused.get(d) else "RUNNING (pid %s)") % ",".join(str(p["pid"]) for p in running) if running else "not running",
                                                          "ETA %s (%s)" % (widgets.age(e), note) if running and e else (st["msg"][:200] if st else ""),
                                                          self.round_state(d, bool(running))))
        self.stop.setEnabled(bool(running))
        self.resume.setEnabled(bool(self.ctx.unfinished(d)) and not running)
        self.show_priority(d)
        hist = runreader.stage_timings(ents)
        rows = [[s, (v, str(v)), ""] for s, v in hist.items()]
        for name, rc, secs in runreader.parse_phases(os.path.join(d, "phases.txt")):
            rows.append(["phase " + name, (secs, str(secs)), "rc=%d" % rc])
        widgets.fill(self.stages, rows)
        self.render_log()

    def round_state(self, d, running):
        """run_round.py's <out>/round-status.json in one line: state (running / stopped / failed / done / refused), exit codes, times. A 'running' state
        with no process alive is shown as such (the runner was killed without a word)."""
        rs = prio.read_json(d, "round-status.json")
        if not rs:
            unf = None if running else self.ctx.unfinished(d)
            return "<b>%s</b> (round.json exists, no round-status.json)" % resume.label(unf) if unf else ""
        state = rs.get("state", "?")
        bits = ["round state: <b>%s</b>" % state]
        unf = None if running else self.ctx.unfinished(d)
        if unf:
            bits.insert(0, "<b>%s</b>" % resume.label(unf))
        if state == "running" and not running:
            bits.append("(no round process is alive: the runner was killed without writing a stop)")
        for k in ("driver_exit", "generator_exit"):
            if rs.get(k) is not None:
                bits.append("%s %s" % (k.replace("_", " "), rs[k]))
        if state == "refused":
            bits.append("(the round finished but the generator refused to write tuning files: see driver.out)")
        if state == "failed":
            bits.append("(the driver failed: see driver.out and progress.log)")
        if rs.get("updated"):
            bits.append("at " + str(rs["updated"]))
        return "  ".join(bits)

    def _prio_levels(self, d=None):
        """-> priority module (its ORDER fills the drop-down), or None with the reason in prio_note."""
        try:
            m = prio.load(self.ctx.s)
        except (ImportError, OSError, SyntaxError) as e:
            self.prio.clear()
            self.prio.setEnabled(False)
            self.cores.setEnabled(False)
            self.pause.setEnabled(False)
            self.prio_note.setText("priority table not loaded: %s" % e)
            return None
        if [self.prio.itemText(i) for i in range(self.prio.count())] != list(m.ORDER):
            self.prio.clear()
            self.prio.addItems(list(m.ORDER))
        want = ["All"] + [str(i) for i in range(1, m.nproc(d) + 1)]   # the round's own CPU count (its launch set: a taskset round has fewer)
        if [self.cores.itemText(i) for i in range(self.cores.count())] != want:
            self.cores.clear()
            self.cores.addItems(want)
        return m

    def show_priority(self, d):
        """The selected run's level in the drop-down: the LIVE level of its unit while it runs (with the remembered one beside it when they differ), else
        the remembered level. The systemctl reads run off the GUI thread (bg.run_bg); a stale answer for another run is dropped. Disabled, with the
        plain reason beside it, when the unit is not this round's, the run has no unit, or it is not running."""
        if self.prio.view().isVisible() or self.cores.view().isVisible() or self._prio_busy:
            return                                   # the user is choosing / a change is being applied: do not pull the list from under the pointer
        m = self._prio_levels(d)
        if not m:
            return
        self._prio_seq += 1
        seq = self._prio_seq
        self._prio_pending += 1
        try:
            expected = prio.unit_name(self.ctx.s, d)
        except (ImportError, OSError, SyntaxError, AttributeError) as e:
            expected = None
            self.prio_note.setText("run_round.py unit name not read: %s" % e)

        def read():
            return m.get(d)

        def done(st, err):
            self._prio_pending -= 1
            if seq != self._prio_seq or d != self.sel:
                return
            if err is not None:                      # systemctl missing / hung: shown, not swallowed
                self.prio.setEnabled(False)
                self.cores.setEnabled(False)
                self.pause.setEnabled(False)
                self.prio_note.setText("priority not read: %s" % err)
                return
            ok, why = prio.can_change(st, expected) if expected else (False, "run_round.py unit name not read")
            live, rem = prio.live_level(m, st), st["level"]
            show = live if (st["active"] and live) else rem
            self.prio.blockSignals(True)
            self.prio.setCurrentIndex(max(0, self.prio.findText(show)))
            self.prio.blockSignals(False)
            self.prio.setEnabled(ok)
            paused = bool(st.get("paused"))
            self._paused[d] = paused
            cl = m.count_cpus((st.get("live") or {}).get("AllowedCPUs", ""), st["nproc"]) if st["active"] else None
            cshow = ("All" if cl == st["nproc"] else str(cl)) if cl is not None else ("All" if st["cores"] == "all" else str(st["cores"]))
            self.cores.blockSignals(True)
            self.cores.setCurrentIndex(max(0, self.cores.findText(cshow)))
            self.cores.blockSignals(False)
            self.cores.setEnabled(ok)
            self.pause.setText("Resume" if paused else "Pause")
            self.pause.setEnabled(ok)
            note = why
            if ok and live and live != rem:
                note = "live: %s, remembered for the next start: %s" % (live, rem)
            elif ok and st["active"] and not live:
                note = "live weights match no level (%s); remembered: %s" % (", ".join("%s=%s" % (k, v) for k, v in sorted((st.get("live") or {}).items()) if k in ("CPUWeight", "IOWeight")), rem)
            if ok and paused:
                note = "PAUSED (frozen): " + note if note else "PAUSED (frozen)"
            self.prio_note.setText(note)
        bg.run_bg(read, done)

    def change_priority(self, *_):
        d = self.sel
        m = self._prio_levels(d) if d else None
        if not m:
            return
        level = self.prio.currentText()
        self._prio_busy = True
        self._prio_pending += 1

        def done(st, err):
            self._prio_busy = False
            self._prio_pending -= 1
            if err is not None:                      # ValueError / RuntimeError / OSError / SubprocessError (a hung systemctl): shown, never swallowed
                QMessageBox.critical(self, "Priority not changed", "%s: %s" % (type(err).__name__, err))
            elif st.get("pending_resume"):
                QMessageBox.information(self, "Priority applies on resume", "The run is paused, so nothing was changed yet. The level %s is remembered and applies when you resume it." % level)
            elif not st.get("applied"):
                QMessageBox.warning(self, "Priority remembered only", "The run is not running, so nothing was changed live. The level %s is remembered for its next start." % level)
            if d == self.sel:
                self.show_priority(d)
        def apply():
            try:
                expected = prio.unit_name(self.ctx.s, d)
            except (ImportError, OSError, SyntaxError, AttributeError) as e:
                raise RuntimeError("run_round.py's unit name could not be read: %s" % e)
            ok, why = prio.can_change(m.get(d), expected)
            if not ok and "not running" not in why:
                raise RuntimeError(why)              # another scope's unit file, no unit, or no systemd: nothing is written or applied
            return m.set_level(d, level)
        bg.run_bg(apply, done)

    def _live_apply(self, fn, title):
        """Run fn(m, d) off the GUI thread for the selected run, behind the same guard as the priority change: the unit recorded for the run must be
        the one run_round.py names for it. Errors are shown in a box (never swallowed), and the unit is read again afterwards."""
        d = self.sel
        m = self._prio_levels(d) if d else None
        if not m:
            return
        self._prio_busy = True
        self._prio_pending += 1

        def done(st, err):
            self._prio_busy = False
            self._prio_pending -= 1
            if err is not None:
                QMessageBox.critical(self, title, "%s: %s" % (type(err).__name__, err))
            elif isinstance(st, dict) and st.get("pending_resume"):
                QMessageBox.information(self, title + ": applies on resume", "The run is paused, so nothing was changed yet. The setting is remembered and applies when you resume it.")
            elif isinstance(st, dict) and st.get("applied") is False:
                QMessageBox.warning(self, title + ": remembered only", "The run is not running, so nothing was changed live. The setting is remembered for its next start.")
            if d == self.sel:
                self.show_priority(d)

        def apply():
            try:
                expected = prio.unit_name(self.ctx.s, d)
            except (ImportError, OSError, SyntaxError, AttributeError) as e:
                raise RuntimeError("run_round.py's unit name could not be read: %s" % e)
            ok, why = prio.can_change(m.get(d), expected)
            if not ok and "not running" not in why:
                raise RuntimeError(why)
            return fn(m, d)
        bg.run_bg(apply, done)

    def change_cores(self, *_):
        t = self.cores.currentText()
        self._live_apply(lambda m, d: m.set_cores(d, "all" if t == "All" else t), "Cores not changed")

    def toggle_pause(self, *_):
        resume = self.pause.text() == "Resume"
        self._live_apply(lambda m, d: m.resume(d) if resume else m.pause(d), "Resume failed" if resume else "Pause failed")

    def render_log(self, *_):
        d = self.sel
        if not d:
            return
        ents = self.entries(d)
        c = self.cls.currentText()
        t = self.text.text().lower()
        out = []
        for e in ents:
            if self.acc.isChecked() and not (e["kind"] == "decision" or e.get("accepted") or e["kind"] in ("stage", "start")):
                continue
            if c != "all classes" and e["cls"] != c and e["kind"] not in ("stage", "start"):
                continue
            if t and t not in e["raw"].lower():
                continue
            out.append(e["raw"])
        out = out[-4000:]
        bar = self.log.verticalScrollBar()
        at_end = bar.value() >= bar.maximum() - 4
        pos = bar.value()
        self.log.setPlainText("\n".join(out))
        bar.setValue(bar.maximum() if (self.tail.isChecked() and at_end) or self.tail.isChecked() else pos)

    def resume_run(self):
        d = self.sel
        if not d or self.ctx.is_running(d) or not self.ctx.unfinished(d):
            return
        argv, why = resume.resume_argv(self.ctx.s, d)
        if not argv:
            QMessageBox.critical(self, "Resume refused", "Nothing was started.\n\n" + why)
            return
        binary, given = resume.binary_of(self.ctx.s, d, argv)
        if not os.path.isfile(prio.run_round_path(self.ctx.s)):
            QMessageBox.critical(self, "Resume refused", "Nothing was started.\n\nThis checkout has no tools/iaus_sim/live/run_round.py.")
            return
        try:
            am, bm = resume.conflicts(self.ctx.s, d, argv, binary)
        except OSError as e:
            QMessageBox.critical(self, "Resume refused", "Nothing was started.\n\nThe simulator binary could not be read for the resume check: %s" % e)
            return
        if given and not os.path.isfile(binary):
            bm = bm or "the simulator binary %s no longer exists." % binary
        if am or bm:
            QMessageBox.critical(self, "Resume refused", "Nothing was started. run_round.py would refuse this resume.\n\n" + "\n\n".join(x for x in (am, bm) if x))
            return
        if QMessageBox.question(self, "Resume run", "Resume this round detached, at its remembered priority and cores?\n\n" + commands.shell(argv)) != QMessageBox.Yes:
            return
        log = os.path.join(d, "driver.out")
        try:
            before = os.path.getsize(log) if os.path.exists(log) else 0
            proc = commands.launch_detached_proc(argv, log, cwd=resume.resume_cwd(self.ctx.s, d))
            with open(os.path.join(d, "pid"), "w") as fh:
                fh.write(str(proc.pid) + "\n")
        except OSError as e:
            QMessageBox.critical(self, "Resume failed", str(e))
            return
        self._resumed[d] = (proc, before)
        QTimer.singleShot(4000, lambda: self._check_resumed(d))
        self.ctx.refresh()

    def _check_resumed(self, d):
        """A resume that ended within seconds (run_round.py refused, or another runner holds the round): show what it printed."""
        proc, before = self._resumed.pop(d, (None, 0))
        if proc is None or proc.poll() in (None, 0):
            return
        try:
            with open(os.path.join(d, "driver.out"), "rb") as f:
                f.seek(before)
                tail = f.read().decode(errors="replace")[-3000:]
        except OSError:
            tail = ""
        QMessageBox.critical(self, "The resume ended with exit %d" % proc.returncode, "%s\n\nWhat run_round.py printed:\n\n%s" % (d, tail.strip() or "(nothing)"))

    def stop_run(self):
        running = self.ctx.round_procs_for(self.sel) if self.sel else []
        if not running:
            return
        pg = sorted({p["pgid"] for p in running})
        lines, bad = [], []
        for g in pg:
            ok, mem, why = procs.group_check(g)
            lines += ["group %d:" % g] + ["  %d  %s%s" % (m["pid"], m["cmd"][:110], "" if m["ok"] else "   <- NOT a tuning process") for m in mem]
            if not ok:
                bad.append(why)
        if bad:
            QMessageBox.critical(self, "Stop refused", "Nothing was signalled.\n\n" + "\n".join(bad) + "\n\n" + "\n".join(lines[:40]))
            return
        if QMessageBox.warning(self, "Stop run", "Send SIGTERM to every process of these group(s)?\n\n%s\n\nThe run is resumable: running the same command "
                               "again continues from cache.jsonl." % "\n".join(lines[:40]),
                               QMessageBox.Yes | QMessageBox.Cancel, QMessageBox.Cancel) != QMessageBox.Yes:
            return
        try:
            m = prio.load(self.ctx.s)                   # a frozen round cannot act on SIGTERM (and systemd refuses to stop it): thaw it first. Always: the cached
            if m.unit_of(self.sel) not in ("", "none"):  # _paused can be stale (a CLI pause since the last read), and thaw() itself checks FreezerState
                if prio.unit_name(self.ctx.s, self.sel) == m.unit_of(self.sel):
                    m.thaw(m.unit_of(self.sel))
                elif self._paused.get(self.sel):
                    raise RuntimeError("the unit recorded for this run is not the one run_round.py names for it: it was not thawed")
            for g in pg:
                procs.stop_group(g)
        except (OSError, ValueError, RuntimeError, ImportError, SyntaxError, AttributeError, subprocess.SubprocessError) as e:
            QMessageBox.critical(self, "Stop failed", str(e))
        self.ctx.refresh()
