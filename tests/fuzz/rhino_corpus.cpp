// SPDX-License-Identifier: GPL-3.0-or-later
//
// Writes every Rhino fixture (rhino_fixtures.hpp) as a `.3dm` file into the
// directory it is given: CTest runs it first, as the setup of the tests
// that read files (FIXTURES_SETUP rhino_corpus), the Rhino reader's fuzz
// target among them, whose seed corpus it is. The files are made by
// openNURBS from our own code each time, so none is committed (ADR026).
//
//   lilivy_rhino_corpus <directory>

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <system_error>

#include "rhino_fixtures.hpp"

int main(int argc, char** argv) {
    const std::span arguments{argv, static_cast<std::size_t>(argc)};
    if (arguments.size() != 2) {
        std::fputs("usage: lilivy_rhino_corpus <directory>\n", stderr);
        return 2;
    }
    const std::filesystem::path directory{arguments[1]};
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        std::fprintf(stderr, "lilivy_rhino_corpus: cannot make %s\n", arguments[1]);
        return 1;
    }
    int failures = 0;
    for (const auto& [name, bytes] : lilivy::geometry::rhino_fixtures::corpus()) {
        const std::string file_name{name};
        if (bytes.empty()) {
            std::fprintf(stderr, "lilivy_rhino_corpus: openNURBS wrote no %s\n", file_name.c_str());
            ++failures;
            continue;
        }
        std::ofstream file{directory / file_name, std::ios::binary};
        for (const std::byte byte : bytes) {
            file.put(static_cast<char>(byte));
        }
        if (!file) {
            std::fprintf(stderr, "lilivy_rhino_corpus: cannot write %s\n", file_name.c_str());
            ++failures;
        }
    }
    return failures == 0 ? 0 : 1;
}
