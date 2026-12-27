# Coding Standard — Safe C++ Subset

Lilivy Jewelry Studio is written in **C++23** restricted to a safe subset.
The subset is inspired by the JSF AV C++ rules (used on the F-35 program) and
follows their modern successors: **MISRA C++:2023**, **AUTOSAR C++14** and the
**C++ Core Guidelines**. The goal is Rust-like discipline: ownership is
explicit, invalid states cannot be represented, and errors are values.

Rules marked **[tool]** are enforced automatically in CI and block merges.

## 1. Memory and ownership

1. No raw `new` / `delete`, and no `malloc` / `free`. Use `std::make_unique`,
   containers, or OCCT `Handle<T>`. **[tool: cppcoreguidelines-owning-memory, hicpp-no-malloc]**
2. A raw pointer (`T*`) or reference never owns memory. Prefer references; use
   `T*` only for an optional, non-owning parameter.
3. No pointer arithmetic and no C arrays. Use `std::array`, `std::vector`,
   `std::span`. **[tool: cppcoreguidelines-pro-bounds-*]**
4. Containers are indexed with `.at()` or range-`for`, unless a hot loop has a
   proven bound and a comment explains it.
5. Qt objects that use parent ownership are the only exception to rule 1, and
   only in the UI layer, through one function: `ui::make_child<T>(parent,
   args...)` (`lilivy/ui/make_child.hpp`). It takes the parent by reference,
   so a child without an owner cannot be written, and refuses at compile time a
   widget under a non-widget parent. It holds one of the codebase's two
   `NOLINT(cppcoreguidelines-owning-memory)`; the other is the geometry layer's
   `detail::make_handle<T>(args...)` (`src/geometry/src/make_handle.hpp`),
   which hands a new OpenCASCADE object straight to the reference-counted
   handle that owns it, as `std::make_shared` does. A bare `new` anywhere else under
   `src/` fails clang-tidy (`scripts/lint.sh` lints `src/` only; tests use the
   same function by convention). A widget that a library reparents on its own, such as a
   KDDockWidgets dock (parented to whichever window shows it, and to nothing
   when closed), is owned by a `std::unique_ptr` instead. An object handed to
   a library that documents taking ownership of what it is given by raw
   pointer, such as KDDockWidgets' `Config::setViewFactory`, is made with
   `std::make_unique<T>(args...)` and given as `.release()` in the call
   itself: no `new` is written, and the hand-over is visible where it
   happens.
   **[tool: cppcoreguidelines-owning-memory]**

## 2. Types and conversions

1. No C-style casts; no `reinterpret_cast`; no `const_cast`.
   **[tool: -Wold-style-cast, cppcoreguidelines-pro-type-*]**
   The one exception is Win32, whose interface passes pointers as integers
   (ADR030): `src/ui/src/window_frame_win.cpp`, the only file under `src/`
   that calls it, and its test, `tests/ui/window_frame_test.cpp`, may use
   `reinterpret_cast` for them. clang-tidy does not see that code.
2. No implicit narrowing or sign conversion. **[tool: -Wconversion -Wsign-conversion]**
3. Physical quantities use strong types (`Millimetres`, not `double`).
4. Classes enforce their invariants in the constructor or a factory; an
   object that exists is always valid. Use `enum class`, never plain `enum`.
5. No `union`; use `std::variant`. **[tool: cppcoreguidelines-pro-type-union-access]**

## 3. Errors

1. Recoverable errors are returned as `std::expected<T, E>`; callers must not
   ignore them (`[[nodiscard]]`).
2. Our code does not throw. Third-party exceptions (OCCT `Standard_Failure`,
   `std::bad_alloc` from containers) are caught at the module boundary that
   calls the library and converted to `std::expected`.
3. Functions that cannot fail are `noexcept`.
4. `assert` is only for internal logic errors, never for input validation.
5. An error that a person may read carries a `core::Message`, not a string,
   so that `ui` can show it in the user's language (ADR031). Text that is
   not ours or that stays in English goes in through `Message::verbatim`.

## 4. Control flow and language features

1. No `goto`, no `setjmp`/`longjmp`, no recursion in geometry code that walks
   user data (use explicit stacks; user data can be deep).
2. No macros except include guards replaced by `#pragma once`, and
   platform/export macros. Use `constexpr` and templates instead.
   **[tool: cppcoreguidelines-macro-usage]**
3. No floating-point loop counters. **[tool: cert-flp30-c]**
4. Floating-point values are compared with an explicit tolerance.
5. No mutable global state. Constants are `constexpr` in an anonymous namespace.
   The one exception is the theme in use (ADR029).
6. Every `switch` over an `enum class` handles all values, without `default`.

## 5. Concurrency

1. Data shared between threads is either immutable or guarded by a mutex held
   via `std::scoped_lock`, or is an atomic holding a stop flag or a progress
   value (`geometry::Interrupt`, ADR024). Long work (booleans, render) runs
   off the UI thread and returns results through a message/queue, never shared
   mutable state.

## 6. Verification required for every change

The ordered gate list, and the exact commands, are CONTRIBUTING.md §Gates.

| Check | How | When |
|---|---|---|
| Format | `scripts/check-format.sh` (clang-format 19) | CI, pre-push, locally |
| Warnings as errors | GCC and Clang `-Werror`, MSVC `/W4 /WX` | every build |
| Unit tests | GoogleTest via CTest | CI + locally |
| Valgrind memcheck | `scripts/memcheck.sh` | WSL2, before every push; not in CI (ADR023) |
| ASan + UBSan | `asan` preset (Clang 19) | CI + WSL2 |
| clang-tidy + cppcheck | `scripts/lint.sh`, `.clang-tidy` profile | CI + WSL2 |
| MSVC + ASan | `msvc-debug` preset with `-DLILIVY_SANITIZERS=address` | CI (`msvc` job) + Windows |

Fuzzing (libFuzzer) will be added for file importers and the geometry API
once they exist.

## 7. Naming

`CamelCase` for types and enum values, `lower_case` for functions and
variables, `kCamelCase` for constants, trailing `_` for private members,
`lower_case` namespaces under `lilivy::`.
