## What and why

<!-- What changed, and the reason it changed. The diff shows the what; this is
     for the why, in the terms someone debugging this in a year would need.
     Link the issue it answers (e.g. "Closes #12"). -->

## AI assistance

<!-- Required when any commit here carries an Assisted-by: trailer
     (CONTRIBUTING §Use of AI tools). Name each tool and model, and what it
     did: first draft, tests, review, docs. Write "None" otherwise. -->

## Checklist

<!-- Every PR is rebase-merged (`gh pr merge --rebase --delete-branch`): no
     merge commits, no squash, so every commit here becomes a mainline commit
     as written. -->

- [ ] Branch cut with `scripts/new-branch.sh` (base is `origin/master`, not a
      branch left over from the last PR)
- [ ] Rebased onto the latest `master`, with no merge commits
- [ ] Every commit builds and passes the tests on its own, and is one logical
      idea — `scripts/check-series.sh` green, and no commit undoes or reworks
      an earlier one of this series
- [ ] Gate list run locally (CONTRIBUTING §Gates): `scripts/check-format.sh`,
      `scripts/check-translations.sh`,
      `debug` build + `ctest`, `scripts/memcheck.sh` (Valgrind, local only: CI
      does not run it; its wall time in the body), `asan` build + `ctest`,
      `scripts/lint.sh`
- [ ] `/code-review` was offered to the user before the push (it is never
      auto-run); if run, its findings acted on and the fixes put back through the
      gates. No script in the gate
      list can see a false claim in a doc comment, a colliding cache key, or a
      test asserting the opposite of its name — this box is the only thing
      standing where those get caught. One pass over the fixes, by a different
      reviewer (the `code-reviewer` agent), is the expectation; these reviews
      do not converge to zero, so file what is left as a `tech-debt` issue rather than holding
      the branch.
- [ ] Every commit an AI tool helped write carries `Assisted-by: <Tool>
      (<model>)`, the "AI assistance" section above is filled in, and I have
      read and can defend every line (CONTRIBUTING §Use of AI tools)
- [ ] New tests fail-first from a **committed** state, and assert the mechanism
      ran — not just that the result is equivalent; a bug fix's regression test
      was run red on the pre-fix code and the PR body says so
      (CONTRIBUTING §Writing a test that can actually fail)
- [ ] `CHANGELOG.md` `[Unreleased]` updated, **or** this change is not
      user-visible
- [ ] A decision that would surprise someone reading only the code has its
      ADR in `docs/architecture-decisions/`
- [ ] Nothing pending is left unfiled: every follow-up this change leaves
      behind is a GitHub issue labelled `bug`, `enhancement` or `tech-debt`,
      checked against the code first, and this PR's "Left open" list — or the
      session's record — cites the number (CONTRIBUTING §Ending a session)
- [ ] Before merging: rebased onto the current `origin/master`,
      `scripts/check-series.sh` run again, and `scripts/check-unpushed.sh
      <branch>` — `--delete-branch` deletes the local branch too

## Left open (optional)

<!-- Follow-ups this change leaves behind, one per line, each ending in its
     issue number. -->
