#include "core/pricing.h"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "core/state_machine.h"

namespace t06 {

Result<void> validateTariffConfig(const TariffConfig &config) {
    if (config.bands.empty()) {
        return Result<void>::failure(ErrorCode::InvalidInput, "配置字段 bands：峰谷时段不能为空");
    }
    std::vector<TariffBand> sorted = config.bands;
    for (const TariffBand &b : sorted) {
        if (b.startMinuteOfDay < 0 || b.endMinuteOfDay > 1440 ||
            b.startMinuteOfDay >= b.endMinuteOfDay) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 bands：时段起止须满足 0 <= start < end <= 1440");
        }
        if (b.rateCentsPerKwh < 0) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 bands.rateCentsPerKwh：费率不能为负");
        }
        if (b.name.empty()) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 bands.name：时段名称不能为空");
        }
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const TariffBand &a, const TariffBand &b) {
                  return a.startMinuteOfDay < b.startMinuteOfDay;
              });
    if (sorted.front().startMinuteOfDay != 0 || sorted.back().endMinuteOfDay != 1440) {
        return Result<void>::failure(ErrorCode::InvalidInput,
                                     "配置字段 bands：时段必须覆盖全天 [0, 1440)");
    }
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i].startMinuteOfDay != sorted[i - 1].endMinuteOfDay) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 bands：全天时段不能重叠或留空");
        }
    }

    std::unordered_map<std::string, int> seenHolidays;
    for (const HolidayRule &h : config.holidays) {
        if (!isValidDateString(h.date)) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 holidays.date：日期格式须为 YYYY-MM-DD 且合法，实际=" +
                                             h.date);
        }
        if (h.percent < 100) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 holidays.percent：倍率百分比必须为 >= 100 的整数");
        }
        if (h.name.empty()) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 holidays.name：节假日名称不能为空");
        }
        if (!seenHolidays.emplace(h.date, h.percent).second) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         "配置字段 holidays.date：节假日日期重复 " + h.date);
        }
    }

    const auto checkNonNegative = [](int value, const char *field) -> Result<void> {
        if (value < 0) {
            return Result<void>::failure(ErrorCode::InvalidInput,
                                         std::string("配置字段 ") + field + "：不能为负");
        }
        return Result<void>::success();
    };
    Result<void> r = checkNonNegative(config.checkInLeadMinutes, "checkInLeadMinutes");
    if (!r.ok()) return r;
    r = checkNonNegative(config.defaultBufferMinutes, "defaultBufferMinutes");
    if (!r.ok()) return r;
    r = checkNonNegative(config.graceMinutes, "graceMinutes");
    if (!r.ok()) return r;
    r = checkNonNegative(config.overtimeCentsPerMinute, "overtimeCentsPerMinute");
    if (!r.ok()) return r;
    r = checkNonNegative(config.highwayPriorityWeight, "highwayPriorityWeight");
    if (!r.ok()) return r;
    r = checkNonNegative(config.vipPriorityWeight, "vipPriorityWeight");
    return r;
}

Result<std::vector<EnergySlice>> buildEnergySlices(
    std::int64_t chargingStartedAt,
    std::int64_t finishAt,
    int ratedPowerW,
    const TariffConfig &config,
    const ILocalTimeConverter &converter) {
    Result<void> cfgCheck = validateTariffConfig(config);
    if (!cfgCheck.ok()) {
        return Result<std::vector<EnergySlice>>::failure(cfgCheck.error, cfgCheck.message);
    }
    if (chargingStartedAt < 0 || finishAt <= chargingStartedAt || ratedPowerW < 0) {
        return Result<std::vector<EnergySlice>>::failure(
            ErrorCode::InvalidInput, "充电区间须满足 0 <= start < finish 且额定功率非负");
    }
    const Result<std::int64_t> totalWh = computeEnergyWh(ratedPowerW, finishAt - chargingStartedAt);
    if (!totalWh.ok()) {
        return Result<std::vector<EnergySlice>>::failure(totalWh.error, totalWh.message);
    }

    // 生成切片边界：午夜 00:00 + 所有峰谷时段起止（本地分钟）。
    // 由于节假日按本地日期切换，日期边界与午夜重合，无需额外边界。
    std::set<int> boundaryMinutes;
    boundaryMinutes.insert(0);
    boundaryMinutes.insert(1440);
    for (const TariffBand &band : config.bands) {
        boundaryMinutes.insert(band.startMinuteOfDay);
        boundaryMinutes.insert(band.endMinuteOfDay);
    }

    std::vector<std::int64_t> boundaries;
    boundaries.push_back(chargingStartedAt);
    boundaries.push_back(finishAt);

    const LocalMinute firstLocal = converter.toLocal(chargingStartedAt);
    int dayCursor = 0;
    while (true) {
        const LocalMinute dayLocal{
            firstLocal.year, firstLocal.month, firstLocal.day + dayCursor, 0
        };
        const std::int64_t dayStart = converter.toEpoch(dayLocal);
        if (dayStart > finishAt) break;
        for (int minute : boundaryMinutes) {
            const std::int64_t candidate = dayStart + minute;
            if (candidate > chargingStartedAt && candidate < finishAt) {
                boundaries.push_back(candidate);
            }
        }
        ++dayCursor;
        if (dayCursor > 100000) {  // 防御性上限，避免非法转换器死循环
            return Result<std::vector<EnergySlice>>::failure(ErrorCode::InvalidInput,
                                                             "时间转换器返回异常日期");
        }
    }
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());

    // 建立本地日期 -> 节假日、本地分钟 -> 费率的查表；按切片起点归属。
    std::unordered_map<std::string, HolidayRule> holidayByDate;
    for (const HolidayRule &h : config.holidays) {
        holidayByDate.emplace(h.date, h);
    }
    std::vector<TariffBand> sortedBands = config.bands;
    std::sort(sortedBands.begin(), sortedBands.end(),
              [](const TariffBand &a, const TariffBand &b) {
                  return a.startMinuteOfDay < b.startMinuteOfDay;
              });

    const auto cumulativeWhAt = [&](std::int64_t at) -> Result<std::int64_t> {
        return computeEnergyWh(ratedPowerW, at - chargingStartedAt);
    };

    std::vector<EnergySlice> slices;
    for (std::size_t i = 1; i < boundaries.size(); ++i) {
        const std::int64_t s = boundaries[i - 1];
        const std::int64_t e = boundaries[i];
        const Result<std::int64_t> whStart = cumulativeWhAt(s);
        const Result<std::int64_t> whEnd = cumulativeWhAt(e);
        if (!whStart.ok() || !whEnd.ok()) {
            return Result<std::vector<EnergySlice>>::failure(ErrorCode::Overflow, "切片电量计算溢出");
        }
        const std::int64_t wh = *whEnd - *whStart;  // 累计整数差分，保证 Σ slice.wh == totalWh
        if (wh <= 0) continue;

        const LocalMinute local = converter.toLocal(s);
        const TariffBand *band = nullptr;
        for (const TariffBand &b : sortedBands) {
            if (local.minuteOfDay >= b.startMinuteOfDay && local.minuteOfDay < b.endMinuteOfDay) {
                band = &b;
                break;
            }
        }
        if (band == nullptr) {
            return Result<std::vector<EnergySlice>>::failure(ErrorCode::InvalidInput,
                                                             "配置字段 bands：未能匹配峰谷时段");
        }
        EnergySlice slice;
        slice.startAt = s;
        slice.endAt = e;
        slice.wh = wh;
        slice.rateCentsPerKwh = band->rateCentsPerKwh;
        slice.bandName = band->name;
        slice.holidayPercent = 100;
        const auto holidayIt = holidayByDate.find(local.dateString());
        if (holidayIt != holidayByDate.end()) {
            slice.holidayPercent = holidayIt->second.percent;
            slice.holidayName = holidayIt->second.name;
        }
        slices.push_back(std::move(slice));
    }

    return Result<std::vector<EnergySlice>>::success(std::move(slices));
}

Result<EnergyCharge> computeEnergyCharge(const std::vector<EnergySlice> &slices) {
    std::int64_t numerator = 0;    // Σ (wh_i * rate_i * percent_i)
    std::int64_t baseNumerator = 0;  // Σ (wh_i * rate_i * 100)
    std::int64_t totalWh = 0;

    for (const EnergySlice &s : slices) {
        if (s.wh < 0 || s.rateCentsPerKwh < 0 || s.holidayPercent < 100) {
            return Result<EnergyCharge>::failure(ErrorCode::InvalidInput,
                                                 "用电切片电量/费率/倍率非法");
        }
        std::int64_t base = 0;
        std::int64_t weighted = 0;
        if (!checkedMul(s.wh, s.rateCentsPerKwh, base) ||
            !checkedMul(base, s.holidayPercent, weighted) ||
            !checkedMul(base, 100, base) ||
            !checkedAdd(numerator, weighted, numerator) ||
            !checkedAdd(baseNumerator, base, baseNumerator) ||
            !checkedAdd(totalWh, s.wh, totalWh)) {
            return Result<EnergyCharge>::failure(ErrorCode::Overflow, "计费整数分子溢出");
        }
    }

    // 四舍五入到分只在整单做一次：(N + 50000) / 100000。
    std::int64_t rounded = 0;
    std::int64_t roundedBase = 0;
    if (!checkedAdd(numerator, 50000, rounded) ||
        !checkedAdd(baseNumerator, 50000, roundedBase)) {
        return Result<EnergyCharge>::failure(ErrorCode::Overflow, "计费舍入前分子溢出");
    }
    const std::int64_t energyCents = rounded / 100000;
    const std::int64_t baseCents = roundedBase / 100000;

    EnergyCharge charge;
    charge.totalWh = totalWh;
    charge.energyBaseCents = Money(baseCents);
    charge.energyCents = Money(energyCents);
    charge.holidayPremiumCents = charge.energyCents - charge.energyBaseCents;
    return Result<EnergyCharge>::success(charge);
}

EnergyCharge TimeOfUsePricingStrategy::price(const std::vector<EnergySlice> &slices) const {
    const Result<EnergyCharge> result = computeEnergyCharge(slices);
    if (!result.ok()) {
        throw std::overflow_error(result.message);
    }
    return *result;
}

}  // namespace t06
