#!/usr/bin/env bash
# scripts/algorithm-checks.sh
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# Run the algorithms-check clang-tidy plugin over the headers under src/smd.
#
# The plugin is not built here and is not a gate: it loads only into the
# clang-tidy of the LLVM it was built against, so a machine either has the
# pair or it does not. Without a plugin this says so and exits 0, which keeps
# the target harmless where it cannot run.
#
#   ALGORITHMS_CHECK_PLUGIN   path to libalgorithms_check.so (required to run)
#   CLANG_TIDY                the clang-tidy that loads it (default clang-tidy-23)
#   ALGORITHMS_CHECK_RUNTIME  directory of the libstdc++ the plugin was linked
#                             with, put first on the loader's path when set
#
# The checks and their options come from .clang-tidy at the repository root.
# Every header is read through one translation unit, which clang parses with
# libstdc++. Findings are printed and counted by check.
#
# The tree is written for GCC and clang is not one of its compilers, so clang
# may reject something GCC accepts. Such errors are printed and counted, and
# the findings are then those of the code clang could still read. The exit
# status is 0 whether or not there are findings or such errors, and non-zero
# only when the plugin does not load or clang-tidy reports nothing at all.

set -o nounset
set -o errexit
set -o pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
plugin=${ALGORITHMS_CHECK_PLUGIN:-}
clang_tidy=${CLANG_TIDY:-clang-tidy-23}

if [[ -z ${plugin} ]]; then
    echo "algorithm-checks: ALGORITHMS_CHECK_PLUGIN is not set; nothing run." >&2
    exit 0
fi
if [[ ! -f ${plugin} ]]; then
    echo "algorithm-checks: no plugin at ${plugin}; nothing run." >&2
    exit 0
fi
if ! command -v "${clang_tidy}" >/dev/null; then
    echo "algorithm-checks: ${clang_tidy} is not on the path; nothing run." >&2
    exit 0
fi
if [[ -n ${ALGORITHMS_CHECK_RUNTIME:-} ]]; then
    export LD_LIBRARY_PATH="${ALGORITHMS_CHECK_RUNTIME}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
fi

mkdir -p "${root}/.build"
work=$(mktemp -d "${root}/.build/algorithm-checks.XXXXXX")
trap 'rm -rf "${work}"' EXIT

# One translation unit that includes every header, by its canonical spelling.
(cd "${root}/src" && find smd -name '*.hpp' | LC_ALL=C sort |
    sed 's|.*|#include <&>|') >"${work}/all.cpp"

status=0
"${clang_tidy}" -load="${plugin}" --config-file="${root}/.clang-tidy" \
    --header-filter="${root}/src/smd/.*" "${work}/all.cpp" -- \
    -std=gnu++26 -stdlib=libstdc++ -I "${root}/src" \
    -I "${root}/vendor/execution/include" >"${work}/findings.txt" \
    2>"${work}/stderr.txt" || status=$?

cat "${work}/findings.txt"
errors=$(grep -c '\[clang-diagnostic-error\]$' "${work}/findings.txt" || true)
if [[ ${status} -ne 0 && ${errors} -eq 0 ]]; then
    cat "${work}/stderr.txt" >&2
    echo "algorithm-checks: ${clang_tidy} failed with status ${status}." >&2
    exit 1
fi

echo
echo "algorithm-checks: $(wc -l <"${work}/all.cpp") headers"
grep -o '\[algorithms-[a-z-]*\]$' "${work}/findings.txt" | LC_ALL=C sort |
    uniq -c || echo "      0 findings"
if [[ ${errors} -ne 0 ]]; then
    echo "algorithm-checks: ${clang_tidy} could not compile ${errors} place(s)," \
        "printed above, so the findings may be incomplete."
fi
