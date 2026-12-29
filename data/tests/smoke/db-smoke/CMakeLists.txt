cmake_minimum_required(VERSION 3.21)
project(db_smoke LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Sql Widgets)

# 使用正式的 charging_data 静态库，验证公开的 probeMySqlConnection() 接口。
get_filename_component(CHARGING_DATA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
add_subdirectory("${CHARGING_DATA_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/charging_data" EXCLUDE_FROM_ALL)

add_executable(db_smoke main.cpp)
# 显式声明公开头文件目录：既给编译器，也方便 Qt Creator 代码模型解析。
target_include_directories(db_smoke PRIVATE "${CHARGING_DATA_ROOT}/src/include")
target_link_libraries(db_smoke PRIVATE charging_data Qt6::Core Qt6::Sql Qt6::Widgets)

if(MSVC)
    target_compile_options(db_smoke PRIVATE /W4)
else()
    target_compile_options(db_smoke PRIVATE -Wall -Wextra -Wpedantic)
endif()
