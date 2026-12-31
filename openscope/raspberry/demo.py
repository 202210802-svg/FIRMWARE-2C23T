"""A pretend 2C23T, to look at the application without the device.

It speaks the protocol of the firmware. CH1 sees a 1 kHz calibration signal and
CH2 the output of the generator, as if a cable joined them.
"""

import math
import random
import threading
import time

import link

GAIN = 1.02  # the factory gain of a real unit is never exactly the nominal one
ROLL = link.TIMEBASES.index("100M")


def wave(kind, p, duty):
    """One period of the generator's signals, 0..1, at the phase `p`."""
    s = math.sin(2 * math.pi * p)
    if kind == 1:
        return 1.0 if p < duty else 0.0
    if kind == 2:
        return p
    if kind == 3:
        return max(s, 0)
    if kind == 4:
        return abs(s)
    if kind == 5:
        return min(int(p * 5), 4) / 4
    if kind == 6:
        return 1 - min(int(p * 5), 4) / 4
    if kind in (7, 8):
        rise = (1 - math.exp(-5 * p)) / (1 - math.exp(-5))
        return rise if kind == 7 else 1 - rise
    if kind == 9:
        return 1.0
    if kind == 10:
        v = s + math.sin(6 * math.pi * p) / 2 + math.sin(10 * math.pi * p) / 3
        return min(max((v + 1) / 2, 0), 1)
    if kind == 11:
        return 1 - p / duty if p < duty else 0.0
    if kind == 12:
        return 1 / (1 + ((p - 0.5) * 11) ** 2)
    if kind == 13:
        return p / duty if p < duty else (1 - p) / (1 - duty) if duty < 1 else 0.0
    if kind == 14:
        return random.random()
    if kind == 15:
        return 0.0
    return 0.5 + 0.5 * s


class DemoDevice:
    name = "demo"

    def __init__(self):
        self.out = bytearray()
        self.ready = threading.Condition()
        self.closed = False
        self.mode = "SCOPE"
        self.run = True
        self.tb = link.TIMEBASES.index("500U")
        self.vdiv, self.on, self.dc, self.x10 = [5, 5], [1, 1], [1, 1], [0, 0]
        self.trig, self.src, self.edge, self.level, self.pos = 0, 0, 0, 1.0, 0
        self.gen = {"on": 1, "hz": 1500, "wave": 0, "amp": 20, "duty": 50}
        self.frame = 0
        self.record = None
        threading.Thread(target=self.loop, daemon=True).start()

    # The three calls Link makes on a serial port.
    def read(self, timeout):
        with self.ready:
            self.ready.wait_for(lambda: self.out, timeout)
            data, self.out = bytes(self.out), bytearray()
            return data

    def write(self, data):
        self.command(data.decode("ascii").strip())

    def close(self):
        self.closed = True

    def say(self, text):
        with self.ready:
            if len(self.out) < 4096:  # like the device, drop what nobody reads
                self.out += text.encode("ascii") + b"\r\n"
            self.ready.notify_all()

    # --- Signals ------------------------------------------------------------

    def input(self, ch, t):
        if ch == 0:
            v = 3.3 if (t * 1000) % 1 < 0.5 else 0.0
            mean = 1.65
        else:
            g = self.gen
            top = g["amp"] / 10 if g["on"] else 0.0
            v = top * wave(g["wave"], (t * g["hz"]) % 1, g["duty"] / 100)
            mean = top / 2
        return v if self.dc[ch] else v - mean

    def scale(self, ch):
        return link.VDIVS[self.vdiv[ch]] * link.NOMINAL_CODES * GAIN

    def code(self, ch, t):
        v = 128 + self.input(ch, t) / self.scale(ch) + random.gauss(0, 0.35)
        return min(max(int(v + 0.5), 0), 255)

    def step(self):
        return max(link.seconds(link.TIMEBASES[self.tb]) / 25, 20e-9)

    def capture(self):
        """2048 points a channel, and the point where the trigger fired."""
        step = self.step()
        start = time.time() % 1000
        out = [[self.code(ch, start + i * step) for i in range(2048)] if self.on[ch] else [] for ch in (0, 1)]
        shown = 250 if self.tb >= 3 else max(int(10 * link.seconds(link.TIMEBASES[self.tb]) / step), 2)
        left = int((self.pos + 120) * shown / 240)
        source = out[self.src]
        level = 128 + self.level / (self.scale(self.src) * (10 if self.x10[self.src] else 1))
        locked = None
        for i in range(left + 2, 2040 - (shown - left)) if source and self.trig != 3 else ():
            a, b = source[i - 1], source[i]
            if (a <= level < b) if not self.edge else (a >= level > b):
                locked = i
                break
        if locked is None and self.trig in (1, 2):
            return
        self.record = {"data": out, "trigger": 1024 if locked is None else locked, "left": left, "shown": shown}
        self.frame += 1
        if self.trig == 2:
            self.run = False

    def roll(self):
        step = link.seconds(link.TIMEBASES[self.tb]) / 25
        last = int(time.time() / step)
        out = [[self.code(ch, (last - 249 + i) * step * 1.0007) for i in range(250)] if self.on[ch] else []
               for ch in (0, 1)]
        self.record = {"data": out, "trigger": 0, "left": 0, "shown": 250}
        self.frame += 1

    def loop(self):
        while not self.closed:
            if self.mode == "SCOPE":
                if self.run:
                    self.roll() if self.tb >= ROLL else self.capture()
                self.show()
            time.sleep(0.066)

    def show(self):
        labels = [link.VDIVS[r] * (10 if x else 1) for r, x in zip(self.vdiv, self.x10)]
        labels = ["%dM" % round(v * 1000) if v < 1 else "%dV" % v for v in labels]
        hz = [1000 if self.on[0] else 0, self.gen["hz"] if self.on[1] and self.gen["on"] and self.gen["wave"] not in (9, 14, 15) else 0]
        self.say("$SCOPE,%s,%s,%s,%d,0,%d,0,%d,%d,%d" % (
            link.TIMEBASES[self.tb], labels[0], labels[1], hz[0], hz[1], self.run, self.on[0], self.on[1]))
        r = self.record
        for ch in (0, 1) if r else ():
            data = r["data"][ch]
            if not self.on[ch] or not data:
                continue
            start = r["trigger"] - r["left"]
            points = []
            for x in range(250):
                at = start + x * (r["shown"] if r["shown"] < 250 else 249) / 249
                i = min(int(at), len(data) - 2)
                points.append(int(data[i] + (data[i + 1] - data[i]) * (at - i) + 0.5) if r["shown"] < 250 else data[min(int(at + 0.5), len(data) - 1)])
            self.say("$WAVE,%d,%s" % (ch + 1, bytes(points).hex().upper()))

    # --- Commands -------------------------------------------------------------

    def command(self, text):
        head, _, arg = text.partition(":")
        if text == "VER?":
            self.say("$VER,demo,PC")
        elif head == "MODE" and arg in ("SCOPE", "GEN", "DMM"):
            if self.mode != arg:
                self.mode = arg
                self.say("$MODE," + arg)
        elif head == "GEN":
            self.generator(arg)
        elif head == "SCOPE" and self.mode == "SCOPE":
            self.scope(arg)

    def generator(self, arg):
        name, _, value = arg.partition(":")
        g = self.gen
        if name == "RUN":
            g["on"] = 1
        elif name == "STOP":
            g["on"] = 0
        elif name == "DUTY":
            if value != "?":
                g["duty"] = min(max(int(value), 1), 100)
            self.say("$DUTY,%d" % g["duty"])
        elif name == "FREQ":
            g["hz"] = min(max(int(value), 1), 2000000)
        elif name == "WAVE" and int(value) < link.WAVE_COUNT:
            g["wave"] = int(value)
        elif name == "AMP":
            g["amp"] = min(max(int(value), 1), 33)
        self.say("$GEN,%d,%d,%d,%d" % (g["on"], g["hz"], g["wave"], g["amp"]))

    def scope(self, arg):
        name, _, value = arg.partition(":")
        frozen = not self.run and self.record
        if name == "?":
            r = self.record or {"data": [[], []], "trigger": 0}
            points = max(len(d) for d in r["data"]) if self.tb < ROLL else 0
            self.say("$STATE,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d" % (
                self.tb, self.run, self.trig, self.src + 1, self.edge, round(self.level * 1000), self.pos,
                self.frame, points, r["trigger"], round(self.step() * 1e12) if self.tb < ROLL else 0))
            for ch in (0, 1):
                probe = 10 if self.x10[ch] else 1
                self.say("$CHAN,%d,%d,%d,%d,%d,%d" % (ch + 1, self.on[ch], self.vdiv[ch], self.dc[ch], self.x10[ch],
                                                       round(self.scale(ch) * probe * 1e8)))
        elif name == "REC":
            ch, offset = (int(v) for v in value.split(":"))
            data = self.record["data"][ch - 1][offset:offset + 128] if self.record and self.tb < ROLL else []
            self.say("$REC,%d,%d,%d,%s" % (self.frame, ch, offset, bytes(data).hex().upper()))
        elif name == "RUN":
            self.run = True
        elif name == "STOP":
            self.run = False
        elif name == "AUTO":
            self.auto()
        elif name == "TB" and not frozen:
            self.tb = (self.tb + (1 if value == "+" else -1)) % 26 if value in "+-" else min(int(value), 25)
            self.record = None
        elif name == "TRIG":
            if value in link.TRIGGER_MODES:
                self.trig = link.TRIGGER_MODES.index(value)
            elif value in ("CH1", "CH2"):
                self.src = int(value[2]) - 1
                self.on[self.src] = 1
            elif value in ("RISE", "FALL"):
                self.edge = int(value == "FALL")
            else:
                self.level = int(value) / 1000
        elif name == "POS":
            self.pos = min(max(int(value), -120), 120)
        elif name in ("CH1", "CH2"):
            ch = int(name[2]) - 1
            if value in ("ON", "OFF"):
                self.on[ch] = int(value == "ON")
            elif value in ("AC", "DC") and not frozen:
                self.dc[ch] = int(value == "DC")
            elif value in ("X1", "X10"):
                self.x10[ch] = int(value == "X10")
            elif not frozen and value not in ("AC", "DC"):
                self.vdiv[ch] = (self.vdiv[ch] + (1 if value == "+" else -1)) % 9 if value in "+-" else min(int(value), 8)

    def auto(self):
        self.vdiv, self.dc, self.on = [5, 4 if self.gen["amp"] < 16 else 5], [1, 1], [1, 1]
        self.tb, self.level, self.pos, self.run = link.TIMEBASES.index("500U"), 1.0, 0, True
