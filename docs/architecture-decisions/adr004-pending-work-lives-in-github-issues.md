# ADR004: Pending work lives only in GitHub Issues

- Status: Accepted
- Date: 2026-12-05

## Context

A working session that finds a shortfall and does not fix it must leave a
record somewhere, or the finding is rediscovered later at its own convenience.
Pending work comes in three kinds: defects, wanted features, and technical
debt (something we could fix today and choose not to). Some projects keep
debt in an in-tree register with ids minted by a script and checked by a
gate, beside an issue tracker for the rest.

This repository is maintained by one person, who wants a single place to look
for everything still to be done.

## Decision

We will track **all** pending work as GitHub issues, distinguished by label:
`bug` for defects, `enhancement` for wanted features, and `tech-debt` for
shortfalls we could fix today and chose not to — each `tech-debt` issue
saying why it was accepted and the trigger that retires it. There is no
in-tree register.

The other kinds of finding each have one home in the tree:

- status lives only in `docs/PROGRESS.md`;
- what happened in a session is a point-in-time record in `docs/history/`;
- what bit us and transfers is an entry in `docs/lessons.md`;
- a decision is an ADR.

A finding that is not fixed in the session that found it is filed in that
session, and the session's record ends every deferred item in its issue
number.

- **Rejected an in-tree debt register:** its ids can be checked by a gate,
  but it splits pending work across two lists, and two copies of one item
  drift.

## Consequences

- One list to read, filter and close; debt is visible next to bugs and
  features, and an issue number is never reused.
- Debt is not tracked in git history or checked by a gate: an issue body lives
  outside the tree, so it is not reviewed in a PR and can be edited without a
  trace in the repository.
- The commit that pays a debt closes its issue with a `Closes:` trailer.
