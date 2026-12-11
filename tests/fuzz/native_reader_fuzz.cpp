// SPDX-License-Identifier: GPL-3.0-or-later
//
// libFuzzer target of the `.lilivy` reader (ADR021): any bytes go in, and
// the reader must return a document or an error, never crash, leak or read
// out of bounds. Built with the asan preset only (Clang, AddressSanitizer).
//
// CTest runs it on its seed corpus, tests/data/native/, each file once and
// with no mutation: an out-of-memory inside OpenCASCADE on a mutated blob
// would make a CI run flaky. Fuzzing proper is run by hand, on a copy of
// the corpus, and what it finds is filed as an issue:
//
//   mkdir -p /tmp/corpus && cp tests/data/native/* /tmp/corpus/
//   ASAN_OPTIONS=allocator_may_return_null=1:max_allocation_size_mb=1024 \
//   build/asan/tests/lilivy_native_reader_fuzz /tmp/corpus -max_len=16384 \
//       -rss_limit_mb=4096 -timeout=30 -max_total_time=600
//
// The kernel's B-rep reader is known to exhaust memory and to fault on some
// blobs (#86, ADR021's residual risk): the options above turn a huge
// allocation into the kernel's own exception, so that fuzzing goes on
// past it; a fault still stops the run.

#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>

#include "lilivy/core/units.hpp"
#include "native_reader.hpp"

namespace {

/// Coarse, so that a shape the fuzzer finds valid is meshed quickly.
constexpr lilivy::core::Millimetres kDeflection{1.0};

}  // namespace

// The entry point libFuzzer calls, with its C signature.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    std::string bytes;
    bytes.reserve(size);
    for (std::size_t index = 0; index < size; ++index) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): libFuzzer's buffer.
        bytes.push_back(static_cast<char>(data[index]));
    }
    std::istringstream in{bytes};
    static_cast<void>(lilivy::geometry::detail::read_document(in, size, "fuzz", kDeflection));
    return 0;
}
