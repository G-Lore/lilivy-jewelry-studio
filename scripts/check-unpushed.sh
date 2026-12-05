#!/usr/bin/env bash
# check-unpushed.sh — before merging a PR with --delete-branch, prove the branch
# holds nothing that only exists locally.
#
#   scripts/check-unpushed.sh wip/some-work
#   scripts/check-unpushed.sh                 # the current branch
#
# `gh pr merge --delete-branch` deletes the LOCAL branch too. If work was
# committed on top of it after the PR was opened — stacking a follow-up on a
# branch that already had a PR — those commits become unreachable the moment the
# merge lands: the branch ref is gone, nothing else points at them, and
# `git rebase --onto origin/master <base> <deleted-branch>` dies on
# "fatal: no such branch/commit". They survive in the reflog for a while, so the
# loss is recoverable *if noticed* — which is the whole problem, because nothing
# announces it.
#
# This is what makes it announce itself. Run it before the merge. Cheap, and the
# failure it prevents is silent.
set -euo pipefail

# ── Adapt: the branch a merge never deletes ──────────────────────────────────
DEFAULT_BRANCH=master

root=$(git rev-parse --show-toplevel)
cd "$root"

branch=${1:-$(git rev-parse --abbrev-ref HEAD)}

# Defaulting to the current branch is a trap when that branch is the default
# one: checking it out before merging a PR is ordinary, and the check would then
# cheerfully clear it while the PR's branch — the one about to be deleted — still
# holds unpushed commits. The default branch is never what a merge deletes, so
# being asked about it means the wrong thing is being checked.
# `main` and `master` are listed beside the variable on purpose, not as a missed
# substitution: neither is ever a topic branch, and a repo mid-rename has both.
# Adapting DEFAULT_BRANCH= above is still required — that is what the refusal
# message and the rest of the guard read.
case "$branch" in
"$DEFAULT_BRANCH" | main | master)
	echo "check-unpushed: '$branch' is never the branch a merge deletes." >&2
	echo "  Name the PR's branch:  scripts/check-unpushed.sh <branch>" >&2
	echo "  (or 'gh pr view <n> --json headRefName -q .headRefName' to get it)" >&2
	exit 1
	;;
esac

# A name this script cannot resolve must FAIL. Reporting "nothing to lose" for a
# mistyped argument — or for the literal "HEAD" a detached checkout produces —
# would green-light the very merge that orphans the commits, which is the one
# outcome this script exists to prevent. (The guard shipped with exactly that
# bug; it is the reason this paragraph is here.)
if ! git show-ref --verify --quiet "refs/heads/$branch"; then
	echo "check-unpushed: no local branch '$branch'." >&2
	echo "  Refusing rather than reporting safety: a mistyped name must not read" >&2
	echo "  as 'nothing to lose'. Local branches:" >&2
	git --no-pager branch --format='    %(refname:short)' >&2
	exit 1
fi

# Fetch BEFORE looking for the tracking ref: a fresh clone, or a branch pushed
# from another machine, may have no `refs/remotes/origin/<branch>` yet, and
# checking first would report a pushed branch as entirely local.
remote="origin/$branch"
git fetch --quiet origin "$branch" 2>/dev/null || true

if ! git show-ref --verify --quiet "refs/remotes/$remote"; then
	echo "check-unpushed: '$branch' has no upstream on origin." >&2
	echo "  Every commit on it is local-only. Push before merging anything." >&2
	exit 1
fi

ahead=$(git rev-list --count "$remote..$branch")
if [ "$ahead" -ne 0 ]; then
	echo "check-unpushed: '$branch' has $ahead commit(s) that are not on $remote:" >&2
	git --no-pager log --oneline "$remote..$branch" >&2
	echo >&2
	echo "  Merging with --delete-branch would delete the local branch and leave" >&2
	echo "  these reachable only from the reflog. Push them, or move them to" >&2
	echo "  their own branch, first." >&2
	exit 1
fi

printf "check-unpushed: '%s' matches %s — safe to merge and delete.\n" "$branch" "$remote"
