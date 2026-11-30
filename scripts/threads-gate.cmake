# Threads gate: no recursive mutex anywhere, and no plain std::thread in the application.
#
#   cmake -DPV_ROOT=<root> -P scripts/threads-gate.cmake
#
# Workers are std::jthread with a stop token. std::thread::hardware_concurrency and
# std::this_thread stay legal. The scan floor counts files only.
#
# Exit: 0 ok; 1 refused; 2 missing input or too few files scanned (never a pass).
cmake_minimum_required(VERSION 3.29)

if(NOT PV_ROOT)
  message("THREADS-REFUSED PV_ROOT is not set")
  cmake_language(EXIT 2)
endif()

file(GLOB_RECURSE candidates
  "${PV_ROOT}/app/*.cpp" "${PV_ROOT}/app/*.hpp" "${PV_ROOT}/app/*.h"
  "${PV_ROOT}/tests/*.cpp" "${PV_ROOT}/tests/*.hpp" "${PV_ROOT}/tests/*.h")
set(scanned "")
foreach(file IN LISTS candidates)
  string(FIND "${file}" "${PV_ROOT}/tests/gates/" in_gates)
  string(FIND "${file}" "${PV_ROOT}/build/" in_build)
  if(NOT in_gates EQUAL 0 AND NOT in_build EQUAL 0)
    list(APPEND scanned "${file}")
  endif()
endforeach()
list(LENGTH scanned file_count)
if(file_count LESS 5)
  message("THREADS-REFUSED only ${file_count} files scanned, expected at least 5")
  cmake_language(EXIT 2)
endif()

foreach(file IN LISTS scanned)
  string(REPLACE "${PV_ROOT}/" "" shown "${file}")
  file(READ "${file}" text)
  if(text MATCHES "recursive_mutex" OR text MATCHES "recursive_timed_mutex")
    message("THREADS-REFUSED ${shown}: uses a recursive mutex")
    cmake_language(EXIT 1)
  endif()
  string(FIND "${file}" "${PV_ROOT}/app/" in_app)
  if(in_app EQUAL 0 AND text MATCHES "std::thread[^:A-Za-z_]")
    message("THREADS-REFUSED ${shown}: constructs a plain std::thread, use std::jthread")
    cmake_language(EXIT 1)
  endif()
endforeach()

message("THREADS-OK files=${file_count}")
