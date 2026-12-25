#!/usr/bin/env bash
# memcheck.sh — the Valgrind gate (CONTRIBUTING §Gates): every test of the
# `debug` build under `ctest -T memcheck`, as many at a time as this machine's
# memory takes. Local only, before every push (ADR023).
#
#   scripts/memcheck.sh                  # the gate: the whole list
#   scripts/memcheck.sh -R '<test>'      # the rest of the line is ctest's
#
# Valgrind gives a process one core, so the run is as short as the number of
# processes side by side makes it, and what bounds that number is memory
# before cores: the largest process, a ui one, took 1,260 MB (2026-12-25). So
# the number is the memory available now, less 4 GB left for everything else,
# at 1.5 GB a job; never more than the cores, and at least one. Memory that something else
# takes later is not foreseen: start nothing large beside it.
#
# MEMCHECK_JOBS overrides the number.
#
# Build the `debug` preset first; this script does not.
set -euo pipefail

cd "$(dirname "$0")/.."

build=build/debug
if [ ! -f "$build/CTestTestfile.cmake" ]; then
	echo "memcheck: $build is not built — run: cmake --preset debug && cmake --build --preset debug" >&2
	exit 2
fi

job_mb=1536
spare_mb=4096

if [ -n "${MEMCHECK_JOBS:-}" ]; then
	jobs=$MEMCHECK_JOBS
	case $jobs in
	*[!0-9]* | 0*)
		echo "memcheck: MEMCHECK_JOBS must be a positive integer, not '$jobs'" >&2
		exit 2
		;;
	esac
	echo "memcheck: $jobs at a time (MEMCHECK_JOBS)"
else
	available_mb=$(awk '/^MemAvailable:/ { print int($2 / 1024) }' /proc/meminfo 2>/dev/null || true)
	if [ -z "$available_mb" ]; then
		echo "memcheck: cannot read the available memory from /proc/meminfo — set MEMCHECK_JOBS" >&2
		exit 2
	fi
	jobs=$(((available_mb - spare_mb) / job_mb))
	cores=$(nproc)
	if [ "$jobs" -gt "$cores" ]; then jobs=$cores; fi
	if [ "$jobs" -lt 1 ]; then jobs=1; fi
	echo "memcheck: $jobs at a time ($available_mb MB available, $cores cores)"
fi

# --no-tests=error: a -R that matches nothing must not read as a clean run.
exec ctest --test-dir "$build" -T memcheck --output-on-failure --no-tests=error -j "$jobs" "$@"
