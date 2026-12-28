#pragma once

#include <vector>

#include "core/time_converter.h"
#include "core/types.h"

// ============================================================
// 充电切片、分时/节假日计价策略与配置校验
//
// 依据：
// - T06-充电网6天设计书.md §3.1-3.2 / §3.4 / §4.2 / §7.1
// - T06-充电网10天从零学习与实施方案.md §2.4 / §2.6 / §4.8
//
// 金额公式（全整数，单次舍入）：
//   energyWh = rated_power_w * chargingMinutes / 60
//   N = Σ (wh_i * rate_i * percent_i)
//   energyCents = (N + 50000) / 100000
//   baseCents   = 令全部 percent_i = 100 同式算得
//   holidayPremiumCents = energyCents - baseCents
// 不允许逐片先四舍五入再相加。
// ============================================================

namespace t06 {

// 加载配置后校验（由 data 适配层在启动时调用）：
// - 时段按 minuteOfDay 覆盖全天 [0,1440) 且不重叠，费率为非负整数，名称非空；
// - 倍率 >= 100 的整数，节假日日期格式合法且不重复；
// - checkInLeadMinutes / defaultBufferMinutes / graceMinutes / overtimeCentsPerMinute /
//   highwayPriorityWeight / vipPriorityWeight 均为非负整数。
// 失败时 message 指出具体字段。
Result<void> validateTariffConfig(const TariffConfig &config);

// 按峰谷边界、午夜/日期边界、节假日日期边界切分 [chargingStartedAt, finishAt)。
// 每个切片的 Wh 由累计整数电量差分得到，保证 Σ slice.wh == totalWh；
// 只保留 wh > 0 的非空切片。÷60 向下取整。
Result<std::vector<EnergySlice>> buildEnergySlices(
    std::int64_t chargingStartedAt,
    std::int64_t finishAt,
    int ratedPowerW,
    const TariffConfig &config,
    const ILocalTimeConverter &converter = ShanghaiLocalTimeConverter{});

// 纯函数：按整单一次舍入公式计算基础费、最终能源费与节假日加价。
Result<EnergyCharge> computeEnergyCharge(const std::vector<EnergySlice> &slices);

// 策略接口：业务代码只依赖抽象接口，不在 UI 写 if(时段)。
// 写法对齐 10 天方案 §4.8 与 6 天设计书 §4.2。
// 失败一律返回 Result，不向调用方抛异常（与 core 全局错误边界一致）。
class PricingStrategy {
public:
    virtual ~PricingStrategy() = default;
    virtual Result<EnergyCharge> price(const std::vector<EnergySlice> &slices) const = 0;
};

// 峰谷 + 节假日倍率策略：直接返回 computeEnergyCharge() 的结果（含 Overflow / InvalidInput）。
class TimeOfUsePricingStrategy final : public PricingStrategy {
public:
    Result<EnergyCharge> price(const std::vector<EnergySlice> &slices) const override;
};

}  // namespace t06
