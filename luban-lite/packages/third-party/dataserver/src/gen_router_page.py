#!/usr/bin/env python3
"""router_page.html -> ds_router_page.h (the page as a C string; run it after editing the page; test_router_page.py checks that they agree)."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def generate():
    html = open(os.path.join(HERE, "router_page.html"), encoding="utf-8").read()
    out = ["/* generated from router_page.html by gen_router_page.py: do not edit by hand */\n", "static const char DS_ROUTER_PAGE[] =\n"]
    for line in html.splitlines(keepends=True):
        esc = line.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("?", "\\?")
        out.append('    "%s"\n' % esc)
    out.append("    ;\n")
    return "".join(out)


if __name__ == "__main__":
    text = generate()
    path = os.path.join(HERE, "ds_router_page.h")
    if len(sys.argv) > 1 and sys.argv[1] == "--check":
        sys.exit(0 if os.path.exists(path) and open(path).read() == text else 1)
    open(path, "w").write(text)
    print("%s: %d bytes of page" % (path, len(open(os.path.join(HERE, "router_page.html"), "rb").read())))
