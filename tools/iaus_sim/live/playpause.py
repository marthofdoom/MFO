"""iaus_sim/live/playpause.py -- PAUSE WHILE I PLAY and the pause by hand, held by the round's own runner (marth 12-21: "Could be built into
the tuner"), so both work with the tune app closed.

Two files in the round dir, written by the app (or by hand):
  <out>/hand_pause        present = paused by hand. A game that ends never undoes it. It survives a restart of the computer.
  <out>/pause_while_play  "off" = keep running during a game. Anything else, or no file = pause while a game runs (the default).
The computer-wide hand pause of the run-idler (PAUSE_ALL, read only) counts as a pause by hand too.

The runner freezes its own unit (priority.py's cgroup freezer) and thaws ONLY what it froze. Every pause by hand (the app, priority.py --pause)
leaves hand_pause, so it stays.
The run-idler unit on this machine touches gu-* / mfo-* SERVICES only, a round is a .scope, so the two never act on one unit."""
import os
import re
import time

import priority as P

# what counts as a game being played (from _tools/game-pause/game_pause.py)
GAME = re.compile(r"SteamLaunch AppId=\d+|(?:^|[/\\ ])(?:Starfield|SkyrimSE|SkyrimVR|sfse_loader|skse64_loader|Fallout4|FalloutNV)\.exe", re.I)
NOT_A_GAME = re.compile(r"\b(grep|rg|tail|less|vim?|nano)\b|game_pause|claude|LoadTest\.exe|winedump|objdump")
PAUSE_ALL = os.environ.get("MFO_PAUSE_ALL", "/mnt/gaming/modlists/Projects/_tools/game-pause/PAUSE")
GONE = 60   # seconds without a game before the round goes on


def game():
    """The running game's command text, or None. Own processes only. MFO_PLAY_DETECT=0 (tests) sees none."""
    if os.environ.get("MFO_PLAY_DETECT") == "0":
        return None
    for d in os.listdir("/proc"):
        if not d.isdigit() or int(d) == os.getpid():
            continue
        try:
            if os.stat("/proc/" + d).st_uid != os.getuid():
                continue
            with open("/proc/%s/cmdline" % d, "rb") as f:
                c = f.read().decode("utf-8", "replace").replace("\0", " ")
        except OSError:
            continue
        m = GAME.search(c)
        if m and not NOT_A_GAME.search(c):
            return m.group(0).strip()
    return None


def by_hand(out):
    return os.path.exists(os.path.join(out, "hand_pause")) or os.path.exists(PAUSE_ALL)


def while_play(out):
    return P.read_file(out, "pause_while_play") != "off"


class Keeper:
    """step() every few seconds: freeze or thaw the round's unit to match the two files and the game. -> "hand" | "game" | "" (why it rests)."""

    def __init__(self, out, unit, find_game=game, clock=time.time, gone=GONE):
        self.out, self.unit, self.find_game, self.clock, self.gone = out, unit, find_game, clock, gone
        self.last_game = None
        self.froze = False

    def why(self):
        if self.find_game():
            self.last_game = self.clock()
        if by_hand(self.out):
            return "hand"
        if while_play(self.out) and self.last_game is not None and self.clock() - self.last_game <= self.gone:
            return "game"
        return ""

    def step(self):
        why = self.why()
        if not P.unit_active(self.unit):
            return why
        frozen = P.freezer_state(self.unit) in ("frozen", "freezing")
        if why:
            if not frozen:
                P._systemctl(["freeze", self.unit], "pause")
                self.froze = True
            else:
                self.froze = True     # frozen at the click, or a pause by hand during a game: the reason is still there, so its end thaws
        elif frozen and self.froze:
            P._thaw_apply(self.out)   # thaws, then applies the level and cores set while it was frozen; leaves hand_pause alone
            self.froze = False
        elif not frozen:
            self.froze = False
        return why
