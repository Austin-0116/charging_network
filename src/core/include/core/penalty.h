#pragma once

#include "core/pricing.h"
#include "core/types.h"

// ============================================================
// 超时占位罚款（独立于电价策略，不乘节假日倍率）
//
// 依据：
// - T06-充电网6天设计书.md §3.3 / §7.1
// - T06-充电网10天从零学习与实施方案.md §2.5
//
// penaltyCents = max(0, finishAt - (endAt + graceMinutes)) * overtimeCentsPerMinute
// 报障中止标注 FaultFinish，免罚（超时分钟与罚款均为 0）。
// ============================================================

namespace t06 {

Result<PenaltyResult> computeOvertimePenalty(std::int64_t finishAt,
                                             std::int64_t endAt,
                                             int graceMinutes,
                                             int overtimeCentsPerMinute,
                                             bool faultTerminated = false);

// 由切片计费结果与罚款拼出固定三行账单，并核对行和 == 总账。
// 任一行金额可为 0，但不省略行；line_no 固定 1=EnergyBase、2=HolidayPremium、3=OvertimePenalty。
Result<Bill> buildBill(const std::vector<EnergySlice> &slices,
                       const PenaltyResult &penalty,
                       const PricingStrategy &pricing);

}  // namespace t06
