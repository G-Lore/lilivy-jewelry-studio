# ADR010: CMake as the build system, not Meson

- Status: Accepted
- Date: 2026-12-05

## Context

The project needs a build system for C++23 code that links OpenCASCADE,
Qt 6, KDDockWidgets, Manifold, openNURBS, OpenSubdiv and LuxCoreRender, runs
its tests under Valgrind and the sanitizers, and builds on Linux and Windows.

Meson was the alternative considered. It has the cleaner language, faster
configuration, and built-in options for what the gates need
(`b_sanitize=address,undefined`, `meson test --wrap` for Valgrind).

## Decision

We will use **CMake** (3.28 or newer, with presets).

Qt 6 is built with CMake and supports it as its primary build system:
`qt_add_executable`, `qt_add_qml_module` and the deployment helpers exist
only there, and Meson's `qt6` module covers moc, uic and rcc but not the rest.
OpenCASCADE builds only with CMake and ships `OpenCASCADEConfig.cmake`, as do
KDDockWidgets, Manifold, OpenSubdiv and LuxCoreRender. Meson can consume
those packages only through its CMake dependency method, an extra layer for
every one of them. Package managers (vcpkg, Conan) and IDEs (Qt Creator,
CLion, Visual Studio, VS Code) also treat CMake as the first-class case.

## Consequences

- Every planned dependency is a `find_package` call away.
- The build language is CMake's, which is clumsier than Meson's; the strict
  settings live in small modules under `cmake/` so the top-level files stay
  short.
- Sanitizers and Valgrind are wired by hand (`cmake/Sanitizers.cmake`,
  `ctest -T memcheck`) instead of through built-in options.
