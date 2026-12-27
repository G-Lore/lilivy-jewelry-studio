<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/brand/mark-on-dark.svg">
    <img src="docs/brand/mark-on-light.svg" alt="Lilivy Jewelry Studio logo: a lily-of-the-valley bell cut like a gem" width="128">
  </picture>
</p>

# Lilivy Jewelry Studio

A free desktop CAD for designing jewelry: rings, settings, halos and pavé,
modeled as exact solids a caster or a 3D printer can take as they are, and
rendered with gems that behave like gems.

Jewelry CAD today means a proprietary plug-in on top of a proprietary
modeler, licensed by the year. Lilivy Jewelry Studio is the open
alternative: GPL-licensed, built on the OpenCASCADE geometry kernel, and
shaped around how a jeweler works rather than around a general-purpose
modeler.

> **Status: early.** The application runs, but only when built from source:
> it models rings, sets gems, exports for printing, reads and writes STEP,
> STL and Rhino files, and renders with
> [Blender](https://www.blender.org/), which you install yourself
> ([how](docs/rendering.md)). There is no release.
> [PROGRESS.md](docs/PROGRESS.md) says how far along each part is, and the
> [roadmap](docs/ROADMAP.md) says what comes next.

## What it is for

- **Rings first.** A ring built from a rail and profiles, sized in the
  units a jeweler uses: US, UK and EU ring sizes, inner diameter and
  circumference.
- **Gems as objects, not shapes.** A gem library with real cuts and
  proportions, gems placed on a surface at the right depth, and the heads,
  prongs, bezels and cutters that hold them.
- **The tedious parts, automated.** Halos and pavé laid out over a surface,
  with spacing and seat cutters generated rather than placed by hand.
- **Ready for production.** STEP for exchange, STL for printing and casting,
  and Rhino `.3dm` to work alongside existing files.
- **Renders that sell the piece.** A renderer aware of gem optics:
  refraction, dispersion and caustics; and batches of them, one design in
  many metals and views, or all the way round it.

- **In your language.** The interface is in English, Spanish, French, and the
  Portuguese of Brazil and of Portugal; the commands you type are the same in
  all.

## How it is built

Two choices shape the code more than any other.

- **Exact geometry.** Every model is a boundary-representation solid on the
  [OpenCASCADE](https://dev.opencascade.org/) kernel, the same family of
  geometry professional CAD uses, so fillets, offsets and booleans stay
  precise down to the micron a setting needs.
- **Memory safety in C++.** The code is a restricted, Rust-like subset of
  C++23: no owning raw pointers, no unchecked casts, errors returned as values.
  Every test runs under Valgrind (GCC), AddressSanitizer and UBSan (Clang)
  and AddressSanitizer (MSVC): the sanitizers in CI, which nothing merges
  without, and Valgrind in the local gate list before every push. The rules
  are in [docs/CODING_STANDARD.md](docs/CODING_STANDARD.md).

| Area | Library | License |
|---|---|---|
| Geometry kernel | OpenCASCADE (OCCT) | LGPL-2.1 with exception |
| User interface | Qt 6 Widgets, KDDockWidgets | LGPL-3.0 / GPL |
| Mesh booleans | Manifold | Apache-2.0 |
| Rhino files | openNURBS | MIT-style |
| Subdivision | OpenSubdiv | Apache-2.0 (modified) |
| Rendering | Blender 5.3 or newer (Cycles), installed by the user and run as a separate program | GPL-3.0-or-later |

The code is in four layers: `core`, the jewelry logic that needs neither
a kernel nor a window; `geometry`, the boundary around OpenCASCADE;
`render`, what Blender is told of metals and gems; and `ui`, the main
window with its views and commands. How far each has come is in
[docs/PROGRESS.md](docs/PROGRESS.md). The layers are described in
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), and every decision behind them
is a short record in
[docs/architecture-decisions/](docs/architecture-decisions/README.md).

## Building

The reference platform is Ubuntu 24.04, natively or in WSL2 on Windows,
because Valgrind is one of the gates and it does not run on Windows.

```sh
# the packages, vcpkg and VCPKG_ROOT: CONTRIBUTING.md, Prerequisites

cmake --preset debug && cmake --build --preset debug     # GCC
ctest --preset debug -j "$(nproc)"                       # unit tests
scripts/memcheck.sh                                      # Valgrind (local only)

cmake --preset asan && cmake --build --preset asan       # Clang 19
ctest --preset asan -j "$(nproc)"                        # ASan + UBSan
scripts/lint.sh                                          # clang-tidy + cppcheck

build/debug/src/app/lilivy                               # run it (needs a display)
```

On Windows, Visual Studio 2022 builds the `msvc-debug` preset; CI runs it
with AddressSanitizer on every pull request.

## Contributing

Ideas, questions and designs you would like to model are welcome in
[Discussions](https://github.com/G-Lore/lilivy-jewelry-studio/discussions);
bugs and concrete requests go in
[Issues](https://github.com/G-Lore/lilivy-jewelry-studio/issues).

To contribute code, read [CONTRIBUTING.md](CONTRIBUTING.md) first. Every change
lands through a pull request that is rebase-merged onto a linear `master`.
Every commit has to build and pass the gates on its own. Run
`scripts/install-hooks.sh` once per checkout. AI-assisted work is welcome
and is disclosed in the history, never hidden (see CONTRIBUTING §Use of AI
tools).

Conduct: [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Security issues:
[SECURITY.md](SECURITY.md).

## License

[GPL-3.0-or-later](LICENSE).
