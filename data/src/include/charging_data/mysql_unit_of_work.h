#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QString>

#include "charging_data/database_connection.h"
#include "charging_data/unit_of_work.h"

namespace charging::data {

// 基于 Qt QMYSQL 的真实 MySQL IUnitOfWork。每个实例拥有一个唯一命名连接，
// 仅应由创建它的线程使用；需要并发时创建多个实例。密码只在 create() 的调用栈中传入，
// 不保存到对象字段、日志或仓库文件。
//
// 隔离级别：在连接建立时执行 SET SESSION TRANSACTION ISOLATION LEVEL READ COMMITTED，
// 所以写事务锁桩后 listActiveReservationsForChargerForUpdate 的 FOR UPDATE 是当前读。
// 不自动重连（连接断开后返回 DatabaseFailure，需要调用方重建实例）。
class MySqlUnitOfWork final : public IUnitOfWork {
public:
    // 打开 QMYSQL 连接并设置 READ COMMITTED。失败返回 DatabaseFailure 中文 message。
    // 成功返回的 unique_ptr 析构时会 rollback（若仍有事务）、close 并 removeDatabase。
    static t06::Result<std::unique_ptr<MySqlUnitOfWork>> create(
        const DatabaseConnectionConfig &config, const QString &password);

    ~MySqlUnitOfWork() override;
    MySqlUnitOfWork(const MySqlUnitOfWork &) = delete;
    MySqlUnitOfWork &operator=(const MySqlUnitOfWork &) = delete;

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

    // 只用于测试/diagnostic：当前是否有未提交的本连接事务。
    bool hasActiveTransaction() const noexcept;

private:
    struct Impl;
    explicit MySqlUnitOfWork(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace charging::data
