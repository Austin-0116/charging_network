# charging_ui（C · 界面线）：Qt Widgets 主程序
# 请从仓库根目录配置，以便同时构建规则层和数据层。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    message(FATAL_ERROR "Open the repository root CMakeLists.txt to build charging_ui.")
endif()

qt_standard_project_setup()
set(CMAKE_AUTORCC ON)
add_library(charging_ui_components OBJECT
    mainwindow.cpp mainwindow.h
    pages.cpp pages.h
    orderactions.h
    mapmodel.cpp mapmodel.h
    displaytext.cpp displaytext.h
)
target_link_libraries(charging_ui_components PUBLIC Qt6::Widgets charging_data)

qt_add_executable(charging_ui WIN32 main.cpp resources/resources.qrc)
target_link_libraries(charging_ui PRIVATE charging_ui_components)
set_target_properties(charging_ui PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

configure_file("${PROJECT_SOURCE_DIR}/config/tariff.json"
               "${CMAKE_BINARY_DIR}/config/tariff.json" COPYONLY)

add_executable(ui_map_tests main.cpp map_tests.cpp resources/resources.qrc)
target_link_libraries(ui_map_tests PRIVATE charging_ui_components)
add_test(NAME ui_map_tests COMMAND ui_map_tests --inmemory -platform offscreen)
set_tests_properties(ui_map_tests PROPERTIES WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 30)

add_executable(ui_order_tests main.cpp order_tests.cpp resources/resources.qrc)
target_link_libraries(ui_order_tests PRIVATE charging_ui_components)
add_test(NAME ui_order_tests COMMAND ui_order_tests --inmemory -platform offscreen)
set_tests_properties(ui_order_tests PROPERTIES WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 30)
