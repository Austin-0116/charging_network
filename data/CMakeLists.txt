# T06 数据线 D1/D2：charging_data 库（Qt Core + Qt Sql，不依赖 Widgets）
# 可作为独立工程配置，也可由根工程 add_subdirectory(data) 接入。
cmake_minimum_required(VERSION 3.21)
project(charging_data LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Sql)

# 根工程先 add_subdirectory(core)；独立配置 data/ 时把 charging_core 一并接入，
# 使 data 的公开契约与单元测试不依赖根 CMakeLists.txt。
if(NOT TARGET charging_core)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../core ${CMAKE_BINARY_DIR}/_charging_core_standalone)
endif()

add_library(charging_data STATIC
    src/include/charging_data/database_connection.h
    src/include/charging_data/tariff_config.h
    src/include/charging_data/unit_of_work.h
    src/include/charging_data/in_memory_unit_of_work.h
    src/include/charging_data/mysql_unit_of_work.h
    src/include/charging_data/charging_service.h
    src/database_connection.cpp
    src/tariff_config.cpp
    src/in_memory_unit_of_work.cpp
    src/mysql_unit_of_work.cpp
    src/charging_service.cpp
)

target_compile_features(charging_data PUBLIC cxx_std_17)
target_include_directories(charging_data PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/include)
target_link_libraries(charging_data PUBLIC Qt6::Core Qt6::Sql charging_core)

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

# D2：配置/仓储/ChargingService 单元测试；从任意构建目录都能定位仓库里的费率文件。
add_executable(charging_data_d2_unit_tests tests/d2_tests.cpp)
target_link_libraries(charging_data_d2_unit_tests PRIVATE charging_data)
if(MSVC)
    target_compile_options(charging_data_d2_unit_tests PRIVATE /W4)
else()
    target_compile_options(charging_data_d2_unit_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME charging_data_d2_unit_tests
         COMMAND charging_data_d2_unit_tests ${CMAKE_CURRENT_SOURCE_DIR}/../config/tariff.json)

# D2：真实 MySQL 集成测试。未设置 T06_DB_PASSWORD 时返回 77，由 CTest 记为 Skipped。
add_executable(charging_data_d2_mysql_tests tests/mysql_d2_tests.cpp)
target_link_libraries(charging_data_d2_mysql_tests PRIVATE charging_data)
if(MSVC)
    target_compile_options(charging_data_d2_mysql_tests PRIVATE /W4)
else()
    target_compile_options(charging_data_d2_mysql_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME charging_data_d2_mysql_tests
         COMMAND charging_data_d2_mysql_tests ${CMAKE_CURRENT_SOURCE_DIR}/../config/tariff.json)
set_tests_properties(charging_data_d2_mysql_tests PROPERTIES SKIP_RETURN_CODE 77)


add_executable(charging_data_d3_unit_tests tests/d3_tests.cpp)
target_link_libraries(charging_data_d3_unit_tests PRIVATE charging_data)
if(MSVC)
    target_compile_options(charging_data_d3_unit_tests PRIVATE /W4)
else()
    target_compile_options(charging_data_d3_unit_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME charging_data_d3_unit_tests
         COMMAND charging_data_d3_unit_tests ${CMAKE_CURRENT_SOURCE_DIR}/../config/tariff.json)

add_executable(charging_data_d3_mysql_tests tests/mysql_d3_tests.cpp)
target_link_libraries(charging_data_d3_mysql_tests PRIVATE charging_data)
if(MSVC)
    target_compile_options(charging_data_d3_mysql_tests PRIVATE /W4)
else()
    target_compile_options(charging_data_d3_mysql_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME charging_data_d3_mysql_tests
         COMMAND charging_data_d3_mysql_tests ${CMAKE_CURRENT_SOURCE_DIR}/../config/tariff.json)
set_tests_properties(charging_data_d3_mysql_tests PROPERTIES SKIP_RETURN_CODE 77)
