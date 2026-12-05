#!/usr/bin/env bash
# lint.sh — the static-analysis gate (CONTRIBUTING §Gates): clang-tidy with
# the safe-subset profile in .clang-tidy, then cppcheck. Both block.
#
# Reads the compile database of the `asan` build, which Clang produced: a
# GCC database carries GCC-only warning flags that clang-tidy reports as
# unknown options, and under WarningsAsErrors that is a failure unrelated to
# the code. Run `cmake --preset asan` first.
#
# Only first-party sources under src/ are linted. Tests use GoogleTest's
# macros, which trip most of the safe-subset checks by design. Third-party
# headers those sources include (GoogleTest under _deps, OpenCASCADE under
# vcpkg_installed) are not ours to fix, so cppcheck's findings in them are
# suppressed.
#
# CLANG_TIDY overrides the binary (default: clang-tidy-19, then clang-tidy).
set -euo pipefail

cd "$(dirname "$0")/.."

db=build/asan
if [ ! -f "$db/compile_commands.json" ]; then
	echo "lint: $db/compile_commands.json missing — run: cmake --preset asan" >&2
	exit 2
fi

if [ -n "${CLANG_TIDY:-}" ]; then
	ct=$CLANG_TIDY
elif command -v clang-tidy-19 >/dev/null 2>&1; then
	ct=clang-tidy-19
else
	ct=clang-tidy
fi

sources=()
while IFS= read -r f; do sources+=("$f"); done < <(git ls-files 'src/*.cpp')

if [ ${#sources[@]} -gt 0 ]; then
	echo "lint: $ct over ${#sources[@]} file(s)"
	"$ct" -p "$db" --quiet "${sources[@]}"
fi

echo "lint: cppcheck"
cppcheck --project="$db/compile_commands.json" \
	-i build -i "$PWD/build" -i tests -i "$PWD/tests" \
	--suppress='*:*/_deps/*' \
	--suppress='*:*/vcpkg_installed/*' \
	--enable=warning,style,performance,portability \
	--inline-suppr \
	--suppress=missingIncludeSystem \
	--check-level=exhaustive \
	--error-exitcode=1 \
	--quiet

echo "lint: ok"
