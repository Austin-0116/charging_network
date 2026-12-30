#include "test_support.h"

#include <limits>
#include <vector>

#include "core.h"

namespace t06 {
namespace test {

namespace {

EnergySlice makeSliceForTest(std::int64_t wh, int rate) {
    return EnergySlice{0, 1, wh, rate, 100, "", "平段"};
}

// 测试用固定结果计价策略：用于构造 buildBill 的总额溢出、行合计不一致等边界。
class FixedPricingStrategy final : public PricingStrategy {
public:
    explicit FixedPricingStrategy(EnergyCharge charge) : charge_(std::move(charge)) {}

    Result<EnergyCharge> price(const std::vector<EnergySlice> &) const override {
        return Result<EnergyCharge>::success(charge_);
    }

private:
    EnergyCharge charge_;
};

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

    // 跨天边界：23:50 结束 + 10 分钟宽限 = 次日 00:00 前不罚，00:01 起计 1 分钟
    const std::int64_t dayT = 30000000;
    const std::int64_t end2350 = dayT + 23 * 60 + 50;
    p = computeOvertimePenalty(dayT + 24 * 60, end2350, 10, perMinute);
    CHECK(p.ok() && p->overtimeMinutes == 0 && p->penaltyCents == Money(0));
    p = computeOvertimePenalty(dayT + 24 * 60 + 1, end2350, 10, perMinute);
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
        // 切片快照随账单返回给 B 直接保存，不在 data 层重算
        CHECK_EQ(bill->slices.size(), std::size_t(2));
        if (bill->slices.size() == 2) {
            CHECK_EQ(bill->slices[0].startAt, normal.startAt);
            CHECK_EQ(bill->slices[0].endAt, normal.endAt);
            CHECK_EQ(bill->slices[0].wh, 500);
            CHECK_EQ(bill->slices[0].rateCentsPerKwh, 45);
            CHECK_EQ(bill->slices[0].holidayPercent, 100);
            CHECK_EQ(bill->slices[1].wh, 500);
            CHECK_EQ(bill->slices[1].holidayPercent, 120);
            CHECK_EQ(bill->slices[1].holidayName, std::string("国庆"));
        }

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

    runner().section("buildBill 错误传播：计价溢出/非法切片/总额溢出均返回 Result，不抛异常");
    // 计费分子溢出：buildBill 直接返回 Overflow
    bool threw = false;
    Result<Bill> overflowBill;
    try {
        overflowBill = buildBill(
            {makeSliceForTest(std::numeric_limits<std::int64_t>::max(), 1)}, noPenalty, pricing);
    } catch (...) {
        threw = true;
    }
    CHECK_MSG(!threw, "buildBill 遇到计费溢出不得抛出异常");
    CHECK(!overflowBill.ok());
    CHECK(overflowBill.error == ErrorCode::Overflow);

    // 非法切片（倍率 99）：原样返回 InvalidInput
    const EnergySlice illegalSlice{0, 1, 10, 1, 99, "", "平段"};
    Result<Bill> illegalBill = buildBill({illegalSlice}, noPenalty, pricing);
    CHECK(!illegalBill.ok());
    CHECK(illegalBill.error == ErrorCode::InvalidInput);

    // 能源费 + 罚款总额相加溢出：由 buildBill 的 checkedAdd 拦截为 Overflow
    EnergyCharge hugeCharge;
    hugeCharge.totalWh = 1;
    hugeCharge.energyBaseCents = Money(std::numeric_limits<std::int64_t>::max());
    hugeCharge.energyCents = Money(std::numeric_limits<std::int64_t>::max());
    hugeCharge.holidayPremiumCents = Money(0);
    FixedPricingStrategy hugePricing(hugeCharge);
    PenaltyResult onePenalty{1, Money(1)};
    Result<Bill> totalOverflow = buildBill({makeSliceForTest(1000, 40)}, onePenalty, hugePricing);
    CHECK(!totalOverflow.ok());
    CHECK(totalOverflow.error == ErrorCode::Overflow);

    // 费用行合计与总额不一致：仍按 Overflow 拒绝，不静默返回错账
    EnergyCharge mismatchCharge;
    mismatchCharge.totalWh = 1;
    mismatchCharge.energyBaseCents = Money(20);
    mismatchCharge.energyCents = Money(10);
    mismatchCharge.holidayPremiumCents = Money(0);
    FixedPricingStrategy mismatchPricing(mismatchCharge);
    Result<Bill> mismatchBill =
        buildBill({makeSliceForTest(1000, 40)}, noPenalty, mismatchPricing);
    CHECK(!mismatchBill.ok());
    CHECK(mismatchBill.error == ErrorCode::Overflow);
}

}  // namespace test
}  // namespace t06
