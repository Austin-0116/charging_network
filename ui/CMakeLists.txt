# charging_ui（C · 界面线）：Qt Widgets 主程序
# 请从仓库根目录配置，以便同时构建规则层和数据层。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    message(FATAL_ERROR "Open the repository root CMakeLists.txt to build charging_ui.")
endif()

# 当前界面源码没有 Q_OBJECT，不需要 moc；若将来加了 Q_OBJECT 信号槽类，删掉这一行重新启用 AUTOMOC。
set(CMAKE_AUTOMOC OFF)
qt_standard_project_setup()
set(CMAKE_AUTORCC ON)
qt_add_executable(charging_ui WIN32
    main.cpp
    mainwindow.cpp mainwindow.h
    pages.cpp pages.h
    displaytext.cpp displaytext.h
    resources/resources.qrc
)
target_link_libraries(charging_ui PRIVATE Qt6::Widgets charging_data charging_core)
set_target_properties(charging_ui PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
