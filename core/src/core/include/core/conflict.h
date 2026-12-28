#pragma once

#include <vector>

#include "core/types.h"

// ============================================================
// 同桩含缓冲区间冲突检测
//
// 依据：
// - T06-充电网6天设计书.md §2.1 冲突公式与缓冲快照
// - T06-充电网10天从零学习与实施方案.md §4.3 overlaps / §7.1 验收 F02
//
// 公式（只比较同一桩的活跃预约）：
//   new.startAt < old.endAt + old.bufferMinutes
//   && old.startAt < new.endAt + new.bufferMinutes  → 冲突
// buffer=0 时首尾相接不冲突；buffer=10 时 16:00-17:00 占到 17:10，
// 17:05 冲突、17:10 可行。跨天合法，全程使用 epoch 分钟整数。
// ============================================================

namespace t06 {

// 两个闭开区间是否重叠：a.start < b.end && b.start < a.end。
bool overlaps(const TimeRange &a, const TimeRange &b);

// 提案区间加自身缓冲后，与已有占用区间是否重叠。
bool overlapsWithBuffer(const Interval &existing, const TimeRange &proposed, int proposedBufferMinutes);

// 在已有同桩活跃占用列表中找第一个冲突，返回冲突预约 id（供 UI 提示）。
// 调用方负责先按 chargerId 过滤、并排除 Completed/Cancelled/Expired（见 isActiveReservation）。
ConflictResult findConflict(const std::vector<Interval> &existing,
                            const TimeRange &proposed, int proposedBufferMinutes);

// 便捷重载：先按 chargerId 过滤并排除非活跃状态，再构造占用区间调用 findConflict。
ConflictResult findConflictInReservations(const std::vector<ReservationRecord> &reservations,
                                          std::int64_t chargerId,
                                          const TimeRange &proposed, int proposedBufferMinutes);

// 预约记录是否合法（startAt < endAt、buffer >= 0、createdAt >= 0 等）。
Result<void> validateReservationRecord(const ReservationRecord &record);

}  // namespace t06
