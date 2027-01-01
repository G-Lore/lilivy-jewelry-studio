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
# clang-tidy runs one process per file, LINT_JOBS at a time (default: nproc),
# each into a log of its own. The logs are printed afterwards, in source
# order, so clang-tidy's output never interleaves; the "N warnings generated."
# count each process prints is dropped, and anything else is kept, from a
# passing file too. A clang-tidy crash fails the gate like a diagnostic does.
# A finding in a header shows once per source that includes it, each source
# named as failing: the single serial process used to de-duplicate those.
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
	jobs=${LINT_JOBS:-$(nproc)}
	# xargs reads -P 0 as "no limit": 48 processes at ~740 MB each.
	case $jobs in
	'' | *[!0-9]* | 0*)
		echo "lint: LINT_JOBS must be a positive integer, not '$jobs'" >&2
		exit 2
		;;
	esac
	echo "lint: $ct over ${#sources[@]} file(s), $jobs at a time"
	logs=$(mktemp -d)
	trap 'rm -rf "$logs"' EXIT
	tidy=0
	# Each job exits 1, never clang-tidy's own status: a 255 would make xargs
	# stop launching the remaining files. `|| tidy=$?` keeps set -e from
	# exiting before the logs below are printed.
	# shellcheck disable=SC2016 # the inner sh expands them
	printf '%s\0' "${sources[@]}" |
		ct=$ct db=$db logs=$logs xargs -0 -n 1 -P "$jobs" sh -c '
			mkdir -p "$logs/${1%/*}"
			"$ct" -p "$db" --quiet "$1" >"$logs/$1.log" 2>&1 || {
				echo "lint: $ct failed on $1 (exit $?)" >>"$logs/$1.log"
				exit 1
			}' sh || tidy=$?
	count='^[0-9]+ (warnings?|errors?)( and [0-9]+ errors?)? generated\.$'
	for f in "${sources[@]}"; do
		if [ -f "$logs/$f.log" ]; then
			grep -Ev "$count" "$logs/$f.log" || true
		fi
	done
	if [ "$tidy" -ne 0 ]; then
		echo "lint: clang-tidy failed" >&2
		exit 1
	fi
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
