# Sanitizer selection for owned targets. The flags are attached through an interface
# target, never through CMAKE_CXX_FLAGS, so they stay off the cargo build.
set(PLOTVIEW_SANITIZER "off" CACHE STRING "Sanitizer for owned targets: off, asan-ubsan or tsan")
set_property(CACHE PLOTVIEW_SANITIZER PROPERTY STRINGS off asan-ubsan tsan)

add_library(plotview_sanitizer INTERFACE)

if(PLOTVIEW_SANITIZER STREQUAL "off")
  # Nothing to add.
elseif(PLOTVIEW_SANITIZER STREQUAL "asan-ubsan")
  target_compile_options(plotview_sanitizer INTERFACE
    -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
  target_link_options(plotview_sanitizer INTERFACE -fsanitize=address,undefined)
elseif(PLOTVIEW_SANITIZER STREQUAL "tsan")
  target_compile_options(plotview_sanitizer INTERFACE
    -fsanitize=thread -fno-omit-frame-pointer)
  target_link_options(plotview_sanitizer INTERFACE -fsanitize=thread)
else()
  message(FATAL_ERROR
    "PLOTVIEW_SANITIZER must be off, asan-ubsan or tsan, got '${PLOTVIEW_SANITIZER}'")
endif()
