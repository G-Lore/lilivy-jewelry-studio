# ADR006: Plan drafts stay out of the repository

- Status: Accepted
- Date: 2026-12-05

## Context

Claude Code's plan mode writes every approved plan to a per-user,
per-machine store (`~/.claude/plans/`). One option is to copy each approved
plan into the repository, so it outlives that machine.

This repository is public. A plan draft is written for the maintainer and an
assistant session, before the work: it can name local paths and half-made
choices, and it may not match what shipped. The maintainer keeps approved
plans, multi-milestone tracks and session notes in a private notebook outside
the repository (`~/.claude/notebook/`).

## Decision

We will not archive plan-mode drafts in this repository. An approved plan, and
a track built from it, lives in the maintainer's private notebook. What the
repository keeps is what a contributor needs:

- the decision, as an ADR;
- the change, as pull requests whose descriptions say what landed and why;
- the outcome, as a `docs/history/` session record when a session is worth
  one;
- anything deferred, as a GitHub issue.

- **Rejected archiving plans in `docs/history/plans/`:** it publishes drafts
  written for a private audience, and a draft that diverged from what shipped
  is noise to a contributor reading the tree.
- **Rejected publishing a cleaned copy of each plan:** cleaning is a review
  step nobody would keep doing. The ADR and the PR description already carry
  what survives of a plan.

## Consequences

The public tree holds only what is true of the code, or was true when it was
written down. The cost is that the original intent of a change lives only in
its PR description and ADR, not in a plan file.
