# T06 数据线 D1：charging_data 最小库（Qt Core + Qt Sql，不依赖 Widgets）
# 可作为独立工程配置，也可由根工程 add_subdirectory(data) 接入。
cmake_minimum_required(VERSION 3.21)
project(charging_data LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Sql)

add_library(charging_data STATIC
    src/include/charging_data/database_connection.h
    src/database_connection.cpp
)

target_compile_features(charging_data PUBLIC cxx_std_17)
target_include_directories(charging_data PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/include)
target_link_libraries(charging_data PUBLIC Qt6::Core Qt6::Sql)

if(MSVC)
    target_compile_options(charging_data PRIVATE /W4)
else()
    target_compile_options(charging_data PRIVATE -Wall -Wextra -Wpedantic)
endif()

# D1 的编译/驱动自测只在 data/ 独立构建时生成；根工程接入后由 C 的 data_tests 接管。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()
    add_executable(charging_data_d1_smoke tests/smoke/d1_data_smoke.cpp)
    target_link_libraries(charging_data_d1_smoke PRIVATE charging_data)
    if(MSVC)
        target_compile_options(charging_data_d1_smoke PRIVATE /W4)
    else()
        target_compile_options(charging_data_d1_smoke PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME charging_data_d1_smoke COMMAND charging_data_d1_smoke)
endif()
