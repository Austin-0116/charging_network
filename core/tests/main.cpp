// ============================================================
// core_tests 入口：纯 C++17 控制台程序，不连 MySQL、不启动 Qt。
// 覆盖 T06-充电网6天设计书.md §7.1 与执行手册 D2-D4 的规则边界。
// ============================================================

#include "test_support.h"

namespace t06 {
namespace test {

void runValueObjectTests();
void runStateMachineTests();
void runConflictTests();
void runPricingTests();
void runPenaltyTests();
void runWorkOrderTests();

}  // namespace test
}  // namespace t06

int main() {
    std::cout << "t06 charging_core 规则自测开始\n";
    t06::test::runValueObjectTests();
    t06::test::runStateMachineTests();
    t06::test::runConflictTests();
    t06::test::runPricingTests();
    t06::test::runPenaltyTests();
    t06::test::runWorkOrderTests();
    return t06::test::runner().summary();
}
