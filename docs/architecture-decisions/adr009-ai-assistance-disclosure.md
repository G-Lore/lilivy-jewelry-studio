# ADR009: AI assistance is disclosed with `Assisted-by:`, never credited as authorship

- Status: Accepted
- Date: 2026-12-05

## Context

This project is built with the help of AI coding assistants, and it is
published as free software. Parts of the free-software community distrust
AI-generated contributions, and some projects refuse them outright, so how
that help is recorded matters as much as whether it is used.

Three forms were considered:

1. **No disclosure.** It hides how the code was written, and a public history
   cannot be annotated after the fact.
2. **`Co-authored-by: <tool>`**, which several assistants add by default and
   which GitHub displays with an avatar. It states that the tool is an
   author — but a tool cannot hold copyright, cannot agree to the licence
   and cannot answer for a defect, so the trailer misstates who is
   responsible. Many maintainers object to it for that reason.
3. **`Assisted-by: <Tool> (<model>)`**, the form adopted by projects with an
   explicit AI policy such as Fedora: the person who commits is the author,
   and the trailer records which tool and model helped.

## Decision

We will disclose AI assistance **from the first commit**, with an
`Assisted-by: <Tool> (<exact model id>)` trailer on every commit an AI tool
helped write, and an "AI assistance" section in every pull request that
contains one. A tool is never named as a co-author. The contributor remains
the author and is accountable for every line, under the same gates and
review as any other change. The policy is CONTRIBUTING.md §Use of AI tools.

## Consequences

- Anyone reading `git log` can see exactly which changes had AI help, and
  with which model — `git log --grep='^Assisted-by:'` lists them.
- GitHub shows no avatar for `Assisted-by:`; the disclosure is in the
  history and the PR, not in the contributor graph. That is intended: the
  graph counts authors.
- The `commit-msg` hook checks the trailer's shape and refuses a tool named
  as co-author; nothing can check that an assisted commit was disclosed at
  all, so that part is convention, and the PR checklist asks about it.
