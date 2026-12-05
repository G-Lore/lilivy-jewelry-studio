# ADR003: GNOME-style commit messages

- Status: Accepted
- Date: 2026-12-05

## Context

With rebase-merge every commit lands on `master` as written (ADR002), so every
commit message is permanent history. Two formats were considered: the GNOME
commit message guidelines (`component: Summary`) and Angular / Conventional
Commits (`type(scope): summary`), often paired with a kernel-shaped
`Fixes: <hash> ("subject")` trailer.

## Decision

We will follow the GNOME commit message guidelines: a `component: Summary`
subject, a body explaining why, and `Closes:` / `Fixes:` / `Issue:` issue
trailers, as CONTRIBUTING.md describes. A commit that repairs something an
earlier commit on `master` broke names that commit in the body, by its hash
on `master` and its subject, so `git log --grep` still answers "what did this
commit go on to break?".

A commit is authored by whoever committed it: no tool, assistant or model is
named as a co-author, and no "Generated with" footer. AI help is disclosed
with an `Assisted-by:` trailer instead (ADR009).

- **Rejected Angular / Conventional Commits:** its value is changelog and
  version automation, which this project does not use; `CHANGELOG.md` is
  written by hand. Its closed type set also puts a classification in front of
  every subject that the component tag and the summary already carry.
- **Rejected the kernel-shaped `Fixes:` trailer:** under rebase-merge a commit
  in the same series has no final hash to name, and a trailer nothing can
  resolve reads as an answer while linking nothing. The edge lives in the
  body, where it can also say why.

## Consequences

History reads as plain sentences and the bar for new contributors is low.
Branch names follow GNOME too (`wip/short-description`). The `commit-msg`
hook and CI check the grammar, the trailer shapes and the no-attribution rule.
Nothing can be generated from commit messages, so the changelog stays manual.
Switching later would need a new ADR and a change to CONTRIBUTING.md.
