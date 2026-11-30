add_subdirectory(core)

qt_add_executable(plotview main.cpp)
target_link_libraries(plotview PRIVATE Qt6::Widgets plotview_app_core)
pv_apply_build_policy(plotview)
