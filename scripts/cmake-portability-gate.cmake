# Portability gate for the build files: they must stay usable with MSVC, Apple Clang, Clang and GCC.
#
#   cmake -DPV_ROOT=<root> -P scripts/cmake-portability-gate.cmake
#
# Refused in any scanned file: a compiler pin, the literal compiler name used by the gate presets, and
# host-tuning flags. Required in the root file: C++23, extensions off, and warning flags for both
# MSVC and GNU-style compilers.
#
# Exit: 0 ok; 1 refused; 2 missing input or too few files scanned (never a pass).
cmake_minimum_required(VERSION 3.29)

if(NOT PV_ROOT)
  message("PORTABILITY-REFUSED PV_ROOT is not set")
  cmake_language(EXIT 2)
endif()

file(GLOB_RECURSE app_files "${PV_ROOT}/app/CMakeLists.txt")
file(GLOB module_files "${PV_ROOT}/cmake/*.cmake")
set(scanned "${PV_ROOT}/CMakeLists.txt" ${app_files} "${PV_ROOT}/tests/CMakeLists.txt" ${module_files})
list(REMOVE_DUPLICATES scanned)

set(existing "")
foreach(file IN LISTS scanned)
  if(EXISTS "${file}")
    list(APPEND existing "${file}")
  endif()
endforeach()
list(LENGTH existing file_count)
if(file_count LESS 4)
  message("PORTABILITY-REFUSED only ${file_count} build files found, expected at least 4")
  cmake_language(EXIT 2)
endif()

foreach(file IN LISTS existing)
  file(READ "${file}" text)
  string(REPLACE "${PV_ROOT}/" "" shown "${file}")
  if(text MATCHES "set\\(CMAKE_CXX_COMPILER" OR text MATCHES "set\\(CMAKE_C_COMPILER")
    message("PORTABILITY-REFUSED ${shown}: sets a compiler")
    cmake_language(EXIT 1)
  endif()
  if(text MATCHES "clang-21")
    message("PORTABILITY-REFUSED ${shown}: names the gate compiler")
    cmake_language(EXIT 1)
  endif()
  if(text MATCHES "-march=native")
    message("PORTABILITY-REFUSED ${shown}: uses a host-tuning flag")
    cmake_language(EXIT 1)
  endif()
endforeach()

file(READ "${PV_ROOT}/CMakeLists.txt" root_text)
foreach(required "CMAKE_CXX_STANDARD 23" "CMAKE_CXX_EXTENSIONS OFF" "/W4" "-Wpedantic")
  string(FIND "${root_text}" "${required}" found)
  if(found EQUAL -1)
    message("PORTABILITY-REFUSED CMakeLists.txt: missing '${required}'")
    cmake_language(EXIT 1)
  endif()
endforeach()

message("PORTABILITY-OK files=${file_count}")
