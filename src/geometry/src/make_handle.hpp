// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the one way to make an OpenCASCADE object
// that lives behind a reference-counted handle (a Standard_Transient), such
// as the point array a curve is fitted through.

#include <Standard_Handle.hxx>

#include <type_traits>
#include <utility>

namespace lilivy::geometry::detail {

/// A new `T`, owned from the start by the handle returned: the kernel's
/// `std::make_shared`. It allocates, so call it inside `guarded`.
template <typename T, typename... Args>
[[nodiscard]] opencascade::handle<T> make_handle(Args&&... args) {
    // The handle takes the object as it is made, and its count frees it
    // (CODING_STANDARD.md §1.5).
    return opencascade::handle<T>{
        new T(std::forward<Args>(args)...)};  // NOLINT(cppcoreguidelines-owning-memory)
}

/// A new `T`, owned from the start by a handle to `Base`, one of its bases:
/// as `make_handle`, but with no handle to `T` made and dropped on the way,
/// whose release clang's analyzer, not counting the references, reports as
/// a use of freed memory.
template <typename Base, typename T, typename... Args>
[[nodiscard]] opencascade::handle<Base> make_handle_as(Args&&... args) {
    static_assert(std::is_base_of_v<Base, T>);
    return opencascade::handle<Base>{
        new T(std::forward<Args>(args)...)};  // NOLINT(cppcoreguidelines-owning-memory)
}

}  // namespace lilivy::geometry::detail
