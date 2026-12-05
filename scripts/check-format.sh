#!/usr/bin/env bash
# check-format.sh — the first gate (CONTRIBUTING §Gates): every tracked C++
# file is already formatted as .clang-format says. Reports, never rewrites.
#
#   scripts/check-format.sh          # check
#   scripts/check-format.sh --fix    # rewrite the files in place
#
# CLANG_FORMAT overrides the binary (default: clang-format-19, then
# clang-format). The version matters: two clang-format majors can disagree on
# the same file, and CI pins 19.
set -euo pipefail

cd "$(dirname "$0")/.."

if [ -n "${CLANG_FORMAT:-}" ]; then
	cf=$CLANG_FORMAT
elif command -v clang-format-19 >/dev/null 2>&1; then
	cf=clang-format-19
elif command -v clang-format >/dev/null 2>&1; then
	cf=clang-format
else
	echo "check-format: clang-format not found (install clang-format-19)" >&2
	exit 2
fi

files=()
while IFS= read -r f; do files+=("$f"); done < <(git ls-files '*.cpp' '*.hpp')
if [ ${#files[@]} -eq 0 ]; then
	echo "check-format: no C++ files tracked"
	exit 0
fi

if [ "${1:-}" = "--fix" ]; then
	"$cf" -i "${files[@]}"
	echo "check-format: formatted ${#files[@]} file(s) with $cf"
	exit 0
fi

"$cf" --dry-run --Werror "${files[@]}"
echo "check-format: ${#files[@]} file(s) clean ($cf)"
