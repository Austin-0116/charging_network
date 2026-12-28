# ============================================================
# charging_core 构建脚本（A · 规则线负责）
#
# 要点：
# 1. 纯 C++17 静态库；不依赖 Qt、Widgets、SQL、JSON 解析库；
# 2. 由 C 的根 CMakeLists.txt 通过 add_subdirectory(src/core) 接入；
# 3. 头文件目录对外 PUBLIC 暴露，供 charging_data 与 core_tests 使用；
#    下游只需 #include "core/core.h" 或具体头文件。
#
# 写法参考 Learning/TestFilesQt/10-LayeredTaskLab/core/CMakeLists.txt，
# 区别是本库连 Qt::Core 都不链接，故使用 CMake 原生 add_library。
# ============================================================

add_library(charging_core STATIC
    include/core/core.h
    include/core/errors.h
    include/core/types.h
    include/core/charger.h
    include/core/state_machine.h
    include/core/conflict.h
    include/core/time_converter.h
    include/core/pricing.h
    include/core/penalty.h
    include/core/work_order.h
    include/core/active_index.h

    src/types.cpp
    src/charger.cpp
    src/state_machine.cpp
    src/conflict.cpp
    src/time_converter.cpp
    src/pricing.cpp
    src/penalty.cpp
    src/work_order.cpp
    src/active_index.cpp
)

target_compile_features(charging_core PUBLIC cxx_std_17)

target_include_directories(charging_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(charging_core PRIVATE /W4)
else()
    target_compile_options(charging_core PRIVATE -Wall -Wextra -pedantic)
endif()
