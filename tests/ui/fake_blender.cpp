// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in for Blender, for the tests of what runs it: no gate may need the
// real one (ADR028). It answers the command line Lilivy gives Blender, and
// LILIVY_FAKE_BLENDER in its environment says how it behaves:
//
//   (not set)       Blender 5.3.1
//   old             Blender 4.0.2
//   stranger        some other program, which prints no version of Blender's
#include <QByteArray>
#include <QtEnvironmentVariables>

#include <cstdio>
#include <span>
#include <string_view>

namespace {

void print(std::string_view text) {
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

}  // namespace

int main(int argc, char** argv) {
    const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
    const QByteArray behaviour = qgetenv("LILIVY_FAKE_BLENDER");

    if (arguments.size() == 2 && std::string_view(arguments[1]) == "--version") {
        if (behaviour == "stranger") {
            print("GNU bash, version 5.2.21(1)-release\n");
        } else {
            print(behaviour == "old" ? "Blender 4.0.2\n" : "Blender 5.3.1\n");
            print("\tbuild date: 2026-12-08\n");
        }
        return 0;
    }
    return 1;
}
