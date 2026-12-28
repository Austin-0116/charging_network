#include "core/penalty.h"

#include <utility>

namespace t06 {

Result<PenaltyResult> computeOvertimePenalty(std::int64_t finishAt,
                                             std::int64_t endAt,
                                             int graceMinutes,
                                             int overtimeCentsPerMinute,
                                             bool faultTerminated) {
    if (finishAt < 0 || endAt < 0 || graceMinutes < 0 || overtimeCentsPerMinute < 0) {
        return Result<PenaltyResult>::failure(ErrorCode::InvalidInput, "罚款计算输入参数非法");
    }
    PenaltyResult result;
    if (faultTerminated) {
        return Result<PenaltyResult>::success(result);  // 故障停充、FaultFinish 免罚
    }
    std::int64_t freeUntil = 0;
    if (!checkedAdd(endAt, graceMinutes, freeUntil)) {
        return Result<PenaltyResult>::failure(ErrorCode::Overflow, "宽限截止时刻溢出");
    }
    if (finishAt <= freeUntil) {
        return Result<PenaltyResult>::success(result);  // 恰好在 endAt + grace 不罚
    }
    result.overtimeMinutes = finishAt - freeUntil;
    std::int64_t cents = 0;
    if (!checkedMul(result.overtimeMinutes, overtimeCentsPerMinute, cents)) {
        return Result<PenaltyResult>::failure(ErrorCode::Overflow, "超时罚款计算溢出");
    }
    result.penaltyCents = Money(cents);
    return Result<PenaltyResult>::success(result);
}

Result<Bill> buildBill(const std::vector<EnergySlice> &slices,
                       const PenaltyResult &penalty,
                       const PricingStrategy &pricing) {
    const EnergyCharge charge = pricing.price(slices);
    const Money total = charge.energyCents + penalty.penaltyCents;

    Bill bill;
    bill.energyWh = charge.totalWh;
    bill.energyCents = charge.energyCents;
    bill.penaltyCents = penalty.penaltyCents;
    bill.totalCents = total;
    bill.slices = slices;

    // 固定三行，行号 1/2/3；不适用时金额写 0，不省略行。
    bill.feeLines.push_back(FeeLine{1, FeeKind::EnergyBase, "基础能源费",
                                    charge.energyBaseCents});
    bill.feeLines.push_back(FeeLine{2, FeeKind::HolidayPremium, "节假日加价",
                                    charge.holidayPremiumCents});
    bill.feeLines.push_back(FeeLine{3, FeeKind::OvertimePenalty, "超时罚款",
                                    penalty.penaltyCents});

    Money lineSum{0};
    for (const FeeLine &line : bill.feeLines) {
        lineSum = lineSum + line.amountCents;
    }
    if (!(lineSum == total)) {
        return Result<Bill>::failure(ErrorCode::Overflow, "费用行合计与账单总额不一致");
    }
    return Result<Bill>::success(std::move(bill));
}

}  // namespace t06
