"""The simple window's look (the approved mock-up's colours), light and dark following the desktop. MFO_TUNE_THEME=light|dark forces one."""
import os

from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QGuiApplication, QPainter, QPen, QPixmap

LIGHT = dict(bg="#e9e6dc", panel="#f8f6ef", ink="#1d2a2b", dim="#56625f", line="#cfc9b8", accent="#0f6a66", accent_ink="#ffffff", brass="#9a6a12",
             good="#27703a", warn="#8a5a00", bad="#a4332a", run="#1d5fa8", none="#6d6a62")
DARK = dict(bg="#121919", panel="#1b2424", ink="#e8e4d6", dim="#9fada9", line="#32403f", accent="#5cc4b6", accent_ink="#08211f", brass="#d8ab52",
            good="#7fce8c", warn="#e5b350", bad="#ef8b7d", run="#83b8f2", none="#9a978d")
STATE_COLOR = {"tuned": "good", "retune": "warn", "running": "run", "not": "ink", "notready": "none"}
NEEDLE = {"tuned": 0, "retune": 38, "running": -18, "not": -62, "notready": None}


def colors():
    want = os.environ.get("MFO_TUNE_THEME")
    if not want:
        hints = QGuiApplication.styleHints()
        want = "dark" if getattr(hints, "colorScheme", None) and hints.colorScheme() == Qt.ColorScheme.Dark else "light"
    return DARK if want == "dark" else LIGHT


def qss(c):
    return """
QWidget#home, QWidget#page, QDialog { background: %(bg)s; color: %(ink)s; }
QScrollArea { border: none; background: %(bg)s; }
QWidget#home QLabel, QDialog QLabel { color: %(ink)s; background: transparent; font-size: 11pt; }
QLabel[role="title"] { font-size: 19pt; font-weight: 700; }
QLabel[role="h2"] { font-size: 15pt; font-weight: 700; }
QLabel[role="h3"] { font-size: 11pt; font-weight: 700; }
QLabel[role="big"] { font-size: 30pt; font-weight: 700; }
QLabel[role="verdict"] { font-size: 22pt; font-weight: 700; }
QLabel[role="lead"] { font-size: 12.5pt; }
QWidget#home QLabel[role="dim"], QDialog QLabel[role="dim"] { color: %(dim)s; font-size: 9.5pt; }
QFrame[role="card"] { background: %(panel)s; border: 1px solid %(line)s; border-radius: 10px; }
QFrame[role="rule"] { background: %(line)s; border: none; max-height: 1px; min-height: 1px; }
QFrame[role="meter"] { border: none; border-left: 3px solid %(brass)s; }
QFrame[role="banner"] { border: 2px solid %(line)s; border-radius: 8px; }
QPushButton { background: %(panel)s; color: %(ink)s; border: 1px solid %(line)s; border-bottom-width: 3px; border-radius: 6px; padding: 6px 13px; font-weight: 700; }
QPushButton:hover { border-color: %(accent)s; }
QPushButton:focus { border: 2px solid %(brass)s; border-bottom-width: 3px; padding: 5px 12px; }
QPushButton[main="true"] { background: %(accent)s; border-color: %(accent)s; color: %(accent_ink)s; }
QPushButton[main="true"]:focus { border-color: %(brass)s; }
QPushButton[quiet="true"] { background: transparent; border-color: transparent; color: %(accent)s; }
QPushButton[quiet="true"]:focus { border: 2px solid %(brass)s; }
QPushButton:checked { background: %(ink)s; color: %(bg)s; border-color: %(ink)s; }
QPushButton:disabled { color: %(none)s; }
QProgressBar { border: 2px solid %(ink)s; border-radius: 3px; background: transparent; max-height: 14px; }
QProgressBar::chunk { background: %(accent)s; }
QProgressBar[stopped="true"]::chunk { background: %(none)s; }
QComboBox, QLineEdit { background: %(panel)s; color: %(ink)s; border: 1px solid %(line)s; border-radius: 6px; padding: 4px; }
QComboBox:focus, QLineEdit:focus { border: 2px solid %(brass)s; }
QComboBox QAbstractItemView { background: %(panel)s; color: %(ink)s; }
QCheckBox { color: %(ink)s; spacing: 8px; font-size: 11pt; }
QCheckBox:focus { color: %(accent)s; }
QCheckBox::indicator { width: 16px; height: 16px; border: 2px solid %(dim)s; border-radius: 3px; background: %(panel)s; }
QCheckBox::indicator:checked { image: url(%(tick)s); border-color: %(accent)s; }
QSlider::groove:horizontal { height: 4px; background: %(line)s; border-radius: 2px; }
QSlider::sub-page:horizontal { background: %(accent)s; border-radius: 2px; }
QSlider::handle:horizontal { width: 14px; margin: -6px 0; border-radius: 7px; background: %(panel)s; border: 2px solid %(accent)s; }
QSlider::handle:horizontal:focus { border: 3px solid %(brass)s; }
QCheckBox::indicator:focus { border-color: %(brass)s; }
""" % dict(c, tick=os.path.join(os.path.dirname(os.path.abspath(__file__)), "tick.svg"))


def needle(state, c, ratio=1.0):
    """The row's gauge: where the needle stands says the state before the word does."""
    pm = QPixmap(int(30 * ratio), int(20 * ratio))
    pm.setDevicePixelRatio(ratio)
    pm.fill(Qt.transparent)
    p = QPainter(pm)
    p.setRenderHint(QPainter.Antialiasing)
    col = QColor(c[STATE_COLOR[state]])
    faint = QColor(col)
    faint.setAlphaF(0.4)
    p.setPen(QPen(faint, 2))
    p.drawArc(QRectF(2, 4, 26, 26), 0, 180 * 16)
    p.setPen(QPen(col, 2))
    p.drawLine(QPointF(15, 4), QPointF(15, 7))
    a = NEEDLE[state]
    if a is None:
        p.setPen(QPen(col, 2, Qt.DashLine))
        p.drawLine(QPointF(9, 17), QPointF(21, 17))
    else:
        p.translate(15, 17)
        p.rotate(a)
        p.drawLine(QPointF(0, 0), QPointF(0, -11))
        p.setBrush(col)
        p.drawEllipse(QPointF(0, 0), 2, 2)
    p.end()
    return pm
