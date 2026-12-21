// SPDX-License-Identifier: GPL-3.0-or-later
//
// libFuzzer target of the `.3dm` reader (ADR026): any bytes go in, and the
// reader must return a model's objects or an error, never crash, leak or
// read out of bounds. Built with the asan preset only (Clang,
// AddressSanitizer).
//
// CTest runs it on its seed corpus once, with no mutation (-runs=0): the
// fixtures lilivy_rhino_corpus writes, which openNURBS makes from our own
// code, so no `.3dm` of unknown provenance is committed. Fuzzing proper is
// run by hand, on a copy of the corpus, and what it finds is filed as an
// issue:
//
//   mkdir -p /tmp/corpus && cp build/asan/tests/rhino_corpus/* /tmp/corpus/
//   ASAN_OPTIONS=allocator_may_return_null=1:max_allocation_size_mb=1024 \
//   build/asan/tests/lilivy_rhino_reader_fuzz /tmp/corpus -max_len=65536 \
//       -rss_limit_mb=4096 -timeout=30 -max_total_time=600
//
// openNURBS's reader is not hardened (ADR026's residual risk): a fault
// inside it stops the run, and is a finding.

#include <cstddef>
#include <cstdint>
#include <span>

#include "lilivy/geometry/interrupt.hpp"
#include "rhino_reader.hpp"

// The entry point libFuzzer calls, with its C signature.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span bytes = std::as_bytes(std::span{data, size});
    static_cast<void>(lilivy::geometry::detail::read_3dm(bytes, "fuzz.3dm",
                                                         lilivy::geometry::Interrupt::never()));
    return 0;
}
