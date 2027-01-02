#!/usr/bin/env python3
# src/smd/cps/measure_front_end.py
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Measure what reading a generated program costs the compiler.

Usage: measure_front_end.py FAMILY SIZES PASSES [GCC] [OVERLAY]

FAMILY is sum, ifs, lets or flat; SIZES and PASSES are comma-separated. A
pass is install, read, expand or elaborate, and includes those before it.
GCC is 16 (the default) or 17. OVERLAY is a directory placed before src/ on
the include path, so a changed copy of a header can be measured without
touching the repository.

One compile runs at a time, under a limit of 12 GB of address space: without
one, a program a little too large has taken 35 GB and the machine with it.
Each result is printed as a line of JSON.
"""

import json
import os
import resource
import subprocess
import sys
import tempfile
from pathlib import Path

LIMIT_BYTES = 12_000_000 * 1024
ROOT = Path(__file__).resolve().parents[3]


def balanced(low: int, high: int) -> str:
    if high - low == 1:
        return str(low % 7 + 1)
    mid = (low + high) // 2
    return f"(+ {balanced(low, mid)} {balanced(mid, high)})"


def conditionals(low: int, high: int) -> str:
    if high - low == 1:
        return str(low % 7 + 1)
    mid = (low + high) // 2
    other = f"(if (< x {low % 9}) {conditionals(mid, high)} 1)"
    return f"(+ {conditionals(low, mid)} {other})"


def bindings(size: int) -> str:
    text = f"x{size - 1}"
    for i in range(size - 1, -1, -1):
        value = f"(+ x{i - 1} 1)" if i else "1"
        text = f"(let ((x{i} {value})) {text})"
    return text


def sequence(size: int) -> str:
    """Small forms in nested progns, as a core node has eight children."""
    forms = [f"(+ {i % 7 + 1} {i % 5 + 1})" for i in range(size)]
    while len(forms) > 1:
        forms = [
            f"(progn {' '.join(forms[i : i + 7])})"
            for i in range(0, len(forms), 7)
        ]
    return forms[0]


FAMILIES = {
    "sum": lambda size: balanced(0, size),
    "ifs": lambda size: f"(let ((x 5)) {conditionals(0, size)})",
    "lets": bindings,
    "flat": sequence,
}

READ = """
    auto const form = smd::cl::reader::read_datum<datum_nodes,
        smd::cl::conformance::default_datum_list>(
        smd::cl::reader::cursor{program{}()}, symbols);
    if (!form.has_value()) { return -1; }"""
EXPAND = """
    auto const expanded = smd::cl::macroexpand::expand<
        std::max(datum_nodes, smd::cl::conformance::default_expansion_nodes)>(
        form.value().value, symbols);
    if (!expanded.has_value()) { return -2; }"""
ELABORATE = """
    smd::cl::core::core_tree<capacity.core_nodes,
        smd::cl::conformance::default_core_children> core;
    auto const root = smd::cl::elaborator::elaborate_into(
        expanded.value(), symbols, core);
    if (!root.has_value()) { return -3; }"""
PASSES = {
    "install": "",
    "read": READ,
    "expand": READ + EXPAND,
    "elaborate": READ + EXPAND + ELABORATE,
}


def unit(source: str, which: str) -> str:
    chunks = [source[i : i + 4000] for i in range(0, len(source), 4000)]
    text = "\n".join(f'"{chunk}"' for chunk in chunks)
    return f"""#include <smd/cps/core_source.hpp>
struct program {{
    static constexpr auto operator()() -> std::string_view {{ return {text}; }}
}};
constexpr auto capacity = smd::cps::capacity_for(program{{}}());
constexpr int datum_nodes = capacity.datum_nodes;
constexpr auto measured() -> int {{
    smd::cl::eval::symbol_table<capacity.symbols, capacity.name_chars> symbols;
    (void)smd::cl::eval::install_builtins(symbols);{PASSES[which]}
    return symbols.size();
}}
static_assert(measured() > 0);
"""


def cap_memory() -> None:
    resource.setrlimit(resource.RLIMIT_AS, (LIMIT_BYTES, LIMIT_BYTES))


def measure(family: str, size: int, which: str, gcc: str, overlay: str) -> bool:
    with tempfile.TemporaryDirectory() as scratch:
        file = Path(scratch) / "unit.cpp"
        file.write_text(unit(FAMILIES[family](size), which))
        figures = Path(scratch) / "time"
        ran = subprocess.run(
            ["/usr/bin/time", "-o", figures, "-f", "%e %U %M", f"g++-{gcc}"]
            + ["-std=gnu++26", "-freflection", "-O0", "-g3"]
            + ["-fconstexpr-ops-limit=2147483647"]
            + ([f"-I{overlay}"] if overlay else [])
            + [f"-I{ROOT}/src", f"-I{ROOT}/vendor/execution/include"]
            + ["-c", file, "-o", Path(scratch) / "unit.o"],
            capture_output=True,
            text=True,
            preexec_fn=cap_memory,
        )
        wall, user, rss = figures.read_text().split()[-3:]
    row = {
        "compiler": f"gcc-{gcc}",
        "family": family,
        "leaves": size,
        "pass": which,
        "overlay": overlay,
        "compiled": ran.returncode == 0,
        "wall_s": float(wall),
        "user_s": float(user),
        "max_rss_kb": int(rss),
        "load_1m": round(os.getloadavg()[0], 1),
    }
    print(json.dumps(row), flush=True)
    if ran.returncode:
        errors = [x for x in ran.stderr.splitlines() if "error:" in x]
        print("\n".join(errors[:3])[:1000], file=sys.stderr)
    return ran.returncode == 0


def main() -> int:
    if len(sys.argv) < 4:
        print(__doc__, file=sys.stderr)
        return 2
    family, sizes, passes, *rest = sys.argv[1:]
    gcc = rest[0] if rest else "16"
    overlay = rest[1] if len(rest) > 1 else ""
    for which in passes.split(","):
        for size in map(int, sizes.split(",")):
            if not measure(family, size, which, gcc, overlay):
                break
    return 0


if __name__ == "__main__":
    sys.exit(main())
