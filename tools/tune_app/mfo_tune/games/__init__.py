"""Game profiles: everything the simple window knows about one game (names, the list of followers and classes, paths, the commands of a round).
The window and board.py hold no game text of their own. A new game is a new module here plus its line in PROFILES
(tuning-lab/ADDING-A-GAME.md has the agreed shape). Results of two games never share a round folder or a table."""
from . import skyrim, starfield

PROFILES = [skyrim.PROFILE, starfield.PROFILE]


def get(key):
    return next((p for p in PROFILES if p.key == key), PROFILES[0])
