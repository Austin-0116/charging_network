#pragma once

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/types.h"

// ============================================================
// 活跃预约内存索引（plate / chargerId -> 活跃预约 id 集合）
//
// 依据：
// - T06-充电网6天设计书.md §5.3 / §7.1（值必须是集合，不能是单个 id）
// - T06-充电网10天从零学习与实施方案.md §4.10（ActiveOrderIndex 片段、缓存不当真相）
//
// 注意：MySQL 是唯一真相；此索引仅作内存加速，提交成功后更新，
// 启动/重连时从数据库 rebuild。查询返回有序 vector，不暴露可变内部容器。
// ============================================================

namespace t06 {

class ActiveReservationIndex {
public:
    // 仅收录活跃预约（Pending / CheckedIn / Charging）；重复 add 幂等。
    void add(const ReservationRecord &record);
    void remove(std::int64_t reservationId);
    void clear();

    // 从数据库读取的全量记录重建；自动丢弃非活跃记录。
    void rebuild(const std::vector<ReservationRecord> &records);

    std::vector<std::int64_t> byPlate(const std::string &plate) const;
    std::vector<std::int64_t> byCharger(std::int64_t chargerId) const;
    std::size_t size() const { return meta_.size(); }

private:
    struct Entry {
        std::string plate;
        std::int64_t chargerId = 0;
    };

    void eraseFromMaps(const Entry &entry, std::int64_t reservationId);

    std::unordered_map<std::string, std::set<std::int64_t>> byPlate_;
    std::unordered_map<std::int64_t, std::set<std::int64_t>> byCharger_;
    std::unordered_map<std::int64_t, Entry> meta_;
};

}  // namespace t06
