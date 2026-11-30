add_library(plotview_ui STATIC plot_canvas.cpp main_window.cpp)
target_include_directories(plotview_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(plotview_ui PUBLIC Qt6::Widgets plotview_app_core)
pv_apply_build_policy(plotview_ui)
