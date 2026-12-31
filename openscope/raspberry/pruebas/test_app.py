"""Tests of the application. They need neither the device nor a Raspberry.

    python3 -m unittest discover -s pruebas

With `make virtual-device` done before, the last group also talks to the real
firmware, running on this computer behind a pseudo-terminal.
"""

import csv
import http.client
import json
import math
import os
import pty
import random
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import tty
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import demo  # noqa: E402
import hacer_pc  # noqa: E402
import link  # noqa: E402
import measure  # noqa: E402
import server  # noqa: E402

VIRTUAL = os.path.join(HERE, "..", "..", "build", "virtual-device")


def until(condition, seconds=8):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = condition()
        if value:
            return value
        time.sleep(0.02)
    raise AssertionError("it never happened")


class Measure(unittest.TestCase):
    def trace(self, f, noise=0.3):
        r = random.Random(1)
        return bytes(min(max(int(f(i) + 128.5 + r.gauss(0, noise)), 0), 255) for i in range(250))

    def test_sine(self):
        m = measure.measure(self.trace(lambda i: 60 * math.sin(2 * math.pi * i / 50)), 0.01, 1e-5)
        self.assertAlmostEqual(m["freq"], 2000, delta=5)
        self.assertAlmostEqual(m["vac"], 0.6 / math.sqrt(2), delta=0.005)
        self.assertAlmostEqual(m["vpp"], 1.2, delta=0.03)
        self.assertAlmostEqual(m["duty"], 50, delta=1)
        self.assertFalse(m["clip"])

    def test_square(self):
        m = measure.measure(self.trace(lambda i: 80 if i % 40 < 12 else 0), 0.05, 1e-3)
        self.assertAlmostEqual(m["duty"], 30, delta=0.5)
        self.assertAlmostEqual(m["period"], 0.04, delta=1e-4)
        self.assertLess(m["rise"], 1.01e-3)
        self.assertAlmostEqual(m["vavg"], 80 * 0.05 * 0.3, delta=0.12)  # 250 points are not whole periods

    def test_slow_edges(self):
        m = measure.measure(self.trace(lambda i: 50 * max(-1, min(1, math.sin(2 * math.pi * i / 125) * 4)), 0), 1, 1)
        self.assertAlmostEqual(m["rise"], m["fall"], delta=0.5)
        self.assertGreater(m["rise"], 6)

    def test_nothing_connected(self):
        m = measure.measure(self.trace(lambda i: 0), 0.01, 1e-5)
        self.assertIsNone(m["freq"])
        self.assertIsNone(m["duty"])

    def test_out_of_the_screen(self):
        self.assertTrue(measure.measure(self.trace(lambda i: 200 if i % 40 < 20 else 0), 0.01, 1e-5)["clip"])

    def test_device_frequency(self):
        slow = self.trace(lambda i: 60 * math.sin(2 * math.pi * i / 400))
        self.assertEqual(measure.measure(slow, 0.01, 1e-5, 250)["freq"], 250)


class Scales(unittest.TestCase):
    def test_labels(self):
        # The page finds the time/div by its exact value.
        with open(os.path.join(HERE, "..", "web", "app.js"), encoding="utf-8") as f:
            text = f.read()
        for name, values in (("TIEMPOS", [link.seconds(name) for name in link.TIMEBASES]), ("VOLTIOS", link.VDIVS)):
            listed = re.search(r"const %s = \[(.*?)\]" % name, text, re.S).group(1)
            self.assertEqual(values, [float(v) for v in listed.split(",")])
        self.assertEqual([link.volts(v) for v in ("20M", "500M", "1V", "100V")], [0.02, 0.5, 1, 100])


class Orders(unittest.TestCase):
    def test_only_known_commands_get_through(self):
        good = {
            "SCOPE:TB:25": {"que": "tiempo", "valor": 25},
            "SCOPE:CH2:8": {"que": "escala", "canal": 2, "valor": 8},
            "SCOPE:CH1:X10": {"que": "canal", "canal": 1, "valor": "X10"},
            "SCOPE:TRIG:-1250": {"que": "nivel", "valor": -1.25},
            "SCOPE:POS:-120": {"que": "posicion", "valor": -1},
            "GEN:FREQ:2000000": {"que": "gen_hz", "valor": 2000000},
            "GEN:AMP:33": {"que": "gen_voltios", "valor": 3.3},
        }
        for command, order in good.items():
            self.assertEqual(server.commands(order), [command])
            self.assertLess(len(command) + 1, 32)
        for order in ({}, {"que": "tiempo", "valor": 26}, {"que": "tiempo", "valor": "3\nSHOT"}, {"que": "tiempo", "valor": True},
                      {"que": "canal", "canal": 1, "valor": "ON\n"}, {"que": "canal", "canal": 3, "valor": "ON"},
                      {"que": "gen_hz", "valor": float("nan")}, {"que": "disparo", "valor": "100"}, {"que": "KEY", "valor": "MENU"}):
            with self.assertRaises((ValueError, TypeError), msg=order):
                server.commands(order)


class Web(unittest.TestCase):
    """The whole application on top of the simulator."""

    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory()
        cls.app = server.App(pretend=True, folder=cls.folder.name)
        cls.web = cls.app.serve("127.0.0.1", 0)
        cls.port = cls.web.server_address[1]
        threading.Thread(target=cls.web.serve_forever, daemon=True).start()
        until(lambda: cls.app.link.state["full"] and cls.app.link.last_frame)

    @classmethod
    def tearDownClass(cls):
        cls.app.link.stopping = True
        cls.web.shutdown()
        cls.web.server_close()
        cls.folder.cleanup()

    def ask(self, path, body=None, headers=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        headers = {"X-2C23T": "1", **(headers or {})}
        c.request("GET" if body is None else "POST", path, None if body is None else json.dumps(body), headers)
        r = c.getresponse()
        data = r.read()
        c.close()
        return r.status, data

    def order(self, **order):
        self.assertEqual(self.ask("/api/orden", order)[0], 200)

    def test_files(self):
        for path in server.FILES:
            status, data = self.ask(path)
            self.assertEqual(status, 200)
            self.assertTrue(data)
        for path in ("/server.py", "/../server.py", "/api/registros/../server.py", "/api/registros/registro-x.csv"):
            self.assertEqual(self.ask(path)[0], 404)

    def test_strangers_are_refused(self):
        order = {"que": "marcha", "valor": True}
        self.assertEqual(self.ask("/api/orden", order, {"X-2C23T": ""})[0], 403)
        self.assertEqual(self.ask("/api/orden", order, {"Host": "example.com"})[0], 403)
        self.assertEqual(self.ask("/", None, {"Host": "example.com"})[0], 403)
        self.assertEqual(self.ask("/", None, {"Host": "192.168.1.50:8080"})[0], 200)
        self.assertEqual(self.ask("/api/orden", {"que": "tiempo", "valor": 99})[0], 400)
        self.assertEqual(self.ask("/api/orden", [1])[0], 400)

    def test_events(self):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        c.request("GET", "/api/eventos")
        r = c.getresponse()
        seen = set()
        while not {"estado", "registro", "cuadro"} <= seen:
            line = r.readline().decode()
            if line.startswith("event: "):
                kind = line[7:].strip()
                data = json.loads(r.readline().decode()[6:])
                seen.add(kind)
                if kind == "cuadro":
                    self.assertEqual(len(bytes.fromhex(data["ch"][0]["raw"])), 250)
        c.close()

    def test_controls_and_capture(self):
        state = self.app.link.snapshot
        self.order(que="tiempo", valor=11)
        self.order(que="nivel", valor=1.2)
        self.order(que="disparo", valor="FALL")
        until(lambda: state()["scope"]["tb"] == 11 and state()["scope"]["level"] == 1.2 and state()["scope"]["edge"] == "FALL")
        until(lambda: self.app.link.last_frame["tb"] == 200e-6)
        self.order(que="marcha", valor=False)
        until(lambda: state()["scope"]["run"] is False and state()["scope"]["points"])
        status, data = self.ask("/api/captura")
        self.assertEqual(status, 200)
        record = json.loads(data)
        self.assertEqual([len(c["raw"]) for c in record["ch"]], [4096, 4096])
        self.assertAlmostEqual(record["dt"], 8e-6)
        raw, at = bytes.fromhex(record["ch"][0]["raw"]), record["trigger"]
        self.assertGreater(raw[at - 2], raw[at + 2])  # the falling edge is where it says
        self.order(que="marcha", valor=True)
        self.order(que="disparo", valor="RISE")
        until(lambda: state()["scope"]["run"])
        self.assertEqual(self.ask("/api/captura")[0], 409)

    def test_generator(self):
        gen = lambda: self.app.link.snapshot()["gen"]
        self.order(que="gen_hz", valor=1234)
        self.order(que="gen_onda", valor=1)
        self.order(que="gen_ciclo", valor=25)
        self.order(que="gen_voltios", valor=3.3)
        self.order(que="generador", valor=False)
        until(lambda: gen() == {"on": False, "hz": 1234, "wave": 1, "amp": 3.3, "duty": 25})

    def test_no_multimeter(self):
        self.app.link.send("MODE:DMM")
        until(lambda: self.app.link.state["mode"] == "SCOPE" and not self.app.link.port.closed)
        n = self.app.link.frame_seq
        until(lambda: self.app.link.frame_seq > n + 2)

    def test_recorder(self):
        self.assertEqual(self.ask("/api/registro", {"activo": True, "cada": 0.1})[0], 200)
        until(lambda: self.app.recorder.rows >= 5)
        self.assertEqual(self.ask("/api/registro", {"activo": False})[0], 200)
        saved = json.loads(self.ask("/api/registros")[1])
        self.assertEqual(len(saved), 1)
        point = self.ask("/api/registros/" + saved[0]["nombre"])[1].decode("utf-8-sig").splitlines()
        comma = self.ask("/api/registros/" + saved[0]["nombre"] + "?coma=1")[1].decode("utf-8-sig").splitlines()
        self.assertGreaterEqual(len(point), 6)
        self.assertEqual({len(line.split(",")) for line in point}, {21})
        self.assertEqual({len(line.split(";")) for line in comma}, {21})
        self.assertNotIn(".", comma[1].split(";", 1)[1])
        header, first = point[0].split(","), point[1].split(",")
        self.assertAlmostEqual(float(first[header.index("ch1_vpp")]), 3.3, delta=0.2)


class OldFirmware(demo.DemoDevice):
    """Before r5: the stream, but nothing to ask about the scope."""

    def scope(self, arg):
        if arg[:2] in ("RU", "ST", "AU") or arg[-1] in "+-":
            super().scope(arg)


class Cable(unittest.TestCase):
    def start(self, port=None, opener=None):
        self.news = []
        worker = link.Link(lambda kind, data: self.news.append((kind, data)), port, opener)
        worker.start()
        self.addCleanup(setattr, worker, "stopping", True)
        return worker

    def test_older_firmware(self):
        worker = self.start(opener=OldFirmware)
        until(lambda: worker.last_frame and worker.state["scope"]["tb"] is not None)
        time.sleep(1.2)
        self.assertFalse(worker.state["full"])
        self.assertAlmostEqual(worker.last_frame["ch"][0]["m"]["freq"], 1000, delta=5)
        self.assertIsNone(worker.record())

    def fake_port(self, path):
        master, slave = pty.openpty()
        tty.setraw(slave)
        if os.path.islink(path):
            os.remove(path)
        os.symlink(os.ttyname(slave), path)
        os.close(slave)
        return master

    def test_unplug_and_plug_again(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "port")
            worker = self.start(path)
            until(lambda: worker.state["problem"] == "cable")
            for _ in range(2):
                master = self.fake_port(path)
                until(lambda: worker.state["connected"])
                self.assertIn(b"VER?\n", os.read(master, 100))
                frame = "$SCOPE,1M,500M,1V,0,0,0,0,1,1,0\r\n$WAVE,1,%s\r\n" % ("80" * 125 + "C0" * 125)
                worker.last_frame = None
                # Cut anywhere, with rubbish before it.
                for part in ("VE,1,80\r\n$SCO", "PE,1\r\n" + frame[:60], frame[60:300], frame[300:]):
                    os.write(master, part.encode())
                    time.sleep(0.03)
                seen = until(lambda: worker.last_frame)
                self.assertIsNone(seen["ch"][1])
                self.assertAlmostEqual(seen["ch"][0]["m"]["vpp"], 64 * 0.5 * link.NOMINAL_CODES)
                os.close(master)
                os.remove(path)
                until(lambda: not worker.state["connected"])

    def test_silent_port(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "port")
            master = self.fake_port(path)
            worker = self.start(path)
            until(lambda: worker.state["problem"] == "mudo")
            os.write(master, b"$VER,v1,HW4.0\r\n")
            until(lambda: worker.state["problem"] is None and worker.state["version"] == "v1")
            worker.stopping = True
            os.close(master)

    def test_not_a_serial_port(self):
        with tempfile.NamedTemporaryFile() as f:
            worker = self.start(f.name)
            until(lambda: worker.state["problem"] == "cable")
            self.assertTrue(worker.is_alive())


@unittest.skipUnless(os.path.exists(VIRTUAL), "make virtual-device")
class Firmware(unittest.TestCase):
    """The same conversation with the real firmware."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        path = os.path.join(self.folder.name, "device")
        self.device = subprocess.Popen([VIRTUAL, path], stdout=subprocess.DEVNULL)
        self.addCleanup(self.device.wait)
        self.addCleanup(self.device.send_signal, signal.SIGKILL)
        until(lambda: os.path.exists(path))
        self.link = link.Link(lambda kind, data: None, path)
        self.link.start()
        self.addCleanup(setattr, self.link, "stopping", True)
        until(lambda: self.link.state["full"] and self.link.last_frame)

    def order(self, **order):
        for command in server.commands(order):
            self.link.send(command)
        self.link.send("SCOPE:?")
        self.link.send("GEN:?")

    def scope(self):
        return self.link.snapshot()["scope"]

    def test_settings(self):
        self.order(que="tiempo", valor=11)
        self.order(que="escala", canal=1, valor=6)
        self.order(que="canal", canal=2, valor="AC")
        self.order(que="canal", canal=2, valor="X10")
        self.order(que="nivel", valor=1.5)
        self.order(que="posicion", valor=-0.5)
        self.order(que="disparo", valor="NORM")
        self.order(que="disparo", valor="FALL")
        until(lambda: self.scope()["edge"] == "FALL")
        s, ch = self.scope(), self.link.snapshot()["ch"]
        self.assertEqual((s["tb"], s["trig_mode"], s["pos"]), (11, "NORM", -0.5))
        self.assertAlmostEqual(s["level"], 1.5, delta=0.09)  # one code at 2 V/div
        self.assertEqual((ch[0]["vdiv"], ch[1]["dc"], ch[1]["x10"]), (6, False, True))
        self.order(que="canal", canal=2, valor="OFF")
        until(lambda: self.link.last_frame["ch"][1] is None and self.link.last_frame["tb"] == 200e-6)
        self.assertAlmostEqual(self.link.last_frame["ch"][0]["m"]["vpp"], 3.3, delta=0.25)

    def test_capture_matches_the_screen(self):
        self.order(que="marcha", valor=False)
        until(lambda: self.scope()["run"] is False and not self.link.last_frame["run"])
        record, frame = self.link.record(), self.link.last_frame
        self.assertEqual(len(record["ch"][0]["raw"]), 4096)
        self.assertAlmostEqual(record["dt"], frame["dt"], delta=frame["dt"] * 1e-3)
        whole, shown = bytes.fromhex(record["ch"][0]["raw"]), bytes.fromhex(frame["ch"][0]["raw"])
        left = record["trigger"] - 125
        difference = [abs(a - b) for a, b in zip(whole[left:left + 250], shown)]
        self.assertLess(sum(d > 6 for d in difference), 25)  # only the edges, by a fraction of a point

    def test_generator(self):
        self.order(que="gen_hz", valor=2500)
        self.order(que="gen_voltios", valor=3)
        self.order(que="generador", valor=True)
        until(lambda: self.link.snapshot()["gen"]["on"])
        until(lambda: abs((self.link.last_frame["ch"][1]["m"]["freq"] or 0) - 2500) < 20)
        self.assertAlmostEqual(self.link.last_frame["ch"][1]["m"]["vpp"], 3, delta=0.25)

    def test_no_multimeter(self):
        self.link.send("MODE:DMM")
        time.sleep(0.5)
        n = self.link.frame_seq
        until(lambda: self.link.state["mode"] == "SCOPE" and self.link.frame_seq > n + 2)

NODE = shutil.which("node")


@unittest.skipUnless(NODE, "node")
class Pc(unittest.TestCase):
    """The page for a PC, where web/pc.js takes the place of this server."""

    def node(self, *args, stdin=None):
        run = subprocess.run([NODE, os.path.join(HERE, "pc.js"), *args], input=stdin, capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, run.stderr)
        return json.loads(run.stdout)

    def test_same_readings(self):
        r = random.Random(5)
        cases = [[[128] * 250, 0.01, 1e-5, 0], [[0, 255] * 125, 0.01, 1e-5, 0]]
        for _ in range(300):
            period, size, noise = r.uniform(3, 400), r.uniform(1, 140), r.choice((0, 0.3, 3))
            f = r.choice((math.sin, lambda x: 1 if x % 6.283 < 2 else -0.4, lambda x: x % 6.283 / 3.14 - 1,
                          lambda x: max(-1, min(1, 4 * math.sin(x)))))
            raw = [min(max(int(size * f(6.283 * i / period) + 128 + r.gauss(0, noise)), 0), 255) for i in range(250)]
            cases.append([raw, r.uniform(1e-4, 1), 10 ** r.uniform(-9, 0), r.choice((0, 0, 3, 1000))])
        for case, got in zip(cases, self.node("measure", stdin=json.dumps(cases))):
            wanted = measure.measure(bytes(case[0]), *case[1:])
            self.assertEqual(wanted.keys(), got.keys())
            for name, value in wanted.items():
                if value is None or isinstance(value, bool):
                    self.assertEqual(value, got[name], name)
                else:
                    self.assertAlmostEqual(value, got[name], delta=abs(value) * 1e-9 + 1e-15, msg=name)

    def test_one_file(self):
        html = hacer_pc.page()
        self.assertIsNone(re.search(r"""(?:src|href)=["'](?!data:)|url\((?!data:)|@import""", html.split("<script>")[0]))
        self.assertEqual(html.count("<script>"), 2)
        self.assertLess(html.index("window.servidorLocal = "), html.index("const servidor = "))

    @unittest.skipUnless(os.path.exists(VIRTUAL), "make virtual-device")
    def test_real_firmware(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "device")
            device = subprocess.Popen([VIRTUAL, path], stdout=subprocess.DEVNULL)
            try:
                until(lambda: os.path.exists(path))
                with open(path, "rb+", buffering=0) as raw:
                    tty.setraw(raw)
                    out = self.node("talk", path)
            finally:
                device.kill()
                device.wait()
        self.assertEqual((out["first"]["mode"], out["first"]["problem"]), ("SCOPE", None))
        scope, ch = out["changed"]["scope"], out["changed"]["ch"]
        self.assertEqual((scope["tb"], scope["edge"], ch[0]["vdiv"], ch[1]["x10"]), (11, "FALL", 6, True))
        self.assertAlmostEqual(scope["level"], 1.5, delta=0.09)
        self.assertAlmostEqual(out["vpp"], 3.3, delta=0.25)
        rows = list(csv.reader(out["csv"].lstrip("\ufeff").splitlines(), delimiter=";"))
        self.assertEqual(rows[0][:5], ["fecha", "segundos", "tiempo_div_s", "ch1_v_div", "ch1_freq"])
        self.assertGreaterEqual(len(rows), 6)
        self.assertEqual({len(row) for row in rows}, {21})
        self.assertEqual(rows[1][2], "0,0002")
        self.assertAlmostEqual(float(rows[1][5].replace(",", ".")), 3.3, delta=0.25)
        # The capture behind the stopped screen shows the same signal.
        record, frame = out["record"], out["frame"]
        self.assertEqual(len(record["ch"][0]["raw"]), 2 * 2048)
        self.assertAlmostEqual(record["ch"][0]["scale"], frame["ch"][0]["scale"], delta=1e-9)
        self.assertEqual(out["bad"], "fuera de rango")
        self.assertEqual(out["gone"], ["cable", 1])
        self.assertEqual(out["back"], [out["first"]["version"], 2])


if __name__ == "__main__":
    unittest.main()
