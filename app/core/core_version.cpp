#include "core_version.hpp"

#include "plotview_core.h"

#include <cstdint>
#include <expected>

namespace plotview {

std::expected<std::uint32_t, CoreError> core_version() noexcept {
    const std::uint32_t version = plotview_core_version();
    if (version == 0) {
        return std::unexpected(CoreError::Unavailable);
    }
    return version;
}

} // namespace plotview
