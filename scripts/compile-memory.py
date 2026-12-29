#!/usr/bin/env python3
# scripts/compile-memory.py
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Report the peak memory of compiling each matching object on its own.

Usage: scripts/compile-memory.py PATTERN [CONFIG] [BUILD_DIR]

PATTERN is a regular expression matched against each object's output path
in the build's compile_commands.json; CONFIG is Debug (the default), Asan
or another configuration; BUILD_DIR defaults to .build/build-gcc-16. Each
object is compiled alone, into a temporary directory, under /usr/bin/time,
so the figures are what one compiler process needs, the number CI's runners
run out of.
"""

import json
import re
import shlex
import subprocess
import sys
import tempfile


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    pattern = re.compile(sys.argv[1])
    config = sys.argv[2] if len(sys.argv) > 2 else "Debug"
    build = sys.argv[3] if len(sys.argv) > 3 else ".build/build-gcc-16"
    with open(f"{build}/compile_commands.json") as f:
        entries = json.load(f)
    failed = 0
    for entry in entries:
        out = entry.get("output", "")
        if f"/{config}/" not in out or not pattern.search(out):
            continue
        args = shlex.split(entry["command"])
        if "ctest" in args[0] and "--" in args:
            args = args[args.index("--") + 1 :]
        # GCC names its dependency files after the object, so the object
        # goes to a directory of its own, away from the build's.
        with tempfile.TemporaryDirectory() as scratch:
            args[args.index("-o") + 1] = f"{scratch}/object.o"
            if "-MF" in args:
                args[args.index("-MF") + 1] = f"{scratch}/object.d"
            run = subprocess.run(
                ["/usr/bin/time", "-f", "%M %e", *args],
                cwd=entry["directory"],
                capture_output=True,
                text=True,
            )
        kilobytes, seconds = run.stderr.strip().split("\n")[-1].split()
        name = re.sub(r".*CMakeFiles/(.*?)\.dir/.*/(.*)\.cpp\.o", r"\1:\2", out)
        status = "ok" if run.returncode == 0 else "FAIL"
        failed += run.returncode != 0
        print(
            f"{name}\t{int(kilobytes) / 1e6:.2f} GB\t{seconds}s\t{status}",
            flush=True,
        )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
