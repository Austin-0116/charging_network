#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "charging_data/unit_of_work.h"

namespace charging::data {

// 与 data/sql/seed.sql 的 8 个桩一一对应（ID 1..8，全部 Idle）。
std::vector<t06::ChargerRecord> makeSeedChargerRecords();

// 单连接、进程内的 IUnitOfWork，供单测和 --inmemory 演示使用，不冒充 MySQL 验收。
// 事务用整库快照实现：begin 保存副本，提交丢弃副本，回滚恢复副本。
// 同一实例的方法用互斥量串行；它不提供多连接隔离级别语义，不能替代 D4 的 MySQL 并发验证。
class InMemoryUnitOfWork final : public IUnitOfWork {
public:
    // 默认种子：8 个与 seed.sql 相同的 Idle 桩，0 条预约。
    InMemoryUnitOfWork();
    // 自定义夹具：chargers 原顺序即 id 排序；reservations 可为空。
    explicit InMemoryUnitOfWork(std::vector<t06::ChargerRecord> chargers,
                                std::vector<t06::ReservationRecord> reservations = {},
                                std::vector<t06::WorkOrder> workOrders = {});
    ~InMemoryUnitOfWork() override = default;

    InMemoryUnitOfWork(const InMemoryUnitOfWork &) = delete;
    InMemoryUnitOfWork &operator=(const InMemoryUnitOfWork &) = delete;

    t06::Result<std::vector<t06::ChargerRecord>> listChargers(
        std::optional<t06::SiteType> siteType = std::nullopt,
        std::optional<t06::ChargerState> state = std::nullopt) override;
    t06::Result<std::vector<t06::ReservationRecord>> listReservations(
        std::optional<std::int64_t> chargerId = std::nullopt,
        std::optional<std::string> plate = std::nullopt,
        std::optional<t06::ReservationStatus> status = std::nullopt) override;

    t06::Result<void> beginTransaction() override;
    t06::Result<void> commitTransaction() override;
    void rollbackTransaction() noexcept override;

    t06::Result<t06::ChargerRecord> lockChargerForUpdate(std::int64_t chargerId) override;
    t06::Result<t06::ChargerRecord> expireOverdueForCharger(
        std::int64_t chargerId, std::int64_t now) override;
    t06::Result<std::vector<t06::ReservationRecord>>
    listActiveReservationsForChargerForUpdate(std::int64_t chargerId) override;
    t06::Result<std::int64_t> insertReservation(const t06::ReservationRecord &record) override;

    t06::Result<t06::ReservationRecord> getReservation(std::int64_t reservationId) override;
    t06::Result<void> updateReservation(const t06::ReservationRecord &record) override;
    t06::Result<void> updateChargerState(std::int64_t chargerId, t06::ChargerState state) override;
    t06::Result<void> insertFeeLines(std::int64_t reservationId,
                                     const std::vector<t06::FeeLine> &lines) override;
    t06::Result<std::vector<t06::FeeLine>> listFeeLines(std::int64_t reservationId) override;
    t06::Result<std::vector<t06::WorkOrder>> listWorkOrders() override;

private:
    struct FeeLineRow {
        std::int64_t reservationId = 0;
        t06::FeeLine line;
    };
    struct Snapshot {
        std::vector<t06::ChargerRecord> chargers;
        std::vector<t06::ReservationRecord> reservations;
        std::vector<FeeLineRow> feeLines;
        std::vector<t06::WorkOrder> workOrders;
        std::int64_t nextReservationId = 1;
    };

    std::size_t findChargerIndex(std::int64_t chargerId) const;

    mutable std::mutex mutex_;
    std::vector<t06::ChargerRecord> chargers_;
    std::vector<t06::ReservationRecord> reservations_;
    std::vector<FeeLineRow> feeLines_;
    std::vector<t06::WorkOrder> workOrders_;
    std::int64_t nextReservationId_ = 1;
    bool inTransaction_ = false;
    std::optional<Snapshot> snapshot_;
};

} // namespace charging::data
