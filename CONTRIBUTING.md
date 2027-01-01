# Contributing

Lilivy Jewelry Studio — a free and open-source desktop CAD for jewelry design,
written in a safe subset of C++.

**Language.** Everything in this repository — commits, pull requests, issues,
code comments and documentation — is written in **English**.

This may well be a solo project, and it still follows the practices a team
would use: **`master` is always green and deployable, its history is linear,
and every change lands through a short-lived branch and a pull request.** The
point is not ceremony — it buys a self-review moment, a history that reads as
a straight line of small steps, clean reverts, and a mainline that
`git bisect` can walk.

For build/test commands and the invariants every change must preserve, see
[CLAUDE.md](CLAUDE.md). Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
Every standing rule in one index: [docs/HOUSE-RULES.md](docs/HOUSE-RULES.md).
Security reports: [SECURITY.md](SECURITY.md). Conduct:
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## Prerequisites

The reference platform is **Ubuntu 24.04** — natively, or in **WSL2** on
Windows. Valgrind exists only on Linux and macOS, and it is a gate here, so a
Windows checkout builds and tests inside WSL2.

```sh
sudo apt install build-essential cmake ninja-build valgrind \
                 clang-19 clang-tidy-19 clang-format-19 cppcheck \
                 git curl zip unzip tar pkg-config \
                 libgl-dev libglu1-mesa-dev libx11-dev \
                 '^libxcb.*-dev' libx11-xcb-dev libxrender-dev libxi-dev \
                 libxkbcommon-dev libxkbcommon-x11-dev libegl1-mesa-dev \
                 autoconf autoconf-archive automake libtool \
                 xvfb xauth libgl1-mesa-dri qt6-l10n-tools
git clone https://github.com/microsoft/vcpkg.git ~/vcpkg
~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
echo 'export VCPKG_ROOT="$HOME/vcpkg"' >> ~/.bashrc   # then open a new shell
```

- **CMake ≥ 3.28** and **Ninja**.
- **GCC ≥ 13** (the `debug` preset; Valgrind runs on this build) and
  **Clang 19** (the `asan` preset and clang-tidy). Clang 18 and older cannot
  use libstdc++'s `std::expected`, which the code relies on.
- **vcpkg**, and **`VCPKG_ROOT`** pointing at it. OpenCASCADE, Qt,
  KDDockWidgets, nlohmann-json and Manifold come from vcpkg in manifest mode, at the versions
  `vcpkg.json` pins through its `builtin-baseline` (the decision: [ADR011](docs/architecture-decisions/adr011-dependencies-through-vcpkg.md)).
  openNURBS, which vcpkg does not package, comes from the overlay port in
  `ports/opennurbs/`, which `vcpkg-configuration.json` names; vcpkg builds
  it with the rest, and the first configure takes it in with no step of
  yours ([ADR026](docs/architecture-decisions/adr026-opennurbs-through-an-overlay-port.md)).
  Clone vcpkg in full, not `--depth 1`: it reads that baseline commit from
  its own history. Without `VCPKG_ROOT`, configure stops and says so. The
  OpenGL and X11 headers in the `apt` line are for OCCT's visualization
  toolkits, which vcpkg always builds; the xcb, xkbcommon and EGL headers are
  what vcpkg's Qt takes from the system for its X11 platform plugin, and the
  autotools build `gperf`, a build tool of vcpkg's fontconfig.
- **A display for the ui tests:** `xvfb` (with `xauth` and Mesa's DRI
  drivers) gives them a virtual one: under CTest each ui test starts its own
  (§Gates). `QT_QPA_PLATFORM=xcb xvfb-run -a build/debug/tests/lilivy_ui_tests`
  runs them directly, with QtTest's full report; `--suite viewport` first
  runs one suite, and a test function named after it only that one. The
  application itself is `build/debug/src/app/lilivy`, and needs a real
  display (WSLg provides one on Windows 11).
- **`qt6-l10n-tools`** brings `lupdate`, which `scripts/check-translations.sh`
  runs. It only reads the source, so Ubuntu's own version serves; the build
  does not use it (ADR031).
- **The first configure builds OpenCASCADE and Qt from source**, which takes a long
  time (CI's measured figure is in ADR011). vcpkg keeps the result in its
  binary cache (`~/.cache/vcpkg/archives`), and the `debug` and `asan`
  presets share one install (`build/vcpkg_installed`), so it happens once
  per machine and per dependency change, not once per preset.
- GoogleTest is fetched by CMake at configure time, so the first configure
  needs network access.
- Optional: **ccache** (`sudo apt install ccache`). Where it is installed, the
  Linux builds compile through it (`cmake/CompilerCache.cmake`; a tree
  configured before takes it in at its next configure); without it they work
  the same. `-DLILIVY_CCACHE=OFF` leaves it out, and a
  `CMAKE_CXX_COMPILER_LAUNCHER` of your own wins over it.
- Optional, on Windows: Visual Studio 2022 for the `msvc-debug` preset
  (triplet `x64-windows`), with *Desktop development with C++* and its *C++
  CMake tools for Windows*. vcpkg is either a full clone with `VCPKG_ROOT`
  set as a user variable, or Visual Studio's own *vcpkg package manager*
  component, which sets `VCPKG_ROOT` inside Visual Studio and its Developer
  PowerShell (not in a plain console). Open the folder, pick `msvc-debug`,
  and run `lilivy.exe`: a `qt.conf` that the build writes beside each Qt
  executable points at vcpkg's Qt plugins for the configuration built
  (`cmake/QtRuntime.cmake`), so it starts from F5, a console or Explorer
  — in place, in the build tree: the path is absolute.

All C++ follows [docs/CODING_STANDARD.md](docs/CODING_STANDARD.md), the safe
subset this project is written in (the decision:
[ADR008](docs/architecture-decisions/adr008-safe-cpp-subset.md)).

## The workflow

**Nothing reaches `master` except a pull request, rebased onto `master` and
merged with GitHub's *Rebase and merge*.** No merge commits, on any branch;
no squash. Not a local merge, not a direct push, however small the change and
however solo the project.

```sh
scripts/install-hooks.sh --check          # once per checkout: are the guards on?
scripts/new-branch.sh wip/short-description   # fetches; branches from
                                          #  origin/master; refuses a dirty tree
                                          #  (§Starting the next unit of work)
# …hack, committing as you go, keeping every commit green (below)…
# …run the gates (§Gates)…
#
# Then: ASK whether to run /code-review (and at what level) — it is expensive
# and never auto-run (see below). If it runs, act on its findings, re-run the
# gates over the fixes, and review the fixes. It is a slash command,
# not a shell command, and is deliberately NOT in this block: pasting the
# block must never look like the review step completed.
git fetch origin && git rebase origin/master   # never merge master into the branch
git push -u origin wip/short-description       # --force-with-lease after a later rebase
gh pr create
# read the PR's full diff — every commit lands on master as written — then,
# with the branch on top of the current origin/master:
scripts/check-series.sh                   # every commit green on its own; refuses
                                          #  a branch that is not on top of the
                                          #  base (§The bisectability rule)
scripts/check-unpushed.sh wip/short-description   # --delete-branch deletes the
                                          #  LOCAL branch; anything committed
                                          #  onto it since would survive only
                                          #  in the reflog
gh pr merge --rebase --delete-branch
```

`scripts/new-branch.sh` branches from `origin/master` directly, which is what
makes this class of mistake unreachable rather than merely warned about.
Branching from a local `master` that is **ahead of `origin/master`** folds its
commits into your PR's range, so your PR ends up containing another track's
work under your title. Branching
from the branch you *just pushed*, which is where `gh pr create` leaves you,
does the same and then loses the commits when that PR merges with
`--delete-branch`. See §Starting the next unit of work.

- **One branch, one coherent change.** If it grows two tracks, it is two PRs.
  This is the precondition for everything else on this page: a branch holding
  two unrelated changes produces mainline history mislabelled for one of them.
- **Branch naming:** `wip/short-description` or `wip/yournick/short-description`,
  lower-case, using digits and `. _ -`. The `wip/` prefix says the branch's
  history may still be rewritten — which it will be, when you rebase it.
- **Multi-phase work ships a PR per phase.**
- **Delete the branch at merge** (`--delete-branch`), and `git fetch --prune`
  locally.

**`/code-review` is expensive and never auto-run — before you push, and again
after any commit that answers review findings, ask the user whether to run
`/code-review` (and at what level) or continue without it.** The gate list
proves the tree builds, tests, formats and stays inside the invariants. It
cannot read a claim in a doc comment and notice it is false, spot a cache key
that collides, or see that a test asserts the opposite of its name — and every
one of those passes a fully green gate run. The review is the only check aimed
at *meaning* rather than mechanics, so it belongs where the mechanics end:
after the last commit, before the branch leaves the machine.

The order is **gates → review → fix → gates *and* review again → push**. The
second gate run is not belt-and-braces: the fixes are commits that no scripted
check has seen, and on a checkout whose hooks are off (they start off and
silent — §Local hooks) nothing else will look at them before the merge lands.
Reviewing after the push still helps, but it has already lost the property the
rule is for — that nothing leaves the machine unexamined.

**Which level.** When asked, recommend `high` for engine, codec, writer,
allocation or invariant changes and `medium` for docs, GUI wiring and i18n.

**How many rounds, and by whom.** When a review ran, one pass over the fixes
is the expectation — asked for like the first, never auto-run — and it is a
*different* reviewer: `Agent(subagent_type: "code-reviewer")` (Opus, and
observable), not another `/code-review`. The same reviewer re-run finds
defects in the previous round's fixes indefinitely (11→7→8→4→4→5 findings on
one branch); a different one breaks the cycle. After that it is judgement, not
iteration: these reviews do **not** converge to zero findings, so a branch
held until a clean pass is a branch that never ships. Land what is a defect,
file the rest as `tech-debt` issues, and push — stop when what remains is
cosmetic. The rule buys a deliberate second look, not an empty queue.

Two habits make it worth the minutes:

- **Re-review after fixing.** The fixes are new code, written fast, under the
  impression the hard part is over. A follow-up pass on them is where the second
  round of defects lives.
- **Findings about claims are findings.** A wrong sentence in a performance
  record or a doc comment is not cosmetic: those documents are read later as
  evidence and re-measured against. Fix them in the same breath as a logic
  defect.

### Linear history: why rebase, not merge

`master` has a **linear history**: no merge commits and no squashing. Pull
requests are landed with GitHub's *Rebase and merge*, so every commit you
wrote becomes a commit on `master`, as written. That is why each one has to
build and pass on its own, and why you rebase rather than merge. The payoff is
a history that reads as a sequence of small, reviewable steps, reverts that
touch exactly one idea, and `git bisect` runs that stop on the commit that
actually caused a problem (the decision and the alternatives it rejected:
[ADR002](docs/architecture-decisions/adr002-linear-history.md)).

Two consequences worth knowing. GitHub's rebase-merge always writes new
commits with new hashes: when you refer to a commit, use its hash **on
`master`**, not the one from your branch. And a rebase-merge replays your
commits onto `master`'s *current* tip, so the trees that land are the trees
you built only if the branch was on top of that tip when you checked it —
which is why `scripts/check-series.sh` refuses a branch that is not, and why
the merge follows the check at once.

### The bisectability rule

**Every commit that reaches `master` must build and pass the test suite** —
not just the tip of the branch.

This is the one rule worth being pedantic about, because it is the only one
that cannot be retrofitted. Formatting can be fixed later, a bad commit message
can be lived with, an unsigned tag can be re-cut — but a commit that never
built is permanently useless to `git bisect`, and you find out at the worst
possible moment. Every merge here is a rebase-merge, so the branch's own
commits become mainline commits: the rule has teeth on every PR, not only the
large ones.

Four habits make it cost almost nothing while you are still on the branch:

- **Commit `fixup!`, not "fix the thing I broke two commits ago".**
  `git commit --fixup=<sha>`, then `git rebase -i --autosquash origin/master`
  folds the repairs into the commits they belong to. A commit whose message
  must change too is `git commit --fixup=amend:<sha>`.
- **The series only moves forward.** No commit in a PR undoes, reworks or
  repairs an earlier commit of the same PR. When a design changes mid-branch,
  fold the change into the commits that added the old version, or rebuild the
  series from the final tree — never stack "remove X" on top of "add X".
- **Refactor and behaviour never share a commit.** A commit that moves code
  *and* changes what it does is unreviewable and unbisectable at once; it is the
  single most common way a series stops being green.
- **Order the series like a kernel patch series:** prerequisites first, the
  behaviour change in the middle, **tests and docs with the change that needs
  them** — never a trailing "add tests" commit, which leaves every commit before
  it green only because nothing was checking.

`scripts/check-series.sh` fetches `origin/master`, refuses a branch that is
not on top of it or that holds a merge commit, and then builds and tests every
commit on the branch in a throwaway worktree (`--quick` = build only). Run it
before every merge, so the greenness is a checked fact rather than an
intention. CI can *observe* this rule but cannot cheaply *enforce* it — a PR
run tests the tip, and walking every commit on a hosted runner costs
N × build+test (§Enforcement) — so it stays with the author.

### Gate optimizations (for iterative work)

A per-commit walk costs N × build+test, and the rule is only kept if the walk
stays affordable. `scripts/check-series.sh` has four levers, cheapest first,
each safe for a stated reason (its header has the reasoning):

- **Docs-only commits are not built.** A commit that changes no build input
  hands the toolchain the same tree as its parent, so it inherits the parent's
  verdict; `--all` builds them anyway. The path list is the script's
  `no_build_inputs` — check it against *this* tree before trusting it (a test
  that reads a docs/ file makes that path a build input).
- **`AFFECTED_ONLY=1`** is a hook for later: it would narrow each built
  commit's tests to what it changed, through a `scripts/affected-tests.sh`
  lister and a `test_one` that honours the list. Neither exists yet, so the
  variable falls back to the whole suite. CTest's whole suite is cheap at this
  size; write both when it stops being so.
- **`--quick`** drops the tests — a first pass, not a verdict.
- **ccache**, where it is installed (§Prerequisites), keeps what a walk
  compiled. Every walk starts in a new, empty worktree, so without it the
  first commit is compiled from nothing each time, and again after every
  rebase or review fix; with it, a later walk compiles only what no earlier
  one did, and the few tests that are given a path into the checkout.
  Linking and running the tests are never cached.

`FAIL_FAST=1` is the other variable the hooks honour: a hook that
collects every gate's result before reporting stops at the first failure
instead, which is what you want while fixing one thing and re-pushing. The
shipped hook already stops at the first failure.

## Landing a pull request

With the branch rebased onto the current `origin/master`:

```sh
scripts/check-series.sh              # every commit builds and passes tests
scripts/check-unpushed.sh <branch>   # nothing committed since the PR opened
gh pr merge --rebase --delete-branch
```

Rebase, check, merge, in one sitting. If `master` moves before the merge,
rebase and run the check again: the rebased commits are new objects nothing
has built. Commits must be small and atomic — one logical idea per commit — so
that `git bisect` finds high-resolution answers, code review reads as a series
of reviewable steps, and reverts are surgical. Small, atomic commits also keep
the context needed to reason about one change small, for a reader, a reviewer
or an assistant session alike.

**If a branch holds two separable changes the answer is still two PRs**, never
"merge it to keep the history" — a PR carrying two tracks produces mainline
history that is mislabelled for one of them.

The forge holds the rule as well as this page — a rule the forge still offers
a button against is a rule waiting to be broken: `allow_rebase_merge` **on**,
`allow_merge_commit` **off**, `allow_squash_merge` **off**,
delete-branch-on-merge **on**. One call sets all four:

```sh
gh api -X PATCH repos/G-Lore/lilivy-jewelry-studio \
  -F allow_rebase_merge=true -F allow_merge_commit=false \
  -F allow_squash_merge=false -F delete_branch_on_merge=true
```

`master` also has a ruleset, with no bypass for anyone, the maintainer
included: no deletion, no force-push, *require linear history*, *require a
pull request* with rebase as the only merge method, and three required status
checks that must pass on a branch up to date with `master` — `commits and
hooks` (`hygiene.yml`), `gates` and `msvc` (`ci.yml`). Both workflows run on
every pull request, doc-only ones included: a workflow skipped by
`paths-ignore` never reports, and a required check that never reports leaves
the pull request unmergeable. A ruleset is a repository setting, not a file,
so nothing in the checkout proves it; read back the rules in force on
`master`, with their parameters, with:

```sh
gh api repos/G-Lore/lilivy-jewelry-studio/rules/branches/master
```

- **Never merge into your local `master`, or into any branch.** Not
  `git merge`, not a divergent `git pull`. A merge into `master` strands
  commits `origin` has never seen; the next branch you cut carries them, and
  its PR range silently contains work from another track. A merge into a topic
  branch cannot be rebase-merged without being flattened. `pre-merge-commit`
  refuses both; a `--ff-only` merge is still a merge into `master`, and it is
  the one form **no hook catches**: it creates no commit, so nothing fires, and
  `git status -sb` showing `[ahead 1]` is the only signal. `install-hooks.sh`
  sets `pull.ff only` to turn the divergent case into an error at `git pull`.
- **Never push to `master` directly.** `.githooks/pre-push` refuses it, and
  refuses any merge commit in what you push.
- **Judge a branch by the forge, never by `git branch --merged`.** The flag
  answers **ancestry, not whether a PR was accepted**, and a rebase-merged
  branch is never an ancestor of `master` — its commits landed under new
  hashes — so every landed branch looks unmerged forever. Ask the forge —
  `gh pr list --state merged --limit 100 --json headRefName --jq '.[].headRefName'`
  — and use `git diff master <branch>` for content (empty = already on
  `master`). Deleting the **head** branch of an open PR closes it;
  deleting a **base** branch auto-closes dependents unrecoverably. Do not delete
  an unmerged branch without asking: "nobody remembers what it holds" is a
  reason to look, not to remove.
- **Cite the PR number, and the commit hash on `master` when the exact change
  matters.** Both are stable once the PR has merged: the PR is the
  human-readable unit of work, the hash the exact change inside it. A hash
  from a branch is not — the rebase-merge rewrites every one of them — so cite
  a commit only after the merge, and by its mainline hash.

## Starting the next unit of work

**`scripts/new-branch.sh wip/short-description`.** It fetches and branches
from `origin/master`, refuses a dirty tree, and refuses a name that is not in
the GNOME shape.

Use it rather than doing it by hand. "Branch from an up-to-date `master`" was
already written down — in §The workflow and HOUSE-RULES §1, both saying to check
`git status -sb` first — and was still broken three times in one session in the
repo this came from, because the wrong base is **what you get by doing nothing**
after `gh pr create`: you are left standing on the branch you just pushed, and
the next edit lands there. Twice that meant work stacked on a branch whose PR
was about to be merged with `--delete-branch`; one needed a reflog rescue. A
rule cannot beat a default, so the script changes the default.

It also keeps local `master` current. `scripts/check-series.sh` fetches and
uses `origin/master` itself, but any range gate that takes `master..HEAD` — one
run by hand, or by a pre-push hook — would otherwise include commits that
already landed. A post-rebase series check once reported "All 8 commits green"
for a 6-commit branch that way, and it was read past.

**Before `gh pr merge --delete-branch`, run `scripts/check-unpushed.sh
<branch>`.** The merge deletes the *local* branch too, so anything committed
onto it after the PR was opened becomes unreachable — the ref is gone, nothing
else points at the commits, and `git rebase --onto origin/master <base>
<deleted-branch>` dies on `fatal: no such branch/commit`. The reflog keeps them
for a while, which makes this recoverable *if noticed*, and nothing announces
it. The script announces it.

## Stacked PRs — avoid them; merge them carefully when unavoidable

**Default: don't stack.** Branch from `master`, merge, branch again. Stack only
when later work genuinely cannot wait for the earlier PR to merge.

**What makes a stack fragile.** The bottom PR's commits land on `master` under
new hashes, so every branch above still carries the originals, and the forge
sees "both sides" editing the same lines until the branch above is rebased.
And **deleting a PR's base branch auto-closes the PR, unrecoverably.**

The safe procedure, bottom-up, one PR at a time:

1. Record every branch's tip: `git rev-parse <branch>` for the whole stack —
   a note to recover from if a step goes wrong.
2. Retarget the **next** PR to `master` *before* the merge deletes its base:
   `gh pr edit <next> --base master`. (A PR closed by base deletion cannot be
   reopened.)
3. Merge the bottom PR: `gh pr merge --rebase --delete-branch`, after
   `scripts/check-series.sh` on it.
4. Rebase the next branch onto the new `master`, dropping the bottom's commits,
   which are now on `master` under other hashes:
   `git fetch origin && git rebase --onto origin/master <recorded bottom tip>
   <next>`, then `git push --force-with-lease`.
5. Wait for `gh pr view <next> --json mergeable` to report `MERGEABLE`; the
   value is **stale for a few seconds** after a merge or push, so poll rather
   than trusting the first read. Run `scripts/check-series.sh` on the rebased
   branch: its commits are new objects nothing has built.
6. Repeat 2–5 up the stack.

A **CONFLICTING PR gets no workflow runs at all** — pushes are silently ignored
and `gh pr checks` says "no checks reported". If a PR mysteriously has no CI,
check `mergeable` first.

## Commit messages

We follow the
[GNOME commit message guidelines](https://handbook.gnome.org/development/commit-messages.html)
(the decision and the alternative it rejected:
[ADR003](docs/architecture-decisions/adr003-gnome-commit-messages.md)):

```
core: Reject ring sizes outside the US scale

A negative size produced a negative inner diameter, which the sweep
that builds the shank accepted and turned into a self-intersecting
solid. Rejecting the size at construction keeps every UsRingSize
valid, so nothing downstream has to check it again.

Closes: #12
```

- **Subject line:** `component: Summary`.
  - The component tag is optional and a single word naming the part of the
    project the commit touches: a module under `src/` (`core` today;
    `geometry`, `ui` and `render` as they land), or `docs`, `build`, `ci`,
    `lint`, `hooks`, `scripts`.
  - The summary is in the imperative ("Add", not "Added"), **starts with a
    capital letter** (or with an identifier written as it appears in code,
    ``core: `inner_diameter()` uses the US scale``), has **no trailing
    period**, and stays within about **72 characters**.
- **A blank second line**, always.
- **Body:** plain prose wrapped at 75 columns, explaining *why* the change is
  needed — the diff already shows *how*. Name any invariant the change
  touches, and record the counterfactual when there was a real alternative:
  "a default would have silently shipped `OK`" is worth more in five years
  than three paragraphs describing the code. If the commit fixes a bug
  introduced by an earlier commit, name it in the body as
  `64aee44 ("core: Cache gem outlines")`, using the hash on `master`, so
  `git log --grep` still answers "what did this commit go on to break?".
- **Issue references** go in the last paragraph, one per line:
  - `Closes: #12` or `Fixes: #12` closes the issue when the commit reaches
    `master` — put it on the commit that actually completes the work;
  - `Issue: #12` refers to an issue without closing it, as each commit of a
    series toward one issue does.

  The value is `#12`, `owner/repo#12` or a full URL.
- **`Assisted-by:`** discloses an AI tool that helped write the commit — the
  tool, then the exact model in parentheses, one line per tool, in the same
  last paragraph as the issue trailers (§Use of AI tools):

  ```
  Assisted-by: Claude Code (claude-opus-5-5)
  ```

  No other trailer carries meaning here; the hook warns about an unknown one
  rather than refusing it, since a new trailer is a change to this page, not a
  typo.
- **A commit is authored by whoever committed it.** No `Co-Authored-By:` naming
  an assistant, model or tool, in any casing or spelling; no "Generated with …"
  footer, badge or link — not in commit messages, amendments, PR titles, PR
  descriptions or issue comments. This holds for text written through `gh` or
  any other client, and if a tool would add such a line, replace it with the
  `Assisted-by:` trailer. A tool cannot hold copyright, sign off on the
  licence or answer for a defect, so naming it as an author misstates who is
  responsible. Checked by the `commit-msg` hook and by CI.

## Use of AI tools

AI assistants (Claude Code, Codex, Antigravity, Copilot and the like) may be
used to write code, tests and documentation here, under three rules
(the decision: [ADR009](docs/architecture-decisions/adr009-ai-assistance-disclosure.md)):

1. **You are the author, and you are accountable.** Commit only what you have
   read, understood and can defend in review: the same gates, the same review
   and the same standard apply whoever — or whatever — typed it. "The model
   wrote it" is never an answer to a review comment.
2. **Disclose it, every time.** A commit that an AI tool helped write ends
   with an `Assisted-by: <Tool> (<model>)` trailer naming the exact model.
   A pull request with any such commit fills in its "AI assistance" section:
   which tools, and what they did (wrote the first draft, wrote the tests,
   reviewed, translated the docs).
3. **Never as an author.** No `Co-authored-by:` for a tool, and nothing
   generated may be committed that you could not have licensed yourself
   under GPL-3.0-or-later — if a tool reproduces recognisable third-party
   code, it does not go in.

Disclosure is not an apology and does not lower the bar: it tells reviewers
and users exactly how the code was made, which is what the free-software
community asks of AI-assisted projects.

More examples:

```
geometry: Convert OCCT exceptions to std::expected at the boundary
build: Pin GoogleTest to v1.17.0
Add a README
```

Git's own subjects (`Revert "…"`, `fixup! …`, `squash! …`, `amend! …`) are
accepted as they are; for a revert, add the reason to the body.

## Gates (must pass before merge)

Cheapest first, so a formatting slip fails in seconds. A local run is every
line, before every push. CI runs every line but Valgrind memcheck, in this
order (`.github/workflows/ci.yml`), on every pull request, on every push to
`master` and weekly; memcheck runs only locally (ADR023).

```sh
scripts/check-format.sh                          # clang-format, no rewrite
scripts/check-translations.sh                    # every text in every language
cmake --preset debug && cmake --build --preset debug   # GCC, -Werror
ctest --preset debug -j "$(nproc)"               # unit tests
scripts/memcheck.sh                              # Valgrind: local only
cmake --preset asan && cmake --build --preset asan     # Clang, ASan + UBSan
ctest --preset asan -j "$(nproc)"                # unit tests under sanitizers
scripts/lint.sh                                  # clang-tidy + cppcheck
```

Valgrind memcheck is the local list's line alone: CI does not run it, and no
required check stands for it (ADR023). It runs on the whole list before every
push, and again before the push of any commit that answers review findings;
the pull request says so, with its wall time. On the owner's WSL machine (24
threads, 31 GB) the whole run took 1,087 s with nothing beside it, 17 tests at
a time; the longest, a geometry shard, took 916 s, which no larger number
would shorten. A branch that has not run it is not ready to push, however
green CI is.

To reproduce or fix a memcheck failure, run the one failing CTest test,
with origins tracked; for the gumball's suite, say:
`VALGRIND_OPTS=--track-origins=yes scripts/memcheck.sh -R '^lilivy_ui_tests\.gumball$'`
(its log is `build/debug/Testing/Temporary/MemoryChecker.<n>.log`; a suite
split into shards has the shard in the name, `main_window\.2`, and a pattern
that matches no test is an error). The fix's regression test is shown red
and green under the same command.

The gate's options leave out `--track-origins=yes`, which doubles the run
and only says where an uninitialised value was created; `VALGRIND_OPTS`
adds it back, as above.

The ui tests open windows. Under CTest each test process on Linux starts a
virtual X display of its own, an Xvfb server ([`tests/ui/own_display.hpp`](tests/ui/own_display.hpp)):
they need a display even where there is no desktop (CI, a plain SSH
session), they should not open on the desktop where there is one (WSLg),
and tests run side by side must not share one, whose input focus and
pointer they would take from each other. Started by the test, the server is
a child Valgrind does not trace, so memcheck stays on the test itself.

`-j` runs the tests side by side; it matters most under Valgrind, which gives
each process one core, and is why each ui suite is a CTest test of its own
(`lilivy_ui_tests.<suite>`, the one executable run with `--suite <suite>`),
the longest suites several, their shards (`lilivy_ui_tests.<suite>.<i>`,
with `--shard <i>/<count>` after the suite), and each GoogleTest executable
several too (`lilivy_geometry_tests.<i>`, the executable with GoogleTest's
`GTEST_TOTAL_SHARDS` and `GTEST_SHARD_INDEX`; `-R lilivy_geometry_tests`
still runs them all). Memcheck's `-j` follows the memory, not the cores: a
process under Valgrind takes up to about 1.3 GB, so a machine with more cores
than memory for them runs out of memory at `-j "$(nproc)"`.
`scripts/memcheck.sh` counts how many the memory available when it starts has
room for; `MEMCHECK_JOBS=<n>` sets the number by hand.

Valgrind and the sanitizers are never combined in one build: they instrument
memory in incompatible ways, so Valgrind runs on the plain GCC `debug` build
and the sanitizers get their own `asan` build. OpenCASCADE from vcpkg
allocates with `calloc` and `free`, which Valgrind sees. The core and
geometry tests still run with `MMGT_OPT=0`, set as a CTest property, as a
guard: it matters only to a build that selects the kernel's `FLEXIBLE` memory
manager, whose pooling would hide its memory.

CI's `msvc` job adds the Windows half on `windows-2022`: the `msvc-debug`
preset with `-DLILIVY_SANITIZERS=address` (`/W4 /WX`), then its tests under
MSVC's AddressSanitizer. On a Windows machine with Visual Studio 2022 the same
two commands run from a developer prompt:

```sh
cmake --preset msvc-debug -DLILIVY_SANITIZERS=address && cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

Additionally, when the change warrants it:

```sh
# a change to render_scene.py, to the files it reads or to how Blender is run:
# the ui tests that run the real Blender, 5.3 or newer, which every other run
# skips (ADR028). No gate needs it; the pull request says how it went.
LILIVY_BLENDER=<full path of blender> ctest --preset debug -R 'render_(run|studio)' --verbose

scripts/check-series.sh          # the branch is on top of origin/master, holds
                                 #  no merge commit, and every commit builds
                                 #  and tests green — required before every
                                 #  merge, since every PR is rebase-merged and
                                 #  every commit becomes a mainline commit
                                 #  (--quick = build only, for a first pass)
```


The same shape of check covers the commits themselves: CI's hygiene workflow
runs `.githooks/commit-msg` over every commit of the PR and fails on any merge
commit in it, which the local hooks already refused at commit time and at
push time.

**The local run is a real part of the gate, not a rehearsal**, and for
Valgrind memcheck it is the whole of it. See §Enforcement for exactly how
much of it CI is currently carrying.

**After this list and before the push, ask the user whether to run
`/code-review` — it is never auto-run** (§The workflow). It is deliberately *not* called a gate: the gates are the scripted
checks above, which is what the `pre-push` hook runs and what it reports on.
Nothing automated can run the review, so nothing automated can report it as
done — that is the whole reason it needs a rule and a PR-checklist box instead
of a script. Everything above checks mechanics; the review is the only pass
aimed at meaning, and the defects it catches (a false claim in a doc comment, a
colliding cache key, a test asserting the opposite of its name) are invisible to
every script in this list by construction.

## Adding or translating a text

Every text of the interface is written in English in the source and has a
translation in each file of
[`src/ui/translations/`](src/ui/translations/) (ADR031). A change that adds
or rewords one brings its translations with it:

1. Write the text through `tr`, as a literal and as a whole sentence, with
   `%1` where a value goes. A count is two texts, "1 object" and "%1
   objects". A free function translates through a class with
   `Q_DECLARE_TR_FUNCTIONS`, and a table marks its texts with
   `QT_TRANSLATE_NOOP`.
   In `core`, `geometry` and `render`, which have no Qt, an error is a
   `core::Message` of a text marked with `core::marked("Message", "…")`; a
   name that goes into others as a value is a `core::phrase`. `ui` shows it
   with `translated`.
2. `scripts/check-translations.sh --update` adds it to every
   `lilivy_<key>.ts`, marked `type="unfinished"`.
3. Translate it there, by hand or in Qt Linguist, with the words of
   [the glossary](docs/translation-glossary.md), and take the mark away.
4. `scripts/check-translations.sh` passes, and so does the `language` suite.

`qt_<key>.ts` has the texts of Qt and KDDockWidgets that we show, and is
written by hand: `lupdate` must not be run on it. A new dialog or widget of
Qt's may show texts that are not there yet.

What is typed is never translated: the names of commands, of their arguments
and of their options.

**A new language** is one value of `ui::Language` with its key and title,
its two files, listed in `src/ui/CMakeLists.txt`, and its column in the
glossary. The `language` suite then checks its menus' letters, and
`language_fit` that its texts fit the window.

## Local hooks — install them

```sh
scripts/install-hooks.sh          # idempotent; sets core.hooksPath + pull.ff
scripts/install-hooks.sh --check  # report only; non-zero if a guard is off
```

Hooks live in tracked [`.githooks/`](.githooks/) and are enabled through
`core.hooksPath`, never by copying into `.git/hooks` — so a hook edit reaches
every checkout through a normal pull. But **git cannot enable them for you**:
`core.hooksPath` is per-checkout local config, so a fresh clone, or a machine
migration that did not carry `.git/config`, starts with every guard **off and
silent**.

- [`commit-msg`](.githooks/commit-msg) — the grammar above, the issue-trailer
  shapes, the `Assisted-by:` shape and the no-tool-as-author rule, checked at commit time so a bad message
  never exists. CI runs this same file over every commit of a PR.
- [`pre-merge-commit`](.githooks/pre-merge-commit) — **refuses a merge commit
  on any branch**. On `master` it is the mistake that puts one track's commits
  inside another track's PR; on a topic branch it is a commit that cannot be
  rebase-merged. `pre-push` fires too late for either: the damage is done
  locally, before anything is pushed.
- [`pre-commit`](.githooks/pre-commit) — refuses to **complete** a merge the
  hook above refused, and refuses a `--squash` merge, on any branch. It does
  nothing otherwise. Without it, git's own recovery hint ("use `git commit` to
  complete the merge") is a one-liner that performs the merge that was just
  blocked — `git commit` runs `pre-commit`, not `pre-merge-commit`.
- [`pre-push`](.githooks/pre-push) — refuses a direct push to `master` and any
  merge commit in the pushed range, then runs the scripted fast gates. It
  cannot run `/code-review`, so a green hook says the mechanics passed and
  says nothing about whether the branch was reviewed — which is an explicit
  ask, not an automatic step (§The workflow).
- [`post-checkout`](.githooks/post-checkout) / [`post-commit`](.githooks/post-commit)
  / [`post-merge`](.githooks/post-merge), and the head of `pre-push` — **chain
  git-lfs.** `core.hooksPath` shadows `.git/hooks`, where `git lfs install`
  puts its hooks; without these, opting in would silently stop LFS smudging
  pointers into real files. Nothing errors — the files are just wrong. Harmless
  in a repo that does not use LFS, so keep them.

Bypass any of them once with `SKIP_HOOKS=1`.

**What the hooks do and do not cover.** `git merge --squash` creates no merge
commit, so `pre-merge-commit` never sees it, and writes no `MERGE_HEAD` — yet it
stages another branch's work for an ordinary commit, which is strictly worse
than a fast-forward. `pre-commit` catches it on the `SQUASH_MSG` git leaves for
the duration. **`git merge --ff-only master` is caught by nothing**: it creates
no commit and pushes nothing, so it reaches no hook and is invisible until
someone pushes. That is why the rule is "rebase, never merge" rather than "the
hooks will stop you".

**A hook that is not executable is not a hook.** Git skips it and prints a hint
to stderr that nobody reads, so the guard stops existing without ever failing:
a hook committed `100644` is inert from the day it lands. A working-tree
`chmod +x` changes **nothing in the commit**; the mode must be staged:

```sh
git update-index --chmod=+x .githooks/* scripts/*.sh
git ls-files -s .githooks scripts | awk '$1 != 100755 {print "NOT EXECUTABLE:", $4}'
```

**A changed hook is tested.** [`scripts/test-hooks.sh`](scripts/test-hooks.sh)
runs `commit-msg` and `pre-push` on messages and pushes whose verdict is
known, in a temporary directory. Run it after changing either, and add the
case that made the change necessary; CI's hygiene workflow runs it on every
pull request, and shellcheck 0.11.0 over every hook and script.

CI's hygiene workflow refuses any file under `.githooks/` or matching
`scripts/*.sh` that is not committed `100755`, and `install-hooks.sh --check`
verifies the bit as well as the path.

## Enforcement

A rule that lives only in a document is a suggestion. Each belongs at the
cheapest layer that can actually hold it:

| Layer | Holds | Notes |
|---|---|---|
| **`commit-msg` hook** | Grammar, subject length, trailer shapes, AI disclosure shape, no tool as author | Instant. A wrong message is caught before it exists. |
| **`pre-merge-commit` + `pre-commit` hooks** | No merge commit on any branch, no `git commit` completing one, and no `--squash` merge | The pair is needed: git's own recovery hint after a refused merge ("use `git commit` to complete the merge") runs `pre-commit`, not `pre-merge-commit`. `--squash` reaches only the second, via `SQUASH_MSG`. Neither sees `--ff-only`. |
| **`pre-push` hook** | No direct push to `master`; no merge commit in the pushed range; format | Seconds only. A hook that costs minutes gets bypassed into irrelevance — the slow gates are the gate list's, run by hand (§Gates), and CI's. |
| **`new-branch.sh` / `check-unpushed.sh` / `check-series.sh`** | The right base for a branch; nothing lost to `--delete-branch`; the branch on top of `origin/master` with every commit green | Scripts, because a rule cannot beat a default. Each closes a failure that is silent at the moment it happens. |
| **`/code-review`** | Meaning: false claims, colliding keys, tests asserting their own inverse | Not a gate and cannot be one — nothing automated can run it; it is never auto-run. The assistant asks the user whether to run it, and the PR-checklist box records the answer. |
| **CI** | `hygiene.yml` on every PR and push: the commit grammar over the range, no merge commits, the hooks' own tests, shellcheck, hook/script executability. `ci.yml`: the gate list but Valgrind memcheck, on Linux and MSVC (tag signatures from the first release on) | The backstop, not the primary loop. Memcheck has none: it runs only in the local list (ADR023). |
| **Ruleset on `master`** | Require a PR with rebase as the only method, require linear history, require `commits and hooks`, `gates` and `msvc` up to date, block force-push and deletion; no bypass | The only layer that holds when someone is in a hurry. Hooks are bypassable and local; this is neither. |
| **The author** | Bisectability, "one branch one change", why-not-what bodies | Genuinely cannot be automated — which is why everything automatable should be automated. Attention is the scarce resource. |

**A layer that cannot be had is written down rather than implied**: a GitHub
issue labelled `tech-debt` names what the gap costs and the trigger that
closes it. CI is not such a layer: the repository is public, hosted runners
cost nothing, and `ci.yml` runs the gate list on every pull request, every
push to `master` and once a week. If a budget ever returns, cut *when* CI
runs and *how many runners* it spins up before you cut *which gates* it runs.
Valgrind memcheck is the one line CI leaves out, by decision rather than for
a budget (ADR023): it runs only locally, and only its leak check has a stand-in
in CI, LeakSanitizer in the `asan` tests.

**The forge refuses; the hooks refuse earlier.** The ruleset turns away a
direct push, a force-push and a pull request that is not rebased or not
green, whoever sends it. The hooks still matter, because they fail on your
machine in seconds rather than on the forge: `pre-push` for a direct push and
a pushed merge commit, `pre-merge-commit` and `pre-commit` for a local merge.
Nothing at all catches `git merge --ff-only` locally — it creates no commit
and pushes nothing — which is why the rule is "rebase, never merge" rather
than "the hooks will stop you". Install them once per checkout
(`scripts/install-hooks.sh`); a fresh clone starts with every guard off.

## Tags, releases and signing

Nothing outside this repository pins a tag here, so there is no tag-signing
ceremony and no `.github/allowed_signers` — decided, not forgotten. When a
release is first cut, this section gains the tag grammar and the signing
rules, and CI gains the tag-verification step.

## Where findings go

A session that finds a shortfall and does not fix it must leave a record, or the
finding is simply re-discovered later at somebody else's convenience.

| File | Answers |
|---|---|
| [docs/architecture-decisions/](docs/architecture-decisions/README.md) | *Why is it like this?* One record per decision, numbered and indexed, never rewritten — a reversal is a new record that supersedes the old. Written whenever a choice would surprise someone reading only the code. |
| [docs/PROGRESS.md](docs/PROGRESS.md) | *How far along is it?* The single status source — no other doc carries percentages, test counts or status dates. |
| [docs/ROADMAP.md](docs/ROADMAP.md) | *What are we building, in what order?* |
| [GitHub Issues](https://github.com/G-Lore/lilivy-jewelry-studio/issues) | *What is pending?* Bugs (`bug`), wanted features (`enhancement`) and knowingly accepted shortfalls (`tech-debt`, with the **trigger** that retires each). Closed in the change that resolves it. The only home for pending work (ADR004). |
| [docs/history/](docs/history/README.md) | *What happened in that session?* Point-in-time, never updated, indexed in a README. |
| [docs/lessons.md](docs/lessons.md) | *What bit us, and what transfers?* One entry per incident — Symptom / Root cause / Fix / Lesson — written in the general case. Distilled from history records; a lesson that becomes a standing rule is indexed in [docs/HOUSE-RULES.md](docs/HOUSE-RULES.md) and reasoned about here. |

The `tech-debt` line is ownership: **debt is what we could pay today and
chose not to.** Something never built is roadmap/progress, not debt; work
blocked on someone else is scope with the blocker named.
## Ending a session

**Every item still pending when a session ends is filed before it ends, as a
GitHub issue: a bug, technical debt, or anything else still wanted.** A
finding that lives only in a transcript or a closing summary is lost when the session closes: the next session starts from
`master` and the issue list, not from what the last one remembered.

*Pending* is anything the session surfaced and did not finish — a defect
noticed and not fixed, a review finding declined as cosmetic or out of scope,
a test or gate gap left open, a decision the owner still has to take, a
follow-up a brief deferred. A decision that was *taken* is not pending (it is
an [ADR](docs/architecture-decisions/README.md)), and work blocked on someone else is
scope, named in the status file with its blocker.

| The item is… | It is filed as | With |
|---|---|---|
| a **bug** — the product does something wrong | a GitHub issue labelled `bug` | what happens, why it is filed rather than fixed, a reproduction, and the decision it needs if there is one |
| **technical debt** — something we could pay today and chose not to | a GitHub issue labelled `tech-debt` | why it was accepted, and the trigger that retires it |
| **something else still wanted** that the roadmap does not already carry — a feature the session found missing, a follow-up that is neither a defect nor a shortcut | a GitHub issue labelled `enhancement` | what is wanted, and why it was left |

A decision the owner still has to take rides on the issue or entry of the
thing it decides, with the options laid out.

One home each: every pending item is one issue, and nothing is copied into
an in-tree file as well — two copies drift. Planned work already on the
roadmap or the status file is not re-filed as an issue: that file is its home.
What ties them together is the **session's record**: a `docs/history/` record
for a session substantial enough to have one, otherwise the body of the PR
that ends the session, under a "Left open" heading. Every deferred item there
ends in its issue number; an item without one is the
omission this rule exists to catch. A `history/` record is written once, so an
item that surfaces after it landed is cited in the next one.

**Verify before filing.** Read each item against the code on current `master`
first. A "noticed but not fixed" list handed back by a delegated agent is a
claim, not a finding, and an unverified one can travel into a track log and a
PR body before anyone notices it is false. Filing is the last point at which a
wrong claim is cheap to catch.

The record lands through the normal PR, in the session that surfaced the
items; issues are filed before the session's last message. Convention,
not a gate: a script can see that a "Left open" line cites a number, not that
the session listed everything it left behind.

## Changelog

[CHANGELOG.md](CHANGELOG.md) follows
[Keep a Changelog](https://keepachangelog.com): every PR with a **user-visible**
effect (feature, fix, behaviour change, string change) adds a line under
`[Unreleased]` **in the same PR**. Internal-only refactors and docs do not need
one. Write for the user, not the diff: a bold lede sentence saying what is
different for them, then a short paragraph on why it matters or what it
replaces. Name the surface (menu path, flag, endpoint) so it can be found.

## Timeless code

Comments and identifiers describe the **current design and its constraints** —
never project milestones, arrival dates or development narrative. "Added in
v0.2", "since Revision 6", "extracted in M2.2" all rot the moment they land; say
*what the code is*, not *when it came*. The sanctioned exception is an explicit
pointer to a decision record — "the history is linear (ADR002)" — where the
number is the lookup key. History belongs in git and in the docs above.

## Writing a test that can actually fail

Four habits, each of which catches a defect that a review would otherwise
have to find by reading — or would miss.

- **Fail-first, from a committed state.** Before believing a new test, break the
  code it covers and watch it go red. Twice in one session a test asserted the
  *opposite* of its own name and passed: one asserted a value was too small to
  be cached while using a fixture the cache was in fact taking, and a thrash
  test stacked its inputs so the access pattern was a sequential scan rather
  than the cycle that thrashes. Both were found this way and neither by reading.

  **Commit before you break something** — the commit is the safeguard, not the
  restore command. `git checkout <path>` and plain `git restore <path>` both
  take the file from the *index*, so both silently discard uncommitted work in
  that same file; that is how a real fix was lost mid-break-test. Once the work
  is committed either command is exact. If you must break an uncommitted file,
  copy it aside first (`cp x /tmp/x.bak`) and copy it back.

- **Assert that the mechanism ran.** A test proving an optimization is
  *equivalent* proves nothing if the optimization never executed. A whole
  cache-equivalence sweep passed against a cache the code path never reached;
  one `assert!(cache.builds() > 0)` fails that instantly. Whenever the thing
  under test is a cache, a fast path or a skip, count its activations and assert
  the count. A weaker assertion — "the cache is still `Some`" — passed with the
  optimization entirely disabled.

- **A cache needs a collision test.** For any key derived from a value, assert
  that two *different* inputs get two different entries. A key that narrowed an
  `f64` to 32 bits shipped: every round-millimetre crop hashed to the same
  thing, so one item was composited with another's pixels — a wrong output, and
  only when the cache was warm.

- **Every bug fix ships with a regression test shown to fail on the pre-fix
  code.** Fail-first above covers a new test; this makes the proof a condition
  of the fix itself. Set the fix aside (`git stash`, or `cp` the file), run the
  new test and watch it go red, restore the fix, run it green — and say so in
  the handback, in those words. The implementer proves it; a reviewer only
  checks the claim. The reason it is a separate rule: review passes over fixes
  that had no such proof kept finding the same class of defect, round after
  round, because a fix whose test cannot fail is a fix nobody has seen work.

## Definition of done

- The gates pass locally, Valgrind memcheck included, in the order §Gates
  lists them, and CI's `gates` and `msvc` jobs are green.
- The branch is on top of `origin/master`, holds no merge commit, and every
  commit builds and passes the tests on its own (`scripts/check-series.sh`).
- Tests and docs land **with** the change, not after it; a bug fix carries a
  regression test shown red on the pre-fix code (§Writing a test that can
  actually fail).
- A user-visible effect has its `[Unreleased]` changelog line in the same PR.
- Anything found and knowingly not fixed has a GitHub issue labelled
  `tech-debt` with a trigger, filed in the same session — and nothing else
  pending is left unfiled: a bug is an issue labelled `bug`, anything still
  wanted an issue labelled `enhancement`, and the session's record cites
  every number (§Ending a
  session).
- A decision that would surprise someone reading only the code has an ADR in
  [docs/architecture-decisions/](docs/architecture-decisions/README.md).
