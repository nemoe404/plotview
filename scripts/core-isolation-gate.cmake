# Isolation gate: the C++ core stays free of Qt widget code, and unsafe Rust stays in one module.
#
#   cmake -DPV_ROOT=<root> -P scripts/core-isolation-gate.cmake
#
# Refused: Qt widget or GUI includes and links under app/core; the word unsafe in any Rust module
# except ffi.rs; any Rust module except ffi.rs and lib.rs that does not begin with the inner attribute
# forbidding unsafe code (a crate-wide forbid would make ffi.rs uncompilable, so it is per file).
#
# Exit: 0 ok; 1 refused; 2 missing input or too few files scanned (never a pass).
cmake_minimum_required(VERSION 3.29)

if(NOT PV_ROOT)
  message("ISOLATION-REFUSED PV_ROOT is not set")
  cmake_language(EXIT 2)
endif()

file(GLOB_RECURSE cpp_files "${PV_ROOT}/app/core/*.hpp" "${PV_ROOT}/app/core/*.cpp")
file(GLOB_RECURSE rust_files "${PV_ROOT}/core/src/*.rs")
list(LENGTH cpp_files cpp_count)
list(LENGTH rust_files rust_count)
if(cpp_count LESS 3 OR rust_count LESS 4)
  message("ISOLATION-REFUSED too few files: ${cpp_count} C++ under app/core (need 3), ${rust_count} Rust under core/src (need 4)")
  cmake_language(EXIT 2)
endif()

set(cmake_file "${PV_ROOT}/app/core/CMakeLists.txt")
if(NOT EXISTS "${cmake_file}")
  message("ISOLATION-REFUSED missing app/core/CMakeLists.txt")
  cmake_language(EXIT 2)
endif()

set(widget_pattern "#[ \t]*include[ \t]*[<\"][^>\"]*(QtWidgets/|QtGui/|QWidget|QPainter|QApplication|QMainWindow)")
foreach(file IN LISTS cpp_files)
  file(READ "${file}" text)
  if(text MATCHES "${widget_pattern}")
    string(REPLACE "${PV_ROOT}/" "" shown "${file}")
    message("ISOLATION-REFUSED ${shown}: includes a Qt widget or GUI header")
    cmake_language(EXIT 1)
  endif()
endforeach()

file(READ "${cmake_file}" cmake_text)
if(cmake_text MATCHES "Qt6::Widgets" OR cmake_text MATCHES "Qt6::Gui")
  message("ISOLATION-REFUSED app/core/CMakeLists.txt: links Qt widgets or GUI")
  cmake_language(EXIT 1)
endif()

foreach(file IN LISTS rust_files)
  get_filename_component(name "${file}" NAME)
  if(name STREQUAL "ffi.rs")
    continue()
  endif()
  string(REPLACE "${PV_ROOT}/" "" shown "${file}")
  file(READ "${file}" text)
  string(REGEX REPLACE "//[^\n]*" "" code "${text}")
  if(code MATCHES "(^|[^A-Za-z0-9_])unsafe([^A-Za-z0-9_]|$)")
    message("ISOLATION-REFUSED ${shown}: contains unsafe code outside ffi.rs")
    cmake_language(EXIT 1)
  endif()
  if(NOT name STREQUAL "lib.rs")
    if(NOT text MATCHES "^[ \t\r\n]*#!\\[forbid\\(unsafe_code\\)\\]")
      message("ISOLATION-REFUSED ${shown}: does not begin with the forbid(unsafe_code) attribute")
      cmake_language(EXIT 1)
    endif()
  endif()
endforeach()

message("ISOLATION-OK files=${cpp_count} rust=${rust_count}")
