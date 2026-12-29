#!/usr/bin/env bash
# Checks the nodelang library (Source/ThirdParty/NodeLangLibrary) with GCC and Clang: a clean build with warnings as errors, then
# its CTest suite (corpus, goldens, formatter, CLI, allocations, example, CMake package).
# Exit: 0 ok, 1 failure, 2 a compiler or cmake is missing (never a pass with a skip).
# Output: $NODELANG_SAVED, else Saved/NodeLang of the project that holds the plugin, else Saved/NodeLang of the plugin.
set -u
PLUGIN_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LIB="$PLUGIN_ROOT/Source/ThirdParty/NodeLangLibrary"
SAVED="$PLUGIN_ROOT/Saved/NodeLang"
compgen -G "$PLUGIN_ROOT/../../*.uproject" >/dev/null && SAVED="$PLUGIN_ROOT/../../Saved/NodeLang"
OUT="${NODELANG_SAVED:-$SAVED}"

for tool in cmake ctest g++ clang++; do
	command -v "$tool" >/dev/null 2>&1 || { echo "nl_lib_test: '$tool' not found; cannot run the full GCC + Clang check" >&2; exit 2; }
done

check() {
	local dir="$OUT/$1" cxx="$2"
	echo "== $1 =="
	{ cmake -S "$LIB" -B "$dir" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$cxx" -DNODELANG_TOOLS=ON -DNODELANG_WERROR=ON \
		&& cmake --build "$dir" --parallel 4; } >"$dir.build.log" 2>&1 || { cat "$dir.build.log"; return 1; }
	ctest --test-dir "$dir" --output-on-failure --parallel 4
}

# The two compilers share only the sources, so they run at the same time; each log is printed whole.
mkdir -p "$OUT"
check lib_gcc g++ >"$OUT/nl_lib_test_gcc.log" 2>&1 & gcc_pid=$!
check lib_clang clang++ >"$OUT/nl_lib_test_clang.log" 2>&1 & clang_pid=$!
status=0
wait "$gcc_pid" || status=1
wait "$clang_pid" || status=1
cat "$OUT/nl_lib_test_gcc.log" "$OUT/nl_lib_test_clang.log"
[ "$status" -eq 0 ] && echo "nl_lib_test: OK (gcc + clang)" || echo "nl_lib_test: FAILED" >&2
exit "$status"
