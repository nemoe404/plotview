# Registers one Qt Test executable as a ctest test that runs offscreen. The skip pattern is
# deliberately unanchored: Qt prints "SKIP   : " with padding, and ctest matches the whole output.
function(pv_add_qt_test name source)
  qt_add_executable(${name} ${source})
  target_link_libraries(${name} PRIVATE Qt6::Test ${ARGN})
  target_compile_definitions(${name} PRIVATE PLOTVIEW_SAMPLES_DIR="${CMAKE_SOURCE_DIR}/samples")
  pv_apply_build_policy(${name})
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    SKIP_REGULAR_EXPRESSION "SKIP +: ")
endfunction()

file(GLOB pv_test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp)
foreach(test_source IN LISTS pv_test_sources)
  get_filename_component(test_name ${test_source} NAME_WE)
  set(test_libs "")
  if(test_name MATCHES "^gui_window_")
    list(APPEND test_libs plotview_ui)
  elseif(test_name MATCHES "^gui_")
    list(APPEND test_libs Qt6::Widgets)
  elseif(test_name MATCHES "^app_core_")
    list(APPEND test_libs plotview_app_core)
  endif()
  pv_add_qt_test(${test_name} ${test_source} ${test_libs})
endforeach()
