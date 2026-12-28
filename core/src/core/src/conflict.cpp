#include "core/conflict.h"

#include <limits>

#include "core/state_machine.h"

namespace t06 {

bool overlaps(const TimeRange &a, const TimeRange &b) {
    return a.startAt < b.endAt && b.startAt < a.endAt;
}

bool overlapsWithBuffer(const Interval &existing, const TimeRange &proposed,
                        int proposedBufferMinutes) {
    const TimeRange occupied{existing.startAt, existing.occupiedUntil()};
    // 拟约占用截止时刻同样做饱和加法，避免 endAt + buffer 溢出未定义行为。
    std::int64_t proposedUntil = 0;
    if (!checkedAdd(proposed.endAt, proposedBufferMinutes, proposedUntil)) {
        proposedUntil = std::numeric_limits<std::int64_t>::max();
    }
    const TimeRange proposedOccupied{proposed.startAt, proposedUntil};
    return overlaps(occupied, proposedOccupied);
}

ConflictResult findConflict(const std::vector<Interval> &existing,
                            const TimeRange &proposed, int proposedBufferMinutes) {
    ConflictResult result;
    if (!proposed.valid() || proposedBufferMinutes < 0) {
        return result;  // 非法输入由调用方先校验，这里保守返回“无冲突”
    }
    for (const Interval &item : existing) {
        if (item.bufferMinutes < 0) continue;
        if (overlapsWithBuffer(item, proposed, proposedBufferMinutes)) {
            result.conflict = true;
            result.conflictReservationId = item.reservationId;
            return result;
        }
    }
    return result;
}

ConflictResult findConflictInReservations(const std::vector<ReservationRecord> &reservations,
                                          std::int64_t chargerId,
                                          const TimeRange &proposed, int proposedBufferMinutes) {
    std::vector<Interval> intervals;
    for (const ReservationRecord &r : reservations) {
        if (r.chargerId != chargerId || !isActiveReservation(r.status)) continue;
        intervals.push_back(Interval{r.id, r.startAt, r.endAt, r.bufferMinutes});
    }
    return findConflict(intervals, proposed, proposedBufferMinutes);
}

Result<void> validateReservationRecord(const ReservationRecord &record) {
    if (record.id <= 0 || record.chargerId <= 0 || record.plate.empty()) {
        return Result<void>::failure(ErrorCode::InvalidInput, "预约记录 id/桩号/车牌非法");
    }
    if (!TimeRange{record.startAt, record.endAt}.valid()) {
        return Result<void>::failure(ErrorCode::InvalidInput, "预约区间须满足 startAt < endAt 且非负");
    }
    if (record.bufferMinutes < 0 || record.createdAt < 0) {
        return Result<void>::failure(ErrorCode::InvalidInput, "缓冲快照或创建时刻不能为负");
    }
    std::int64_t occupiedUntil = 0;
    if (!checkedAdd(record.endAt, record.bufferMinutes, occupiedUntil)) {
        return Result<void>::failure(ErrorCode::Overflow, "预约缓冲占位截止时刻溢出");
    }
    return Result<void>::success();
}

}  // namespace t06
