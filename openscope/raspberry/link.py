"""The 2C23T on the other end of a USB cable.

The firmware answers in lines of text over a serial port (see "USB serial" in
the project's README). This module finds the port, keeps it open, turns the
lines into frames and settings, and sends commands. Standard library only.
"""

import errno
import glob
import os
import select
import threading
import time

import measure

try:
    import fcntl
    import termios
except ImportError:  # Windows: only the demo works there
    fcntl = termios = None

USB_ID = ("2e3c", "5720")
CODE_ZERO = 128
NOMINAL_CODES = 0.0377  # volts per code at 1 V/div, before the factory gain

TIMEBASES = [
    "50N", "100N", "200N", "500N", "1U", "2U", "5U", "10U", "20U", "50U", "100U", "200U", "500U",
    "1M", "2M", "5M", "10M", "20M", "50M", "100M", "200M", "500M", "1S", "2S", "5S", "10S",
]
VDIVS = [0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10]
TRIGGER_MODES = ["AUTO", "NORM", "SINGLE", "FREE"]
WAVE_COUNT = 16


def seconds(label):
    """'500U' -> 0.0005"""
    # As text, so that the result is exactly 0.0002 and the page can look it up.
    return float(label[:-1] + {"N": "e-9", "U": "e-6", "M": "e-3", "S": ""}[label[-1]])


def volts(label):
    """'200M' -> 0.2, '1V' -> 1.0"""
    return float(label[:-1] + {"M": "e-3", "V": ""}[label[-1]])


def point_seconds(timebase):
    """Time between two of the 250 points of a frame."""
    # From 500 ns/div on, 25 samples make a division. Faster than that the
    # firmware stretches fewer samples over the 249 steps of the screen.
    return timebase / 25 if timebase > 4e-7 else timebase * 10 / 249


def find_port():
    """The serial port of a connected 2C23T, or None."""
    for path in sorted(glob.glob("/sys/class/tty/ttyACM*")):
        usb = os.path.dirname(os.path.realpath(os.path.join(path, "device")))
        try:
            found = tuple(open(os.path.join(usb, name)).read().strip().lower() for name in ("idVendor", "idProduct"))
        except OSError:
            continue
        if found == USB_ID:
            return "/dev/" + os.path.basename(path)
    return None


class SerialPort:
    def __init__(self, path):
        self.name = path
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            # Raw: without it the terminal layer would echo every frame back.
            mode = termios.tcgetattr(self.fd)
            mode[0] = mode[1] = mode[3] = 0
            mode[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
            mode[4] = mode[5] = termios.B115200
            mode[6][termios.VMIN], mode[6][termios.VTIME] = 0, 0
            termios.tcsetattr(self.fd, termios.TCSANOW, mode)
            termios.tcflush(self.fd, termios.TCIOFLUSH)
            fcntl.ioctl(self.fd, termios.TIOCEXCL)
        except (OSError, termios.error) as e:
            os.close(self.fd)
            raise OSError(e.args[0], "serial port") from e  # termios has its own kind of error

    def read(self, timeout):
        if not select.select([self.fd], [], [], timeout)[0]:
            return b""
        data = os.read(self.fd, 4096)
        if not data:
            raise OSError(errno.EIO, "unplugged")
        return data

    def write(self, data):
        # One write is one USB packet, and the firmware takes one command from each.
        select.select([], [self.fd], [], 0.5)
        os.write(self.fd, data)

    def close(self):
        os.close(self.fd)


class Link(threading.Thread):
    """Keeps the device connected. `publish(kind, data)` gets every news."""

    def __init__(self, publish, port=None, opener=None):
        super().__init__(daemon=True)
        self.publish = publish
        self.wanted = port
        self.opener = opener or self.open_serial
        self.port = None
        self.lock = threading.RLock()
        self.write_lock = threading.Lock()
        self.reply = threading.Condition()
        self.pieces = {}
        self.record_busy = threading.Lock()
        self.stopping = False
        self.frame_seq = 0
        self.last_frame = None
        self.reset()

    def reset(self):
        with self.lock:
            self.state = {
                "connected": False, "port": None, "problem": None, "version": None, "hardware": None,
                "mode": None, "full": False,
                "scope": {"tb": None, "run": None, "trig_mode": None, "trig_ch": None, "edge": None,
                          "level": None, "pos": 0, "points": 0, "record_trigger": 0, "sample_s": 0},
                "ch": [{"on": True, "vdiv": None, "dc": None, "x10": None, "gain": 1.0} for _ in range(2)],
                "gen": {"on": None, "hz": None, "wave": None, "amp": None, "duty": None},
            }
            self.record_frame = None
            self.pending = None

    # --- Port ---------------------------------------------------------------

    def open_serial(self):
        path = self.wanted or find_port()
        if not path:
            raise FileNotFoundError("no device")
        return SerialPort(path)

    def run(self):
        while not self.stopping:
            try:
                port = self.opener()
            except OSError as e:
                self.disconnected(e)
                time.sleep(1)
                continue
            try:
                self.serve(port)
            except OSError as e:
                self.port = None
                port.close()
                self.disconnected(e)
                time.sleep(0.5)

    def disconnected(self, error):
        # Only "it is there but may not be opened" deserves its own message.
        problem = {errno.EACCES: "permiso", errno.EBUSY: "ocupado"}.get(getattr(error, "errno", None), "cable")
        with self.lock:
            if not self.state["connected"] and self.state["problem"] == problem:
                return
            self.reset()
            self.state["problem"] = problem
        with self.reply:
            self.pieces.clear()
            self.reply.notify_all()
        self.changed()

    def serve(self, port):
        self.reset()
        self.port = port
        with self.lock:
            self.state.update(connected=True, port=port.name)
        self.changed()
        for command in ("VER?", "MODE:SCOPE", "GEN:?", "GEN:DUTY:?"):
            self.send(command)
        rest = b""
        ask = 0
        last_data = time.monotonic()
        while not self.stopping:
            now = time.monotonic()
            if now >= ask:
                ask = now + 1
                self.send("SCOPE:?")
                self.send("GEN:?")
                if self.state["version"] is None:
                    self.send("VER?")
            data = port.read(0.1)
            if data:
                last_data = now
                self.set_problem(None)
                *lines, rest = (rest + data).split(b"\n")
                rest = rest[-4096:]
                for line in lines:
                    try:
                        self.line(line.decode("ascii").strip())
                    except (ValueError, IndexError, KeyError):
                        pass  # a line cut by plugging in; the next one is whole
            elif now - last_data > 3:
                self.set_problem("mudo")

    def set_problem(self, problem):
        if self.state["problem"] != problem:
            self.state["problem"] = problem
            self.changed()

    def send(self, command):
        data = (command + "\n").encode("ascii")
        if len(data) >= 32:
            raise ValueError("command too long")
        port = self.port
        if not port:
            return False
        with self.write_lock:
            port.write(data)
            time.sleep(0.003)
        return True

    def changed(self):
        self.publish("estado", self.snapshot())

    def snapshot(self):
        with self.lock:
            s = self.state
            return dict(s, scope=dict(s["scope"]), ch=[dict(c) for c in s["ch"]], gen=dict(s["gen"]))

    # --- What the device says -------------------------------------------------

    def line(self, text):
        if not text.startswith("$"):
            return
        kind, *f = text[1:].split(",")
        handler = getattr(self, "on_" + kind.lower(), None)
        if handler:
            handler(f)

    def update(self, group, **values):
        with self.lock:
            target = self.state if group is None else self.state[group]
            before = dict(target)
            target.update(values)
            different = before != target
        if different:
            self.changed()

    def on_ver(self, f):
        self.update(None, version=f[0], hardware=f[1])

    def on_mode(self, f):
        self.update(None, mode=f[0])
        if f[0] == "DMM":
            self.leave_meter()

    def on_dmm(self, f):
        self.on_mode(["DMM"])

    def leave_meter(self):
        # With the Raspberry connected the device is an oscilloscope and a generator.
        self.send("MODE:SCOPE")
        self.publish("aviso", {"texto": "multimetro"})

    def on_gen(self, f):
        on, hz, wave, amp = (int(v) for v in f)
        self.update("gen", on=bool(on), hz=hz, wave=wave, amp=amp / 10)

    def on_duty(self, f):
        self.update("gen", duty=int(f[0]))

    def on_state(self, f):
        v = [int(x) for x in f]
        with self.lock:
            first = not self.state["full"]
            self.state["full"] = True
            self.record_frame = v[7]
        self.update("scope", tb=v[0], run=bool(v[1]), trig_mode=TRIGGER_MODES[v[2]], trig_ch=v[3],
                    edge="FALL" if v[4] else "RISE", level=v[5] / 1000, pos=v[6] / 120,
                    points=v[8], record_trigger=v[9], sample_s=v[10] * 1e-12)
        if first:
            self.changed()

    def on_chan(self, f):
        n, on, rng, dc, x10, code = (int(x) for x in f)
        nominal = VDIVS[rng] * (10 if x10 else 1) * NOMINAL_CODES
        with self.lock:
            channel = self.state["ch"][n - 1]
            before = dict(channel)
            channel.update(on=bool(on), vdiv=rng, dc=bool(dc), x10=bool(x10), gain=code * 1e-8 / nominal)
            different = before != channel
        if different:
            self.changed()

    def on_scope(self, f):
        tb, v1, v2, f1, _, f2, _, run, on1, on2 = f
        self.finish_frame()
        self.pending = {
            "tb": seconds(tb), "run": run == "1", "missing": {n for n, on in ((1, on1), (2, on2)) if on == "1"},
            "ch": [{"on": on == "1", "vdiv": volts(v), "freq": int(hz), "raw": None}
                   for on, v, hz in ((on1, v1, f1), (on2, v2, f2))],
        }
        with self.lock:
            s = self.state
            quiet = {"mode": "SCOPE"}
            if not s["full"]:  # firmware without SCOPE:? still tells this much
                s["scope"]["tb"] = TIMEBASES.index(tb)
                for channel, on in zip(s["ch"], (on1, on2)):
                    channel["on"] = on == "1"
            changed = s["scope"]["run"] != self.pending["run"] or s["mode"] != "SCOPE"
            s["scope"]["run"] = self.pending["run"]
        self.update(None, **quiet)
        if changed:
            self.changed()

    def on_wave(self, f):
        n = int(f[0])
        raw = bytes.fromhex(f[1])
        if not self.pending or n not in self.pending["missing"] or len(raw) < 100:
            return
        self.pending["missing"].discard(n)
        self.pending["ch"][n - 1]["raw"] = raw
        if not self.pending["missing"]:
            self.finish_frame()

    def finish_frame(self):
        frame, self.pending = self.pending, None
        if not frame or not any(c["raw"] for c in frame["ch"]):
            return
        self.frame_seq += 1
        step = point_seconds(frame["tb"])
        out = {"n": self.frame_seq, "tb": frame["tb"], "run": frame["run"], "dt": step, "ch": []}
        for i, c in enumerate(frame["ch"]):
            if not c["raw"]:
                out["ch"].append(None)
                continue
            scale = c["vdiv"] * NOMINAL_CODES * self.state["ch"][i]["gain"]
            out["ch"].append({"vdiv": c["vdiv"], "scale": scale, "raw": c["raw"].hex(),
                              "m": measure.measure(c["raw"], scale, step, c["freq"])})
        self.last_frame = out
        self.publish("cuadro", out)

    # --- The whole capture ----------------------------------------------------

    def on_rec(self, f):
        with self.reply:
            self.pieces[(int(f[1]), int(f[2]))] = (int(f[0]), bytes.fromhex(f[3]))
            self.reply.notify_all()

    def piece(self, ch, offset):
        for _ in range(4):
            with self.reply:
                self.pieces.pop((ch, offset), None)
            if not self.send("SCOPE:REC:%d:%d" % (ch, offset)):
                return None
            with self.reply:
                if self.reply.wait_for(lambda: (ch, offset) in self.pieces or not self.port, 0.4):
                    return self.pieces.pop((ch, offset), None)
        return None

    def record(self):
        """All the points behind a stopped screen, or None."""
        with self.record_busy:
            state = self.snapshot()
            scope = state["scope"]
            if not state["full"] or scope["run"] or not scope["points"]:
                return None
            frames = set()
            channels = []
            for ch in (1, 2):
                raw = b""
                while state["ch"][ch - 1]["on"] and len(raw) < scope["points"]:
                    got = self.piece(ch, len(raw))
                    if not got:
                        return None
                    if not got[1]:
                        break
                    frames.add(got[0])
                    raw += got[1]
                channels.append(raw)
            if len(frames) != 1 or not any(channels):
                return None  # it was running again
            out = {"dt": scope["sample_s"], "trigger": scope["record_trigger"], "ch": []}
            for raw, c in zip(channels, state["ch"]):
                vdiv = VDIVS[c["vdiv"]] * (10 if c["x10"] else 1) if raw else None
                out["ch"].append({"vdiv": vdiv, "scale": vdiv * NOMINAL_CODES * c["gain"], "raw": raw.hex()} if raw else None)
            return out
