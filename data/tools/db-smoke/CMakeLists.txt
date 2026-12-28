cmake_minimum_required(VERSION 3.21)
project(db_smoke LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Sql Widgets)

add_executable(db_smoke main.cpp)
target_link_libraries(db_smoke PRIVATE Qt6::Core Qt6::Sql Qt6::Widgets)
