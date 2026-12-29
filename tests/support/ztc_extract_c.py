"""Take production C/C++ that needs Zephyr into a host test, which supplies the fakes.

Usage: ztc_extract_c.py <source> <output> [--between START END | FUNCTION...]

With no function the whole file goes in, without its Zephyr includes.
"""
import re
import sys
from pathlib import Path


def function(source, name):
    start = re.search(r"^[a-z][^;\n]*\b" + re.escape(name) + r"\([^;{]*\)\s*\{", source, re.M)
    if start is None:
        raise ValueError("Missing function: " + name)
    depth = 0
    for end in range(start.end() - 1, len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if depth == 0:
            return source[start.start():end + 1]
    raise ValueError("Incomplete function: " + name)


def main():
    source = Path(sys.argv[1]).read_text(encoding="utf-8")
    wanted = sys.argv[3:]
    if wanted[:1] == ["--between"]:
        start = source.index(wanted[1])
        text = source[start:source.index(wanted[2], start)]
    elif wanted:
        text = "\n\n".join(function(source, name) for name in wanted)
    else:
        text = re.sub(r'^#include (<zephyr/|"ZephyrWiFiStation\.h").*\n', "", source, flags=re.M)
    Path(sys.argv[2]).write_text(text + "\n", encoding="utf-8")


main()
