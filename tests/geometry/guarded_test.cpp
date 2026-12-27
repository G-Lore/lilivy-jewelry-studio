// SPDX-License-Identifier: GPL-3.0-or-later
// The exception boundary, through the layer's internal header: a box cannot
// be made to fail inside the kernel on demand, so these tests throw directly.
#include "guarded.hpp"

#include <Standard_Failure.hxx>

#include <gtest/gtest.h>

#include <expected>
#include <stdexcept>
#include <string>

#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry {
namespace {

using Result = std::expected<int, GeometryError>;

void expect_kernel_failure(const Result& result, const std::string& expected_text) {
    ASSERT_FALSE(result.has_value()) << "the operation returned " << *result;
    EXPECT_EQ(result.error().kind, GeometryErrorKind::KernelFailure);
    EXPECT_NE(result.error().message.text().find(expected_text), std::string::npos)
        << result.error().message.text();
}

// The message names the kernel's exception type, which says which of its
// checks failed.
TEST(Guarded, KernelExceptionBecomesAnError) {
    const Result result = detail::guarded([]() -> Result { throw Standard_Failure("forced"); });
    expect_kernel_failure(result, "forced");
    expect_kernel_failure(result, "Standard_Failure");
}

TEST(Guarded, StandardExceptionBecomesAnError) {
    const Result result =
        detail::guarded([]() -> Result { throw std::runtime_error("exhausted"); });
    expect_kernel_failure(result, "exhausted");
}

// Neither a kernel nor a standard exception: the last catch-all.
TEST(Guarded, AnyOtherThrownValueBecomesAnError) {
    const Result result = detail::guarded([]() -> Result { throw 42; });
    expect_kernel_failure(result, "unknown exception");
}

TEST(Guarded, ResultPassesThrough) {
    const Result result = detail::guarded([]() -> Result { return 42; });
    ASSERT_TRUE(result.has_value()) << result.error().message.text();
    EXPECT_EQ(*result, 42);
}

}  // namespace
}  // namespace lilivy::geometry
