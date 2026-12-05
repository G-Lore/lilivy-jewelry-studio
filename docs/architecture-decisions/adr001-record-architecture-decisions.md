# ADR001: Record architecture decisions

- Status: Accepted
- Date: 2026-12-05

## Context

Decisions about workflow, tooling and design are made once and then live on
in the code and the process. Without a record, the reasons are lost, newcomers
cannot tell a deliberate choice from an accident, and settled debates come
back.

A single dated decision log is the common alternative. It grows into one long
file where a reader looking for one decision reads past all the others, and a
superseded entry stays in the same list as its replacement.

## Decision

We will keep Architecture Decision Records in `docs/architecture-decisions/`,
one Markdown file per decision, numbered `adrNNN-short-name.md`, in the
Context / Decision / Consequences format. The folder's
[README](README.md) indexes them and explains how to add one.

- **Rejected a single dated log:** one file per decision is linkable by
  number, has a status of its own, and is superseded by another record rather
  than by an entry further up the same list.

## Consequences

Anyone can find why something is the way it is, and propose a change by
writing a new ADR in a pull request. Records cost a few minutes each and only
help if people keep writing them; a decision taken without one leaves a gap.
Commit messages and docs cite a record by saying what it decided, with the
number in parentheses.
