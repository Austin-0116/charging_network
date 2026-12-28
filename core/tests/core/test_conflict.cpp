#include "test_support.h"

#include <limits>
#include <vector>

#include "core/core.h"

namespace t06 {
namespace test {

void runConflictTests() {
    runner().section("基础闭开区间重叠 overlaps");
    CHECK(!overlaps(TimeRange{0, 10}, TimeRange{10, 20}));  // buffer=0 首尾相接不冲突
    CHECK(overlaps(TimeRange{0, 11}, TimeRange{10, 20}));
    CHECK(overlaps(TimeRange{10, 20}, TimeRange{0, 11}));
    CHECK(overlaps(TimeRange{0, 30}, TimeRange{10, 20}));   // 完全包含
    CHECK(overlaps(TimeRange{10, 20}, TimeRange{0, 30}));   // 被包含
    CHECK(overlaps(TimeRange{0, 10}, TimeRange{0, 10}));    // 相等
    CHECK(!overlaps(TimeRange{0, 10}, TimeRange{20, 30}));
    CHECK(overlaps(TimeRange{1430, 1470}, TimeRange{1465, 1490}));  // 跨午夜

    // 以 epoch 分钟 16:00 为基准，模拟设计书 §2.1 的 17:05 / 17:10 真值表
    const std::int64_t base = 30000000;
    const auto at = [&](int hour, int minute) {
        return base + hour * 60 + minute;
    };
    const TimeRange first{at(16, 0), at(17, 0)};  // 16:00-17:00

    runner().section("含缓冲冲突检测（buffer 快照）");
    // buffer=0：首尾相接不冲突
    std::vector<Interval> zeroBuffer{Interval{1, first.startAt, first.endAt, 0}};
    CHECK(!findConflict(zeroBuffer, TimeRange{first.endAt, at(18, 0)}, 0).conflict);
    CHECK(findConflict(zeroBuffer, TimeRange{first.endAt - 1, at(18, 0)}, 0).conflict);

    // buffer=10：16:00-17:00 占位到 17:10，17:05 冲突、17:09 冲突、17:10 可行
    std::vector<Interval> buffered{Interval{7, first.startAt, first.endAt, 10}};
    ConflictResult c = findConflict(buffered, TimeRange{at(17, 5), at(18, 0)}, 10);
    CHECK(c.conflict);
    CHECK(c.conflictReservationId.has_value() && *c.conflictReservationId == 7);
    CHECK(findConflict(buffered, TimeRange{at(17, 9), at(18, 0)}, 10).conflict);
    CHECK(!findConflict(buffered, TimeRange{at(17, 10), at(18, 0)}, 10).conflict);
    CHECK(findConflict(buffered, TimeRange{at(15, 55), at(16, 0)}, 10).conflict);

    // 提案自身缓冲：已有 16:00-17:00 buffer=0，提案 15:55-16:00 带 10 分钟缓冲仍冲突
    CHECK(findConflict(zeroBuffer, TimeRange{at(15, 55), at(16, 0)}, 10).conflict);

    // 完全包含 / 跨午夜缓冲
    const TimeRange overnight{at(23, 50), at(24, 10)};  // 23:50-次日00:10
    std::vector<Interval> night{Interval{9, overnight.startAt, overnight.endAt, 10}};
    CHECK(findConflict(night, TimeRange{at(24, 15), at(24, 30)}, 0).conflict);  // 占到 00:20
    CHECK(!findConflict(night, TimeRange{at(24, 20), at(24, 30)}, 0).conflict);

    runner().section("只比较同桩活跃预约、返回冲突预约 id");
    std::vector<ReservationRecord> records;
    auto makeRecord = [&](std::int64_t id, std::int64_t chargerId,
                          std::int64_t s, std::int64_t e, int buffer,
                          ReservationStatus status) {
        ReservationRecord r;
        r.id = id;
        r.chargerId = chargerId;
        r.plate = "京A00001";
        r.startAt = s;
        r.endAt = e;
        r.bufferMinutes = buffer;
        r.status = status;
        r.createdAt = s - 100;
        return r;
    };
    records.push_back(makeRecord(11, 1, first.startAt, first.endAt, 10, ReservationStatus::Pending));
    records.push_back(makeRecord(12, 2, first.startAt, first.endAt, 10, ReservationStatus::Pending));
    records.push_back(makeRecord(13, 1, first.startAt, first.endAt, 10, ReservationStatus::Completed));
    records.push_back(makeRecord(14, 1, first.startAt, first.endAt, 10, ReservationStatus::Cancelled));
    records.push_back(makeRecord(15, 1, first.startAt, first.endAt, 10, ReservationStatus::Expired));

    const ConflictResult same = findConflictInReservations(
        records, 1, TimeRange{at(17, 5), at(18, 0)}, 10);
    CHECK(same.conflict);
    CHECK(same.conflictReservationId.has_value() && *same.conflictReservationId == 11);

    // 已完成/取消/过期不占位；换成无效状态后同桩不冲突
    records[0].status = ReservationStatus::Expired;
    CHECK(!findConflictInReservations(records, 1, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);
    // 不同桩互不影响
    CHECK(findConflictInReservations(records, 2, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);
    CHECK(!findConflictInReservations(records, 3, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);

    CHECK(validateReservationRecord(records[0]).ok());
    records[0].startAt = records[0].endAt;
    CHECK(validateReservationRecord(records[0]).error == ErrorCode::InvalidInput);
    records[0] = makeRecord(11, 1, first.startAt, first.endAt, 10, ReservationStatus::Pending);
    records[0].bufferMinutes = -1;
    CHECK(validateReservationRecord(records[0]).error == ErrorCode::InvalidInput);

    // 缓冲占位相加溢出：validateReservationRecord 返回 Overflow；
    // findConflict 内部用饱和加法，不产生有符号溢出未定义行为。
    records[0] = makeRecord(11, 1, first.startAt, first.endAt, 10, ReservationStatus::Pending);
    records[0].endAt = std::numeric_limits<std::int64_t>::max();
    CHECK(validateReservationRecord(records[0]).error == ErrorCode::Overflow);
    const std::vector<Interval> saturated{
        Interval{1, first.startAt, std::numeric_limits<std::int64_t>::max(), 10}};
    CHECK(findConflict(saturated, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);
    CHECK(overlapsWithBuffer(saturated[0], TimeRange{at(17, 5), at(18, 0)}, 10));
}

}  // namespace test
}  // namespace t06
