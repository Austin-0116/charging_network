# ============================================================
# core_tests 构建脚本（A · 规则线负责）
#
# 纯 C++17 控制台自测程序，不连数据库、不启动 Qt 窗口；
# 由 C 的根 CMakeLists.txt 通过 add_subdirectory(tests/core) 接入，
# 并用 enable_testing() + add_test() 注册到 CTest。
# 自测程序写法参考 10 天方案 Day2 的 check(condition, message) 断言工具。
# ============================================================

enable_testing()

add_executable(core_tests
    test_support.h
    main.cpp
    test_value_objects.cpp
    test_state_machine.cpp
    test_conflict.cpp
    test_pricing.cpp
    test_penalty.cpp
    test_work_order.cpp
)

target_link_libraries(core_tests PRIVATE
    charging_core
)

if(MSVC)
    target_compile_options(core_tests PRIVATE /W4)
else()
    target_compile_options(core_tests PRIVATE -Wall -Wextra -pedantic)
endif()

add_test(NAME core_tests COMMAND core_tests)
