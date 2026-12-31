#!/usr/bin/env python3
"""Put the page in one HTML file that a PC opens without a Raspberry.

    python3 hacer_pc.py osciloscopio-pc.html

Chrome or Edge open it with a double click and read the USB port themselves
(web/pc.js). The Raspberry's page is the same one without pc.js.
"""

import base64
import os
import sys

WEB = os.path.join(os.path.dirname(os.path.abspath(__file__)), "web")


def read(name):
    with open(os.path.join(WEB, name), encoding="utf-8") as f:
        return f.read()


def swap(text, old, new):
    if text.count(old) != 1:
        raise SystemExit("%r should appear once" % old)
    return text.replace(old, new)


def page():
    with open(os.path.join(WEB, "inter.woff2"), "rb") as f:
        font = "data:font/woff2;base64," + base64.b64encode(f.read()).decode("ascii")
    style = swap(read("estilo.css"), "url(inter.woff2)", "url(%s)" % font)
    scripts = [read("pc.js"), read("app.js")]
    if any("</script" in s for s in scripts):
        raise SystemExit("a script would end too early")
    html = swap(read("index.html"), '<link rel="stylesheet" href="estilo.css">', "<style>\n%s</style>" % style)
    html = swap(html, '<script src="app.js"></script>', "".join("<script>\n%s</script>\n" % s for s in scripts).rstrip())
    return swap(html, "<title>2C23T</title>", "<title>Osciloscopio 2C23T en la PC</title>")


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    with open(sys.argv[1], "w", encoding="utf-8", newline="\n") as f:
        f.write(page())


if __name__ == "__main__":
    main()
