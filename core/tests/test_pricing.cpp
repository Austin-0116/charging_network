#include "test_support.h"

#include <limits>
#include <stdexcept>
#include <vector>

#include "core.h"

namespace t06 {
namespace test {

namespace {

EnergySlice makeSlice(std::int64_t wh, int rate, int percent = 100,
                      std::string holidayName = {}) {
    EnergySlice s;
    s.startAt = 0;
    s.endAt = 1;
    s.wh = wh;
    s.rateCentsPerKwh = rate;
    s.holidayPercent = percent;
    s.holidayName = std::move(holidayName);
    return s;
}

TariffConfig slicingConfig() {
    TariffConfig config;
    config.bands = {
        TariffBand{0, 480, 30, "谷段"},
        TariffBand{480, 1380, 45, "平段"},
        TariffBand{1380, 1440, 60, "峰段"}  // 23:00 起峰段，便于验证跨峰谷边界切片
    };
    config.holidays = {HolidayRule{"2026-10-01", 120, "国庆"}};
    return config;
}

}  // namespace

void runPricingTests() {
    runner().section("设计书 §3.2 三个可核验算例（整单一次舍入）");
    // 两段各 500Wh，45 分/kWh，普通日：N=4,500,000 -> 45 分（逐段舍入会错成 46 分）
    {
        std::vector<EnergySlice> slices{makeSlice(500, 45), makeSlice(500, 45)};
        Result<EnergyCharge> charge = computeEnergyCharge(slices);
        CHECK(charge.ok());
        if (charge.ok()) {
            CHECK_EQ(charge->totalWh, 1000);
            CHECK_EQ(charge->energyCents.cents(), 45);
            CHECK_EQ(charge->energyBaseCents.cents(), 45);
            CHECK_EQ(charge->holidayPremiumCents.cents(), 0);
            // 错误口径对照：逐片先舍入再相加会得到 46 分，必须与整单一次舍入的 45 分不同
            std::int64_t perSliceRounded = 0;
            for (const EnergySlice &s : slices) {
                perSliceRounded += (s.wh * s.rateCentsPerKwh * s.holidayPercent + 50000) / 100000;
            }
            CHECK_EQ(perSliceRounded, 46);
            CHECK(perSliceRounded != charge->energyCents.cents());
        }
    }
    // 普通 500Wh×45 + 节假日 500Wh×45×120%：N=4,950,000 -> 50 分 = 基础 45 + 加价 5
    {
        std::vector<EnergySlice> slices{makeSlice(500, 45), makeSlice(500, 45, 120, "国庆")};
        Result<EnergyCharge> charge = computeEnergyCharge(slices);
        CHECK(charge.ok());
        if (charge.ok()) {
            CHECK_EQ(charge->energyCents.cents(), 50);
            CHECK_EQ(charge->energyBaseCents.cents(), 45);
            CHECK_EQ(charge->holidayPremiumCents.cents(), 5);
        }
    }
    // 1000Wh × 40 分/kWh -> 40 分
    {
        Result<EnergyCharge> charge = computeEnergyCharge({makeSlice(1000, 40)});
        CHECK(charge.ok());
        if (charge.ok()) CHECK_EQ(charge->energyCents.cents(), 40);
    }

    runner().section("四舍五入边界与溢出保护");
    // N=4,949,900 -> 49；N=4,950,000 -> 50；N=4,950,100 -> 50
    CHECK_EQ(computeEnergyCharge({makeSlice(49499, 1)})->energyCents.cents(), 49);
    CHECK_EQ(computeEnergyCharge({makeSlice(49500, 1)})->energyCents.cents(), 50);
    CHECK_EQ(computeEnergyCharge({makeSlice(49501, 1)})->energyCents.cents(), 50);

    Result<EnergyCharge> overflow = computeEnergyCharge(
        {makeSlice(std::numeric_limits<std::int64_t>::max(), 1, 100)});
    CHECK(overflow.error == ErrorCode::Overflow);
    CHECK(computeEnergyCharge({makeSlice(10, 1, 99)}).error == ErrorCode::InvalidInput);
    CHECK(computeEnergyCharge({makeSlice(-1, 1, 100)}).error == ErrorCode::InvalidInput);

    // 策略接口与 computeEnergyCharge 同口径：失败返回 Result，不抛异常
    TimeOfUsePricingStrategy strategy;
    Result<EnergyCharge> overflowPrice =
        strategy.price({makeSlice(std::numeric_limits<std::int64_t>::max(), 1, 100)});
    CHECK(!overflowPrice.ok());
    CHECK(overflowPrice.error == ErrorCode::Overflow);
    CHECK(overflowPrice.message.find("溢出") != std::string::npos);

    Result<EnergyCharge> invalidPrice = strategy.price({makeSlice(10, 1, 99)});
    CHECK(!invalidPrice.ok());
    CHECK(invalidPrice.error == ErrorCode::InvalidInput);

    Result<EnergyCharge> normalPrice = TimeOfUsePricingStrategy{}.price({makeSlice(1000, 40)});
    CHECK(normalPrice.ok() && normalPrice->energyCents == Money(40));

    runner().section("跨峰谷 / 午夜 / 节假日日期切片");
    const TariffConfig config = slicingConfig();
    const ShanghaiLocalTimeConverter converter;
    // 2026-10-01 22:50 -> 2026-10-02 08:10，120kW 恒定功率
    const std::int64_t start = converter.toEpoch(LocalMinute{2026, 10, 1, 22 * 60 + 50});
    const std::int64_t finish = converter.toEpoch(LocalMinute{2026, 10, 2, 8 * 60 + 10});
    const Result<std::vector<EnergySlice>> sliced =
        buildEnergySlices(start, finish, 120000, config, converter);
    CHECK(sliced.ok());
    if (sliced.ok()) {
        const std::vector<EnergySlice> &slices = *sliced;
        CHECK_EQ(slices.size(), std::size_t(4));  // 23:00、00:00、08:00 三处边界切出 4 片
        std::int64_t sumWh = 0;
        for (const EnergySlice &s : slices) {
            CHECK(s.wh > 0);
            CHECK(s.startAt < s.endAt);
            sumWh += s.wh;
        }
        CHECK_EQ(sumWh, 1120000);  // 120000 * 560 / 60
        if (slices.size() == 4) {
            CHECK_EQ(slices[0].holidayPercent, 120);  // 22:50-23:00 国庆平段
            CHECK_EQ(slices[0].rateCentsPerKwh, 45);
            CHECK_EQ(slices[1].holidayPercent, 120);  // 23:00-00:00 国庆峰段
            CHECK_EQ(slices[1].rateCentsPerKwh, 60);
            CHECK_EQ(slices[2].holidayPercent, 100);  // 00:00-08:00 次日谷段
            CHECK_EQ(slices[2].rateCentsPerKwh, 30);
            CHECK_EQ(slices[3].holidayPercent, 100);  // 08:00-08:10 次日平段
            CHECK_EQ(slices[3].rateCentsPerKwh, 45);
            CHECK_EQ(slices[2].holidayName, std::string(""));
            CHECK_EQ(converter.toLocal(slices[2].startAt).dateString(), std::string("2026-10-02"));
            // 逐片精确预期：起止、Wh、峰谷名称与节假日名称
            CHECK_EQ(slices[0].wh, 20000);   // 10min * 120kW
            CHECK_EQ(slices[1].wh, 120000);  // 60min
            CHECK_EQ(slices[2].wh, 960000);  // 480min
            CHECK_EQ(slices[3].wh, 20000);   // 10min
            CHECK_EQ(slices[0].bandName, std::string("平段"));
            CHECK_EQ(slices[1].bandName, std::string("峰段"));
            CHECK_EQ(slices[2].bandName, std::string("谷段"));
            CHECK_EQ(slices[3].bandName, std::string("平段"));
            CHECK_EQ(slices[0].holidayName, std::string("国庆"));
            CHECK_EQ(slices[1].holidayName, std::string("国庆"));
            CHECK_EQ(slices[0].startAt, start);
            CHECK_EQ(slices[1].startAt, converter.toEpoch(LocalMinute{2026, 10, 1, 23 * 60}));
            CHECK_EQ(slices[1].endAt, converter.toEpoch(LocalMinute{2026, 10, 2, 0}));
            CHECK_EQ(slices[3].endAt, finish);
        }
        // 节假日倍率只作用于 10-01 的切片，不放大普通日切片
        Result<EnergyCharge> chargeResult = TimeOfUsePricingStrategy{}.price(slices);
        CHECK(chargeResult.ok());
        if (chargeResult.ok()) {
            const EnergyCharge &charge = *chargeResult;
            CHECK(charge.energyCents > charge.energyBaseCents);
            CHECK(charge.holidayPremiumCents == charge.energyCents - charge.energyBaseCents);
            // 整单一次舍入的精确预期：
            // N = 20000*45*120 + 120000*60*120 + 960000*30*100 + 20000*45*100
            //   = 3,942,000,000 -> (N+50000)/100000 = 39420 分
            // 基础分子 3,780,000,000 -> 37800 分；加价 = 39420 - 37800 = 1620 分
            CHECK_EQ(charge.totalWh, 1120000);
            CHECK_EQ(charge.energyCents.cents(), 39420);
            CHECK_EQ(charge.energyBaseCents.cents(), 37800);
            CHECK_EQ(charge.holidayPremiumCents.cents(), 1620);
        }
    }

    CHECK(buildEnergySlices(start, start, 120000, config).error == ErrorCode::InvalidInput);
    CHECK(buildEnergySlices(start, finish, 120000, TariffConfig{}).error ==
          ErrorCode::InvalidInput);
    CHECK(buildEnergySlices(start, finish, -1, config, converter).error ==
          ErrorCode::InvalidInput);
    // 电量分子溢出必须返回 Overflow，不静默截断
    const Result<std::vector<EnergySlice>> huge = buildEnergySlices(
        0, 5000000000LL, std::numeric_limits<int>::max(), config, converter);
    CHECK(huge.error == ErrorCode::Overflow);

    // 非空才保留：功率极低、时长不足 1 分钟时向下取整为 0，不产生 0Wh 切片
    const Result<std::vector<EnergySlice>> tiny = buildEnergySlices(
        start, start + 1, 1, config, converter);
    CHECK(tiny.ok());
    if (tiny.ok()) CHECK(tiny->empty());
}

}  // namespace test
}  // namespace t06
