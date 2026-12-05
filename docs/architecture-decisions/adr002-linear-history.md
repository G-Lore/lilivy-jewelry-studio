# ADR002: Linear history with rebase-merge

- Status: Accepted
- Date: 2026-12-05

## Context

How changes reach `master` decides whether the history can be read and
bisected. Three ways were considered: a merge commit per pull request
(`--no-ff`), squash-merge, and GitHub's *Rebase and merge*. The GNOME
programming guidelines on version control recommend "rebase commits rather
than merging, to have a linear history".

The usual objection to rebase-merge is that it replays
commits that were never built on top of `master`. Two things answer that.
`scripts/check-series.sh` fetches `origin/master` and refuses a branch that is
not on top of it, so the trees it builds are the trees that land, as long as
the merge follows at once. And CI's hygiene run on the push to `master`
checks the landed commits' messages and linearity, and the build gates' push
leg tests the landed tip.

## Decision

We will land every change through a pull request, rebased onto `master` and
merged with GitHub's *Rebase and merge* (`gh pr merge --rebase
--delete-branch`): no merge commits on any branch, no squash. Every commit on
`master` must build and pass the tests on its own, which the author proves
with `scripts/check-series.sh` immediately before the merge.

The forge holds the rule as well as the prose: rebase merging on, merge
commits and squash merging off, delete-branch-on-merge on. A ruleset on
`master` adds *require linear history*, *require a pull request* with rebase
as the only method, and the hygiene and build jobs as required checks that
must be up to date; their workflows run on every pull request, since a job
skipped on a doc-only one never reports.

- **Rejected merge commits:** they add nodes that `git log` and `git bisect`
  have to step around, for no benefit in projects this size; the pull request
  is already the forge's record of the series.
- **Rejected squash-merge:** it folds well-separated commits into one, which
  defeats small atomic commits.

## Consequences

`git bisect` works on every commit, and history reads as a straight line of
small changes. Contributors keep each commit green, keep a series moving
forward (a fix to an earlier commit of the same series is folded into it,
never stacked on top), and rebase before merging.

GitHub's rebase-merge writes new commits with new hashes, so a commit is cited
by its hash on `master`, never the branch's; no rebase-merged branch is ever
an ancestor of `master`, so a branch is judged merged by the forge's record,
never by `git branch --merged`; and `scripts/check-unpushed.sh` still matters,
because `--delete-branch` deletes the local branch. A stacked pull request is
rebased onto `master` after the one below it merges.
