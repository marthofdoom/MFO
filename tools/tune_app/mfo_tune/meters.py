"""How busy and how warm this computer is, from /proc and /sys. None = this computer does not report it (never guessed)."""
import glob
import time

_CPU_SENSORS = ("k10temp", "coretemp", "zenpower")
_RAPL = "/sys/class/powercap/intel-rapl:0/energy_uj"


def _read(p):
    try:
        with open(p) as f:
            return f.read().strip()
    except OSError:
        return ""


class Meters:
    def __init__(self):
        self.cpu = self.energy = None

    def read(self):
        """-> {"load": percent | None, "temp": degrees C | None, "watts": W | None} of the processor."""
        load = temp = watts = None
        try:
            v = [int(x) for x in _read("/proc/stat").split("\n")[0].split()[1:9]]
            total, idle = sum(v), v[3] + v[4]
            if self.cpu and total > self.cpu[0]:
                load = round(100.0 * (1 - (idle - self.cpu[1]) / (total - self.cpu[0])))
            self.cpu = (total, idle)
        except (ValueError, IndexError):
            pass
        for h in glob.glob("/sys/class/hwmon/hwmon*"):
            if _read(h + "/name") in _CPU_SENSORS and _read(h + "/temp1_input").isdigit():
                temp = round(int(_read(h + "/temp1_input")) / 1000.0)
                break
        e = _read(_RAPL)
        if e.isdigit():
            now = time.time()
            if self.energy and now > self.energy[0] and int(e) >= self.energy[1]:
                watts = round((int(e) - self.energy[1]) / 1e6 / (now - self.energy[0]))
            self.energy = (now, int(e))
        return {"load": load, "temp": temp, "watts": watts}
