#!/usr/bin/env bash
# check-series.sh — build and test every commit on this branch, so the
# bisectability rule (CONTRIBUTING §The workflow: every commit that reaches the
# default branch builds and passes the test suite) is a checked fact rather
# than an intention. Runs in a throwaway worktree; your checkout is untouched.
#
#   scripts/check-series.sh              # origin/master..HEAD (fetched first)
#   scripts/check-series.sh <base>       # <base>..HEAD, e.g. upstream/master
#   scripts/check-series.sh --quick      # build only, skip tests (a first pass)
#   scripts/check-series.sh --all        # build docs-only commits too
#
# Required before every merge (CONTRIBUTING §The workflow): every PR is
# rebase-merged, so every commit on the branch becomes a mainline commit, and
# the merge is only as bisectable as the series is green.
#
# The branch must already be rebased onto the base, and hold no merge commits:
# only then are the trees built here the trees the forge's rebase-merge lands.
# Both are refused, not warned about.
#
# Deliberately NOT in CI by default. It costs N x build+test, and a budgeted
# runner that is sometimes red for cost reasons gets ignored rather than
# obeyed. Keep it local, run by the author; if minutes allow, add it to CI
# advisory and --quick, never blocking.
#
# Cost levers, cheapest first:
#   * Docs-only commits are not built. A commit that changes no build input
#     hands the toolchain the same tree as its parent, so it takes its parent's
#     verdict (the first commit's parent is the base, assumed green); --all
#     builds it anyway. What counts as "no build input": `no_build_inputs`.
#   * AFFECTED_ONLY=1 narrows each built commit's tests to the packages it
#     changed plus their dependents, via a scripts/affected-tests.sh not written yet (which
#     prints the package names, nothing for a diff with no build input, or the
#     sentinel `--whole-suite` for a change outside any single package). Empty,
#     the sentinel, or a lister that fails all fall back to the whole suite.
#     Off by default: the rule is "passes the test suite", and narrowing is
#     the operator's call.
#   * --quick drops the tests altogether — a first pass, not a verdict.
#   * ccache, where it is installed (cmake/CompilerCache.cmake), keeps what
#     each walk compiled, so the next one, from its own empty worktree,
#     compiles only what changed since, and the few tests that are given a
#     path into the checkout (tests/CMakeLists.txt). Without it every walk
#     compiles the first commit from nothing.
set -euo pipefail

cd "$(dirname "$0")/.."

# ── Adapt: the branch this repo merges into ─────────────────────────────────
DEFAULT_BRANCH=master

affected_only="${AFFECTED_ONLY:-0}"
quick=0
all=0
base=""
for arg in "$@"; do
	case "$arg" in
		--quick) quick=1 ;;
		--all) all=1 ;;
		-*) printf 'unknown flag: %s\n' "$arg" >&2; exit 2 ;;
		*) base=$arg ;;
	esac
done

if [ -z "$base" ]; then
	base="origin/$DEFAULT_BRANCH"
	# The base a PR is rebase-merged onto is the forge's default branch, not a
	# local copy of it: a stale one would pass a branch that is no longer on
	# top.
	if ! git fetch --quiet origin "$DEFAULT_BRANCH" 2>/dev/null; then
		printf 'note: could not fetch %s — checking against the local copy, which may be stale\n\n' "$base" >&2
	fi
fi

if ! git rev-parse --verify -q "$base^{commit}" >/dev/null; then
	printf 'check-series: cannot resolve base %s\n' "$base" >&2
	exit 2
fi

if ! git merge-base --is-ancestor "$base" HEAD; then
	cat >&2 <<-EOT
		check-series: HEAD is not on top of $base.

		  A rebase-merge would replay these commits onto a tree they were never
		  built on, so a walk from the old base would prove nothing about what
		  lands. Rebase first, then run this again:

		    git rebase $base
	EOT
	exit 1
fi

merges=$(git rev-list --merges "$base..HEAD")
if [ -n "$merges" ]; then
	printf 'check-series: %s..HEAD holds merge commit(s) — history here is linear:\n' "$base" >&2
	# shellcheck disable=SC2086 # one argument per commit
	git --no-pager log --no-walk --format='  %h %s' $merges >&2
	printf '\n  Replay the branch without them:  git rebase %s\n' "$base" >&2
	exit 1
fi

commits=()
while IFS= read -r line; do commits+=("$line"); done < <(git rev-list --reverse "$base..HEAD")
n=${#commits[@]}

if [ "$n" -eq 0 ]; then
	printf 'No commits between %s and HEAD.\n' "$base"
	exit 0
fi

if [ "$n" -eq 1 ]; then
	printf 'One commit — the gate list on the tip already covers it.\n'
	exit 0
fi

wt=$(mktemp -d "${TMPDIR:-/tmp}/check-series.XXXXXX")
# shellcheck disable=SC2329 # the trap below calls it
cleanup() {
	git worktree remove --force "$wt" >/dev/null 2>&1 || true
	rm -rf "$wt"
}
trap cleanup EXIT

git worktree add --detach --quiet "$wt" "$base"

# ── NO-BUILD-INPUT PATHS — adapt: ───────────────────────────────────────────
# True when every path commit $1 changes is one no build, test or doctest
# reads. Check it against the tree before trusting it: a test that opens a
# docs/ file or a README makes that path a build input. If an affected-tests
# lister is ever added (AFFECTED_ONLY=1, above), its own list of paths with no
# build input must match this one. An empty commit changes nothing,
# so it qualifies too. --no-renames: with rename detection on, --name-only
# prints only a moved file's destination, so a source file moved into docs/
# would pass for docs-only.
no_build_inputs() {
	local paths path
	# A commit with no parent (an orphan merged in) has no "$1^": the diff
	# fails, and a failed diff must mean "build it", never "nothing changed".
	paths=$(git diff --no-renames --name-only "$1^" "$1" 2>/dev/null) || return 1
	while IFS= read -r path; do
		case "$path" in
			'' | *.md | docs/* | .claude/* | .github/*) ;;
			LICENSE*) case "$path" in */*) return 1 ;; esac ;;
			*) return 1 ;;
		esac
	done <<<"$paths"
	return 0
}

# ── BUILD/TEST COMMANDS — adapt: ────────────────────────────────────────────
# Both run inside the throwaway worktree at $wt, one commit at a time. Use the
# out-of-tree form your toolchain offers (a --manifest-path, a -C, a chdir)
# rather than `cd`, so nothing depends on the caller's directory. They must be
# the same commands CONTRIBUTING §Gates names for build and test — if the two
# disagree, the doc is the contract and this file is the bug.
#
# test_one receives the affected package names as its arguments when
# AFFECTED_ONLY=1 narrowed them, and no arguments when the whole suite is due.
#
# CMake presets resolve paths from the source directory, so these `cd` into
# the worktree inside a subshell. The build tree (build/debug) lives in the
# worktree and survives between commits, so each commit after the first is an
# incremental build. No affected-tests lister exists yet, so test_one ignores
# its arguments and runs the whole suite; a lister added later must come with
# a test_one that honours them, or the walk reports a narrowing it never did.
# The ui tests open windows, each on a virtual X display of its own that the
# test starts (tests/ui/own_display.hpp), as in §Gates: never on the
# desktop's display, if any.
#
# CCACHE_NOHASHDIR: the worktree has a new path on every run, and ccache would
# otherwise take the build directory, which debug information names, into
# account, and never find what an earlier run compiled.
export CCACHE_NOHASHDIR=1
build_one() {
	(cd "$wt" && cmake --preset debug >/dev/null && cmake --build --preset debug >/dev/null)
}

test_one() {
	(cd "$wt" && ctest --preset debug -j "$(nproc)" >/dev/null)
}

if [ "$quick" = 1 ]; then
	mode='build only'
elif [ "$affected_only" = 1 ]; then
	mode='build + test, tests narrowed by AFFECTED_ONLY=1'
else
	mode='build + test'
fi
printf 'Checking %d commits for per-commit greenness (%s)\n\n' "$n" "$mode"

failed=()
built=0
skipped=0
prev_ok=1
i=0
for c in "${commits[@]}"; do
	i=$((i + 1))
	subject=$(git log -1 --format='%h %s' "$c")
	printf '[%d/%d] %s\n' "$i" "$n" "$subject"

	if [ "$all" = 0 ] && no_build_inputs "$c"; then
		printf '      skipped — no build inputs, same tree as the previous commit for the toolchain\n'
		skipped=$((skipped + 1))
		ok=$prev_ok
	else
		built=$((built + 1))
		# --force: a build that rewrites a tracked file (a lockfile, say) would
		# otherwise stop the walk at the next checkout.
		git -C "$wt" checkout --quiet --force --detach "$c"

		ok=1
		build_one || ok=0
		if [ "$ok" = 1 ] && [ "$quick" = 0 ]; then
			scope=()
			if [ "$affected_only" = 1 ]; then
				# Empty (nothing a package owns changed), the `--whole-suite`
				# sentinel (a build input outside any single package changed)
				# and a lister that fails all keep the whole suite, rather than
				# ending the walk under set -e.
				if [ ! -x scripts/affected-tests.sh ]; then
					printf '      scripts/affected-tests.sh missing — testing everything\n'
				elif ! affected=$(scripts/affected-tests.sh --root "$wt" "$c^" "$c"); then
					printf '      affected-tests.sh failed — testing everything\n'
				elif [ -n "$affected" ] && [ "$affected" != "--whole-suite" ]; then
					read -r -a scope <<<"$affected"
					printf '      testing affected packages: %s\n' "$affected"
				else
					printf '      testing everything (no single-package change set)\n'
				fi
			fi
			# ${arr[@]+"${arr[@]}"}: an empty array under set -u is an error
			# on bash 3.2 (macOS); this form expands to nothing instead.
			test_one ${scope[@]+"${scope[@]}"} || ok=0
		fi
	fi
	prev_ok=$ok

	if [ "$ok" = 1 ]; then
		printf '      ok\n\n'
	else
		printf '      FAILED\n\n'
		failed+=("$subject")
	fi
done

if [ ${#failed[@]} -eq 0 ]; then
	printf 'All %d commits green (%d built, %d docs-only) on top of %s — safe to\n' \
		"$n" "$built" "$skipped" "$base"
	printf 'rebase-merge while %s does not move (gh pr merge --rebase --delete-branch).\n' "$base"
	exit 0
fi

printf '%d of %d commits are not green:\n' "${#failed[@]}" "$n"
printf '  %s\n' "${failed[@]}"
cat <<-EOT

	Fold the repairs into the commits they belong to before merging — every
	commit becomes a mainline commit, so there is no merge type that hides a
	red one:

	  git commit --fixup=<sha> …
	  git rebase -i --autosquash $base

	then run this again (the rebased commits are new objects nothing has built).
EOT
exit 1
