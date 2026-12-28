# 请从仓库根目录配置，以便同时构建规则层和数据层。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    message(FATAL_ERROR "Open the repository root CMakeLists.txt to build charging_ui.")
endif()

qt_standard_project_setup()
set(CMAKE_AUTORCC ON)
qt_add_executable(charging_ui WIN32
    src/ui/main.cpp
    src/ui/mainwindow.cpp src/ui/mainwindow.h
    src/ui/pages.cpp src/ui/pages.h
    src/ui/displaytext.cpp src/ui/displaytext.h
    resources/resources.qrc
)
target_link_libraries(charging_ui PRIVATE Qt6::Widgets charging_data charging_core)
set_target_properties(charging_ui PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
