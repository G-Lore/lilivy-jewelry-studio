# ADR011: Third-party libraries come from vcpkg in manifest mode

- Status: Accepted
- Date: 2026-12-05

## Context

The application shell needs OpenCASCADE (OCCT) now, and Qt 6 with
KDDockWidgets next. They must reach a contributor's Ubuntu 24.04 machine,
the Linux CI job and the Windows (MSVC) CI job at the same versions, and
they must be built in a way the gates can live with: GCC and Clang 19 on
Linux, MSVC with AddressSanitizer on Windows.

The versions each source offers, checked on 2026-12-05:

| Library | Ubuntu 24.04 (`apt`) | vcpkg (baseline `917aa25`) |
|---|---|---|
| OpenCASCADE | 7.6.3 | 8.0.1 |
| Qt 6 (`qtbase`) | 6.4.2 | 6.12.0 |
| KDDockWidgets | not packaged | 2.5.1 |

The options considered:

- **Distribution packages (`apt`).** No build at all, but OCCT is a major
  version behind (7.6 against 8.0) and Qt eight minor versions behind,
  KDDockWidgets is missing, and the Windows job would need a second
  mechanism anyway.
- **Building from source inside our tree** (`FetchContent` or
  `ExternalProject`). One mechanism on both platforms, but every build
  directory rebuilds OCCT, there is no binary cache to share between the
  `debug` and `asan` presets or between CI runs, and our sanitizer and
  warning flags would reach a large third-party code base.
- **Conan.** Binary caching and both platforms, at the cost of a second
  tool, written in Python, beside CMake, for nothing vcpkg lacks here.
- **vcpkg in manifest mode.** One `vcpkg.json` for both platforms, current
  versions, CMake integration through a toolchain file the presets set, and
  a binary cache keyed on each package's ABI (sources, compiler, triplet).

## Decision

We will take every third-party library that is not a test framework from
**vcpkg in manifest mode**: `vcpkg.json` at the repository root, versions
pinned by its `builtin-baseline`, and the vcpkg toolchain set in every
configure preset through `VCPKG_ROOT`. The Linux presets use the `x64-linux`
triplet (static libraries) and share one install directory; the MSVC preset
uses `x64-windows` (DLLs). Distribution packages and in-tree source builds
are not used for these libraries.

OCCT is requested with its default features off. What remains, and why:

- **Off:** FreeType and fontconfig (the port's only default feature), VTK,
  TBB and RapidJSON (optional features), and Draw/TCL, FreeImage and FFmpeg
  (the port disables them itself).
- **Cannot be turned off:** the port's dependency on `opengl`, and the
  visualization, data-exchange and application-framework modules. The port
  builds every OCCT module and offers no switch for them; the Linux job
  installs the OpenGL and X11 headers they compile against. An overlay port
  limited to the modeling modules is the lever if the cold build becomes a
  problem.

## Consequences

- A contributor installs vcpkg once and sets `VCPKG_ROOT`; configure fails
  with a message naming the variable when it is missing. The first configure
  on a machine builds OCCT from source.
- CI clones vcpkg at the baseline and keeps vcpkg's binary cache in the
  Actions cache, keyed on the manifest, the triplet and the runner image.
  The cold build sets the jobs' timeouts (180 minutes). Measured on the
  hosted runners on 2026-12-05 (`ubuntu-24.04`, `windows-2022`):

  | Job | Cold dependency install | Warm dependency install | Whole job, cold | Whole job, warm | Cache size |
  |---|---|---|---|---|---|
  | `gates` (Linux, `x64-linux`) | 46 min 42 s | 18 s | 49 min | 2 min 29 s | 592 MB |
  | `msvc` (Windows, `x64-windows`) | 1 h 23 min 34 s | 28 s | 1 h 25 min | 1 min 49 s | 567 MB |

  A pull request restores its own cache and `master`'s, never another
  branch's, and `master` cannot restore a pull request's. So a new
  manifest pays the cold build twice: in its pull request, and in the
  first run on `master` after the merge. Every later pull request then
  starts warm.

- OCCT is not instrumented by our sanitizers: they check the heap it shares
  with us, not its own stack or globals (`cmake/Sanitizers.cmake`). OCCT 8 is
  built with its native allocator (`calloc` and `free`), which Valgrind
  sees; `MMGT_OPT=0` is set for the tests only as a guard against a build
  that selects its pooling `FLEXIBLE` manager.
- Upgrading a library is a baseline bump in `vcpkg.json`, which pays
  the cold build again, in its pull request and once more on `master`.
- Qt and KDDockWidgets joined the same manifest with the first window. Their
  cold build, with OCCT restored from the cache, measured on 2026-12-06:
  33 min 32 s on Linux and 35 min 45 s on Windows for the dependency install
  (whole jobs: 37 min 40 s and 38 min 4 s). The caches grew to 1,132 MB on
  Linux and 953 MB on Windows.
- A library vcpkg does not package comes through an overlay port in
  `ports/`, which vcpkg still builds outside our tree, with its own flags,
  into the same binary cache: openNURBS is the first (ADR026).
