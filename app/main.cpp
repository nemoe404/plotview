#include "core_version.hpp"
#include "main_window.hpp"

#include <QApplication>
#include <QString>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>

int main(int argc, char** argv) {
    // NOLINTNEXTLINE(misc-const-correctness): Qt needs the application object to be mutable.
    QApplication app(argc, argv);

    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    const auto has_flag = [&args](std::string_view flag) {
        return std::ranges::any_of(
            args, [flag](const char* arg) { return std::string_view(arg) == flag; });
    };

    if (has_flag("--self-check")) {
        const auto version = plotview::core_version();
        return version.has_value() && *version == std::uint32_t{1} ? 0 : 1;
    }
    if (has_flag("--help")) {
        std::cerr << "usage: plotview [file.plt]\n";
        return 0;
    }

    plotview::ui::MainWindow window;
    if (args.size() > 1) {
        window.openFile(QString::fromLocal8Bit(args[1]));
    }
    window.show();
    return QApplication::exec();
}
