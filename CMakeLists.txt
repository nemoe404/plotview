cmake_minimum_required(VERSION 3.29)
project(plotview LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

include(FetchContent)
# Pinned by commit: a tag can move. The commit is release v0.6.1.
FetchContent_Declare(Corrosion
  GIT_REPOSITORY https://github.com/corrosion-rs/corrosion.git
  GIT_TAG 1499b14e4906a2890f5cee1547c8848db261753d)
FetchContent_MakeAvailable(Corrosion)

find_package(Qt6 REQUIRED COMPONENTS Widgets Test)
qt_standard_project_setup()

corrosion_import_crate(MANIFEST_PATH core/Cargo.toml CRATES plotview_core CRATE_TYPES staticlib)
add_library(plotview_core_ffi INTERFACE)
target_link_libraries(plotview_core_ffi INTERFACE plotview_core)
target_include_directories(plotview_core_ffi INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/core/include)

# Warnings are chosen by compiler family, never by pinning a compiler.
add_library(plotview_warnings INTERFACE)
if(MSVC)
  target_compile_options(plotview_warnings INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(plotview_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Apple's libc++ may ship std::jthread only behind an experimental switch; use it when needed.
if(APPLE)
  include(CheckCXXSourceCompiles)
  set(pv_jthread_source "
    #include <stop_token>
    #include <thread>
    int main() {
      std::jthread worker([](std::stop_token) {});
      worker.request_stop();
      return 0;
    }")
  check_cxx_source_compiles("${pv_jthread_source}" PV_HAS_JTHREAD)
  if(NOT PV_HAS_JTHREAD)
    set(CMAKE_REQUIRED_FLAGS -fexperimental-library)
    check_cxx_source_compiles("${pv_jthread_source}" PV_HAS_JTHREAD_EXPERIMENTAL)
    unset(CMAKE_REQUIRED_FLAGS)
    if(NOT PV_HAS_JTHREAD_EXPERIMENTAL)
      message(FATAL_ERROR "This C++ library has no std::jthread, even with -fexperimental-library")
    endif()
    target_compile_options(plotview_warnings INTERFACE -fexperimental-library)
    target_link_options(plotview_warnings INTERFACE -fexperimental-library)
  endif()
endif()

include(cmake/SanitizerFlags.cmake)

# One place that gives an owned target the warning and sanitizer settings.
function(pv_apply_build_policy target)
  target_link_libraries(${target} PRIVATE plotview_warnings plotview_sanitizer)
endfunction()

add_subdirectory(app)

enable_testing()
add_subdirectory(tests)
