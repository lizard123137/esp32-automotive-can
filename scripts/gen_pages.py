"""Generates include/http/generated/html_*.hpp from web/*.html before every build.

Registered as a PlatformIO pre-build hook (platformio.ini):
    extra_scripts = pre:scripts/gen_pages.py

The pages themselves are plain HTML in web/ - edit those, never the generated headers.
"""

import glob
import os

try:
    Import("env")  # provided by PlatformIO when run as an extra_script hook
    PROJECT_DIR = env["PROJECT_DIR"]
except NameError:
    PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

WEB_DIR = os.path.join(PROJECT_DIR, "web")
OUT_DIR = os.path.join(PROJECT_DIR, "include", "http", "generated")

HEADER_TEMPLATE = (
    "#pragma once\n\n#include <Arduino.h>\n\n"
    "// Generated from web/%(page)s.html by scripts/gen_pages.py - do not edit.\n"
    'const char %(symbol)s[] PROGMEM = R"rawliteral(%(html)s)rawliteral";\n'
)


def generate():
    if not os.path.isdir(WEB_DIR):
        print("gen_pages: no web/ directory, nothing to generate")
        return

    os.makedirs(OUT_DIR, exist_ok=True)
    for path in sorted(glob.glob(os.path.join(WEB_DIR, "*.html"))):
        page = os.path.splitext(os.path.basename(path))[0]
        symbol = "html_" + page

        with open(path, encoding="utf-8") as f:
            html = f.read()

        if ")rawliteral" in html:
            raise ValueError(
                f"web/{page}.html contains ')rawliteral', which would terminate "
                "the C++ raw string early. Remove it or change the delimiter in gen_pages.py."
            )

        header = HEADER_TEMPLATE % {"page": page, "symbol": symbol, "html": html}
        out = os.path.join(OUT_DIR, f"{symbol}.hpp")

        if os.path.exists(out):
            with open(out, encoding="utf-8") as f:
                if f.read() == header:
                    continue

        with open(out, "w", encoding="utf-8", newline="\n") as f:
            f.write(header)
        print(f"gen_pages: regenerated {os.path.relpath(out, PROJECT_DIR)}")

generate()
