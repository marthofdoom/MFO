"""The simple window (the approved mock-up): the list of what can be tuned, the Tune sheet, the running round and the results. It shows board.py and
results.py and holds no game text of its own (games/). The former tabbed window is the "expert tools" (mainwindow.py)."""
import os

from PySide6.QtCore import QEvent, Qt, QTimer
from PySide6.QtWidgets import (QApplication, QCheckBox, QComboBox, QDialog, QFrame, QGridLayout, QHBoxLayout, QLabel, QLineEdit, QMainWindow,
                               QProgressBar, QPushButton, QScrollArea, QSlider, QVBoxLayout, QWidget)

from .. import board, games, meters, names, results, runreader, settings
from . import theme


def label(text, role=None, wrap=True, color=None):
    w = QLabel(text)
    w.setWordWrap(wrap)
    w.setTextFormat(Qt.PlainText)
    if role:
        w.setProperty("role", role)
    if color:
        w.setStyleSheet("color: %s;" % color)
    return w


def button(text, name, fn, main=False, quiet=False):
    b = QPushButton(text)
    b.setObjectName(name)
    b.setProperty("main", main)
    b.setProperty("quiet", quiet)
    b.setAutoDefault(False)
    b.setCursor(Qt.PointingHandCursor)
    b.clicked.connect(lambda _=False: fn())
    return b


def frame(role, layout_cls=QVBoxLayout):
    f = QFrame()
    f.setProperty("role", role)
    lay = layout_cls(f)
    return f, lay


def hours(sec):
    h = sec / 3600.0
    if h >= 48:
        return "about %d days" % round(h / 24)
    if h < 1:
        return "about %d minutes" % max(1, round(sec / 60))
    return "about %d hours" % round(h) if round(h) > 1 else "about an hour"


def row_button(row):
    """(text, object name, action, main) of a line's one button."""
    i = row.id
    if row.pending:
        return "Show", "result:" + i, "result", True
    if row.problem or row.state == "running":
        return "Show", "show:" + i, "showrun", False
    if row.state == "retune":
        return "Retune", "tune:" + i, "tune", False
    if row.state == "tuned":
        return "Tune again", "tune:" + i, "tune", False
    if row.state == "not":
        return "Tune", "tune:" + i, "tune", False
    return "Why?", "why:" + i, "why", False


class Sheet(QDialog):
    """The Tune sheet: two plain sentences, how long, Start, and "Advanced" closed by default."""

    def __init__(self, home, ids, title, sentences, how_long, can_start=True, show_running=False, advanced=True):
        super().__init__(home)
        self.home, self.ids = home, ids
        self.setWindowTitle(title)
        self.setModal(True)
        self.setMinimumWidth(460)
        v = QVBoxLayout(self)
        v.addWidget(label(title, "h2"))
        for t in sentences:
            v.addWidget(label(t))
        if how_long:
            v.addWidget(label("How long: %s" % how_long, "h3"))
        self.message = label("", color=theme.colors()["warn"])
        self.message.setObjectName("message")
        self.message.hide()
        v.addWidget(self.message)
        h = QHBoxLayout()
        self.start = None
        if can_start:
            self.start = button("Start", "start", self.go, main=True)
            h.addWidget(self.start)
        if show_running:
            h.addWidget(button("Show the running round", "showrunning", self.running, main=True))
        h.addWidget(button("Cancel" if can_start else "Close", "cancel", self.reject))
        h.addStretch(1)
        v.addLayout(h)
        self.adv = None
        if advanced:
            self.toggle = button("Advanced ▸", "advanced", self.flip, quiet=True)
            v.addWidget(self.toggle, 0, Qt.AlignLeft)
            self.adv = self.build_advanced()
            self.adv.hide()
            v.addWidget(self.adv)
        (self.start or self).setFocus()

    def build_advanced(self):
        p = self.home.profile
        w = QWidget()
        g = QGridLayout(w)
        g.setContentsMargins(0, 0, 0, 0)
        self.world, self.cores, self.priority = QComboBox(), QComboBox(), QComboBox()
        self.world.addItem(p.world_names[""], "")
        for x in p.worlds:
            self.world.addItem(p.world_names.get(x, x), x)
        self.cores.addItem("All", "")
        for n in range(1, (os.cpu_count() or 1)):
            self.cores.addItem(str(n), str(n))
        self.cores.setCurrentIndex(max(0, self.cores.findData(board.default_cores())))
        for key, text in (("", "Only when the computer is idle"), ("low", "Low"), ("normal", "Normal"), ("high", "High")):
            self.priority.addItem(text, key)
        for i, (text, box) in enumerate((("Practise against", self.world), ("Processor cores", self.cores), ("Priority", self.priority))):
            g.addWidget(label(text), i, 0)
            g.addWidget(box, i, 1)
        self.quick = QCheckBox("Quick trial (results do not count)")
        self.scratch = QCheckBox("Start from scratch, reuse nothing")
        self.extra = QLineEdit()
        self.extra.setPlaceholderText("more options for the simulator run (experts)")
        g.addWidget(self.quick, 3, 0, 1, 2)
        g.addWidget(self.scratch, 4, 0, 1, 2)
        g.addWidget(self.extra, 5, 0, 1, 2)
        g.addWidget(button("Open the expert tools", "expert", self.home.expert), 6, 0, 1, 2, Qt.AlignLeft)
        return w

    def flip(self):
        show = self.adv.isHidden()
        self.adv.setVisible(show)
        self.toggle.setText("Advanced ▾" if show else "Advanced ▸")
        self.adjustSize()

    def drop_world(self):
        """A round with a fixed set of worlds (a manifest's own): the choice would change nothing, so it is not shown."""
        if self.adv:
            for i in range(self.adv.layout().count()):
                w = self.adv.layout().itemAt(i).widget()
                if w is self.world or (isinstance(w, QLabel) and w.text() == "Practise against"):
                    w.hide()

    def guard(self):
        """Start is off while the round would be refused, the reason above it; read again when an option changes."""
        self.extra.textChanged.connect(lambda *_: self.recheck())
        self.quick.toggled.connect(lambda *_: self.recheck())
        self.recheck()

    def recheck(self):
        why = self.home.board.blocker(self.ids, self.options())
        self.start.setEnabled(not why)
        self.start.setProperty("main", not why)
        self.start.style().unpolish(self.start)
        self.start.style().polish(self.start)
        self.message.setText(why)
        self.message.setVisible(bool(why))
        self.layout().activate()
        self.resize(self.width(), self.layout().totalHeightForWidth(self.width()))    # adjustSize leaves a wrapped reason no room

    def options(self):
        if not self.adv:
            return {}
        return {"world": self.world.currentData(), "cores": self.cores.currentData(), "priority": self.priority.currentData(),
                "quick": self.quick.isChecked(), "scratch": self.scratch.isChecked(), "extra": self.extra.text().strip()}

    def go(self):
        try:
            self.home.board.start(self.ids, self.options())
        except (ValueError, OSError) as e:
            self.message.setText(str(e))
            self.message.show()
            return
        self.accept()
        self.home.show_view("run")

    def running(self):
        self.accept()
        self.home.show_view("run")


class HomeWindow(QMainWindow):
    def __init__(self, get_settings=settings.load, clock=None, scan=None):
        super().__init__()
        self.get_settings = get_settings
        self.kw = {k: v for k, v in (("clock", clock), ("scan", scan)) if v is not None}
        self.profile = games.PROFILES[0]
        self.board = board.Board(self.profile, get_settings, **self.kw)
        self.meters = meters.Meters()
        self.meters.read()     # the load needs two readings
        self.meter_labels = {}
        self.view, self.current = "list", None
        self.note = ""
        self.stop_armed = False
        self.undo_armed = None
        self.sheet = None
        self._sig = None
        self._expert = None
        self.setWindowTitle("Tuning Lab")
        self.resize(900, 860)

        root = QWidget()
        root.setObjectName("home")
        v = QVBoxLayout(root)
        head = QHBoxLayout()
        head.addWidget(label("Tuning Lab", "title", wrap=False))
        head.addStretch(1)
        self.game_buttons = {}
        for p in games.PROFILES:
            b = button(p.name if p.ready else "%s (not set up yet)" % p.name, "game:" + p.key, lambda k=p.key: self.pick_game(k))
            b.setCheckable(True)
            head.addWidget(b)
            self.game_buttons[p.key] = b
        v.addLayout(head)
        rule, _ = frame("rule")
        v.addWidget(rule)
        self.scroll = QScrollArea()
        self.scroll.setWidgetResizable(True)
        self.scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        v.addWidget(self.scroll, 1)
        self.setCentralWidget(root)
        self.apply_theme()
        hints = QApplication.styleHints()
        if hasattr(hints, "colorSchemeChanged"):
            hints.colorSchemeChanged.connect(lambda *_: (self.apply_theme(), self.render(force=True)))
        QApplication.instance().installEventFilter(self)
        self.timer = QTimer(self)
        self.timer.timeout.connect(self.tick)
        self.timer.start(4000)
        self.meter_timer = QTimer(self)
        self.meter_timer.timeout.connect(self.update_meters)
        self.meter_timer.start(2000)
        self.tick()

    def apply_theme(self):
        self.colors = theme.colors()
        self.setStyleSheet(theme.qss(self.colors))

    # ---- moving around --------------------------------------------------------------------------------------------------------------------------

    def tick(self):
        if self.profile.ready:
            self.board.refresh()
        self.render()

    def show_view(self, view, current=None):
        self.view, self.current, self.note, self.stop_armed, self.undo_armed = view, current, "", False, None
        if self.profile.ready:
            self.board.refresh()
        self.render(force=True)
        self.scroll.verticalScrollBar().setValue(0)
        first = next((b for b in self.scroll.widget().findChildren(QPushButton) if b.property("main")), None) \
            or next(iter(self.scroll.widget().findChildren(QPushButton)), None)
        if first:
            first.setFocus()

    def pick_game(self, key):
        self.profile = games.get(key)
        self.board = board.Board(self.profile, self.get_settings, **self.kw)
        self.show_view("list")

    def expert(self):
        from .mainwindow import MainWindow
        if self.sheet:
            self.sheet.reject()
        if self._expert is None:
            self._expert = MainWindow()
        self._expert.show()
        self._expert.raise_()

    def eventFilter(self, obj, e):
        """Up / Down walk the controls, Enter presses, Escape goes back (the sheet closes itself)."""
        if e.type() == QEvent.KeyPress and isinstance(obj, QWidget) and obj.window() in (self, self.sheet):
            w = QApplication.focusWidget()
            k = e.key()
            if k in (Qt.Key_Up, Qt.Key_Down) and not isinstance(w, (QComboBox, QLineEdit)):
                (w or obj.window()).focusNextPrevChild(k == Qt.Key_Down)
                return True
            if k in (Qt.Key_Return, Qt.Key_Enter) and isinstance(w, (QPushButton, QCheckBox)):
                w.click()
                return True
            if k == Qt.Key_Escape and obj.window() is self and self.view != "list":
                self.show_view("list")
                return True
        return False

    # ---- drawing --------------------------------------------------------------------------------------------------------------------------------

    def signature(self):
        b = self.board
        if not self.profile.ready:
            return (self.profile.key,)
        sig = [self.profile.key, self.view, self.current, self.note, self.stop_armed, self.undo_armed,
               tuple((r.id, r.state, r.when, r.note, r.paused, bool(r.pending), bool(r.problem)) for r in b.rows)]
        if self.view == "card":
            sig += [b.blocker([self.profile.card_id])]
        r = b.running() if self.view == "run" else None
        if r and b.is_card(r):
            c = b.card_progress(r)
            sig += [tuple((x["state"], x["detail"], None if x["left"] is None else hours(x["left"])) for x in c["parts"]),
                    int(100 * c["fraction"]), None if c["left"] is None else hours(c["left"]), c["why"]]
        if r:
            p = b.progress(r)
            sig += [r.dir, r.alive, r.failed, b.refusal(r), b.paused_why(r) if r.alive else "", self.game_running(r), p["done"], p["step"],
                    None if p["left"] is None else hours(p["left"]), b.pp().while_play(r.dir)]
        return tuple(sig)

    def game_running(self, r):
        return bool(r.alive and self.board.pp().game())

    def render(self, force=False):
        sig = self.signature()
        if not force and sig == self._sig:
            return
        slider = self.scroll.widget().findChild(QSlider) if self.scroll.widget() else None
        if slider is not None and slider.isSliderDown():
            return
        self._sig = sig
        focus = QApplication.focusWidget()
        key = focus.objectName() if focus is not None and focus.window() is self else ""
        pos = self.scroll.verticalScrollBar().value()
        for k, b in self.game_buttons.items():
            b.setChecked(k == self.profile.key)
        self.meter_labels = {}
        page = QWidget()
        page.setObjectName("page")
        outer = QHBoxLayout(page)
        column = QWidget()
        column.setMaximumWidth(880)
        lay = QVBoxLayout(column)
        lay.setSpacing(10)
        outer.addWidget(column)
        if not self.profile.ready:
            self.draw_missing(lay)
        elif self.view == "run" and self.board.running():
            self.draw_run(lay, self.board.running())
        elif self.view == "card" and self.board.row(self.profile.card_id):
            self.draw_card(lay, self.board.row(self.profile.card_id))
        elif self.view == "result" and self.board.row(self.current):
            self.draw_result(lay, self.board.row(self.current))
        else:
            self.view = "list"
            self.draw_list(lay)
        lay.addStretch(1)
        self.scroll.setWidget(page)
        if key:
            w = page.findChild(QWidget, key)
            if w:
                w.setFocus()
        self.scroll.verticalScrollBar().setValue(pos)
        self.update_meters()

    def draw_missing(self, lay):
        p = self.profile
        card, v = frame("card")
        v.addWidget(label("%s is not set up yet" % p.name, "h2"))
        v.addWidget(label("One thing is missing: %s" % p.missing))
        v.addWidget(label(p.after))
        v.addWidget(button("Back to %s" % games.PROFILES[0].name, "back", lambda: self.pick_game(games.PROFILES[0].key), main=True), 0, Qt.AlignLeft)
        lay.addWidget(card)

    def draw_list(self, lay):
        b, p, c = self.board, self.profile, self.colors
        top = QHBoxLayout()
        top.addWidget(label(b.summary_line(), "lead"), 1)
        r = b.running()
        first = [b.row(i) for i in p.first_ids()]
        if r and r.alive:
            top.addWidget(button("Show the running round", "showrun", lambda: self.show_view("run"), main=True))
        elif r:
            top.addWidget(button("See what went wrong" if r.failed else "Show the unfinished round", "showrun", lambda: self.show_view("run"), main=True))
        elif any(x and x.state == "not" and not x.pending for x in first):
            top.addWidget(button("Start the first round: %s" % p.first_names(), "first", lambda: self.open_sheet("first"), main=True))
        lay.addLayout(top)
        if self.note:
            lay.addWidget(label(self.note, color=c["bad"]))
        last = results.last_use(p, self.get_settings())
        if last:
            h = QHBoxLayout()
            h.addWidget(label(last["text"], "dim"), 1)
            h.addWidget(button("Press again to undo" if self.undo_armed == last["id"] else "Undo", "undo", lambda: self.undo(last), quiet=True))
            lay.addLayout(h)
        first_done = all(x.state in ("tuned", "retune", "notready") for x in first if x)
        for key, title, sub in p.groups:
            rows = [x for x in b.rows if x.group == key]
            card, v = frame("card")
            v.setSpacing(4)
            head = QHBoxLayout()
            head.addWidget(label(title, "h3", wrap=False))
            head.addWidget(label(sub, "dim", wrap=False))
            head.addStretch(1)
            v.addLayout(head)
            # the classes stay folded until the first round is done (decided), except a line that has something to say
            if key == "class" and not first_done:
                opened = getattr(self, "classes_open", False)
                head.addWidget(button("Hide" if opened else "Show all %d" % len(rows), "fold", self.fold, quiet=True))
                if not opened:
                    rows = [x for x in rows if x.pending or x.problem or x.state == "running"]
            for row in rows:
                rule, _ = frame("rule")
                v.addWidget(rule)
                v.addWidget(self.draw_row(row, c))
            lay.addWidget(card)
        foot = QHBoxLayout()
        foot.addStretch(1)
        foot.addWidget(button("Expert tools", "expertlist", self.expert, quiet=True))
        lay.addLayout(foot)

    def fold(self):
        self.classes_open = not getattr(self, "classes_open", False)
        self.render(force=True)

    def draw_row(self, row, c):
        w = QWidget()
        g = QGridLayout(w)
        g.setContentsMargins(2, 3, 2, 3)
        name = QVBoxLayout()
        name.setSpacing(0)
        name.addWidget(label(row.name, "h3"))
        if row.note:
            name.addWidget(label(row.note, "dim"))
        g.addLayout(name, 0, 0)
        st = QHBoxLayout()
        pic = QLabel()
        pic.setPixmap(theme.needle(row.state, c, self.devicePixelRatioF()))
        pic.setFixedSize(30, 20)
        st.addWidget(pic)
        text = "Running, paused" if row.state == "running" and row.paused else board.LABEL[row.state]
        state = label(text, color=c[theme.STATE_COLOR[row.state]])
        state.setStyleSheet("color: %s; font-weight: 700;" % c[theme.STATE_COLOR[row.state]])
        state.setObjectName("state:" + row.id)
        st.addWidget(state, 1)
        g.addLayout(st, 0, 1)
        g.addWidget(label(row.when, "dim"), 0, 2)
        text, key, action, main = row_button(row)
        if row.id == self.profile.card_id and action == "tune":
            text, action = "Open", "card"
        btn = button(text, key, lambda a=action, i=row.id: self.act(a, i), main=main)
        btn.setFixedWidth(108)
        g.addWidget(btn, 0, 3)
        g.setColumnStretch(0, 13)
        g.setColumnStretch(1, 12)
        g.setColumnStretch(2, 12)
        return w

    def act(self, action, fid):
        if action == "tune" or action == "why":
            self.open_sheet(fid)
        elif action == "result":
            self.show_view("result", fid)
        elif action == "card":
            self.show_view("card")
        else:
            self.show_view("run")

    # ---- the sheet --------------------------------------------------------------------------------------------------------------------------------

    def make_sheet(self, fid):
        b, p = self.board, self.profile
        first = fid == "first"
        ids = p.first_ids() if first else [fid]
        row = None if first else b.row(fid)
        if row is not None and row.state == "notready":
            return Sheet(self, ids, "%s is not ready" % row.name, [row.f.why_not], "", can_start=False, advanced=False)
        if any(r.alive for r in b.rounds):
            return Sheet(self, ids, "One round at a time", ["A round is running now. Start this one when it is finished, or stop the other first."], "",
                         can_start=False, show_running=True, advanced=False)
        name = p.first_names() if first else row.name
        title = "Start the first round" if first else "%s %s" % ("Retune" if row.state == "retune" else "Tune", row.name)
        one = "%s will fight thousands of practice fights on this computer, trying small changes and keeping what works." % name
        if not first and row.group == "extra":
            one = "%s will be practised many times on this computer, trying small changes and keeping what works." % name
        two = "Nothing changes until you choose to use it."
        try:
            also = [b.row(i).name for i in p.manifest(self.get_settings(), ids)["ships"] if i not in ids and b.row(i)]
        except (ValueError, OSError):
            also = []
        if also:
            joined = ", ".join(also[:-1]) + " and " + also[-1] if len(also) > 1 else "".join(also)
            two = "%s %s searched first, so %s a result too. %s" % (joined, "is" if len(also) == 1 else "are",
                                                                   "it gets" if len(also) == 1 else "they get", two)
        sec = b.measured_seconds(ids)
        how = hours(sec) if sec else "not measured yet"
        if fid == p.card_id:
            est = p.estimate(self.get_settings())
            how = hours(sec) if sec else hours(est["hours75"] * 3600) if est else "not known"
            one, two = p.card_about, "%s %s" % (p.card_pause, two)
        sheet = Sheet(self, ids, title, [one, two], how)
        if row is not None and row.f.manifest:
            sheet.drop_world()
        if fid == p.card_id:
            sheet.guard()
        return sheet

    def open_sheet(self, fid):
        self.sheet = self.make_sheet(fid)
        self.sheet.finished.connect(lambda *_: setattr(self, "sheet", None))
        self.sheet.open()

    # ---- the running round ----------------------------------------------------------------------------------------------------------------------

    def draw_run(self, lay, r):
        b, c = self.board, self.colors
        lay.addWidget(button("← Back to the list", "back", lambda: self.show_view("list"), quiet=True), 0, Qt.AlignLeft)
        why = b.paused_why(r) if r.alive else ""
        playing = self.game_running(r)
        pm = b.pm()
        unit = pm.unit_of(r.dir)
        controllable = bool(r.alive and unit and unit != "none")
        asked, why = why == "asked", "" if why == "asked" else why
        banner, color = "", c["run"]
        if r.failed:
            head, banner, color = "Stopped with a problem", "%s\nNothing is lost: finished work is kept. Try again goes on where it was." % b.failure_text(r), c["bad"]
        elif not r.alive:
            head, banner, color = "Stopped before it finished", "The computer was restarted or the round was cut off. It continues where it was.", c["warn"]
            if os.path.exists(os.path.join(r.dir, "hand_pause")):
                banner += "\nPaused by you: after Continue it stays paused until you press Continue again."
        elif why == "hand":
            head, color = "Paused by you", c["warn"]
            banner = "You paused this. It stays paused until you press Continue, even after a game closes." + (" A game is running right now." if playing else "")
        elif why == "all":
            head, color = "Paused by you", c["warn"]
            banner = "Everything on this computer was paused by hand, outside this app. Lift that pause to go on."
        elif why == "game":
            head, banner = "Paused while you play", "A game is running. It continues by itself about a minute after you close the game."
        else:
            head = "Running"
            if playing:
                color = c["warn"]
                banner = ('A game is running and "Pause while I play" is off, so both share the computer.' if not b.pp().while_play(r.dir)
                          else "A game is running. This round pauses in a few seconds." if r.rs.get("pause_aware")
                          else "A game is running. This round does not pause by itself.")
            if asked:
                banner, color = "A pause is asked for, this round has not taken it.", c["warn"]
        if not r.alive and b.refusal(r):
            banner, color = "%s\nIt did not go on: %s" % (banner, b.refusal(r)), c["bad"]
        lay.addWidget(label("%s: %s" % (head, b.names(r.ids)), "h2"))
        if banner:
            f, v = frame("banner")
            f.setStyleSheet("QFrame[role=\"banner\"] { border: 2px solid %s; }" % color)
            v.addWidget(label(banner))
            lay.addWidget(f)
        gear = b.is_card(r)
        p = b.card_progress(r) if gear else b.progress(r)
        card, v = frame("card")
        if gear:
            v.addWidget(label("%d%% done" % int(100 * p["fraction"]), "big"))
        else:
            total = p["total"]
            v.addWidget(label("Step %d of %d" % (min(p["done"] + 1, total), total) if total else "Getting ready", "big"))
        bar = QProgressBar()
        bar.setRange(0, 1000)
        bar.setValue(int(1000 * p["fraction"]))
        bar.setTextVisible(False)
        bar.setProperty("stopped", bool(why or not r.alive))
        bar.setAccessibleName("Part of the round finished" if gear else "Steps finished")
        v.addWidget(bar)
        unknown = {"redo": "not shown while it goes over finished work", "over": "longer than estimated"}.get(p.get("why"), "not measured yet")
        left = "Time left: %s" % unknown if p["left"] is None else "%s left%s" % (hours(p["left"]), " once it runs again" if why or not r.alive else "")
        v.addWidget(label(left[0].upper() + left[1:], "h3"))
        if gear:
            if p["why"] != "redo":
                v.addWidget(label("An estimate. The last checks differ a lot from fight to fight.", "dim"))
            self.draw_parts(v, p["parts"], stopped="Stopped" if not r.alive else "Paused" if why else "")
        else:
            v.addWidget(label(p["step"] + "."))
        h = QHBoxLayout()
        if not r.alive:
            h.addWidget(button("Try again" if r.failed else "Continue", "retry", lambda: self.do(lambda: b.retry(r)), main=True))
            h.addWidget(button("Set it aside", "aside", lambda: (self.do(lambda: b.set_aside(r), redraw=False), self.show_view("list"))))
        else:
            if controllable:
                if why == "hand":
                    h.addWidget(button("Continue", "pause", lambda: self.do(lambda: b.cont(r)), main=True))
                elif why != "all":
                    h.addWidget(button("Pause", "pause", lambda: self.do(lambda: b.pause(r))))
            h.addWidget(button("Press again to stop (finished work is kept)" if self.stop_armed else "Stop", "stop", lambda: self.stop(r)))
        h.addStretch(1)
        v.addLayout(h)
        if self.note:
            v.addWidget(label(self.note, color=c["bad"]))
        lay.addWidget(card)
        if not r.alive:
            return
        card, v = frame("card")
        if controllable:
            h = QHBoxLayout()
            h.addWidget(label("How hard may it work", wrap=False))
            slider = QSlider(Qt.Horizontal)
            slider.setObjectName("power")
            slider.setAccessibleName("How hard may it work, percent of the processor")
            slider.setRange(10, 100)
            slider.setSingleStep(10)
            slider.setPageStep(10)
            slider.setValue(b.power_of(r))
            out = label("%d%%" % slider.value(), wrap=False)
            slider.valueChanged.connect(lambda val: (out.setText("%d%%" % val), None if slider.isSliderDown() else self.do(lambda: b.set_power(r, val), redraw=False)))
            slider.sliderReleased.connect(lambda: self.do(lambda: b.set_power(r, slider.value()), redraw=False))
            h.addWidget(slider, 1)
            h.addWidget(out)
            v.addLayout(h)
            play = QCheckBox("Pause while I play")
            play.setObjectName("whileplay")
            play.setChecked(b.pp().while_play(r.dir))
            aware = bool(r.rs.get("pause_aware"))
            play.setEnabled(aware)
            play.toggled.connect(lambda on: self.do(lambda: b.set_while_play(r, on)))
            v.addWidget(play)
            if not aware:
                v.addWidget(label("This round was started by an older version, so it cannot pause for a game by itself.", "dim"))
        h = QHBoxLayout()
        for key, what in (("load", "processor load"), ("temp", "processor temperature"), ("watts", "processor power")):
            f, m = frame("meter")
            val = label("", "h2", wrap=False)
            val.setObjectName("meter:" + key)
            m.addWidget(val)
            m.addWidget(label(what, "dim"))
            self.meter_labels[key] = val
            h.addWidget(f, 1)
        v.addLayout(h)
        v.addWidget(label("After a restart of the computer, open this app and press Continue. A pause you made stays.", "dim"))
        lay.addWidget(card)

    def update_meters(self):
        if not self.meter_labels:
            return
        m = self.meters.read()
        for key, unit in (("load", "%d%%"), ("temp", "%d °C"), ("watts", "%d W")):
            try:
                self.meter_labels[key].setText("not reported" if m[key] is None else unit % m[key])
            except RuntimeError:       # the page was redrawn
                pass

    def stop(self, r):
        if not self.stop_armed:
            self.stop_armed = True
            self.render(force=True)
            return
        self.do(lambda: self.board.stop(r), redraw=False)
        self.show_view("list")

    def do(self, fn, redraw=True):
        """Run an action on a round; what goes wrong is said on the page, never swallowed."""
        try:
            fn()
            self.note = ""
        except Exception as e:     # noqa: BLE001 - shown to the user
            self.note = "That did not work: %s" % e
            redraw = True
        self.stop_armed = False
        if redraw:
            # redraw after the signal that called us has returned: its widget is about to be replaced
            QTimer.singleShot(0, lambda: (self.board.refresh(), self.render(force=True)))

    # ---- the card ---------------------------------------------------------------------------------------------------------------------------------

    def draw_parts(self, lay, parts, stopped=""):
        for part in parts:
            rule, _ = frame("rule")
            lay.addWidget(rule)
            h = QHBoxLayout()
            h.addWidget(label(part["name"], "h3"), 1)
            state = stopped if stopped and part["state"] == "Working" else part["state"]
            w = label(state, "h3", wrap=False)
            w.setObjectName("part:" + part["key"])
            h.addWidget(w)
            lay.addLayout(h)
            said = [part["detail"] or part["about"][0].upper() + part["about"][1:] + "."]
            if part.get("left") is not None:
                said.append("%s left for this part." % hours(part["left"]).capitalize())
            lay.addWidget(label(" ".join(said), "dim"))

    def draw_report(self, lay, round_dir, buttons=None):
        """A finished round's gear numbers, the mage's magicka and the potions. buttons(layout): the decision, under the potions."""
        p, c = self.profile, self.colors
        rep = p.card_report(runreader.summary(round_dir), lambda spec, old: results.sentence(p, names, spec, old))
        for note in rep["notes"]:
            lay.addWidget(label(note, color=c["warn"]))
        card, v = frame("card")
        for part in rep["parts"]:
            h = QHBoxLayout()
            h.addWidget(label(part["name"], "h3"), 1)
            w = label(part["state"], "h3", wrap=False)
            w.setObjectName("part:" + part["key"])
            h.addWidget(w)
            v.addLayout(h)
        lay.addWidget(card)
        card, v = frame("card")
        v.addWidget(label("Gear numbers", "h3"))
        v.addWidget(label(rep["gear"]))
        if rep["rows"]:
            g = QGridLayout()
            g.setHorizontalSpacing(16)
            g.setVerticalSpacing(2)
            for col, text in enumerate(("How much one point counts", "Before", "This round")):
                g.addWidget(label(text, "dim"), 0, col)
            line = 1
            for name, before, after, why in rep["rows"]:
                g.addWidget(label(name), line, 0)
                g.addWidget(label(before, wrap=False), line, 1)
                g.addWidget(label(after, wrap=False), line, 2)
                line += 1
                if why:
                    g.addWidget(label(why, "dim"), line, 0, 1, 3)
                    line += 1
            g.setColumnStretch(0, 1)
            v.addLayout(g)
            v.addWidget(label(p.gear_unmeasured, "dim"))
        if rep["mage"]:
            v.addWidget(label("How often the mage ran out of magicka", "h3"))
            for t in rep["mage"]:
                v.addWidget(label(t))
        lay.addWidget(card)
        card, v = frame("card")
        v.addWidget(label("Potions", "h3"))
        v.addWidget(label(rep["potions"]))
        for t in rep["values"][:8]:
            v.addWidget(label("•  " + t))
        if len(rep["values"]) > 8:
            v.addWidget(label("and %d smaller changes" % (len(rep["values"]) - 8), "dim"))
        if buttons:
            buttons(v)
        lay.addWidget(card)

    def draw_card(self, lay, row):
        b, p, c = self.board, self.profile, self.colors
        lay.addWidget(button("← Back to the list", "back", lambda: self.show_view("list"), quiet=True), 0, Qt.AlignLeft)
        lay.addWidget(label(row.name, "h2"))
        lay.addWidget(label(p.card_about))
        running = b.running()
        running = running if running and b.is_card(running) else None
        last = b.last_card_round()
        card, v = frame("card")
        v.addWidget(label("Before you start", "h3"))
        est = p.estimate(self.get_settings())
        if est:
            v.addWidget(label("How long: %s at full load (75%% of the processor). If you let it run beside a game at 45%%, %s. About half as "
                              "long if no potion rule turns out better." % (hours(est["hours75"] * 3600), hours(est["hours45"] * 3600))))
        else:
            v.addWidget(label("How long: not known, the simulator tools could not be asked."))
        v.addWidget(label(p.card_pause))
        v.addWidget(label("Nothing changes until you choose to use it."))
        if not running and not row.pending:
            self.draw_parts(v, [{"key": k, "name": n, "about": a, "state": "Not started", "detail": ""} for k, n, _, a in p.card_parts])
        blocker = "" if running or row.pending else b.blocker([row.id])
        if blocker:
            w = label(blocker, color=c["warn"])
            w.setObjectName("blocker")
            v.addWidget(w)
        h = QHBoxLayout()
        if running:
            h.addWidget(button("Show the running round", "showrunning", lambda: self.show_view("run"), main=True))
        elif row.pending:
            h.addWidget(button("Show the new result", "showresult", lambda: self.show_view("result", row.id), main=True))
        else:
            start = button("Start", "start", self.start_card, main=not blocker)
            start.setEnabled(not blocker)
            h.addWidget(start)
            h.addWidget(button("More options", "options", lambda: self.open_sheet(row.id), quiet=True))
        h.addStretch(1)
        v.addLayout(h)
        if self.note:
            v.addWidget(label(self.note, color=c["bad"]))
        lay.addWidget(card)
        if last and not row.pending:
            lay.addWidget(label("The last round", "h2"))
            self.draw_report(lay, last.dir)

    def start_card(self):
        try:
            self.board.start([self.profile.card_id])
        except (ValueError, OSError) as e:
            self.note = str(e)
            self.render(force=True)
            return
        QTimer.singleShot(0, lambda: self.show_view("run"))

    # ---- results ----------------------------------------------------------------------------------------------------------------------------------

    def result_of(self, row):
        return results.read(self.profile, self.get_settings(), row.pending.dir, row.id, names)

    def draw_result(self, lay, row):
        b, c = self.board, self.colors
        lay.addWidget(button("← Back to the list", "back", lambda: self.show_view("list"), quiet=True), 0, Qt.AlignLeft)
        lay.addWidget(label("%s: how did the round go?" % row.name, "h2"))
        waiting = [x for x in b.rows if x.pending]
        if len(waiting) > 1:
            grid = QGridLayout()
            for i, x in enumerate(waiting):
                chip = button(x.name, "chip:" + x.id, lambda f=x.id: self.show_view("result", f))
                chip.setCheckable(True)
                chip.setChecked(x.id == row.id)
                grid.addWidget(chip, i // 4, i % 4)
            lay.addLayout(grid)
        if not row.pending:
            self.view = "list"
            self.draw_list(lay)
            return
        res = self.result_of(row)
        if row.id == self.profile.card_id and "gear" in (runreader.summary(row.pending.dir).get("stages") or {}):
            self.draw_report(lay, row.pending.dir, buttons=lambda v: self.decision(v, row, res))
            return
        card, v = frame("card")
        v.addWidget(label("Did he get better?", "dim"))
        col = c[{"better": "good", "same": "warn", "worse": "bad", "blocked": "warn"}[res.verdict]]
        verdict = label(res.headline, "verdict")
        verdict.setObjectName("verdict")
        verdict.setStyleSheet("color: %s; font-size: 22pt; font-weight: 700;" % col)
        v.addWidget(verdict)
        v.addWidget(label(res.why))
        if res.changes:
            v.addWidget(label("What he does differently" if res.can_use else "What the round had tried", "h3"))
            for t in res.changes[:8]:
                v.addWidget(label("•  " + t))
            if len(res.changes) > 8:
                v.addWidget(label("and %d smaller changes" % (len(res.changes) - 8), "dim"))
        self.decision(v, row, res)
        lay.addWidget(card)

    def decision(self, v, row, res):
        """The two buttons of a waiting result, and what each means."""
        c, gear = self.colors, row.id == self.profile.card_id
        trial = gear and bool((runreader.summary(row.pending.dir).get("config") or {}).get("smoke"))   # a quick trial is never used
        can = res.can_use and not trial
        if gear and not res.can_use and res.verdict != "same":
            v.addWidget(label(res.why, color=c["warn"]))
        h = QHBoxLayout()
        text = "Use the potion rules" if gear else "Use all of them" if res.together else "Use this version"
        use = button(text, "use", lambda: self.use(row), main=can)
        use.setEnabled(can)
        h.addWidget(use)
        text = "Keep the old potion rules" if gear else "Keep the old ones" if res.together else "Keep the old one"
        h.addWidget(button(text, "keep", lambda: self.keep(row), main=not can))
        h.addStretch(1)
        v.addLayout(h)
        if can:
            v.addWidget(label(results.USED, "dim"))
        if self.note:
            v.addWidget(label(self.note, color=c["bad"]))
        old = "The old one is how he behaves today, without tuning. " if row.state == "not" and not gear else ""
        v.addWidget(label(old + "You can tune again at any time.", "dim"))

    def use(self, row):
        d = row.pending.dir
        self.board.refresh()
        try:
            if held := self.board.hold_use():
                raise ValueError(held)
            results.use(self.profile, self.get_settings(), d, row.id, names)
        except results.PartlyDone as e:
            self.say_on_list(str(e))
            return
        except (ValueError, OSError) as e:
            self.note = "Nothing was changed. %s" % e
            self.render(force=True)
            return
        self.next_result()

    def keep(self, row):
        try:
            results.keep(self.profile, self.get_settings(), row.pending.dir, row.id, names)
        except (ValueError, OSError) as e:
            self.note = "That did not work: %s" % e
            self.render(force=True)
            return
        self.next_result()

    def undo(self, last):
        if self.undo_armed != last["id"]:
            self.undo_armed, self.note = last["id"], ""
            QTimer.singleShot(0, lambda: self.render(force=True))
            return
        self.board.refresh()
        said = ""
        try:
            if held := self.board.hold_use():
                raise ValueError(held)
            results.undo(self.profile, self.get_settings(), last)
        except results.PartlyDone as e:
            said = str(e)
        except (ValueError, OSError) as e:
            said = "Nothing was changed. %s" % e
        QTimer.singleShot(0, lambda: self.say_on_list(said))

    def say_on_list(self, text):
        self.show_view("list")
        self.note = text
        self.render(force=True)

    def next_result(self):
        self.board.refresh()
        n = next((x for x in self.board.rows if x.pending), None)
        QTimer.singleShot(0, lambda: self.show_view("result", n.id) if n else self.show_view("list"))
