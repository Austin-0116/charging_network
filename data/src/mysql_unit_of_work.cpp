#include "charging_data/mysql_unit_of_work.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QUuid>
#include <QVariant>
#include <QVariantList>

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "conflict.h"
#include "state_machine.h"

namespace charging::data {
namespace {

using t06::ChargerKind;
using t06::ChargerRecord;
using t06::ChargerState;
using t06::CloseReason;
using t06::ErrorCode;
using t06::FeeKind;
using t06::FeeLine;
using t06::Money;
using t06::ReservationRecord;
using t06::ReservationStatus;
using t06::Result;
using t06::SiteType;
using t06::WorkOrder;
using t06::WorkOrderStatus;

QString sqlSiteType(SiteType value)
{
    switch (value) {
        case SiteType::Highway: return QStringLiteral("Highway");
        case SiteType::Urban: return QStringLiteral("Urban");
    }
    return {};
}

QString sqlChargerState(ChargerState value)
{
    switch (value) {
        case ChargerState::Idle: return QStringLiteral("Idle");
        case ChargerState::Reserved: return QStringLiteral("Reserved");
        case ChargerState::Charging: return QStringLiteral("Charging");
        case ChargerState::FaultMaintenance: return QStringLiteral("FaultMaintenance");
    }
    return {};
}

QString sqlReservationStatus(ReservationStatus value)
{
    switch (value) {
        case ReservationStatus::Pending: return QStringLiteral("Pending");
        case ReservationStatus::CheckedIn: return QStringLiteral("CheckedIn");
        case ReservationStatus::Charging: return QStringLiteral("Charging");
        case ReservationStatus::Completed: return QStringLiteral("Completed");
        case ReservationStatus::Cancelled: return QStringLiteral("Cancelled");
        case ReservationStatus::Expired: return QStringLiteral("Expired");
    }
    return {};
}

QString sqlCloseReason(CloseReason value)
{
    switch (value) {
        case CloseReason::UserFinish: return QStringLiteral("UserFinish");
        case CloseReason::FaultFinish: return QStringLiteral("FaultFinish");
        case CloseReason::UserCancel: return QStringLiteral("UserCancel");
        case CloseReason::FaultCancel: return QStringLiteral("FaultCancel");
        case CloseReason::Expired: return QStringLiteral("Expired");
    }
    return {};
}

std::optional<SiteType> parseSiteType(const QString &text)
{
    if (text == QStringLiteral("Highway")) return SiteType::Highway;
    if (text == QStringLiteral("Urban")) return SiteType::Urban;
    return std::nullopt;
}

std::optional<ChargerKind> parseChargerKind(const QString &text)
{
    if (text == QStringLiteral("Fast")) return ChargerKind::Fast;
    if (text == QStringLiteral("Slow")) return ChargerKind::Slow;
    return std::nullopt;
}

std::optional<ChargerState> parseChargerState(const QString &text)
{
    if (text == QStringLiteral("Idle")) return ChargerState::Idle;
    if (text == QStringLiteral("Reserved")) return ChargerState::Reserved;
    if (text == QStringLiteral("Charging")) return ChargerState::Charging;
    if (text == QStringLiteral("FaultMaintenance")) return ChargerState::FaultMaintenance;
    return std::nullopt;
}

std::optional<ReservationStatus> parseReservationStatus(const QString &text)
{
    if (text == QStringLiteral("Pending")) return ReservationStatus::Pending;
    if (text == QStringLiteral("CheckedIn")) return ReservationStatus::CheckedIn;
    if (text == QStringLiteral("Charging")) return ReservationStatus::Charging;
    if (text == QStringLiteral("Completed")) return ReservationStatus::Completed;
    if (text == QStringLiteral("Cancelled")) return ReservationStatus::Cancelled;
    if (text == QStringLiteral("Expired")) return ReservationStatus::Expired;
    return std::nullopt;
}

std::optional<CloseReason> parseCloseReason(const QString &text)
{
    if (text == QStringLiteral("UserFinish")) return CloseReason::UserFinish;
    if (text == QStringLiteral("FaultFinish")) return CloseReason::FaultFinish;
    if (text == QStringLiteral("UserCancel")) return CloseReason::UserCancel;
    if (text == QStringLiteral("FaultCancel")) return CloseReason::FaultCancel;
    if (text == QStringLiteral("Expired")) return CloseReason::Expired;
    return std::nullopt;
}

QString sqlFeeKind(FeeKind value)
{
    switch (value) {
        case FeeKind::EnergyBase: return QStringLiteral("EnergyBase");
        case FeeKind::HolidayPremium: return QStringLiteral("HolidayPremium");
        case FeeKind::OvertimePenalty: return QStringLiteral("OvertimePenalty");
    }
    return {};
}

std::optional<FeeKind> parseFeeKind(const QString &text)
{
    if (text == QStringLiteral("EnergyBase")) return FeeKind::EnergyBase;
    if (text == QStringLiteral("HolidayPremium")) return FeeKind::HolidayPremium;
    if (text == QStringLiteral("OvertimePenalty")) return FeeKind::OvertimePenalty;
    return std::nullopt;
}

std::optional<WorkOrderStatus> parseWorkOrderStatus(const QString &text)
{
    if (text == QStringLiteral("Open")) return WorkOrderStatus::Open;
    if (text == QStringLiteral("Done")) return WorkOrderStatus::Done;
    return std::nullopt;
}

QVariant int64Value(std::int64_t value)
{
    return QVariant::fromValue<qlonglong>(static_cast<qlonglong>(value));
}

QString errorDetail(const QSqlError &error)
{
    const QString text = error.text().trimmed();
    return text.isEmpty() ? QStringLiteral("驱动未提供错误详情") : text;
}

// 预处理并执行一条 SQL；失败时 errorOut 是带上下文的中文文案（不含密码）。
bool execQuery(QSqlQuery &query, const QString &sql, const QVariantList &binds,
               const QString &context, QString *errorOut)
{
    if (!query.prepare(sql)) {
        *errorOut = context + QStringLiteral("：") + errorDetail(query.lastError());
        return false;
    }
    for (const QVariant &value : binds) {
        query.addBindValue(value);
    }
    if (!query.exec()) {
        *errorOut = context + QStringLiteral("：") + errorDetail(query.lastError());
        return false;
    }
    return true;
}

Result<ChargerRecord> chargerFromQuery(const QSqlQuery &query)
{
    bool ok = false;
    const qlonglong id = query.value(0).toLongLong(&ok);
    const QString code = query.value(1).toString();
    const QString siteName = query.value(2).toString();
    const std::optional<SiteType> siteType = parseSiteType(query.value(3).toString());
    const std::optional<ChargerKind> kind = parseChargerKind(query.value(4).toString());
    bool powerOk = false;
    const int power = query.value(5).toInt(&powerOk);
    const std::optional<ChargerState> state = parseChargerState(query.value(6).toString());
    if (!ok || id <= 0 || code.isEmpty() || siteName.isEmpty() || !siteType.has_value()
        || !kind.has_value() || !powerOk || power <= 0 || !state.has_value()) {
        return Result<ChargerRecord>::failure(
            ErrorCode::DatabaseFailure,
            QStringLiteral("数据库 charger 表记录字段非法（id=%1）").arg(id).toStdString());
    }
    ChargerRecord record;
    record.id = static_cast<std::int64_t>(id);
    record.code = code.toStdString();
    record.siteName = siteName.toStdString();
    record.siteType = *siteType;
    record.kind = *kind;
    record.ratedPowerW = power;
    record.state = *state;
    return Result<ChargerRecord>::success(record);
}

Result<ReservationRecord> reservationFromQuery(const QSqlQuery &query)
{
    const auto invalid = [](const QString &detail) {
        return Result<ReservationRecord>::failure(
            ErrorCode::DatabaseFailure,
            (QStringLiteral("数据库 reservation 表记录字段非法：") + detail).toStdString());
    };

    bool ok = false;
    const qlonglong id = query.value(0).toLongLong(&ok);
    if (!ok || id <= 0) return invalid(QStringLiteral("id"));
    ReservationRecord record;
    record.id = static_cast<std::int64_t>(id);

    const qlonglong chargerId = query.value(1).toLongLong(&ok);
    if (!ok || chargerId <= 0) return invalid(QStringLiteral("charger_id"));
    record.chargerId = static_cast<std::int64_t>(chargerId);
    record.plate = query.value(2).toString().toStdString();

    const qlonglong startAt = query.value(3).toLongLong(&ok);
    if (!ok) return invalid(QStringLiteral("start_at"));
    record.startAt = static_cast<std::int64_t>(startAt);
    const qlonglong endAt = query.value(4).toLongLong(&ok);
    if (!ok) return invalid(QStringLiteral("end_at"));
    record.endAt = static_cast<std::int64_t>(endAt);

    const int bufferMinutes = query.value(5).toInt(&ok);
    if (!ok || bufferMinutes < 0) return invalid(QStringLiteral("buffer_minutes"));
    record.bufferMinutes = bufferMinutes;

    const std::optional<ReservationStatus> status =
        parseReservationStatus(query.value(6).toString());
    if (!status.has_value()) return invalid(QStringLiteral("status"));
    record.status = *status;

    const qlonglong createdAt = query.value(7).toLongLong(&ok);
    if (!ok) return invalid(QStringLiteral("created_at"));
    record.createdAt = static_cast<std::int64_t>(createdAt);

    const auto readOptionalInt64 = [&query](int column, std::optional<std::int64_t> &out) -> bool {
        const QVariant value = query.value(column);
        if (value.isNull()) {
            out.reset();
            return true;
        }
        bool integerOk = false;
        const qlonglong number = value.toLongLong(&integerOk);
        if (!integerOk) return false;
        out = static_cast<std::int64_t>(number);
        return true;
    };
    if (!readOptionalInt64(8, record.checkedInAt)) return invalid(QStringLiteral("checked_in_at"));
    if (!readOptionalInt64(9, record.chargingStartedAt)) {
        return invalid(QStringLiteral("charging_started_at"));
    }
    if (!readOptionalInt64(10, record.closedAt)) return invalid(QStringLiteral("closed_at"));

    const QVariant closeReasonValue = query.value(11);
    if (!closeReasonValue.isNull()) {
        const std::optional<CloseReason> reason = parseCloseReason(closeReasonValue.toString());
        if (!reason.has_value()) return invalid(QStringLiteral("close_reason"));
        record.closeReason = *reason;
    }

    if (!readOptionalInt64(12, record.energyWh)) return invalid(QStringLiteral("energy_wh"));
    if (record.energyWh.has_value() && *record.energyWh < 0) return invalid(QStringLiteral("energy_wh"));

    const auto readOptionalMoney = [&query](int column, std::optional<Money> &out) -> bool {
        const QVariant value = query.value(column);
        if (value.isNull()) {
            out.reset();
            return true;
        }
        bool integerOk = false;
        const qlonglong number = value.toLongLong(&integerOk);
        if (!integerOk || number < 0) return false;
        out = Money(static_cast<std::int64_t>(number));
        return true;
    };
    if (!readOptionalMoney(13, record.energyCents)) return invalid(QStringLiteral("energy_cents"));
    if (!readOptionalMoney(14, record.penaltyCents)) return invalid(QStringLiteral("penalty_cents"));
    if (!readOptionalMoney(15, record.totalCents)) return invalid(QStringLiteral("total_cents"));

    const QVariant snapshot = query.value(16);
    record.energySnapshotJson = snapshot.isNull() ? std::string() : snapshot.toString().toStdString();

    const Result<void> validation = t06::validateReservationRecord(record);
    return Result<ReservationRecord>::success(record);
}

QString reservationColumns()
{
    return QStringLiteral("id, charger_id, plate, start_at, end_at, buffer_minutes, status, created_at, "
                          "checked_in_at, charging_started_at, closed_at, close_reason, energy_wh, "
                          "energy_cents, penalty_cents, total_cents, energy_snapshot_json");
}

Result<FeeLine> feeLineFromQuery(const QSqlQuery &query)
{
    const auto invalid = [](const QString &detail) {
        return Result<FeeLine>::failure(
            ErrorCode::DatabaseFailure,
            (QStringLiteral("数据库 fee_line 表记录字段非法：") + detail).toStdString());
    };
    bool ok = false;
    const int lineNo = query.value(0).toInt(&ok);
    if (!ok || lineNo < 1 || lineNo > 3) return invalid(QStringLiteral("line_no"));
    const std::optional<FeeKind> kind = parseFeeKind(query.value(1).toString());
    if (!kind.has_value()) return invalid(QStringLiteral("kind"));
    const QString description = query.value(2).toString();
    if (description.trimmed().isEmpty()) return invalid(QStringLiteral("description"));
    bool amountOk = false;
    const qlonglong amount = query.value(3).toLongLong(&amountOk);
    if (!amountOk || amount < 0) return invalid(QStringLiteral("amount_cents"));
    FeeLine line;
    line.lineNo = lineNo;
    line.kind = *kind;
    line.description = description.toStdString();
    line.amountCents = Money(static_cast<std::int64_t>(amount));
    return Result<FeeLine>::success(std::move(line));
}

Result<WorkOrder> workOrderFromQuery(const QSqlQuery &query)
{
    const auto invalid = [](const QString &detail) {
        return Result<WorkOrder>::failure(
            ErrorCode::DatabaseFailure,
            (QStringLiteral("数据库 work_order 表记录字段非法：") + detail).toStdString());
    };
    bool ok = false;
    WorkOrder row;
    const qlonglong id = query.value(0).toLongLong(&ok);
    if (!ok || id <= 0) return invalid(QStringLiteral("id"));
    row.id = static_cast<std::int64_t>(id);
    const qlonglong chargerId = query.value(1).toLongLong(&ok);
    if (!ok || chargerId <= 0) return invalid(QStringLiteral("charger_id"));
    row.chargerId = static_cast<std::int64_t>(chargerId);
    const qlonglong reportedAt = query.value(2).toLongLong(&ok);
    if (!ok || reportedAt < 0) return invalid(QStringLiteral("reported_at"));
    row.reportedAt = static_cast<std::int64_t>(reportedAt);
    const int priority = query.value(3).toInt(&ok);
    if (!ok || priority < 0) return invalid(QStringLiteral("priority"));
    row.priority = priority;
    const QVariant vip = query.value(4);
    if (vip.isNull()) return invalid(QStringLiteral("vip_flag"));
    const int vipValue = vip.toInt(&ok);
    if (!ok || (vipValue != 0 && vipValue != 1)) return invalid(QStringLiteral("vip_flag"));
    row.vipFlag = vipValue == 1;
    row.reason = query.value(5).toString().toStdString();
    if (row.reason.empty()) return invalid(QStringLiteral("reason"));
    const std::optional<WorkOrderStatus> status = parseWorkOrderStatus(query.value(6).toString());
    if (!status.has_value()) return invalid(QStringLiteral("status"));
    row.status = *status;
    const QVariant completedAt = query.value(7);
    if (!completedAt.isNull()) {
        const qlonglong value = completedAt.toLongLong(&ok);
        if (!ok) return invalid(QStringLiteral("completed_at"));
        row.completedAt = static_cast<std::int64_t>(value);
    }
    if ((row.status == WorkOrderStatus::Open && row.completedAt.has_value())
        || (row.status == WorkOrderStatus::Done && !row.completedAt.has_value())) {
        return invalid(QStringLiteral("status/completed_at"));
    }
    return Result<WorkOrder>::success(std::move(row));
}

} // namespace

struct MySqlUnitOfWork::Impl {
    QSqlDatabase database;
    QString connectionName;
    bool inTransaction = false;
};

MySqlUnitOfWork::MySqlUnitOfWork(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

MySqlUnitOfWork::~MySqlUnitOfWork()
{
    if (!impl_) {
        return;
    }
    rollbackTransaction();
    const QString connectionName = impl_->connectionName;
    if (impl_->database.isValid()) {
        impl_->database.close();
        impl_->database = QSqlDatabase();
    }
    impl_.reset();
    if (!connectionName.isEmpty()) {
        QSqlDatabase::removeDatabase(connectionName);
    }
}

Result<std::unique_ptr<MySqlUnitOfWork>> MySqlUnitOfWork::create(
    const DatabaseConnectionConfig &config, const QString &password)
{
    using Return = Result<std::unique_ptr<MySqlUnitOfWork>>;
    if (config.host.trimmed().isEmpty() || config.port <= 0 || config.port > 65535
        || config.databaseName.trimmed().isEmpty() || config.userName.trimmed().isEmpty()) {
        return Return::failure(ErrorCode::DatabaseFailure, "MySQL 连接参数非法（host/port/database/user）。");
    }
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QMYSQL"))) {
        return Return::failure(
            ErrorCode::DatabaseFailure,
            (QStringLiteral("Qt 未加载 QMYSQL 驱动。当前可用驱动：")
             + QSqlDatabase::drivers().join(QStringLiteral(", ")))
                .toStdString());
    }

    QString connectionName;
    do {
        connectionName = QStringLiteral("t06_d2_mysql_")
                         + QUuid::createUuid().toString(QUuid::WithoutBraces);
    } while (QSqlDatabase::contains(connectionName));

    QString errorText;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QMYSQL"), connectionName);
        db.setHostName(config.host);
        db.setPort(config.port);
        db.setDatabaseName(config.databaseName);
        db.setUserName(config.userName);
        db.setPassword(password);
        if (!db.open()) {
            errorText = QStringLiteral("打开 MySQL 连接失败：") + errorDetail(db.lastError());
        } else {
            QSqlQuery query(db);
            const QString isolationSql =
                QStringLiteral("SET SESSION TRANSACTION ISOLATION LEVEL READ COMMITTED");
            if (!execQuery(query, isolationSql, {}, QStringLiteral("设置 READ COMMITTED 隔离级别失败"), &errorText)) {
                errorText = QStringLiteral("设置 READ COMMITTED 隔离级别失败：")
                            + errorDetail(query.lastError());
            } else {
                query.finish();
                if (!execQuery(query, QStringLiteral("SET NAMES utf8mb4"), {},
                               QStringLiteral("设置 utf8mb4 会话字符集失败"), &errorText)) {
                    errorText = QStringLiteral("设置 utf8mb4 会话字符集失败：")
                                + errorDetail(query.lastError());
                }
            }
        }
        if (!errorText.isEmpty()) {
            db.close();
        }
    }
    if (!errorText.isEmpty()) {
        QSqlDatabase::removeDatabase(connectionName);
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }

    auto impl = std::make_unique<Impl>();
    impl->database = QSqlDatabase::database(connectionName, false);
    impl->connectionName = connectionName;
    if (!impl->database.isValid() || !impl->database.isOpen()) {
        const QString message = QStringLiteral("MySQL 连接在初始化后不可用。");
        impl->database = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
        return Return::failure(ErrorCode::DatabaseFailure, message.toStdString());
    }
    return Return::success(std::unique_ptr<MySqlUnitOfWork>(new MySqlUnitOfWork(std::move(impl))));
}

bool MySqlUnitOfWork::hasActiveTransaction() const noexcept
{
    return impl_ && impl_->inTransaction;
}

Result<std::vector<ChargerRecord>> MySqlUnitOfWork::listChargers(
    std::optional<SiteType> siteType, std::optional<ChargerState> state)
{
    using Return = Result<std::vector<ChargerRecord>>;
    if (!impl_->database.isOpen()) {
        return Return::failure(ErrorCode::DatabaseFailure, "MySQL 连接已关闭。");
    }
    QString sql = QStringLiteral(
        "SELECT id, code, site_name, site_type, kind, rated_power_w, state FROM charger");
    QStringList conditions;
    QVariantList binds;
    if (siteType.has_value()) {
        conditions << QStringLiteral("site_type = ?");
        binds << sqlSiteType(*siteType);
    }
    if (state.has_value()) {
        conditions << QStringLiteral("state = ?");
        binds << sqlChargerState(*state);
    }
    if (!conditions.isEmpty()) {
        sql += QStringLiteral(" WHERE ") + conditions.join(QStringLiteral(" AND "));
    }
    sql += QStringLiteral(" ORDER BY id ASC");

    QSqlQuery query(impl_->database);
    query.setForwardOnly(true);
    QString errorText;
    if (!execQuery(query, sql, binds, QStringLiteral("读取充电桩失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    std::vector<ChargerRecord> rows;
    while (query.next()) {
        const Result<ChargerRecord> row = chargerFromQuery(query);
        if (!row.ok()) return Return::failure(row.error, row.message);
        rows.push_back(*row);
    }
    return Return::success(std::move(rows));
}

Result<std::vector<ReservationRecord>> MySqlUnitOfWork::listReservations(
    std::optional<std::int64_t> chargerId, std::optional<std::string> plate,
    std::optional<ReservationStatus> status)
{
    using Return = Result<std::vector<ReservationRecord>>;
    if (!impl_->database.isOpen()) {
        return Return::failure(ErrorCode::DatabaseFailure, "MySQL 连接已关闭。");
    }
    QString sql = QStringLiteral("SELECT ") + reservationColumns()
                  + QStringLiteral(" FROM reservation");
    QStringList conditions;
    QVariantList binds;
    if (chargerId.has_value()) {
        conditions << QStringLiteral("charger_id = ?");
        binds << int64Value(*chargerId);
    }
    if (plate.has_value()) {
        conditions << QStringLiteral("plate = ?");
        binds << QString::fromStdString(*plate);
    }
    if (status.has_value()) {
        conditions << QStringLiteral("status = ?");
        binds << sqlReservationStatus(*status);
    }
    if (!conditions.isEmpty()) {
        sql += QStringLiteral(" WHERE ") + conditions.join(QStringLiteral(" AND "));
    }
    sql += QStringLiteral(" ORDER BY charger_id ASC, start_at ASC, id ASC");

    QSqlQuery query(impl_->database);
    query.setForwardOnly(true);
    QString errorText;
    if (!execQuery(query, sql, binds, QStringLiteral("读取预约失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    std::vector<ReservationRecord> rows;
    while (query.next()) {
        const Result<ReservationRecord> row = reservationFromQuery(query);
        if (!row.ok()) return Return::failure(row.error, row.message);
        rows.push_back(*row);
    }
    return Return::success(std::move(rows));
}

Result<void> MySqlUnitOfWork::beginTransaction()
{
    if (!impl_->database.isOpen()) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "MySQL 连接已关闭。");
    }
    if (impl_->inTransaction) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "已有活动事务，不能重复开始。");
    }
    if (!impl_->database.transaction()) {
        return Result<void>::failure(
            ErrorCode::DatabaseFailure,
            (QStringLiteral("开启 MySQL 事务失败：") + errorDetail(impl_->database.lastError()))
                .toStdString());
    }
    impl_->inTransaction = true;
    return Result<void>::success();
}

Result<void> MySqlUnitOfWork::commitTransaction()
{
    if (!impl_->inTransaction) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "没有可提交的 MySQL 事务。");
    }
    if (!impl_->database.commit()) {
        // 仍保留 inTransaction，作用域守卫会再调用 rollbackTransaction。
        return Result<void>::failure(
            ErrorCode::DatabaseFailure,
            (QStringLiteral("提交 MySQL 事务失败：") + errorDetail(impl_->database.lastError()))
                .toStdString());
    }
    impl_->inTransaction = false;
    return Result<void>::success();
}

void MySqlUnitOfWork::rollbackTransaction() noexcept
{
    if (!impl_ || !impl_->inTransaction) {
        return;
    }
    try {
        impl_->database.rollback();
    } catch (...) {
        // 析构/错误路径不能抛；连接随后在析构中关闭。
    }
    impl_->inTransaction = false;
}

Result<ChargerRecord> MySqlUnitOfWork::lockChargerForUpdate(std::int64_t chargerId)
{
    if (!impl_->inTransaction) {
        return Result<ChargerRecord>::failure(ErrorCode::DatabaseFailure, "锁桩必须在活动事务内调用。");
    }
    QSqlQuery query(impl_->database);
    QString errorText;
    if (!execQuery(query,
                   QStringLiteral("SELECT id, code, site_name, site_type, kind, rated_power_w, state "
                                  "FROM charger WHERE id = ? FOR UPDATE"),
                   QVariantList{int64Value(chargerId)}, QStringLiteral("锁定充电桩失败"), &errorText)) {
        return Result<ChargerRecord>::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    if (!query.next()) {
        return Result<ChargerRecord>::failure(
            ErrorCode::ChargerNotFound, "充电桩不存在：#" + std::to_string(chargerId));
    }
    return chargerFromQuery(query);
}

Result<ChargerRecord> MySqlUnitOfWork::expireOverdueForCharger(std::int64_t chargerId, std::int64_t now)
{
    using Return = Result<ChargerRecord>;
    if (!impl_->inTransaction) {
        return Return::failure(ErrorCode::DatabaseFailure, "过期回收必须在活动事务内调用。");
    }
    if (now < 0) {
        return Return::failure(ErrorCode::InvalidInput, "业务时间 now 不能为负。");
    }

    QSqlQuery chargerQuery(impl_->database);
    QString errorText;
    if (!execQuery(chargerQuery,
                   QStringLiteral("SELECT id, code, site_name, site_type, kind, rated_power_w, state "
                                  "FROM charger WHERE id = ? FOR UPDATE"),
                   QVariantList{int64Value(chargerId)}, QStringLiteral("重新锁定充电桩失败"),
                   &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    if (!chargerQuery.next()) {
        return Return::failure(ErrorCode::ChargerNotFound, "充电桩不存在：#" + std::to_string(chargerId));
    }
    const Result<ChargerRecord> chargerResult = chargerFromQuery(chargerQuery);
    if (!chargerResult.ok()) return chargerResult;
    ChargerRecord charger = *chargerResult;
    chargerQuery.finish();

    QSqlQuery expiredCheckedInQuery(impl_->database);
    if (!execQuery(expiredCheckedInQuery,
                   QStringLiteral("SELECT COUNT(*) FROM reservation WHERE charger_id = ? "
                                  "AND status = 'CheckedIn' AND end_at <= ?"),
                   QVariantList{int64Value(chargerId), int64Value(now)},
                   QStringLiteral("查询过期已签到预约失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    if (!expiredCheckedInQuery.next()) {
        return Return::failure(ErrorCode::DatabaseFailure, "查询过期已签到预约失败：COUNT 无返回行。");
    }
    bool countOk = false;
    const qlonglong expiredCheckedInCount = expiredCheckedInQuery.value(0).toLongLong(&countOk);
    expiredCheckedInQuery.finish();
    if (!countOk) {
        return Return::failure(ErrorCode::DatabaseFailure, "查询过期已签到预约失败：COUNT 结果非法。");
    }

    QSqlQuery expireQuery(impl_->database);
    if (!execQuery(expireQuery,
                   QStringLiteral("UPDATE reservation SET status = 'Expired', closed_at = ?, "
                                  "close_reason = 'Expired' WHERE charger_id = ? "
                                  "AND status IN ('Pending', 'CheckedIn') AND end_at <= ?"),
                   QVariantList{int64Value(now), int64Value(chargerId), int64Value(now)},
                   QStringLiteral("回收过期预约失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }

    if (expiredCheckedInCount > 0 && charger.state == ChargerState::Reserved) {
        QSqlQuery remainingQuery(impl_->database);
        if (!execQuery(remainingQuery,
                       QStringLiteral("SELECT COUNT(*) FROM reservation WHERE charger_id = ? "
                                      "AND status = 'CheckedIn'"),
                       QVariantList{int64Value(chargerId)},
                       QStringLiteral("查询剩余已签到预约失败"), &errorText)) {
            return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
        }
        if (!remainingQuery.next()) {
            return Return::failure(ErrorCode::DatabaseFailure, "查询剩余已签到预约失败：COUNT 无返回行。");
        }
        bool remainingOk = false;
        const qlonglong remaining = remainingQuery.value(0).toLongLong(&remainingOk);
        remainingQuery.finish();
        if (!remainingOk) {
            return Return::failure(ErrorCode::DatabaseFailure, "查询剩余已签到预约失败：COUNT 结果非法。");
        }
        if (remaining == 0) {
            QSqlQuery releaseQuery(impl_->database);
            if (!execQuery(releaseQuery,
                           QStringLiteral("UPDATE charger SET state = 'Idle' WHERE id = ? "
                                          "AND state = 'Reserved'"),
                           QVariantList{int64Value(chargerId)},
                           QStringLiteral("释放过期预约占用的充电桩失败"), &errorText)) {
                return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
            }
            charger.state = ChargerState::Idle;
        }
    }
    return Return::success(charger);
}

Result<std::vector<ReservationRecord>> MySqlUnitOfWork::listActiveReservationsForChargerForUpdate(
    std::int64_t chargerId)
{
    using Return = Result<std::vector<ReservationRecord>>;
    if (!impl_->inTransaction) {
        return Return::failure(ErrorCode::DatabaseFailure, "当前读活跃预约必须在活动事务内调用。");
    }
    const QString sql = QStringLiteral("SELECT ") + reservationColumns()
                        + QStringLiteral(" FROM reservation WHERE charger_id = ? "
                                         "AND status IN ('Pending', 'CheckedIn', 'Charging') "
                                         "ORDER BY start_at ASC, id ASC FOR UPDATE");
    QSqlQuery query(impl_->database);
    query.setForwardOnly(true);
    QString errorText;
    if (!execQuery(query, sql, QVariantList{int64Value(chargerId)},
                   QStringLiteral("锁定并当前读同桩活跃预约失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    std::vector<ReservationRecord> rows;
    while (query.next()) {
        const Result<ReservationRecord> row = reservationFromQuery(query);
        if (!row.ok()) return Return::failure(row.error, row.message);
        if (!t06::isActiveReservation(row->status)) {
            return Return::failure(ErrorCode::DatabaseFailure,
                                   "数据库 reservation 表活跃查询返回了非活跃状态。");
        }
        rows.push_back(*row);
    }
    return Return::success(std::move(rows));
}

Result<std::int64_t> MySqlUnitOfWork::insertReservation(const ReservationRecord &record)
{
    using Return = Result<std::int64_t>;
    if (!impl_->inTransaction) {
        return Return::failure(ErrorCode::DatabaseFailure, "插入预约必须在活动事务内调用。");
    }
    // 新预约的主键由数据库 AUTO_INCREMENT 分配；调用方传入的 id 不参与写入，
    // 校验时用非零哨兵，校验其余字段与 endAt + buffer 的溢出。
    ReservationRecord candidate = record;
    candidate.id = 1;
    const Result<void> validation = t06::validateReservationRecord(candidate);
    if (!validation.ok()) {
        return Return::failure(validation.error, validation.message);
    }

    const QString sql = QStringLiteral(
        "INSERT INTO reservation (charger_id, plate, start_at, end_at, buffer_minutes, status, "
        "created_at, checked_in_at, charging_started_at, closed_at, close_reason, energy_wh, "
        "energy_cents, penalty_cents, total_cents, energy_snapshot_json) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    const QVariantList binds{
        int64Value(record.chargerId),
        QString::fromStdString(record.plate),
        int64Value(record.startAt),
        int64Value(record.endAt),
        QVariant::fromValue<int>(record.bufferMinutes),
        sqlReservationStatus(record.status),
        int64Value(record.createdAt),
        record.checkedInAt.has_value() ? int64Value(*record.checkedInAt) : QVariant(),
        record.chargingStartedAt.has_value() ? int64Value(*record.chargingStartedAt) : QVariant(),
        record.closedAt.has_value() ? int64Value(*record.closedAt) : QVariant(),
        record.closeReason.has_value() ? QVariant(sqlCloseReason(*record.closeReason)) : QVariant(),
        record.energyWh.has_value() ? int64Value(*record.energyWh) : QVariant(),
        record.energyCents.has_value() ? int64Value(record.energyCents->cents()) : QVariant(),
        record.penaltyCents.has_value() ? int64Value(record.penaltyCents->cents()) : QVariant(),
        record.totalCents.has_value() ? int64Value(record.totalCents->cents()) : QVariant(),
        record.energySnapshotJson.empty()
            ? QVariant()
            : QVariant::fromValue<QString>(QString::fromStdString(record.energySnapshotJson)),
    };
    QSqlQuery query(impl_->database);
    QString errorText;
    if (!execQuery(query, sql, binds, QStringLiteral("写入预约失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    bool idOk = false;
    const qlonglong id = query.lastInsertId().toLongLong(&idOk);
    if (!idOk || id <= 0) {
        return Return::failure(ErrorCode::DatabaseFailure, "写入预约后未能取得有效的自增 id。");
    }
    return Return::success(static_cast<std::int64_t>(id));
}

Result<ReservationRecord> MySqlUnitOfWork::getReservation(std::int64_t reservationId)
{
    using Return = Result<ReservationRecord>;
    if (!impl_->database.isOpen()) {
        return Return::failure(ErrorCode::DatabaseFailure, "MySQL 连接已关闭。");
    }
    const QString sql = QStringLiteral("SELECT ") + reservationColumns()
                        + QStringLiteral(" FROM reservation WHERE id = ?");
    QSqlQuery query(impl_->database);
    query.setForwardOnly(true);
    QString errorText;
    if (!execQuery(query, sql, QVariantList{int64Value(reservationId)},
                   QStringLiteral("读取预约失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    if (!query.next()) {
        return Return::failure(ErrorCode::ReservationNotFound,
                               "预约单不存在：#" + std::to_string(reservationId));
    }
    return reservationFromQuery(query);
}

Result<void> MySqlUnitOfWork::updateReservation(const ReservationRecord &record)
{
    using Return = Result<void>;
    if (!impl_->inTransaction) {
        return Return::failure(ErrorCode::DatabaseFailure, "更新预约必须在活动事务内调用。");
    }
    const Result<void> validation = t06::validateReservationRecord(record);
    if (!validation.ok()) return validation;

    const QString sql = QStringLiteral(
        "UPDATE reservation SET charger_id = ?, plate = ?, start_at = ?, end_at = ?, "
        "buffer_minutes = ?, status = ?, created_at = ?, checked_in_at = ?, "
        "charging_started_at = ?, closed_at = ?, close_reason = ?, energy_wh = ?, "
        "energy_cents = ?, penalty_cents = ?, total_cents = ?, energy_snapshot_json = ? "
        "WHERE id = ?");
    const QVariantList binds{
        int64Value(record.chargerId),
        QString::fromStdString(record.plate),
        int64Value(record.startAt),
        int64Value(record.endAt),
        QVariant::fromValue<int>(record.bufferMinutes),
        sqlReservationStatus(record.status),
        int64Value(record.createdAt),
        record.checkedInAt.has_value() ? int64Value(*record.checkedInAt) : QVariant(),
        record.chargingStartedAt.has_value() ? int64Value(*record.chargingStartedAt) : QVariant(),
        record.closedAt.has_value() ? int64Value(*record.closedAt) : QVariant(),
        record.closeReason.has_value() ? QVariant(sqlCloseReason(*record.closeReason)) : QVariant(),
        record.energyWh.has_value() ? int64Value(*record.energyWh) : QVariant(),
        record.energyCents.has_value() ? int64Value(record.energyCents->cents()) : QVariant(),
        record.penaltyCents.has_value() ? int64Value(record.penaltyCents->cents()) : QVariant(),
        record.totalCents.has_value() ? int64Value(record.totalCents->cents()) : QVariant(),
        record.energySnapshotJson.empty()
            ? QVariant()
            : QVariant::fromValue<QString>(QString::fromStdString(record.energySnapshotJson)),
        int64Value(record.id),
    };
    QSqlQuery query(impl_->database);
    QString errorText;
    if (!execQuery(query, sql, binds, QStringLiteral("更新预约失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    if (query.numRowsAffected() != 1) {
        return Return::failure(ErrorCode::ReservationNotFound,
                               "预约单不存在：#" + std::to_string(record.id));
    }
    return Return::success();
}

Result<void> MySqlUnitOfWork::updateChargerState(std::int64_t chargerId, ChargerState state)
{
    using Return = Result<void>;
    if (!impl_->inTransaction) {
        return Return::failure(ErrorCode::DatabaseFailure, "更新充电桩必须在活动事务内调用。");
    }
    const QString stateText = sqlChargerState(state);
    if (stateText.isEmpty()) {
        return Return::failure(ErrorCode::InvalidInput, "充电桩状态非法。");
    }
    QSqlQuery query(impl_->database);
    QString errorText;
    if (!execQuery(query, QStringLiteral("UPDATE charger SET state = ? WHERE id = ?"),
                   QVariantList{QVariant(stateText), int64Value(chargerId)},
                   QStringLiteral("更新充电桩状态失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    if (query.numRowsAffected() != 1) {
        return Return::failure(ErrorCode::ChargerNotFound,
                               "充电桩不存在：#" + std::to_string(chargerId));
    }
    return Return::success();
}

Result<void> MySqlUnitOfWork::insertFeeLines(std::int64_t reservationId,
                                              const std::vector<FeeLine> &lines)
{
    using Return = Result<void>;
    if (!impl_->inTransaction) {
        return Return::failure(ErrorCode::DatabaseFailure, "写入账单明细必须在活动事务内调用。");
    }
    if (lines.size() != 3) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               "写入账单明细失败：每单必须固定写三条费用行。");
    }
    const QString sql = QStringLiteral(
        "INSERT INTO fee_line (reservation_id, line_no, kind, description, amount_cents) "
        "VALUES (?, ?, ?, ?, ?)");
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const FeeLine &line = lines[i];
        if (line.lineNo != static_cast<int>(i) + 1) {
            return Return::failure(ErrorCode::DatabaseFailure,
                                   "写入账单明细失败：line_no 必须按 1、2、3 顺序提供。");
        }
        const QString kindText = sqlFeeKind(line.kind);
        if (kindText.isEmpty()) {
            return Return::failure(ErrorCode::DatabaseFailure,
                                   "写入账单明细失败：费用类别非法。");
        }
        QSqlQuery query(impl_->database);
        QString errorText;
        const QVariantList binds{
            int64Value(reservationId),
            QVariant::fromValue<int>(line.lineNo),
            QVariant(kindText),
            QString::fromStdString(line.description),
            int64Value(line.amountCents.cents()),
        };
        const QString context = QStringLiteral("写入账单明细失败（line_no=%1）").arg(line.lineNo);
        if (!execQuery(query, sql, binds, context, &errorText)) {
            return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
        }
    }
    return Return::success();
}

Result<std::vector<FeeLine>> MySqlUnitOfWork::listFeeLines(std::int64_t reservationId)
{
    using Return = Result<std::vector<FeeLine>>;
    if (!impl_->database.isOpen()) {
        return Return::failure(ErrorCode::DatabaseFailure, "MySQL 连接已关闭。");
    }
    const QString sql = QStringLiteral(
        "SELECT line_no, kind, description, amount_cents FROM fee_line "
        "WHERE reservation_id = ? ORDER BY line_no ASC");
    QSqlQuery query(impl_->database);
    query.setForwardOnly(true);
    QString errorText;
    if (!execQuery(query, sql, QVariantList{int64Value(reservationId)},
                   QStringLiteral("读取账单明细失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    std::vector<FeeLine> rows;
    while (query.next()) {
        const Result<FeeLine> row = feeLineFromQuery(query);
        if (!row.ok()) return Return::failure(row.error, row.message);
        rows.push_back(*row);
    }
    return Return::success(std::move(rows));
}

Result<std::vector<WorkOrder>> MySqlUnitOfWork::listWorkOrders()
{
    using Return = Result<std::vector<WorkOrder>>;
    if (!impl_->database.isOpen()) {
        return Return::failure(ErrorCode::DatabaseFailure, "MySQL 连接已关闭。");
    }
    const QString sql = QStringLiteral(
        "SELECT id, charger_id, reported_at, priority, vip_flag, reason, status, completed_at "
        "FROM work_order ORDER BY priority DESC, reported_at ASC, id ASC");
    QSqlQuery query(impl_->database);
    query.setForwardOnly(true);
    QString errorText;
    if (!execQuery(query, sql, {}, QStringLiteral("读取抢修工单失败"), &errorText)) {
        return Return::failure(ErrorCode::DatabaseFailure, errorText.toStdString());
    }
    std::vector<WorkOrder> rows;
    while (query.next()) {
        const Result<WorkOrder> row = workOrderFromQuery(query);
        if (!row.ok()) return Return::failure(row.error, row.message);
        rows.push_back(*row);
    }
    return Return::success(std::move(rows));
}

} // namespace charging::data
