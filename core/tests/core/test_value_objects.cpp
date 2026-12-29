#include "test_support.h"

#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

#include "core/charger.h"
#include "core/core.h"

namespace t06 {
namespace test {

namespace {

TariffConfig sampleConfig() {
    TariffConfig config;
    config.bands = {
        TariffBand{0, 480, 30, "谷段"},
        TariffBand{480, 1080, 45, "平段"},
        TariffBand{1080, 1440, 60, "峰段"}
    };
    config.holidays = {HolidayRule{"2026-10-01", 120, "国庆"}};
    return config;
}

}  // namespace

void runValueObjectTests() {
    runner().section("值对象 Money / TimeRange / 安全整数运算");

    CHECK_EQ(Money::fromCents(0).cents(), 0);
    CHECK(Money(5) + Money(5) == Money(10));
    CHECK(Money(5) < Money(6));
    CHECK(Money(6) - Money(5) == Money(1));
    CHECK(Money(5) == Money(5));

    bool threw = false;
    try {
        Money invalid(-1);
        (void)invalid;
    } catch (const std::invalid_argument &) {
        threw = true;
    }
    CHECK_MSG(threw, "Money 构造负数必须抛异常");

    threw = false;
    try {
        (void)(Money(std::numeric_limits<std::int64_t>::max()) + Money(1));
    } catch (const std::overflow_error &) {
        threw = true;
    }
    CHECK_MSG(threw, "Money 加法溢出必须抛异常");

    CHECK(TimeRange{100, 120}.valid());
    CHECK(!TimeRange{100, 100}.valid());
    CHECK(!TimeRange{120, 100}.valid());
    CHECK(!TimeRange{-1, 100}.valid());
    CHECK(TimeRange{1430, 1470}.valid());  // 跨午夜合法

    Result<TimeRange> created = TimeRange::create(100, 120);
    CHECK(created.ok());
    if (created.ok()) {
        CHECK_EQ(created->startAt, 100);
        CHECK_EQ(created->endAt, 120);
        CHECK_EQ(created->minutes(), 20);
    }
    Result<TimeRange> sameMinute = TimeRange::create(100, 100);
    CHECK(!sameMinute.ok());
    CHECK(sameMinute.error == ErrorCode::InvalidInput);
    CHECK(sameMinute.message.find("startAt") != std::string::npos);
    CHECK(TimeRange::create(120, 100).error == ErrorCode::InvalidInput);
    CHECK(TimeRange::create(-1, 100).error == ErrorCode::InvalidInput);

    std::int64_t out = 0;
    CHECK(checkedAdd(10, 20, out) && out == 30);
    CHECK(!checkedAdd(std::numeric_limits<std::int64_t>::max(), 1, out));
    CHECK(checkedMul(-3, -4, out) && out == 12);
    CHECK(!checkedMul(std::numeric_limits<std::int64_t>::min(), -1, out));
    CHECK(!checkedMul(-1, std::numeric_limits<std::int64_t>::min(), out));
    CHECK(checkedMul(0, std::numeric_limits<std::int64_t>::max(), out) && out == 0);

    runner().section("Charger 抽象基类与 FastCharger / SlowCharger");
    ChargerRecord fastRecord{1, "HW-F01", "京沪高速服务区", SiteType::Highway,
                             ChargerKind::Fast, 120000, ChargerState::Idle};
    ChargerRecord slowRecord{2, "UR-S01", "城区充电站", SiteType::Urban,
                             ChargerKind::Slow, 7000, ChargerState::Idle};
    Result<std::unique_ptr<Charger>> f = makeCharger(fastRecord);
    Result<std::unique_ptr<Charger>> s = makeCharger(slowRecord);
    CHECK(f.ok());
    CHECK(s.ok());
    if (f.ok() && s.ok()) {
        CHECK((*f)->kind() == ChargerKind::Fast);
        CHECK((*s)->kind() == ChargerKind::Slow);
        CHECK_EQ((*f)->ratedPowerW(), 120000);  // 功率来自记录，不写死
        CHECK_EQ((*s)->ratedPowerW(), 7000);
        CHECK_EQ((*f)->id(), 1);
        CHECK_EQ((*f)->code(), std::string("HW-F01"));
        CHECK((*f)->siteType() == SiteType::Highway);

        // 多态遍历：通过基类指针访问派生类实现
        std::vector<Charger *> chargers{f->get(), s->get()};
        int totalPower = 0;
        for (const Charger *c : chargers) totalPower += c->ratedPowerW();
        CHECK_EQ(totalPower, 127000);

        (*f)->setState(ChargerState::Reserved);
        CHECK((*f)->state() == ChargerState::Reserved);
    }
    ChargerRecord badRecord = fastRecord;
    badRecord.ratedPowerW = -1;
    CHECK(makeCharger(badRecord).error == ErrorCode::InvalidInput);
    badRecord = fastRecord;
    badRecord.ratedPowerW = 0;
    CHECK(makeCharger(badRecord).error == ErrorCode::InvalidInput);  // 与 schema rated_power_w > 0 一致
    badRecord = fastRecord;
    badRecord.id = 0;
    CHECK(makeCharger(badRecord).error == ErrorCode::InvalidInput);

    // D2：额定功率与初始状态逐条来自桩记录，不存在写死的固定瓦数
    ChargerRecord anotherFast = fastRecord;
    anotherFast.id = 3;
    anotherFast.code = "HW-F02";
    anotherFast.ratedPowerW = 60000;
    anotherFast.state = ChargerState::FaultMaintenance;
    ChargerRecord anotherSlow = slowRecord;
    anotherSlow.id = 4;
    anotherSlow.code = "UR-S02";
    anotherSlow.ratedPowerW = 11000;
    ChargerRecord thirdFast = fastRecord;
    thirdFast.id = 5;
    thirdFast.ratedPowerW = 240000;
    Result<std::unique_ptr<Charger>> f2 = makeCharger(anotherFast);
    Result<std::unique_ptr<Charger>> s2 = makeCharger(anotherSlow);
    Result<std::unique_ptr<Charger>> f3 = makeCharger(thirdFast);
    CHECK(f2.ok() && s2.ok() && f3.ok());
    if (f2.ok() && s2.ok() && f3.ok()) {
        CHECK((*f2)->kind() == ChargerKind::Fast);
        CHECK_EQ((*f2)->ratedPowerW(), 60000);
        CHECK((*s2)->kind() == ChargerKind::Slow);
        CHECK_EQ((*s2)->ratedPowerW(), 11000);
        CHECK_EQ((*f3)->ratedPowerW(), 240000);
        CHECK((*f2)->state() == ChargerState::FaultMaintenance);  // 状态来自记录
        CHECK((*f2)->code() == std::string("HW-F02"));
        CHECK((*f2)->siteName() == std::string("京沪高速服务区"));
        // 同类型桩功率可不同：均已记录值而非类型常量
        CHECK((*f2)->ratedPowerW() != (*f3)->ratedPowerW());
    }
    badRecord = fastRecord;
    badRecord.code.clear();
    CHECK(makeCharger(badRecord).error == ErrorCode::InvalidInput);
    badRecord = fastRecord;
    badRecord.siteName.clear();
    CHECK(makeCharger(badRecord).error == ErrorCode::InvalidInput);

    runner().section("ErrorCode / 中文显示映射");
    CHECK(std::string(errorMessage(ErrorCode::Conflict)).find("冲突") != std::string::npos);
    CHECK(std::string(displayName(ChargerState::FaultMaintenance)) == "故障维修");
    CHECK(std::string(displayName(ReservationStatus::Pending)) == "待签到");
    CHECK(std::string(displayName(CloseReason::FaultFinish)) == "故障停充结算");
    CHECK(std::string(displayName(FeeKind::HolidayPremium)) == "节假日加价");
    CHECK(std::string(displayName(SiteType::Highway)) == "高速服务区");

    Result<int> r = Result<int>::conflict(42);
    CHECK(r.error == ErrorCode::Conflict);
    CHECK(r.conflictReservationId.has_value() && *r.conflictReservationId == 42);
    CHECK(!r.ok());
    CHECK(Result<int>::success(7).ok());
    CHECK(Result<void>::success().ok());

    runner().section("配置校验 validateTariffConfig");
    CHECK(validateTariffConfig(sampleConfig()).ok());

    TariffConfig bad = sampleConfig();
    bad.bands[0].endMinuteOfDay = 470;  // 留空
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    bad = sampleConfig();
    bad.bands[1].startMinuteOfDay = 470;  // 重叠
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    bad = sampleConfig();
    bad.bands.clear();
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    bad = sampleConfig();
    bad.bands[0].rateCentsPerKwh = -1;
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    bad = sampleConfig();
    bad.holidays[0].percent = 99;
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    bad = sampleConfig();
    bad.holidays[0].date = "2026-02-30";
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    bad = sampleConfig();
    bad.holidays.push_back(HolidayRule{"2026-10-01", 150, "重复"});
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    bad = sampleConfig();
    bad.graceMinutes = -1;
    CHECK(validateTariffConfig(bad).error == ErrorCode::InvalidInput);

    runner().section("Asia/Shanghai 本地时间转换");
    ShanghaiLocalTimeConverter converter;
    LocalMinute epoch0 = converter.toLocal(0);
    CHECK_EQ(epoch0.year, 1970);
    CHECK_EQ(epoch0.month, 1);
    CHECK_EQ(epoch0.day, 1);
    CHECK_EQ(epoch0.minuteOfDay, 8 * 60);  // UTC 1970-01-01 00:00 = 上海 08:00

    const LocalMinute holidayMorning{2026, 10, 1, 9 * 60 + 30};
    const std::int64_t holidayEpoch = converter.toEpoch(holidayMorning);
    const LocalMinute back = converter.toLocal(holidayEpoch);
    CHECK_EQ(back.dateString(), std::string("2026-10-01"));
    CHECK_EQ(back.minuteOfDay, 9 * 60 + 30);
    CHECK_EQ(converter.toEpoch(back), holidayEpoch);

    CHECK(isValidDateString("2024-02-29"));  // 闰年
    CHECK(!isValidDateString("2026-02-29"));
    CHECK(!isValidDateString("2026-13-01"));
    CHECK(!isValidDateString("2026/10/01"));
}

}  // namespace test
}  // namespace t06
