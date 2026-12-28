cmake_minimum_required(VERSION 3.19)
project(ChargingNetwork LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    add_compile_options(/utf-8)
endif()
enable_testing()
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets Sql)

# 和 10-LayeredTaskLab 一样由各子目录定义目标。
# D1 三条线还未合并时，仅在构建目录生成空库，不在 A/B 的目录中写文件。
foreach(layer IN ITEMS core data)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/${layer}/CMakeLists.txt")
        add_subdirectory(src/${layer})
    else()
        message(STATUS "D1: src/${layer} unavailable, building an empty library")
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/empty_${layer}.cpp" "// D1 placeholder\n")
        add_library(charging_${layer} STATIC "${CMAKE_CURRENT_BINARY_DIR}/empty_${layer}.cpp")
        if(layer STREQUAL "data")
            target_link_libraries(charging_data PUBLIC charging_core Qt6::Core PRIVATE Qt6::Sql)
        endif()
    endif()

    # 已有的子工程自行注册 CTest。缺少测试时返回 77，避免误报业务验收通过。
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${layer}/CMakeLists.txt")
        add_subdirectory(tests/${layer})
    else()
        set(testName "${layer}_tests")
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${testName}.cpp"
            "#include <cstdio>\nint main() { std::puts(\"SKIP: tests/${layer} unavailable\"); return 77; }\n")
        add_executable(${testName} "${CMAKE_CURRENT_BINARY_DIR}/${testName}.cpp")
        target_link_libraries(${testName} PRIVATE charging_${layer})
        if(layer STREQUAL "data")
            target_link_libraries(data_tests PRIVATE Qt6::Core Qt6::Sql)
        endif()
        add_test(NAME ${testName} COMMAND ${testName})
        set_tests_properties(${testName} PROPERTIES SKIP_RETURN_CODE 77)
    endif()
endforeach()

# Qt 的自动代码生成仅用于界面，保持 charging_core 为纯 C++。
qt_standard_project_setup()
set(CMAKE_AUTORCC ON)
qt_add_executable(charging_ui WIN32
    src/ui/main.cpp
    src/ui/mainwindow.cpp src/ui/mainwindow.h
    src/ui/pages.cpp src/ui/pages.h
    src/ui/displaytext.cpp src/ui/displaytext.h
    resources/resources.qrc
)
target_link_libraries(charging_ui PRIVATE charging_data Qt6::Widgets)
