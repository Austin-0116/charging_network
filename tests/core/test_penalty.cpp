#include "test_support.h"

#include <limits>
#include <vector>

#include "core/core.h"

namespace t06 {
namespace test {

namespace {

EnergySlice makeSliceForTest(std::int64_t wh, int rate) {
    return EnergySlice{0, 1, wh, rate, 100, "", "平段"};
}

}  // namespace

void runPenaltyTests() {
    runner().section("超时罚款边界（独立于电价与节假日倍率）");
    const std::int64_t endAt = 1000;
    const int grace = 10;
    const int perMinute = 5;

    Result<PenaltyResult> p = computeOvertimePenalty(1010, endAt, grace, perMinute);
    CHECK(p.ok() && p->overtimeMinutes == 0 && p->penaltyCents == Money(0));
    p = computeOvertimePenalty(1000, endAt, grace, perMinute);
    CHECK(p.ok() && p->overtimeMinutes == 0 && p->penaltyCents == Money(0));
    p = computeOvertimePenalty(1011, endAt, grace, perMinute);
    CHECK(p.ok() && p->overtimeMinutes == 1 && p->penaltyCents == Money(5));
    p = computeOvertimePenalty(1020, endAt, grace, perMinute);
    CHECK(p.ok() && p->overtimeMinutes == 10 && p->penaltyCents == Money(50));

    // 故障中止免罚，即便远超宽限
    p = computeOvertimePenalty(5000, endAt, grace, perMinute, true);
    CHECK(p.ok() && p->overtimeMinutes == 0 && p->penaltyCents == Money(0));

    // 宽限为 0 的边界
    p = computeOvertimePenalty(1001, endAt, 0, perMinute);
    CHECK(p.ok() && p->overtimeMinutes == 1 && p->penaltyCents == Money(5));

    CHECK(computeOvertimePenalty(-1, endAt, grace, perMinute).error ==
          ErrorCode::InvalidInput);
    CHECK(computeOvertimePenalty(1011, endAt, -1, perMinute).error ==
          ErrorCode::InvalidInput);
    CHECK(computeOvertimePenalty(1011, std::numeric_limits<std::int64_t>::max(),
                                 grace, perMinute).error == ErrorCode::Overflow);

    runner().section("固定三行账单与合计对账");
    EnergySlice normal{0, 1, 500, 45, 100, "", "平段"};
    EnergySlice holiday{1, 2, 500, 45, 120, "国庆", "平段"};
    TimeOfUsePricingStrategy pricing;
    PenaltyResult penalty{2, Money(10)};  // 罚款不乘 120%
    Result<Bill> bill = buildBill({normal, holiday}, penalty, pricing);
    CHECK(bill.ok());
    if (bill.ok()) {
        CHECK_EQ(bill->energyWh, 1000);
        CHECK_EQ(bill->energyCents.cents(), 50);
        CHECK_EQ(bill->penaltyCents.cents(), 10);
        CHECK_EQ(bill->totalCents.cents(), 60);
        CHECK_EQ(bill->feeLines.size(), std::size_t(3));

        Money lineSum{0};
        for (std::size_t i = 0; i < bill->feeLines.size(); ++i) {
            CHECK_EQ(bill->feeLines[i].lineNo, static_cast<int>(i + 1));
            lineSum = lineSum + bill->feeLines[i].amountCents;
        }
        CHECK_EQ(bill->feeLines[0].kind, FeeKind::EnergyBase);
        CHECK_EQ(bill->feeLines[0].amountCents.cents(), 45);
        CHECK_EQ(bill->feeLines[1].kind, FeeKind::HolidayPremium);
        CHECK_EQ(bill->feeLines[1].amountCents.cents(), 5);
        CHECK_EQ(bill->feeLines[2].kind, FeeKind::OvertimePenalty);
        CHECK_EQ(bill->feeLines[2].amountCents.cents(), 10);
        CHECK(lineSum == bill->totalCents);
    }

    // 无节假日、无罚款时仍写三行，不适用行金额为 0
    PenaltyResult noPenalty{0, Money(0)};
    Result<Bill> plainBill = buildBill({makeSliceForTest(1000, 40)}, noPenalty, pricing);
    CHECK(plainBill.ok());
    if (plainBill.ok()) {
        CHECK_EQ(plainBill->feeLines.size(), std::size_t(3));
        CHECK_EQ(plainBill->feeLines[0].amountCents.cents(), 40);
        CHECK_EQ(plainBill->feeLines[1].amountCents.cents(), 0);
        CHECK_EQ(plainBill->feeLines[2].amountCents.cents(), 0);
        CHECK_EQ(plainBill->totalCents.cents(), 40);
    }
}

}  // namespace test
}  // namespace t06
