#include "core_version.hpp"

#include <QApplication>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>

int main(int argc, char** argv) {
    // NOLINTNEXTLINE(misc-const-correctness): QApplication must stay non-const for Qt's static state.
    QApplication app(argc, argv);

    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    const bool self_check = std::ranges::any_of(
        args, [](const char* arg) { return std::string_view(arg) == "--self-check"; });

    if (!self_check) {
        std::cerr << "usage: plotview --self-check\n";
        return 2;
    }

    const auto version = plotview::core_version();
    return version.has_value() && *version == std::uint32_t{1} ? 0 : 1;
}
