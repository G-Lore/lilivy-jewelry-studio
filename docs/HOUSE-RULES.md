# House rules — the single index

**One place to read every standing rule for working in this repo.** It gathers
what is otherwise scattered across [CLAUDE.md](../CLAUDE.md),
[CONTRIBUTING.md](../CONTRIBUTING.md), the convention docs, and in-code
comments.

**This is an index, not a fork.** Nothing here replaces those sources — *they
remain authoritative*. When a rule and its source disagree, the source wins and
this file is stale; fix it. Add or change a rule in its authoritative home
first, then update the one-liner here in the same change.

Legend for each rule's **enforcement**:
`CI` = a gate fails the build · `hook` = a local git hook refuses it ·
`test` = a unit/golden test catches it · `script` = a script you must choose to
run · `convention` = discipline, not machine-checked.

---

## 1. Git, branches & commits

- **AI help is disclosed, never credited as authorship.** Every commit an AI
  tool helped write ends with `Assisted-by: <Tool> (<exact model>)`, and every
  PR with such commits fills in its "AI assistance" section. Never a
  `Co-Authored-By:` naming an assistant, model or tool (any casing/spelling),
  and never a "Generated with …" footer, badge or link — not in commit
  messages, amendments, PR titles, PR descriptions or issue comments, and not
  through `gh` or any other client. The human who commits is the author and
  answers for the code. `hook`/`CI` for the trailer shapes and the
  co-author ban (`commit-msg`, locally and over the PR range in
  `hygiene.yml`); `convention` for disclosing at all, since no tool can tell
  an assisted commit from an unassisted one ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Use of AI tools,
  [ADR009](architecture-decisions/adr009-ai-assistance-disclosure.md)
- **`master` is always green, deployable, and linear.** **Nothing** reaches it
  except a PR, rebased onto `master` and merged with GitHub's *Rebase and
  merge* — no merge commit on any branch, no squash, no direct push, however
  small and however solo. Every change lands through a short-lived
  `wip/short-description` branch; one PR = one coherent change; multi-phase
  work ships a PR per phase. Start it with `scripts/new-branch.sh` (below),
  which is what makes the base right rather than remembered: branching from
  an unpushed `master` folds its commits into your PR. `hook`/`convention`
  (`pre-merge-commit` refuses a merge commit on any branch, `pre-commit`
  refuses to complete one and catches `--squash` on its `SQUASH_MSG`;
  `pre-push` refuses a direct push and any pushed merge commit — but a local
  `--ff-only` merge creates no commit and pushes nothing, so it trips
  **nothing**, and until you push this rule is convention alone) ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §The workflow,
  [ADR002](architecture-decisions/adr002-linear-history.md)
- **Every commit that reaches `master` builds and passes the test suite** — the
  bisectability rule; the one history property that cannot be retrofitted.
  Every PR is rebase-merged, so every branch commit becomes a mainline commit:
  prove it with `scripts/check-series.sh` (fetches `origin/master`, refuses a
  branch that is not on top of it or that holds a merge commit, then a
  worktree walk, build+test per commit; docs-only commits inherit their
  parent's verdict, `AFFECTED_ONLY=1` narrows the tests, `--quick` = build
  only) immediately before every merge, and again if `master` moved.
  Keep it cheap on the branch: `--fixup`/`--autosquash`, refactor and behaviour
  never in one commit, tests and docs with the change that needs them, and a
  series that only moves forward — no commit undoes or repairs an earlier
  commit of the same PR. `script`/`convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §The workflow
- **Start a branch with `scripts/new-branch.sh wip/short-description`.** It
  fetches, branches from `origin/master`, and refuses a dirty tree or a name
  outside the GNOME shape. Doing it by hand is how work ends up stacked on the
  branch you just pushed — the wrong base is what you get by doing *nothing*
  after `gh pr create`, and a rule cannot beat a default. It also keeps local
  `master` current, which any `master..HEAD` range gate depends on. `script` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Starting the next unit of work
- **Run `scripts/check-unpushed.sh <branch>` before `gh pr merge
  --delete-branch`.** The merge deletes the *local* branch, so commits added to
  it after the PR was opened survive only in the reflog — recoverable if
  noticed, and nothing announces it. `script` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Starting the next unit of work
- **`/code-review` is never auto-run — it is expensive. Ask the user whether to
  run it (and at what level) before a push, and again after fixing review
  findings; do as they say.** The gate list proves the tree builds, tests, formats and holds the
  invariants; it cannot notice a doc comment whose claim is false, a cache key
  that collides, or a test asserting the opposite of its name — all of which
  pass a fully green gate run. Order is gates →
  review → fix → gates *and* review again → push; the fixes are commits no
  scripted check has seen. One pass over the fixes, by a different reviewer,
  is the expectation when a review ran — these reviews do not converge to
  zero, so file the remainder as `tech-debt` issues rather than holding the
  branch. Findings about *claims* (a performance record, a doc comment) count
  as findings: those documents are read later as evidence.
  Deliberately **not** a gate — nothing automated can run it, so `pre-push`
  reports the scripted gates only. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §The workflow
- **Review level and second pass.** Recommend `high` for engine, codec, writer,
  allocation or invariant changes and `medium` for docs, GUI wiring and i18n.
  After one fix round, the second pass is `Agent(subagent_type:
  "code-reviewer")` (Opus, observable), not another `/code-review`: a different
  reviewer breaks the cycle in which each round finds defects in the previous
  round's fixes (11→7→8→4→4→5 on one branch). Stop when what remains is
  cosmetic. The skill's model is not observable from the session, so it never
  satisfies "reviewed on Opus" — for that, use the agent directly.
  `convention` · [CLAUDE.md](../CLAUDE.md) §How work lands
- **Every PR is rebase-merged; never a merge commit, never squash.**
  `gh pr merge --rebase --delete-branch`, right after `check-series.sh` is
  green on a branch on top of the current `origin/master`. The series lands
  as written, so `git bisect` stops on one short commit, review reads one
  idea at a time, a revert is surgical, and the context needed to understand
  any one change stays small. Commits are therefore short and atomic — one
  logical idea each (`--fixup`/`--autosquash` on the branch). The forge holds
  the rule too, not only the prose: `allow_rebase_merge` **on**,
  `allow_merge_commit` **off**, `allow_squash_merge` **off**,
  delete-branch-on-merge on; a ruleset on `master` with no bypass: linear
  history required, a PR with rebase as the only method, `commits and hooks`,
  `gates` and `msvc` required and up to date, no force-push or deletion.
  `repo-setting`/`convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Landing a pull request,
  [ADR002](architecture-decisions/adr002-linear-history.md)
- **GNOME commit messages.** `component: Summary`: at most one one-word tag,
  a capitalised imperative summary (an identifier keeps its case), no trailing
  period, ≈72 chars, a blank second line, a body wrapped at 75 saying why.
  Trailers: `Closes:`, `Fixes:`, `Issue:` with an issue reference (`#N`,
  `owner/repo#N`, a URL); `Closes:`/`Fixes:` close the issue on landing,
  `Issue:` only refers to it. A commit that repairs an earlier mainline
  commit names it in the body, `64aee44 ("area: Subject")`, by its hash on
  `master` — the kernel-shaped `Fixes:` trailer is not used. `hook`/`CI` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Commit messages,
  [ADR003](architecture-decisions/adr003-gnome-commit-messages.md)
- **Judge a branch by the forge, never by `git branch --merged`.** The flag
  answers **ancestry, not whether a PR was accepted** — and a rebase-merged
  branch is never an ancestor of `master`, since its commits landed under new
  hashes, so every landed branch looks unmerged forever. Ask the forge
  (`gh pr list --state merged`) and use `git diff master <branch>` for
  content. Deleting an open PR's head branch closes it; deleting a base
  branch auto-closes dependents unrecoverably. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Landing a pull request
- **Cite the PR number, and the commit hash on `master` when the exact change
  matters.** Both are stable once the PR has merged; a hash from a branch is
  not — the rebase-merge rewrites every one of them — so cite a commit after
  the merge, by its mainline hash. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Landing a pull request
- **Avoid stacked PRs.** When unavoidable, bottom-up: record every tip, retarget
  the *next* PR to `master` **before** the merge deletes its base, merge the
  bottom with `--rebase`, rebase the next branch `--onto origin/master` from
  the bottom's recorded tip, force-push with lease, poll for `MERGEABLE`
  (stale for seconds), run `check-series.sh` again on the rebased branch.
  Base-branch deletion **auto-closes** dependent PRs unrecoverably.
  `convention` · [CONTRIBUTING.md](../CONTRIBUTING.md) §Stacked PRs
- **Install the hooks, and verify them.** `scripts/install-hooks.sh` once per
  checkout (sets `core.hooksPath` + `pull.ff only`); `--check` reports whether
  the guards are on. They are per-checkout local config, so a fresh clone or a
  machine migration starts with them **off and silent**. `hook` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Local hooks
- **Hooks and `scripts/*.sh` are committed `100755`.** Git skips a
  non-executable hook silently, so one committed `100644` looks installed and
  enforces nothing. A working-tree `chmod` does not travel —
  `git update-index --chmod=+x`, verified with `git ls-files -s`, never `ls -l`.
  `CI` (the executability step in `hygiene.yml`) ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Local hooks
- **Every GitHub action is pinned to a full commit hash**, with its release tag
  in a comment beside it, and is of the node24 generation. A tag can be moved
  to other code; a commit cannot. Dependabot moves the hashes once a month,
  and its commit is reworded before the merge, since `commit-msg` refuses its
  subject. `convention` · the headers of
  [ci.yml](../.github/workflows/ci.yml) and
  [dependabot.yml](../.github/dependabot.yml)
- **The gate list is run before every merge**, in the order
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Gates gives. CI runs the same list; if
  the two disagree the doc is the contract and CI is the bug. Valgrind
  memcheck is the one line CI leaves out: it runs only locally, before
  every push (ADR023). `CI`/`convention`
- **Repository text is English.** Commits, PRs, issues, code comments and
  docs, so the project can be opened to outside contributors. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) (top)
- **No tags are signed yet, because nothing outside the repo pins one.**
  Decided, not forgotten; the signing rule arrives with the first release.
  `convention` · [CONTRIBUTING.md](../CONTRIBUTING.md) §Tags

---

## 2. Versioning & releases

*No rules recorded yet.*

---

## 3. Code invariants

- **All C++ is the safe subset.** No owning raw pointers or `new`/`delete`,
  no C-style/`reinterpret_cast`/`const_cast`, no pointer arithmetic or C
  arrays, no implicit narrowing, errors returned as `std::expected`, no
  exception leaves our code. `CI` (clang-tidy `WarningsAsErrors: '*'`,
  cppcheck, `-Wconversion -Wold-style-cast …` under `-Werror`) for most of
  it, `convention` for the rest. `reinterpret_cast` is allowed in the one
  Win32 file and its test (ADR030) ·
  [CODING_STANDARD.md](CODING_STANDARD.md),
  [ADR008](architecture-decisions/adr008-safe-cpp-subset.md)
- **Warnings are errors on every compiler**, our targets only — third-party
  code is not built with our warning set. `CI` ·
  [`cmake/CompilerWarnings.cmake`](../cmake/CompilerWarnings.cmake)
- **`core` knows neither Qt nor OpenCASCADE.** Kernel calls live in
  `geometry`, which converts the kernel's exceptions to `std::expected` at
  its boundary. `convention` (`core` links nothing else) ·
  [ARCHITECTURE.md](ARCHITECTURE.md)
- **Every text of the interface is whole, goes through `tr` (or
  `core::Message`, in a layer with no Qt), and has its translation in every
  language** in the change that adds it; what is typed
  in the command line stays in English. `CI`
  (`scripts/check-translations.sh`: missing, unfinished or orphaned texts,
  and places for values that differ) for the files, `convention` for a text
  that went through neither ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Adding or translating a text,
  [ADR031](architecture-decisions/adr031-translations-read-from-ts-files.md)
- **Physical quantities are strong types** (`Millimetres`, never a bare
  `double`), and domain objects are valid by construction through factories.
  `convention` · [CODING_STANDARD.md](CODING_STANDARD.md) §2

---

## 4. Testing

- **Every test runs clean under Valgrind and under ASan + UBSan.** Valgrind
  on the GCC `debug` build (errors and definite/indirect leaks fail the
  test), the sanitizers on the Clang `asan` build — never both in one build.
  The one exception is UBSan's alignment check in OpenCASCADE's headers,
  which its mesher trips, there and in `std::min<unsigned long>` (#111)
  (`tests/ubsan.supp`, ADR015). Valgrind runs in
  the local gate list only, before every push; CI runs the sanitizers
  (ADR023).
  `CI`/`convention` · [CONTRIBUTING.md](../CONTRIBUTING.md) §Gates
- **A few shards per GoogleTest executable and per long ui suite, one CTest
  test per other ui suite, and `ctest -j`.** Valgrind then starts a few
  processes per executable or suite rather than one per test case, which
  keeps the memcheck gate affordable; it gives each process one core, so
  `-j` runs the shards (`GTEST_TOTAL_SHARDS`/`GTEST_SHARD_INDEX`) and the ui
  suites side by side, the suites from the one `lilivy_ui_tests` executable
  (`--suite <name>`, `--shard <i>/<count>`). A shard that would run nothing
  fails.
  `convention` · [`tests/CMakeLists.txt`](../tests/CMakeLists.txt)
- **A factory's tests cover its rejections**, not only the happy path — the
  rejection is what makes "valid by construction" true. `convention`

- **Fail-first, from a committed state.** Break the code a new test covers and
  watch it go red before believing it. Twice in one session a test asserted the
  *opposite* of its own name and passed. **The commit is the safeguard, not the
  restore command**: `git checkout <path>` and plain `git restore <path>` both
  read the index, so both discard uncommitted work in that file (a real fix was
  lost that way). Copy aside with `cp` if you must break something uncommitted.
  `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Writing a test that can actually fail
- **Every bug fix ships with a regression test shown to fail on the pre-fix
  code.** Set the fix aside (`git stash` or `cp`), run the test red, restore,
  run it green, and state so in the handback; the implementer proves it, the
  reviewer only checks the claim. Fail-first above covers new tests — this
  makes the proof a condition of the fix itself, because review passes over
  fixes without one kept finding the same class of defect. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Writing a test that can actually fail
- **Assert that the mechanism ran.** An equivalence test proves nothing if the
  optimization never executed — a full cache-equivalence sweep passed against a
  cache the code path never reached. Count activations and assert the count; a
  weaker assertion ("the cache is still `Some`") passed with the optimization
  entirely disabled. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Writing a test that can actually fail
- **A cache needs a collision test.** Assert two *different* inputs get two
  different entries. A key that narrowed an `f64` to 32 bits made every
  round-millimetre crop collide, compositing one item with another's pixels — a
  wrong output, and only when warm. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Writing a test that can actually fail

---

## 5. Docs discipline

- **Removing a repeated statement is a search problem before it is a writing
  problem.** Enumerate the *phrasings* first — "how else could someone have
  written this?" — grep each, and write the summary **from the search output**,
  never from recall. And **state a list of surfaces, not a total**: a list can
  be checked against the tree, a total can only be checked against the memory
  that produced it, which is the faculty that failed. An under-count always
  reads as a completed sweep, and no gate has an opinion about a well-formed
  stale sentence. `convention` (nothing can check this)
- **A lesson that produces a standing rule is indexed here and reasoned about
  in [lessons.md](lessons.md).** The register indexes and never forks: one line
  with its enforcement and its authoritative source, and the argument stays
  where it was written. A rule that gets restated in two places drifts in one
  of them. `convention` ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Where findings go
- **A plan-mode draft never enters the repository.** An approved plan, and a
  track built from it, lives in the maintainer's private notebook
  (`~/.claude/notebook/`); the repository keeps the decision (an ADR), the
  change (PR descriptions), the outcome (a `docs/history/` record) and what
  was deferred (an issue). `convention` ·
  [ADR006](architecture-decisions/adr006-plan-drafts-stay-out-of-the-repository.md)
- **A decision that would surprise someone reading only the code gets an
  Architecture Decision Record** in
  [architecture-decisions/](architecture-decisions/README.md): one numbered
  file per decision, Context / Decision / Consequences, indexed in that
  folder's README. A record is never rewritten to match a later reversal —
  the reversal is a new record that supersedes it; small edits that keep the
  decision's spirit are fine in place. Cite a record by saying what it
  decided, with the number in parentheses. `convention` ·
  [architecture-decisions/README.md](architecture-decisions/README.md)
- **Everything pending is a GitHub issue — the only home for it.** A bug →
  label `bug`; technical debt (something we could fix today and chose not
  to, with the trigger that retires it) → label `tech-debt`; anything else
  still wanted → label `enhancement`. There is no in-tree debt register. The
  session's record — a `history/` record, or else the closing PR's "Left
  open" list — ends every deferred item in its issue number; each item is
  verified against current `master` before filing, because a delegated
  agent's "noticed, not fixed" list is a claim. `convention` (a script can
  see a cited number, not a complete list) ·
  [CONTRIBUTING.md](../CONTRIBUTING.md) §Ending a session,
  [ADR004](architecture-decisions/adr004-pending-work-lives-in-github-issues.md)

---

## 6. Assistant sessions

- **Delegate by named agent; the tier comes with it.** `Explore`/`grunt`
  (Haiku) for sweeps and text-or-data mechanical work — never code-touching
  refactors; `implementer-fast` (Sonnet) for fully specified low-risk code and
  code-touching mechanical refactors; `implementer` (Opus) for real coding — a
  core module, an invariant, a codec/writer/allocation path, more than one
  module; `debugger` (Opus) for an unknown cause; `Plan`/`architect`/`design`
  (Fable) for planning and design; `code-reviewer`/`security-reviewer` (Opus)
  for review. Quality over tokens. Bulk fan-out of a catch-all agent uses a
  cheaper tier than the session's (`model: "haiku"`/`"sonnet"`) or it fails on
  tokens — the one case for a bare `model:` override. `convention` ·
  [CLAUDE.md](../CLAUDE.md) §How work lands
- **Sub-agent models are pinned per agent, as a model family.** Set in
  `~/.claude/agents/*.md` frontmatter (`model:`, `effort:`) — there is **no
  `settings.json` key** for it, and an agent that omits `model:` inherits the
  session's, i.e. the most expensive tier. Tiers name a family (`haiku` /
  `sonnet` / `opus` / `fable`), never a dated version: the alias resolves to
  the family's current release, so a new model generation needs no edit here
  or in the agent files. Name the agent and the tier comes with it; a bare
  `model:` override is for bulk fan-out only (above). Definitions load once
  per session, so an edit needs a
  restart, and a repo-local `.claude/agents/` overrides the user-scope roster
  for that repo (worth an ADR). `convention` ·
  [CLAUDE.md](../CLAUDE.md) §How work lands, ADR005
- **`/code-review` and `Agent(subagent_type: "code-reviewer")` are different
  mechanisms.** The skill is what the PR sequence means by "run `/code-review`"
  — ask first, per the rule above. Its internal model is not controlled by the
  agent definitions and not observable from the session, so it must not be
  assumed to satisfy "review runs on Opus"; when an Opus-pinned review is
  specifically wanted (a second opinion, an ad hoc pre-review, a security
  pass), use the `code-reviewer` or `security-reviewer` agent directly.
  `convention` · [CLAUDE.md](../CLAUDE.md) §How work lands

---

## How to keep this current

**Index, not fork.** Change a rule in its authoritative source first — the
tracked doc, the code, or the CI script — then update the one-liner here in the
same change. If this file and a source disagree, the source is right.
