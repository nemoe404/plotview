#pragma once

#include "core_error.hpp"

#include <cstdint>
#include <expected>

namespace plotview {

// Version reported by the Rust core, or CoreError::Unavailable when the call fails.
[[nodiscard]] std::expected<std::uint32_t, CoreError> core_version() noexcept;

} // namespace plotview
