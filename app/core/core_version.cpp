#include "core_version.hpp"

#include "plotview_core.h"

#include <cstdint>
#include <expected>

namespace plotview {

std::expected<std::uint32_t, CoreErrorInfo> core_version() {
    const std::uint32_t version = plotview_core_version();
    if (version == 0) {
        return std::unexpected(CoreErrorInfo{.code = CoreErrorCode::Unavailable,
                                             .byte_offset = 0,
                                             .message = "the core reported no version"});
    }
    return version;
}

} // namespace plotview
