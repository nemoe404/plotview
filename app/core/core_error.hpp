#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace plotview {

enum class CoreErrorCode : std::uint8_t {
    None,
    UnknownCommand,
    OddCoordinateCount,
    NumberOutOfRange,
    MissingSemicolon,
    InvalidSyntax,
    Io,
    InvalidArgument,
    Internal,
    Unavailable,
};

// What went wrong, and for parse errors the byte offset in the input it refers to.
struct CoreErrorInfo {
    CoreErrorCode code{CoreErrorCode::None};
    std::size_t byte_offset{0};
    std::string message;
};

} // namespace plotview
