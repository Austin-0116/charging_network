# ============================================================
# charging_core 构建脚本（A · 规则线负责）
#
# 要点：
# 1. 纯 C++17 静态库；不依赖 Qt、Widgets、SQL、JSON 解析库；
# 2. 由根 CMakeLists.txt 通过 add_subdirectory(core) 接入；
# 3. 头文件与实现平铺在本目录（同 10-LayeredTaskLab 结构），
#    对外 PUBLIC 暴露本目录，下游 #include "core.h" 或具体头文件。
# ============================================================

add_library(charging_core STATIC
    core.h
    errors.h
    types.h
    charger.h
    state_machine.h
    conflict.h
    time_converter.h
    pricing.h
    penalty.h
    work_order.h
    active_index.h

    types.cpp
    charger.cpp
    state_machine.cpp
    conflict.cpp
    time_converter.cpp
    pricing.cpp
    penalty.cpp
    work_order.cpp
    active_index.cpp
)

target_compile_features(charging_core PUBLIC cxx_std_17)

target_include_directories(charging_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

if(MSVC)
    target_compile_options(charging_core PRIVATE /W4)
else()
    target_compile_options(charging_core PRIVATE -Wall -Wextra -pedantic)
endif()

# 自测子目录：注册 core_tests 到 CTest
add_subdirectory(tests)
