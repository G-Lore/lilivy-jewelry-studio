# CLAUDE.md

Guidance for Claude Code (claude.ai/code) and any other assistant session
working in this repository.

## What this is

Lilivy Jewelry Studio is a free and open-source (GPL-3.0-or-later) desktop CAD
for jewelry design — rings, halos, pavé, gem setting and gem-aware rendering —
built from the ground up on the OpenCASCADE kernel with a Qt 6 UI, rather than
as a FreeCAD workbench (ADR007). Two constraints explain most of the design: it
is written in a **safe C++ subset** with Rust-like discipline, checked by
Valgrind, sanitizers, clang-tidy and cppcheck (ADR008,
[docs/CODING_STANDARD.md](docs/CODING_STANDARD.md)); and its reference
platform is **Ubuntu 24.04** (WSL2 on the owner's Windows machine), because
Valgrind is a gate and does not run on Windows.

Everything in the repository — commits, PRs, issues, comments, docs — is in
**English**.

## Commands

```sh
# every configure needs VCPKG_ROOT (CONTRIBUTING.md §Prerequisites)
scripts/check-format.sh            # format check (--fix rewrites)
scripts/check-translations.sh      # every text translated (--update adds the new ones)
cmake --preset debug && cmake --build --preset debug     # GCC build
ctest --preset debug -j "$(nproc)"   # unit tests (the ui tests start their own Xvfb)
scripts/memcheck.sh                # Valgrind: local only, before every push (ADR023)
cmake --preset asan && cmake --build --preset asan       # Clang 19, ASan+UBSan
ctest --preset asan -j "$(nproc)"    # tests under sanitizers
scripts/lint.sh                    # clang-tidy + cppcheck (needs the asan build)

# focused: one GoogleTest case, directly
build/debug/tests/lilivy_core_tests --gtest_filter='UsRingSize.*'
# focused: one ui suite, or one test function of it
QT_QPA_PLATFORM=xcb xvfb-run -a build/debug/tests/lilivy_ui_tests --suite viewport box_is_drawn

# run the application (needs a display: WSLg on Windows 11)
build/debug/src/app/lilivy
```

The full ordered gate list is CONTRIBUTING.md §Gates.

## Architecture

Layers depend downward only: `ui` (Qt) → `geometry` (the only code that
touches OpenCASCADE) → `core` (domain logic with no UI or kernel dependency).
`render` (what Blender is told of metals and gems, ADR028) sits beside
`geometry` and depends on `core` only. All four exist, with `ui` holding the
main window and its four viewports so far; the `lilivy` executable is
`src/app/main.cpp`.
The full explanation, and the reasoning behind the layer boundaries, is in
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — read it before a change that
wants to cross one.

Status and percentages live **only** in [docs/PROGRESS.md](docs/PROGRESS.md);
decisions are architecture decision records in
[docs/architecture-decisions/](docs/architecture-decisions/README.md); the build
order lives in [docs/ROADMAP.md](docs/ROADMAP.md). Every standing rule is
indexed in [docs/HOUSE-RULES.md](docs/HOUSE-RULES.md).

## Invariants — do not break these

1. **No warnings, on any compiler.** GCC and Clang build with `-Werror` and
   the strict set in `cmake/CompilerWarnings.cmake`, MSVC with `/W4 /WX`.
   Enforced by CI (the build steps).
2. **Memory-clean under Valgrind and ASan/UBSan.** Every test passes under
   `ctest -T memcheck` (errors and definite/indirect leaks fail) and under the
   `asan` preset. The sanitizers are enforced by CI; memcheck runs only in
   the local gate list, before every push, and nothing on the forge checks
   it (ADR023, CONTRIBUTING.md §Gates).
3. **The safe C++ subset** — no owning raw pointers, no casts that bypass the
   type system, errors as `std::expected` values, no exceptions out of our
   code. Enforced by clang-tidy with `WarningsAsErrors: '*'` and cppcheck in
   `scripts/lint.sh` (CI); the rules no tool checks are convention, and
   [docs/CODING_STANDARD.md](docs/CODING_STANDARD.md) marks which are which.
4. **`core` depends on neither Qt nor OpenCASCADE.** Keeps the domain logic
   testable without a kernel or a display. Enforced by `src/core/CMakeLists.txt`
   linking nothing but the standard library; convention beyond that.
5. **Domain objects are valid by construction.** A value such as `UsRingSize`
   comes only from a factory that returns `std::expected`, so no later code
   checks it again. Convention, backed by tests of each factory's rejections.

## How work lands

**Nothing reaches `master` except a pull request, rebased onto `master` and
merged with GitHub's *Rebase and merge*** — no merge commit on any branch
(`git merge`, `--ff-only` included), no squash, no direct push, however small
the change and however solo the project. Branch with
**`scripts/new-branch.sh wip/short-description`** (it fetches and branches
from `origin/master`, which by hand is the step that gets skipped) → run the
gate list → **ask the user whether to run `/code-review` (and at what level) or
continue without it — never auto-run it, it is expensive** →
`git fetch origin && git rebase origin/master` → `git push -u origin <branch>`
→ `gh pr create` → with the branch on top of the current `origin/master`,
**`scripts/check-series.sh`** (refuses a branch that is not, or that holds a
merge commit; then every commit green on its own) →
**`scripts/check-unpushed.sh <branch>`** (the merge deletes the local branch;
anything committed onto it since the PR opened would survive only in the
reflog) → `gh pr merge --rebase --delete-branch`, at once — if `master` moved,
rebase and check again. Every commit must be individually green and atomic
(one logical idea per commit), and the series only moves forward: no commit
undoes or repairs an earlier commit of the same PR; fold it instead. Small,
atomic commits aid token efficiency, enable bisect to find culprits (not
entire features), and make review feedback surgical. The rebase-merge writes
new hashes: cite a commit by its hash on `master`, after the merge.

**The review question comes before the push**, and again after any commit
that answers review findings: the gates check mechanics, the review is the
only pass aimed at *meaning*, and a false claim in a doc comment, a colliding
cache key and a test asserting the opposite of its name all pass a fully
green gate run. Order: gates → ask → review → fix →
gates *and* review again → push. When asked which level: recommend `high` for
engine, codec, writer, allocation or invariant changes and `medium` for docs,
GUI wiring and i18n. After one fix round, the second pass is
`Agent(subagent_type: "code-reviewer")`, not another `/code-review` — a
different reviewer breaks the cycle in which each round finds defects in the
previous round's fixes (11→7→8→4→4→5 findings on one branch). Stop when what
remains is cosmetic; file it as a `tech-debt` issue rather than holding the branch
(CONTRIBUTING.md §The workflow). The two are different mechanisms: the skill's
model is not observable from the session, so when an Opus-pinned review is
specifically wanted (a second opinion, a security pass), use the
`code-reviewer` or `security-reviewer` agent directly.

**Every commit that reaches `master` must build and pass the test suite** — not
just the merge result. This is the bisectability rule, and it is the one
property of a history that cannot be retrofitted: formatting can be fixed later
and a bad message lived with, but a commit that never built is permanently
useless to `git bisect`. Keep it cheap on the branch — `git commit --fixup=<sha>`
plus `git rebase -i --autosquash origin/master`, refactor and behaviour never
in one commit, tests and docs with the change that needs them.

**Every bug fix ships with a regression test shown to fail on the pre-fix
code**: set the fix aside (`git stash` or `cp`), run red, restore, run green,
and say so in the handback. The implementer proves it; review only checks the
claim (CONTRIBUTING.md §Writing a test that can actually fail).

**Follow the documented git workflow.** [CONTRIBUTING.md](CONTRIBUTING.md) is
the contract for this repo — workflow, gates, commit grammar, release rules —
and the ADRs carry the reasoning and the rejected alternatives. A change to
the workflow is a change to CONTRIBUTING.md, and worth an ADR.

**Install the hooks once per checkout:** `scripts/install-hooks.sh` (and
`--check` whenever unsure). `core.hooksPath` is per-checkout local config, so a
fresh clone starts with every guard off and says nothing about it. The
`master` ruleset (no bypass; PR with rebase only, linear history, `commits and
hooks`, `gates` and `msvc` required and up to date) refuses a direct push on
the forge; `.githooks/pre-push` refuses it, and a pushed merge commit, before
anything leaves the machine; `.githooks/pre-merge-commit` (with
`.githooks/pre-commit` behind it, for the `git commit` that would complete a
refused merge) is the only thing refusing a merge commit on any branch.
`pre-commit` also catches `git merge --squash`, which creates no merge commit
and so never reaches `pre-merge-commit`, on the `SQUASH_MSG` git leaves
behind. **Nothing covers `git merge --ff-only`** — it creates no commit and
pushes nothing, so it trips no hook at all and is invisible until someone
pushes. That is why the rule is "rebase, never merge" rather than "the hooks
will stop you".

**GitHub Actions: never pin a node20-generation action major** (deprecated on
the runners 2025-09; warns on every job). Minimum majors: `checkout@v5`,
`setup-node@v5`, `cache@v5`, `upload-artifact@v6` (**v5 is still node20**),
`github-script@v8`, `setup-python@v6`; composites are exempt. Before adding or
bumping any action, verify the tag's `action.yml` says `using: node24`
(`gh api repos/<o>/<r>/contents/action.yml?ref=<tag>`). Pin it to the full
commit hash, with the release tag in a comment beside it. Full rule: the
header of `.github/workflows/ci.yml`.

**Commit messages follow CONTRIBUTING.md §Commit messages** — GNOME style,
`component: Summary`, a body saying why, `Closes:`/`Fixes:`/`Issue:` trailers
with an issue reference; the `commit-msg` hook checks them. **A commit is
authored by whoever committed it, and AI help is disclosed, never credited
as authorship** (ADR009): every commit an assistant helped write ends with
`Assisted-by: <Tool> (<exact model id>)` — for this assistant,
`Assisted-by: Claude Code (claude-opus-5-5)`, with the model id the session
actually runs — and every PR it helped with says so in its "AI assistance"
section. Never a `Co-Authored-By:` naming an assistant, model or tool, and
no "Generated with …" footer or badge, in commits, PR titles, PR bodies or
issue comments, through `gh` or any other client. Full policy:
CONTRIBUTING.md §Use of AI tools.

**Delegate to the right model tier, by name.** Fan work out and keep the
main loop for judgment: exploration, sweeps and text-or-data mechanical work →
`Explore` / `grunt` (Haiku); fully specified, low-risk code and code-touching
mechanical refactors → `implementer-fast` (Sonnet); real coding — a core
module, an invariant, a codec, writer or allocation path, more than one module
→ `implementer` (Opus); an unknown cause → `debugger` (Opus: reproduce,
root-cause, regression test); planning and design → `Plan` / `architect` /
`design` (Fable); review → `code-reviewer` / `security-reviewer` (Opus).
Quality over tokens: a defect avoided at implementation is cheaper than the
review rounds it costs. Name the agent (`subagent_type`) and the tier comes
with it — pinned in that agent's own definition (`~/.claude/agents/*.md`
frontmatter; there is **no `settings.json` key** for it, and an agent that
omits `model:` inherits the session's, the most expensive tier). A bare
`model:` override is for one case: bulk fan-out of a catch-all agent at a
cheaper tier than the session's. Tiers name a model *family*
(`haiku` / `sonnet` / `opus` / `fable`), never a dated version: the alias
resolves to the family's current release, so a new generation needs no edit.
That fan-out *must* run a tier below the session's or it fails on tokens
(seven parallel top-tier agents once hit the session limit before writing
most of their files). Definitions load once per session, so an edit needs a
restart; a repo-local `.claude/agents/` **overrides** the user-scope roster
for that repo, which is worth an ADR (the roster's reasoning is ADR005).

## Where findings go

- *Why is it like this?* →
  [docs/architecture-decisions/](docs/architecture-decisions/README.md), one
  record per decision — whenever a choice would surprise someone reading only
  the code.
- *How far along?* → [docs/PROGRESS.md](docs/PROGRESS.md), the single status
  source.
- *What are we building next?* → [docs/ROADMAP.md](docs/ROADMAP.md).
- *What is pending — bugs, wanted features, debt?* → **GitHub Issues, and
  only there** (labels `bug`, `enhancement`, `tech-debt`). This repo has
  no in-tree debt register (ADR004).
- *What happened in that session?* → [docs/history/](docs/history/README.md),
  point-in-time, never updated.
- *What bit us, and what transfers?* → [docs/lessons.md](docs/lessons.md), one
  entry per incident, written in the general case. A lesson that becomes a
  standing rule is indexed in [docs/HOUSE-RULES.md](docs/HOUSE-RULES.md) and
  reasoned about there — the register indexes and never forks.

**Intake is a rule, not a habit: a finding from a working session that is
not fixed in that session gets its GitHub issue in that session**, with the
evidence that produced it. An unrecorded finding is one that will be
re-discovered at its own convenience rather than ours.

**Everything pending at the end of a session is filed before it ends**, as
a GitHub issue: a bug → label `bug`; technical debt (something we could fix
today and chose not to) → label `tech-debt`, with the trigger that should
retire it; anything else still wanted → label `enhancement`. The session's
record (its `docs/history/` record, or else the closing PR's "Left open"
list) ends every deferred item in its issue number. Verify each item against
current `master` before filing — a delegated agent's "noticed, not fixed"
list is a claim, not a finding (CONTRIBUTING.md §Ending a session).