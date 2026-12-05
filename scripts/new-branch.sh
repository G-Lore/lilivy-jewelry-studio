#!/usr/bin/env bash
# new-branch.sh — start a unit of work from a base that is always right.
#
#   scripts/new-branch.sh wip/short-description
#
# Why this is a script and not a sentence. "Branch from an up-to-date default
# branch" is written down in CONTRIBUTING §The workflow and HOUSE-RULES §1, in
# both cases telling you to check `git status -sb` first — and in the repo this
# script came from it was still broken three times in one session: work was
# started on top of a branch that had just been pushed, and twice on top of a
# branch whose PR was about to be merged with `--delete-branch`, which deletes
# the local branch and orphans the commits sitting on it. One needed a reflog
# rescue.
#
# The failure is not ignorance of the rule. It is that the wrong base is what
# you get by *doing nothing* after `gh pr create`: you are left standing on the
# branch you just pushed, and the next edit lands there. A rule cannot beat a
# default, so this removes the choice — the base is `origin/<default>`, freshly
# fetched, always.
#
# It refuses rather than guesses when the working tree has changes a switch
# would carry onto the new branch, since carrying an unrelated edit into the
# next PR is the other half of the same mistake.
set -euo pipefail

# ── Adapt: the branch every unit of work is cut from ─────────────────────────
DEFAULT_BRANCH=master

name=${1:-}
if [ -z "$name" ]; then
	echo "usage: scripts/new-branch.sh wip/<short-description>" >&2
	exit 2
fi

# GNOME's branch names: `wip/short-description` or `wip/nick/short-description`,
# lower-case letters and digits, with `. _ -` and one more `/` at most. The
# `wip/` prefix says the branch's history may still be rewritten — which it
# will be, when it is rebased before the merge.
if ! printf '%s' "$name" | grep -qE '^wip/([a-z0-9][a-z0-9._-]*/)?[a-z0-9][a-z0-9._-]*$'; then
	echo "new-branch: '$name' is not a GNOME-style branch name." >&2
	echo "  use wip/short-description (or wip/nick/short-description): lower-case" >&2
	echo "  letters and digits, with . _ - between them" >&2
	exit 1
fi

root=$(git rev-parse --show-toplevel)
cd "$root"

# Untracked files count: `git switch` carries them onto the new branch, which is
# how an unrelated file ends up committed into the next PR. But say so with a
# command that actually clears them — plain `git stash` leaves untracked files
# exactly where they were, so suggesting it sends you round the loop: the script
# refuses, the suggested fix changes nothing, and you fall back to the
# hand-rolled path this exists to displace.
if [ -n "$(git status --porcelain)" ]; then
	echo "new-branch: the working tree is dirty — a switch would carry these" >&2
	echo "  onto '$name':" >&2
	git status --short >&2
	echo >&2
	echo "  Commit them, or: git stash push -u   (the -u is what takes the" >&2
	echo "  untracked files; plain 'git stash' leaves them behind)." >&2
	exit 1
fi

if git show-ref --verify --quiet "refs/heads/$name"; then
	echo "new-branch: branch '$name' already exists." >&2
	exit 1
fi

git fetch --quiet origin "$DEFAULT_BRANCH"

# The ancestry check runs FIRST, and regardless of where you are standing.
# Position must not change the verdict: the commits this protects are made ON
# the default branch — a cherry-pick, an amend, a merge that got through a
# documented `SKIP_HOOKS=1` bypass or an uninstalled hook — so that is exactly
# the position from which it has to fire. `git merge --ff-only` does not fire
# it: when the local branch is merely AHEAD it reports "Already up to date" and
# exits 0, saying nothing; when it has DIVERGED it exits 128 and git's first
# suggestion is `git merge --no-ff`, the local merge into the default branch
# that pre-merge-commit exists to refuse.
if git show-ref --verify --quiet "refs/heads/$DEFAULT_BRANCH" &&
	! git merge-base --is-ancestor "$DEFAULT_BRANCH" "origin/$DEFAULT_BRANCH"; then
	echo "new-branch: local '$DEFAULT_BRANCH' has commits that are not on" >&2
	echo "  origin/$DEFAULT_BRANCH:" >&2
	echo >&2
	git --no-pager log --oneline "origin/$DEFAULT_BRANCH..$DEFAULT_BRANCH" >&2
	echo >&2
	echo "  Nothing reaches $DEFAULT_BRANCH except through a PR, so these should" >&2
	echo "  not be there — and bringing $DEFAULT_BRANCH up to date would either" >&2
	echo "  discard them or open a merge. Move them to a branch and open one:" >&2
	echo >&2
	echo "    git branch wip/<description> $DEFAULT_BRANCH" >&2
	echo "    git branch --force $DEFAULT_BRANCH origin/$DEFAULT_BRANCH" >&2
	echo >&2
	echo "  Refusing rather than resolving it: this script exists to stop" >&2
	echo "  commits disappearing without a word." >&2
	exit 1
fi

# Past the check above, local `$DEFAULT_BRANCH` is an ancestor of the remote, so
# every one of these is a pure fast-forward. Keeping it current is still worth
# doing: `scripts/check-series.sh` fetches and uses `origin/$DEFAULT_BRANCH`
# itself, but any range gate that takes `$DEFAULT_BRANCH..HEAD` — one run by
# hand, or by a pre-push hook — would otherwise include commits that already
# landed. In the repo this came from, a post-rebase series check once reported
# "All 8 commits green" for a 6-commit branch that way, and it was read past.
# The step that used to keep it fresh (`git switch <default> && git pull`) is
# the one this script replaces.
current=$(git rev-parse --abbrev-ref HEAD)
if [ "$current" = "$DEFAULT_BRANCH" ]; then
	git merge --ff-only --quiet "origin/$DEFAULT_BRANCH"
elif ! git show-ref --verify --quiet "refs/heads/$DEFAULT_BRANCH"; then
	# No local copy yet (a fresh clone that only ever checked out branches).
	git branch --quiet --no-track "$DEFAULT_BRANCH" "origin/$DEFAULT_BRANCH"
else
	git branch --quiet --force "$DEFAULT_BRANCH" "origin/$DEFAULT_BRANCH"
fi

# `--no-track`: branching off `origin/<default>` would otherwise set THAT as the
# new branch's upstream, and a later bare `git push` then fails with git
# helpfully suggesting `git push origin HEAD:<default>` — a direct push to the
# default branch, which the forge's ruleset refuses and the pre-push hook
# refuses earlier, if this checkout has it installed. With no
# upstream, the first push must be the explicit `git push -u origin <branch>`
# the workflow asks for.
git switch --quiet --no-track -c "$name" "origin/$DEFAULT_BRANCH"
printf 'new-branch: %s from origin/%s (%s)\n' "$name" "$DEFAULT_BRANCH" "$(git rev-parse --short HEAD)"
