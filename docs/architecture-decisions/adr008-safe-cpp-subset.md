# ADR008: A safe C++ subset, checked by tools, instead of Rust

- Status: Accepted
- Date: 2026-12-05

## Context

The project wants Rust's discipline — explicit ownership, no invalid states,
errors as values, no obvious memory bugs. The first plan was a Rust core with
a thin C++ layer around OpenCASCADE and Qt. Every library the application
needs (OpenCASCADE, Qt, KDDockWidgets, Manifold, openNURBS, OpenSubdiv,
LuxCoreRender) is C or C++, so a Rust core means three languages, a binding
layer to maintain for each library, and two build systems joined together.

Safety-critical C++ shows the other route: restrict the language to a subset
and check the subset mechanically. The JSF AV C++ rules (F-35 program) are the
classic example; MISRA C++:2023, AUTOSAR C++14 and the C++ Core Guidelines are
its modern successors.

## Decision

We will write the whole application in **C++23 restricted to a safe subset**,
defined in [docs/CODING_STANDARD.md](../CODING_STANDARD.md), and check it on
every change with:

- the strict warning set as errors on GCC, Clang and MSVC;
- **clang-tidy** (Core Guidelines, CERT, bugprone, HIC++ and related checks,
  all as errors) and **cppcheck**;
- the unit tests under **Valgrind memcheck** and under
  **AddressSanitizer + UndefinedBehaviorSanitizer**.

C++23 rather than C++20, for `std::expected`. We rejected the Rust core
because a binding layer per C++ library costs more than the safety it buys
when nearly all the code that touches memory is calling those libraries.

## Consequences

- One language and one build system (CMake). Libraries are called directly.
- Safety depends on the tools catching what the compiler allows. The rules no
  tool can check are marked as convention in the coding standard, and review
  covers them.
- Valgrind runs only on Linux and macOS, so the reference platform is
  Ubuntu 24.04 (WSL2 on Windows), and CI runs there.
- Clang must be 19 or newer: older Clang cannot use libstdc++'s
  `std::expected`.
