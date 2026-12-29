#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "types.h"

namespace charging::data {

class IUnitOfWork;

// D2 数据层对 UI 的唯一业务入口（本轮只实现 listChargers / listReservations / reserve）。
// - 不依赖 Qt Widgets；所有失败都用 Result 的 ErrorCode + 中文 message。
// - 不自己读系统时间：now 一律由调用方显式传入（epoch 分钟）。
// - reserve 在一个事务中按序：锁 charger 行 → 回收该桩过期预约 → 当前读活跃预约
//   → validateReserve → 含缓冲冲突检测（旧单 buffer 快照 + 新单配置 buffer）
//   → INSERT Pending → COMMIT；任何失败/异常由作用域守卫 ROLLBACK，桩状态保持不变。
// - listChargers 的过滤参数为 nullopt 表示不过滤，结果按 id 升序。
// - listReservations 可按 chargerId / plate（精确匹配）/ status 过滤，
//   按 chargerId、startAt、id 升序返回全部状态（过期回收是写用例的职责，不是查询的副作用）。
class ChargingService final {
public:
    // unitOfWork 的生命周期由调用方保证长于本对象；config 为严格校验后的费率配置。
    ChargingService(IUnitOfWork &unitOfWork, t06::TariffConfig config);

    t06::Result<std::vector<t06::ChargerRecord>> listChargers(
        std::optional<t06::SiteType> siteType = std::nullopt,
        std::optional<t06::ChargerState> state = std::nullopt);

    t06::Result<std::vector<t06::ReservationRecord>> listReservations(
        std::optional<std::int64_t> chargerId = std::nullopt,
        std::optional<std::string> plate = std::nullopt,
        std::optional<t06::ReservationStatus> status = std::nullopt);

    // 成功：返回新预约 id，status=Pending，createdAt=now，
    // bufferMinutes=config.defaultBufferMinutes（创建时快照），不修改 charger.state。
    // 失败：InvalidInput / ChargerNotFound / IllegalChargerState / Conflict / DatabaseFailure。
    // Conflict 时 conflictReservationId 必有值。
    t06::Result<std::int64_t> reserve(std::int64_t chargerId, std::string plate,
                                      std::int64_t startAt, std::int64_t endAt, std::int64_t now);

    const t06::TariffConfig &tariffConfig() const { return config_; }

private:
    IUnitOfWork &unitOfWork_;
    t06::TariffConfig config_;
};

} // namespace charging::data
