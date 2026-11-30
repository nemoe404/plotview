#pragma once

#include "core_error.hpp"

#include <cstdint>
#include <expected>

namespace plotview {

// Version reported by the Rust core, or CoreErrorCode::Unavailable when the call fails.
[[nodiscard]] std::expected<std::uint32_t, CoreErrorInfo> core_version();

} // namespace plotview
