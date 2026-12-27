// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the exception boundary. OpenCASCADE
// reports failure by throwing Standard_Failure; this layer reports it as a
// value (CODING_STANDARD.md §3), and every call into the kernel goes through
// `guarded` so that nothing thrown inside can leave.

#include <Standard_Failure.hxx>

#include <exception>
#include <expected>
#include <string>
#include <type_traits>
#include <utility>

#include "errors.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

template <typename T>
struct IsGeometryResult : std::false_type {};

template <typename T>
struct IsGeometryResult<std::expected<T, GeometryError>> : std::true_type {};

/// Runs `operation`, which returns a `std::expected<T, GeometryError>`, and
/// returns its result, or a `KernelFailure` if it throws anything at all.
///
/// `noexcept` is the point: if even the error message cannot be allocated,
/// the process ends here rather than let an exception out of the layer.
template <typename Operation>
[[nodiscard]] std::invoke_result_t<Operation> guarded(Operation&& operation) noexcept {
    using Result = std::invoke_result_t<Operation>;
    static_assert(IsGeometryResult<Result>::value,
                  "a guarded operation returns std::expected<T, GeometryError>");
    try {
        return std::forward<Operation>(operation)();
    } catch (const Standard_Failure& failure) {
        // Before std::exception, which Standard_Failure derives from: its
        // type name says which kernel check failed.
        std::string message = failure.ExceptionType();
        message += ": ";
        message += failure.what();
        return fail(GeometryErrorKind::KernelFailure, core::Message::verbatim(message));
    } catch (const std::exception& error) {
        return fail(GeometryErrorKind::KernelFailure, core::Message::verbatim(error.what()));
    } catch (...) {
        return fail(GeometryErrorKind::KernelFailure, core::marked("Message", "unknown exception"));
    }
}

}  // namespace lilivy::geometry::detail
