// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <random>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/rhino.hpp"

namespace lilivy::geometry {
namespace {

constexpr core::Millimetres kDeflection{0.05};

/// Why `result` was refused, in the words a person reads.
template <typename Value>
std::string refusal(const std::expected<Value, GeometryError>& result) {
    return result ? std::string{"not refused"} : result.error().message.text();
}

// `ring<U+202E>gpj.lilivy` reads as `ringyilil.jpg` in a line of text: no
// message about a file holds the character (#152).
TEST(FileErrors, NameTheFileWithoutItsControlCharacters) {
    std::random_device random;
    const auto folder =
        std::filesystem::temp_directory_path() / ("lilivy-file-errors-" + std::to_string(random()));
    std::filesystem::create_directories(folder);
    const auto path = folder / std::filesystem::path{u"ring\u202Egpj.x"};
    std::ofstream{path, std::ios::binary} << "no such format";
    // A triangle of a mesh that is no solid, for the message of what makes a
    // shape of one.
    const auto flat = folder / std::filesystem::path{u"flat\u202Egpj.x"};
    std::ofstream{flat, std::ios::binary}
        << "solid a\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 0 0 0\n"
           "vertex 0 0 0\nendloop\nendfacet\nendsolid a\n";

    std::stop_source source;
    source.request_stop();
    const Interrupt stopped{source.get_token()};
    const std::array<std::pair<std::string_view, std::function<std::string()>>, 10> refusals{{
        {"load", [&] { return refusal(load_document(path, kDeflection)); }},
        {"import step", [&] { return refusal(import_step(path)); }},
        {"import stl", [&] { return refusal(import_stl(path)); }},
        {"import 3dm", [&] { return refusal(import_3dm(path, Interrupt::never())); }},
        {"cancel 3dm", [&] { return refusal(import_3dm(path, stopped)); }},
        {"export step", [&] { return refusal(export_step(path, {})); }},
        {"export stl", [&] { return refusal(export_stl(path, {}, kDeflection, true)); }},
        {"export 3dm",
         [&] { return refusal(export_3dm(path, {}, RhinoExportOptions{}, Interrupt::never())); }},
        {"print", [&] { return refusal(export_print_stl(path, {}, PrintOptions{})); }},
        {"mesh", [&] { return refusal(import_stl(flat)); }},
    }};
    for (const auto& [name, refused] : refusals) {
        SCOPED_TRACE(name);
        const std::string said = refused();
        EXPECT_NE(said.find("gpj.x"), std::string::npos) << said;
        EXPECT_EQ(said.find("\xE2\x80\xAE"), std::string::npos) << said;
    }
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}

}  // namespace
}  // namespace lilivy::geometry
