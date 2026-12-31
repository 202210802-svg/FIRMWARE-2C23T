#!/usr/bin/env python3
"""Oscilloscope and generator page for a 2C23T connected over USB.

    python3 server.py            the device, on http://<address>:8080
    python3 server.py --demo     without the device
"""

import argparse
import collections
import csv
import datetime
import io
import ipaddress
import json
import os
import re
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

import demo
import link

HERE = os.path.dirname(os.path.abspath(__file__))
FILES = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/estilo.css": ("estilo.css", "text/css; charset=utf-8"),
    "/app.js": ("app.js", "text/javascript; charset=utf-8"),
    "/inter.woff2": ("inter.woff2", "font/woff2"),
}
RECORD_NAME = re.compile(r"^registro-[0-9-]{17}\.csv$")
READINGS = ["freq", "vpp", "vmax", "vmin", "vavg", "vrms", "vac", "duty"]


class Hub:
    """Hands every event to every open page, and drops frames a slow one missed."""

    def __init__(self):
        self.lock = threading.Lock()
        self.pages = set()

    def join(self):
        page = Page()
        with self.lock:
            self.pages.add(page)
        return page

    def leave(self, page):
        with self.lock:
            self.pages.discard(page)

    def publish(self, kind, data):
        text = "event: %s\ndata: %s\n\n" % (kind, json.dumps(data, separators=(",", ":")))
        with self.lock:
            pages = list(self.pages)
        for page in pages:
            page.put(kind, text.encode("utf-8"))


class Page:
    def __init__(self):
        self.ready = threading.Condition()
        self.waiting = collections.OrderedDict()

    def put(self, kind, data):
        with self.ready:
            self.waiting.pop(kind, None)  # only the newest of each kind matters
            self.waiting[kind] = data
            self.ready.notify()

    def take(self, timeout):
        with self.ready:
            self.ready.wait_for(lambda: self.waiting, timeout)
            data, self.waiting = b"".join(self.waiting.values()), collections.OrderedDict()
            return data


class Recorder:
    """Writes the readings to a CSV file at a steady pace, page open or not."""

    def __init__(self, folder, publish):
        self.folder = folder
        self.publish = publish
        self.lock = threading.Lock()
        self.file = None
        self.name = None
        self.every = 1.0
        self.rows = 0
        self.started = self.next = 0.0

    def status(self):
        return {"activo": bool(self.file), "nombre": self.name, "filas": self.rows, "cada": self.every,
                "segundos": time.time() - self.started if self.file else 0}

    def start(self, every):
        with self.lock:
            if self.file:
                return
            os.makedirs(self.folder, exist_ok=True)
            self.name = datetime.datetime.now().strftime("registro-%Y%m%d-%H%M%S-") + "0.csv"
            while os.path.exists(os.path.join(self.folder, self.name)):
                self.name = "%s-%d.csv" % (self.name[:24], int(self.name[25:-4]) + 1)
            self.file = open(os.path.join(self.folder, self.name), "w", newline="", encoding="utf-8")
            self.every, self.rows = every, 0
            self.started = self.next = time.time()
            csv.writer(self.file).writerow(
                ["fecha", "segundos", "tiempo_div_s"] +
                ["ch%d_%s" % (ch, name) for ch in (1, 2) for name in ["v_div"] + READINGS])
        self.publish("registro", self.status())

    def stop(self):
        with self.lock:
            if self.file:
                self.file.close()
                self.file = None
        self.publish("registro", self.status())

    def frame(self, frame):
        now = time.time()
        with self.lock:
            if not self.file or now < self.next or not frame["run"]:
                return
            self.next = max(self.next + self.every, now)
            row = [datetime.datetime.now().isoformat(timespec="milliseconds"), "%.3f" % (now - self.started), "%g" % frame["tb"]]
            for c in frame["ch"]:
                row.append("%g" % c["vdiv"] if c else "")
                row += ["" if not c or c["m"][name] is None else "%.6g" % c["m"][name] for name in READINGS]
            try:
                csv.writer(self.file).writerow(row)
                self.file.flush()
                self.rows += 1
            except OSError:  # the card is full
                self.file.close()
                self.file = None
        self.publish("registro", self.status())

    def saved(self):
        try:
            names = sorted((n for n in os.listdir(self.folder) if RECORD_NAME.match(n)), reverse=True)
        except OSError:
            return []
        return [{"nombre": n, "bytes": os.path.getsize(os.path.join(self.folder, n))} for n in names]

    def read(self, name, comma):
        with open(os.path.join(self.folder, name), encoding="utf-8", newline="") as f:
            text = f.read()
        if not comma:
            return text
        out = io.StringIO()  # what Excel expects where the decimal mark is a comma
        writer = csv.writer(out, delimiter=";")
        for i, row in enumerate(csv.reader(io.StringIO(text))):
            writer.writerow([v if not i or not j else v.replace(".", ",") for j, v in enumerate(row)])
        return out.getvalue()


def whole(value, low, high):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not low <= value <= high:
        raise ValueError("out of range")
    return int(round(value))


def one_of(value, options):
    if value not in options:
        raise ValueError("unknown option")
    return value


def commands(order):
    """What the page asked for, as commands the device knows. Nothing else gets through."""
    what, value = order.get("que"), order.get("valor")
    if what == "marcha":
        return ["SCOPE:RUN" if value else "SCOPE:STOP"]
    if what == "auto":
        return ["SCOPE:AUTO"]
    if what == "tiempo":
        return ["SCOPE:TB:%d" % whole(value, 0, len(link.TIMEBASES) - 1)]
    if what == "tiempo_paso":
        return ["SCOPE:TB:" + one_of(value, ("+", "-"))]
    if what in ("escala", "escala_paso", "canal"):
        ch = whole(order.get("canal"), 1, 2)
        if what == "escala":
            return ["SCOPE:CH%d:%d" % (ch, whole(value, 0, len(link.VDIVS) - 1))]
        if what == "escala_paso":
            return ["SCOPE:CH%d:%s" % (ch, one_of(value, ("+", "-")))]
        return ["SCOPE:CH%d:%s" % (ch, one_of(value, ("ON", "OFF", "AC", "DC", "X1", "X10")))]
    if what == "disparo":
        one_of(value, link.TRIGGER_MODES + ["CH1", "CH2", "RISE", "FALL"])
        # Asking for one more capture also means looking for it.
        return ["SCOPE:TRIG:" + value] + (["SCOPE:RUN"] if value == "SINGLE" else [])
    if what == "nivel":
        return ["SCOPE:TRIG:%d" % whole(value * 1000, -200000, 200000)]
    if what == "posicion":
        return ["SCOPE:POS:%d" % whole(value * 120, -120, 120)]
    if what == "pantalla":
        return ["MODE:SCOPE"]
    if what == "generador":
        return ["GEN:RUN" if value else "GEN:STOP"]
    if what == "gen_hz":
        return ["GEN:FREQ:%d" % whole(value, 1, 2000000)]
    if what == "gen_onda":
        return ["GEN:WAVE:%d" % whole(value, 0, link.WAVE_COUNT - 1)]
    if what == "gen_voltios":
        return ["GEN:AMP:%d" % whole(value * 10, 1, 33)]
    if what == "gen_ciclo":
        return ["GEN:DUTY:%d" % whole(value, 1, 100)]
    raise ValueError("unknown order")


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "2C23T"
    sys_version = ""
    app = None  # set in main()

    def log_message(self, *args):
        pass

    def local(self):
        """The page belongs to this network: refuse names that are not this machine's."""
        host = urlsplit("//" + self.headers.get("Host", "")).hostname or ""
        try:
            ipaddress.ip_address(host)
            return True
        except ValueError:
            name = socket.gethostname().lower()
            return host in ("localhost", name, name + ".local", name + ".lan", name + ".home")

    def reply(self, code, body=b"", kind="application/json", headers=()):
        if not isinstance(body, bytes):
            body = json.dumps(body, separators=(",", ":")).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Content-Type-Options", "nosniff")
        for name, value in headers:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if not self.local():
            return self.reply(403, {"error": "host"})
        url = urlsplit(self.path)
        if url.path in FILES:
            name, kind = FILES[url.path]
            with open(os.path.join(HERE, "web", name), "rb") as f:
                return self.reply(200, f.read(), kind, [("Cache-Control", "no-cache")])
        if url.path == "/api/eventos":
            return self.events()
        if url.path == "/api/captura":
            record = self.app.link.record()
            return self.reply(200 if record else 409, record or {"error": "sin captura"})
        if url.path == "/api/registros":
            return self.reply(200, self.app.recorder.saved())
        if url.path.startswith("/api/registros/"):
            name = url.path.rsplit("/", 1)[1]
            if RECORD_NAME.match(name):
                try:
                    text = self.app.recorder.read(name, parse_qs(url.query).get("coma") == ["1"])
                    # The mark tells Excel that the text is UTF-8.
                    return self.reply(200, ("\ufeff" + text).encode("utf-8"), "text/csv; charset=utf-8",
                                      [("Content-Disposition", 'attachment; filename="%s"' % name)])
                except OSError:
                    pass
        self.reply(404, {"error": "no existe"})

    def events(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True
        app = self.app
        page = app.hub.join()
        try:
            hello = "retry: 1000\n"
            for kind, data in (("estado", app.link.snapshot()), ("registro", app.recorder.status()),
                               ("cuadro", app.link.last_frame if app.link.state["connected"] else None)):
                if data:
                    hello += "event: %s\ndata: %s\n\n" % (kind, json.dumps(data))
            self.wfile.write(hello.encode("utf-8"))
            while True:
                self.wfile.write(page.take(10) or b": sigo aqui\n\n")
        except OSError:
            pass  # the page was closed
        finally:
            app.hub.leave(page)

    def do_POST(self):
        size = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(size) if 0 < size <= 4096 else b""
        # Another site open in the same browser cannot add this header.
        if not self.local() or self.headers.get("X-2C23T") != "1":
            return self.reply(403, {"error": "origen"})
        try:
            order = json.loads(body.decode("utf-8"))
            if self.path == "/api/orden":
                for command in commands(order):
                    if not self.app.link.send(command):
                        return self.reply(409, {"error": "sin equipo"})
                self.app.link.send("SCOPE:?")
            elif self.path == "/api/registro":
                if order.get("activo"):
                    self.app.recorder.start(float(whole(order.get("cada", 1) * 10, 1, 36000)) / 10)
                else:
                    self.app.recorder.stop()
            else:
                return self.reply(404, {"error": "no existe"})
        except (ValueError, TypeError, AttributeError):
            return self.reply(400, {"error": "orden"})
        except OSError:
            return self.reply(409, {"error": "sin equipo"})
        self.reply(200, {"ok": True})


class App:
    def __init__(self, port=None, pretend=False, folder=None):
        self.hub = Hub()
        self.recorder = Recorder(folder or os.path.expanduser("~/osciloscopio-registros"), self.hub.publish)
        self.link = link.Link(self.publish, port, demo.DemoDevice if pretend else None)

    def publish(self, kind, data):
        self.hub.publish(kind, data)
        if kind == "cuadro":
            self.recorder.frame(data)

    def serve(self, address, port):
        handler = type("AppHandler", (Handler,), {"app": self})
        ThreadingHTTPServer.daemon_threads = True
        web = ThreadingHTTPServer((address, port), handler)
        self.link.start()
        return web


def main():
    parser = argparse.ArgumentParser(description="Osciloscopio y generador del 2C23T en el navegador")
    parser.add_argument("--puerto", help="puerto serie, por ejemplo /dev/ttyACM0 (lo busca solo)")
    parser.add_argument("--web", type=int, default=8080, help="puerto de la pagina (8080)")
    parser.add_argument("--solo-local", action="store_true", help="abrir la pagina solo desde esta Raspberry")
    parser.add_argument("--registros", help="carpeta de los registros CSV")
    parser.add_argument("--demo", action="store_true", help="probar sin el equipo")
    args = parser.parse_args()
    if not args.demo and link.termios is None:
        sys.exit("En Windows solo funciona con --demo. El equipo se conecta a la Raspberry.")
    app = App(args.puerto, args.demo, args.registros)
    web = app.serve("127.0.0.1" if args.solo_local else "0.0.0.0", args.web)
    print("Pagina: http://localhost:%d" % args.web, flush=True)
    try:
        web.serve_forever()
    except KeyboardInterrupt:
        app.recorder.stop()


if __name__ == "__main__":
    main()
