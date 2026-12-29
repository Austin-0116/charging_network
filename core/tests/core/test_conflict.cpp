#include "test_support.h"

#include <limits>
#include <vector>

#include "core/core.h"

namespace t06 {
namespace test {

namespace {

// 冲突命中且返回指定已有预约 id
bool hits(const ConflictResult &result, std::int64_t expectedId) {
    return result.conflict && result.conflictReservationId.has_value() &&
           *result.conflictReservationId == expectedId;
}

ReservationRecord makeRecord(std::int64_t id, std::int64_t chargerId,
                             std::int64_t startAt, std::int64_t endAt, int buffer,
                             ReservationStatus status) {
    ReservationRecord r;
    r.id = id;
    r.chargerId = chargerId;
    r.plate = "京A00001";
    r.startAt = startAt;
    r.endAt = endAt;
    r.bufferMinutes = buffer;
    r.status = status;
    r.createdAt = startAt - 100;
    return r;
}

}  // namespace

void runConflictTests() {
    // 模拟设计书 §2.1 的 16:00-17:00 场景；T 为某日 00:00 的 epoch 分钟
    const std::int64_t T = 30000000;
    const auto at = [&](int hour, int minute) {
        return T + static_cast<std::int64_t>(hour) * 60 + minute;
    };
    const TimeRange from16to17{at(16, 0), at(17, 0)};

    runner().section("基础闭开区间重叠 overlaps");
    CHECK(!overlaps(TimeRange{0, 10}, TimeRange{10, 20}));  // buffer=0 首尾相接不冲突
    CHECK(overlaps(TimeRange{0, 11}, TimeRange{10, 20}));
    CHECK(overlaps(TimeRange{10, 20}, TimeRange{0, 11}));
    CHECK(overlaps(TimeRange{0, 30}, TimeRange{10, 20}));   // 完全包含
    CHECK(overlaps(TimeRange{10, 20}, TimeRange{0, 30}));   // 被包含
    CHECK(overlaps(TimeRange{0, 10}, TimeRange{0, 10}));    // 相等
    CHECK(!overlaps(TimeRange{0, 10}, TimeRange{20, 30}));
    CHECK(overlaps(TimeRange{1430, 1470}, TimeRange{1465, 1490}));  // 跨午夜

    runner().section("D2 真值表 C01-C12：同桩缓冲快照冲突");
    // C01 buffer=0 首尾相接不冲突
    const std::vector<Interval> zeroBuffer{Interval{101, from16to17.startAt, from16to17.endAt, 0}};
    ConflictResult c = findConflict(zeroBuffer, TimeRange{at(17, 0), at(18, 0)}, 0);
    CHECK(!c.conflict && !c.conflictReservationId.has_value());

    // C02 buffer=0 部分重叠
    c = findConflict(zeroBuffer, TimeRange{at(16, 30), at(17, 30)}, 0);
    CHECK(hits(c, 101));

    // C03 默认缓冲 17:05：旧单占位至 17:10 -> 冲突
    const std::vector<Interval> buffered{Interval{102, from16to17.startAt, from16to17.endAt, 10}};
    c = findConflict(buffered, TimeRange{at(17, 5), at(18, 0)}, 10);
    CHECK(hits(c, 102));

    // C04 默认缓冲 17:10：旧单占位到 17:10 为止，左闭右开 -> 不冲突
    c = findConflict(buffered, TimeRange{at(17, 10), at(18, 0)}, 10);
    CHECK(!c.conflict && !c.conflictReservationId.has_value());

    // C05 仅新单带缓冲：旧单 b=0 占位结束于 17:00，新单 17:05 起 -> 不冲突
    c = findConflict(zeroBuffer, TimeRange{at(17, 5), at(18, 0)}, 10);
    CHECK(!c.conflict);

    // C06 仅旧单带缓冲：旧单 b=10 占位至 17:10，新单 17:10 起 b=0 -> 不冲突
    c = findConflict(buffered, TimeRange{at(17, 10), at(18, 0)}, 0);
    CHECK(!c.conflict);

    // C07 有缓冲的部分重叠
    c = findConflict(buffered, TimeRange{at(16, 55), at(17, 30)}, 10);
    CHECK(hits(c, 102));

    // C08 完全包含（新包旧）
    const std::vector<Interval> smallOld{Interval{108, at(16, 30), at(16, 45), 0}};
    c = findConflict(smallOld, TimeRange{at(16, 0), at(17, 0)}, 0);
    CHECK(hits(c, 108));

    // C09 完全包含（旧包新）
    const std::vector<Interval> bigOld{Interval{109, at(16, 0), at(17, 0), 0}};
    c = findConflict(bigOld, TimeRange{at(16, 20), at(16, 40)}, 0);
    CHECK(hits(c, 109));

    // C10 区间相等
    const std::vector<Interval> equalOld{Interval{110, at(16, 0), at(17, 0), 10}};
    c = findConflict(equalOld, TimeRange{at(16, 0), at(17, 0)}, 10);
    CHECK(hits(c, 110));

    // C11 跨午夜重叠：23:30-次日 00:20 b=10 占位至次日 00:30；次日 00:25 起冲突
    const std::vector<Interval> overnight{
        Interval{111, at(23, 30), at(24, 20), 10}};
    c = findConflict(overnight, TimeRange{at(24, 25), at(25, 0)}, 10);
    CHECK(hits(c, 111));

    // C12 跨午夜边界相等：次日 00:30 起不冲突
    c = findConflict(overnight, TimeRange{at(24, 30), at(25, 0)}, 10);
    CHECK(!c.conflict && !c.conflictReservationId.has_value());

    runner().section("D2 真值表 C13-C15：不同桩与活跃状态过滤");
    const ReservationRecord pending131 =
        makeRecord(131, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Pending);

    // C13 不同桩互不影响（同桩同区间仍冲突，作对照）
    CHECK(!findConflictInReservations({pending131}, 2,
                                      TimeRange{at(16, 30), at(17, 30)}, 10)
               .conflict);
    CHECK(hits(findConflictInReservations({pending131}, 1,
                                          TimeRange{at(16, 30), at(17, 30)}, 10),
               131));

    // C14 活跃三态 Pending / CheckedIn / Charging 均冲突，各自返回自己的 id
    struct StatusCase {
        ReservationStatus status;
        std::int64_t id;
    };
    const StatusCase activeCases[] = {
        {ReservationStatus::Pending, 141},
        {ReservationStatus::CheckedIn, 142},
        {ReservationStatus::Charging, 143},
    };
    for (const StatusCase &item : activeCases) {
        const ReservationRecord record =
            makeRecord(item.id, 1, at(16, 0), at(17, 0), 10, item.status);
        const ConflictResult result = findConflictInReservations(
            {record}, 1, TimeRange{at(16, 30), at(17, 30)}, 10);
        CHECK(hits(result, item.id));
    }

    // C15 终态 Completed / Cancelled / Expired 均不占位
    const StatusCase endedCases[] = {
        {ReservationStatus::Completed, 151},
        {ReservationStatus::Cancelled, 152},
        {ReservationStatus::Expired, 153},
    };
    for (const StatusCase &item : endedCases) {
        const ReservationRecord record =
            makeRecord(item.id, 1, at(16, 0), at(17, 0), 10, item.status);
        const ConflictResult result = findConflictInReservations(
            {record}, 1, TimeRange{at(16, 30), at(17, 30)}, 10);
        CHECK(!result.conflict && !result.conflictReservationId.has_value());
    }

    runner().section("D2 真值表 C16-C17：缓冲取记录快照，不取当前配置");
    // C16 旧单创建时 b=10（当前默认已改 0），新单按新配置 b=0：17:05 仍冲突
    const ReservationRecord oldSnapshot10 =
        makeRecord(161, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Pending);
    c = findConflictInReservations({oldSnapshot10}, 1,
                                   TimeRange{at(17, 5), at(18, 0)}, 0);
    CHECK(hits(c, 161));

    // C17 旧单创建时 b=0（当前默认已改 10），新单按新配置 b=10：17:05 不冲突
    const ReservationRecord oldSnapshot0 =
        makeRecord(171, 1, at(16, 0), at(17, 0), 0, ReservationStatus::Pending);
    c = findConflictInReservations({oldSnapshot0}, 1,
                                   TimeRange{at(17, 5), at(18, 0)}, 10);
    CHECK(!c.conflict && !c.conflictReservationId.has_value());

    runner().section("D2 真值表 C18：多条命中返回首个冲突 id");
    const std::vector<Interval> twoHits{
        Interval{7, at(16, 0), at(17, 0), 0},
        Interval{9, at(16, 10), at(17, 0), 0},
    };
    CHECK(hits(findConflict(twoHits, TimeRange{at(16, 0), at(17, 0)}, 0), 7));
    const std::vector<Interval> reverseHits{twoHits[1], twoHits[0]};
    CHECK(hits(findConflict(reverseHits, TimeRange{at(16, 0), at(17, 0)}, 0), 9));

    runner().section("D2 真值表 C19：非法输入先校验、非活跃记录跳过");
    // findConflict 对非法提案保守返回“无冲突”，调用方必须先走 validateReservationRecord
    CHECK(!findConflict(zeroBuffer, TimeRange{at(17, 0), at(17, 0)}, 0).conflict);
    CHECK(!findConflict(zeroBuffer, TimeRange{at(18, 0), at(17, 0)}, 0).conflict);
    CHECK(!findConflict(zeroBuffer, TimeRange{at(17, 0), at(18, 0)}, -1).conflict);
    CHECK(!findConflict({Interval{1, at(16, 0), at(17, 0), -1}},
                        TimeRange{at(17, 0), at(18, 0)}, 0)
               .conflict);
    CHECK(validateReservationRecord(
              makeRecord(1, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Pending))
              .ok());
    CHECK(validateReservationRecord(
              makeRecord(1, 1, at(17, 0), at(17, 0), 10, ReservationStatus::Pending))
              .error == ErrorCode::InvalidInput);
    CHECK(validateReservationRecord(
              makeRecord(1, 1, at(18, 0), at(17, 0), 10, ReservationStatus::Pending))
              .error == ErrorCode::InvalidInput);
    CHECK(validateReservationRecord(
              makeRecord(1, 1, at(16, 0), at(17, 0), -1, ReservationStatus::Pending))
              .error == ErrorCode::InvalidInput);

    // 冲突结果按冻结契约映射为 Result 失败 + 冲突预约 id + 中文提示
    const Result<void> conflictError = Result<void>::conflict(7);
    CHECK(conflictError.error == ErrorCode::Conflict);
    CHECK(conflictError.conflictReservationId.has_value() &&
          *conflictError.conflictReservationId == 7);
    CHECK(conflictError.message.find("冲突") != std::string::npos);

    runner().section("同桩混合输入与缓冲占位溢出回归");
    // 同桩：Pending/CheckedIn/Charging 各一条 + 终态各一条；仅活跃记录参与比较
    std::vector<ReservationRecord> mixed;
    mixed.push_back(makeRecord(11, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Pending));
    mixed.push_back(makeRecord(12, 2, at(16, 0), at(17, 0), 10, ReservationStatus::Pending));
    mixed.push_back(makeRecord(13, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Completed));
    mixed.push_back(makeRecord(14, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Cancelled));
    mixed.push_back(makeRecord(15, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Expired));
    const ConflictResult same =
        findConflictInReservations(mixed, 1, TimeRange{at(17, 5), at(18, 0)}, 10);
    CHECK(hits(same, 11));
    CHECK(findConflictInReservations(mixed, 2, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);
    CHECK(!findConflictInReservations(mixed, 3, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);

    // 记录过期回收（Pending -> Expired）后不再参与冲突
    mixed[0].status = ReservationStatus::Expired;
    CHECK(!findConflictInReservations(mixed, 1, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);

    // 缓冲占位相加溢出：validateReservationRecord 返回 Overflow；
    // findConflict 内部用饱和加法，不产生有符号溢出未定义行为。
    ReservationRecord overflowRecord =
        makeRecord(21, 1, at(16, 0), at(17, 0), 10, ReservationStatus::Pending);
    overflowRecord.endAt = std::numeric_limits<std::int64_t>::max();
    CHECK(validateReservationRecord(overflowRecord).error == ErrorCode::Overflow);
    const std::vector<Interval> saturated{
        Interval{22, from16to17.startAt, std::numeric_limits<std::int64_t>::max(), 10}};
    CHECK(findConflict(saturated, TimeRange{at(17, 5), at(18, 0)}, 10).conflict);
    CHECK(overlapsWithBuffer(saturated[0], TimeRange{at(17, 5), at(18, 0)}, 10));
}

}  // namespace test
}  // namespace t06
