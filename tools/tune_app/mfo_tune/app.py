import sys

from PySide6.QtWidgets import QApplication

from .ui.home import HomeWindow


def main(argv=None):
    app = QApplication(argv or sys.argv)
    app.setApplicationName("MFO Tuning Lab")
    app.setDesktopFileName("mfo-tuning-lab")
    w = HomeWindow()
    w.show()
    return app.exec()
