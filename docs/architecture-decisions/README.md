# Architecture Decision Records

The substantial decisions that shape Lilivy Jewelry Studio live here, one short
record each: the context, what was decided, and what follows from it. They
answer "why is it like this?" for anyone reading the code later.

| ADR | Title | Status |
|---|---|---|
| [ADR001](adr001-record-architecture-decisions.md) | Record architecture decisions | Accepted |
| [ADR002](adr002-linear-history.md) | Linear history with rebase-merge | Accepted |
| [ADR003](adr003-gnome-commit-messages.md) | GNOME-style commit messages | Accepted |
| [ADR004](adr004-pending-work-lives-in-github-issues.md) | Pending work lives only in GitHub Issues | Accepted |
| [ADR005](adr005-sub-agent-model-families.md) | Sub-agent tiers are model families, chosen by the named agent | Accepted |
| [ADR006](adr006-plan-drafts-stay-out-of-the-repository.md) | Plan drafts stay out of the repository | Accepted |
| [ADR007](adr007-ground-up-app-on-opencascade.md) | A ground-up application on OpenCASCADE, not a FreeCAD workbench (amended by ADR028: Blender renders, not LuxCoreRender) | Accepted |
| [ADR008](adr008-safe-cpp-subset.md) | A safe C++ subset, checked by tools, instead of Rust | Accepted |
| [ADR009](adr009-ai-assistance-disclosure.md) | AI assistance is disclosed with `Assisted-by:`, never credited as authorship | Accepted |
| [ADR010](adr010-cmake-build-system.md) | CMake as the build system, not Meson | Accepted |
| [ADR011](adr011-dependencies-through-vcpkg.md) | Third-party libraries come from vcpkg in manifest mode | Accepted |
| [ADR012](adr012-viewport-draws-meshes.md) | The viewport draws meshes with its own OpenGL, not OpenCASCADE's AIS | Accepted |
| [ADR013](adr013-direct-modeling-without-feature-history.md) | Direct modeling without feature history | Accepted |
| [ADR014](adr014-modeling-tolerances-and-deflection-floor.md) | Modeling tolerances and the display deflection floor: one micrometre, rejected below | Accepted |
| [ADR015](adr015-ubsan-alignment-suppressed-in-opencascade-headers.md) | UBSan's alignment check is suppressed in OpenCASCADE's headers (amended for #111: and in one `std::min` its mesher reaches) | Accepted |
| [ADR016](adr016-interchange-representation.md) | Interchange: STEP through XCAF with names, layers and colours; STL imported as a polyhedral B-rep (amended by ADR027: built without sewing when it closes) | Accepted |
| [ADR017](adr017-own-svg-icons-through-qt-svg.md) | Icons are our own SVG set, rendered and tinted through Qt Svg (amended by ADR029: by an icon engine, as they are painted) | Accepted |
| [ADR018](adr018-themed-shell-from-one-token-table.md) | The shell is themed with Fusion, a palette and a style sheet built from one token table; dark only (amended by ADR029: five themes) | Accepted |
| [ADR019](adr019-one-command-table-buttons-run-by-name.md) | One command table drives the ribbon and Quick Commands; a button runs its command by name through the command line (amended by ADR033: or opens its form, which runs the line it composes) | Accepted |
| [ADR020](adr020-valgrind-memcheck-runs-in-ci.md) | Valgrind memcheck is a required CI gate, and leaves the local gate list | Superseded by [ADR023](adr023-valgrind-memcheck-runs-locally-only.md) |
| [ADR021](adr021-native-document-format.md) | The native document format: one `.lilivy` file, a JSON manifest read through SAX, shapes in OpenCASCADE's binary B-rep | Accepted |
| [ADR022](adr022-gems-are-b-rep-solids-with-metadata.md) | Gems are B-rep solids carrying their gem as a role, made only from it | Accepted |
| [ADR023](adr023-valgrind-memcheck-runs-locally-only.md) | Valgrind memcheck runs in the local gate list, not in CI (amended for #198: as many tests at a time as the memory takes) | Accepted |
| [ADR024](adr024-long-geometry-runs-on-one-worker-on-isolated-shapes.md) | Long geometry runs on one worker, on isolated shapes; `geometry` gives an interrupt and a deep copy, and starts no thread | Accepted |
| [ADR025](adr025-settings-are-bodies-made-from-a-gem-at-command-time.md) | Settings are plain bodies made from a gem when the command runs, on a Settings layer, with no role and no link | Accepted |
| [ADR026](adr026-opennurbs-through-an-overlay-port.md) | openNURBS comes through an overlay vcpkg port, static, and stays in `geometry`; a `.3dm` file is untrusted input | Accepted |
| [ADR027](adr027-mesh-repair-with-manifold.md) | An imported mesh is welded, checked and united with Manifold, and built without sewing; sewn only where it does not close (amended: overlapping parts united for printing, on request) | Accepted |
| [ADR028](adr028-blender-as-a-separate-program.md) | Renders are made by Blender 5.3 or newer, run as a separate program with one fixed script; nothing of it is linked | Accepted |
| [ADR029](adr029-five-themes-switched-live.md) | Five themes, one token table each, switched live; the icons and the docks' borders are drawn by us | Accepted |
| [ADR030](adr030-our-own-window-frame.md) | On Windows the main window draws its own frame; the system keeps the borders and the behaviour (amended: on Linux too, frameless; the frames Windows draws take the theme) | Accepted |
| [ADR031](adr031-translations-read-from-ts-files.md) | Translations are Qt Linguist's `.ts` files, read by our own translator; numbers and typed commands stay the same in every language (amended: the errors of `core`, `geometry` and `render` too, as `core::Message`) | Accepted |
| [ADR033](adr033-a-button-opens-a-form-that-composes-the-typed-line.md) | A button whose command takes values opens a form, which composes the line a person would type (amends what ADR019 says a button does) | Accepted |
| [ADR034](adr034-booleans-work-on-slices-of-round-faces.md) | Booleans work on slices of round faces, joined back after; seats and beads are checked, not taken on the kernel's word | Accepted |

## When to write one

Write an ADR when a decision would surprise someone reading only the code, is
hard to reverse, or settles a debate that would otherwise come back. Small,
local choices belong in a code comment or the commit message instead.

## Creating an ADR

1. Copy [`adr000-template.md`](adr000-template.md) to
   `adr000-my-decision.md` (a short, descriptive name; leave the number at 000).
2. Fill it in and open a pull request. Discussion happens on the PR.
3. Before merging, give it the next free number, rename the file to match,
   and add it to the table above.

## Changing a decision

Records are not rewritten or deleted. A new decision that replaces an old one
gets its own ADR; the old one's status becomes "Superseded by
[ADRxxx](…)", linking to the new record. An edit that keeps the decision's
spirit — a renamed term, a typo, a stale file name — may be made in place.

## Citing a record

Say what the record decided in words, then name it in parentheses: "every
commit on `master` builds on its own (ADR002)". A bare "see ADR002" sends the
reader away to look it up; the sentence should stand without the number.
