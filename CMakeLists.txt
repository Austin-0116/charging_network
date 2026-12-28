cmake_minimum_required(VERSION 3.21)
project(ChargingNetwork LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    add_compile_options(/utf-8)
endif()
enable_testing()
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets Sql)

# A 的测试子目录自行注册 core_tests。缺少任何子工程时配置直接失败。
add_subdirectory(core/src/core)
add_subdirectory(core/tests/core)
add_subdirectory(data)
target_link_libraries(charging_data PUBLIC charging_core)

# B 的独立工程仅在顶层配置时创建 smoke，集成构建复用同一份测试源码。
add_executable(data_tests data/tests/smoke/d1_data_smoke.cpp)
target_link_libraries(data_tests PRIVATE charging_data)
add_test(NAME data_tests COMMAND data_tests)

add_subdirectory(ui_playC)
