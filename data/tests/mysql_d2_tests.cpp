#include "charging_data/charging_service.h"
#include "charging_data/database_connection.h"
#include "charging_data/mysql_unit_of_work.h"
#include "charging_data/tariff_config.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSysInfo>
#include <QString>
#include <QUuid>
#include <QVariant>

#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "errors.h"
#include "types.h"

namespace {

using charging::data::ChargingService;
using charging::data::DatabaseConnectionConfig;
using charging::data::MySqlUnitOfWork;
using charging::data::loadTariffConfig;
using t06::ErrorCode;
using t06::ReservationRecord;
using t06::ReservationStatus;
using t06::Result;
using t06::TariffConfig;

class Checks {
public:
    void check(bool condition, const std::string &label)
    {
        ++checks_;
        if (condition) {
            std::cout << "[PASS] " << label << "\n";
        } else {
            ++failures_;
            std::cout << "[FAIL] " << label << "\n";
        }
    }
    int failures() const { return failures_; }
    int checks() const { return checks_; }

private:
    int checks_ = 0;
    int failures_ = 0;
};

// 仅集成测试用于独立连接、计数与清理。业务代码从不直接执行 SQL。
class AdminConnection final {
public:
    ~AdminConnection()
    {
        if (db_.isValid()) {
            db_.close();
        }
        db_ = QSqlDatabase();
        if (!name_.isEmpty()) {
            QSqlDatabase::removeDatabase(name_);
        }
    }

    bool open(const DatabaseConnectionConfig &config, const QString &password, QString &error)
    {
        name_ = QStringLiteral("t06_d2_it_admin_")
                + QUuid::createUuid().toString(QUuid::WithoutBraces);
        db_ = QSqlDatabase::addDatabase(QStringLiteral("QMYSQL"), name_);
        if (!db_.isValid()) {
            error = QStringLiteral("无法加载 QMYSQL 驱动");
            return false;
        }
        db_.setHostName(config.host);
        db_.setPort(config.port);
        db_.setDatabaseName(config.databaseName);
        db_.setUserName(config.userName);
        db_.setPassword(password);
        if (!db_.open()) {
            error = db_.lastError().text();
            return false;
        }
        return true;
    }

    QSqlDatabase &database() { return db_; }

    bool execute(const QString &sql, int *affected, QString &error)
    {
        QSqlQuery query(db_);
        if (!query.exec(sql)) {
            error = query.lastError().text();
            return false;
        }
        if (affected != nullptr) {
            *affected = query.numRowsAffected();
        }
        return true;
    }

    bool integerScalar(const QString &sql, qint64 &value, QString &error)
    {
        QSqlQuery query(db_);
        if (!query.exec(sql) || !query.next()) {
            error = query.lastError().text();
            return false;
        }
        bool ok = false;
        value = query.value(0).toLongLong(&ok);
        if (!ok) {
            error = QStringLiteral("scalar is not an integer: ") + sql;
            return false;
        }
        return true;
    }

    bool textScalar(const QString &sql, QString &value, QString &error)
    {
        QSqlQuery query(db_);
        if (!query.exec(sql) || !query.next()) {
            error = query.lastError().text();
            return false;
        }
        value = query.value(0).toString();
        return true;
    }

private:
    QString name_;
    QSqlDatabase db_;
};

struct Counts {
    qint64 chargers = -1;
    qint64 idleChargers = -1;
    qint64 reservations = -1;
    qint64 feeLines = -1;
    qint64 workOrders = -1;
};

bool readCounts(AdminConnection &admin, Counts &counts, QString &error)
{
    return admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM charger"), counts.chargers, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM charger WHERE state = 'Idle'"),
                               counts.idleChargers, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM reservation"),
                               counts.reservations, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM fee_line"), counts.feeLines, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM work_order"), counts.workOrders, error);
}

bool isBaseline(const Counts &counts)
{
    return counts.chargers == 8 && counts.idleChargers == 8 && counts.reservations == 0
        && counts.feeLines == 0 && counts.workOrders == 0;
}

void printCounts(const char *label, const Counts &counts)
{
    std::cout << label << ": charger=" << counts.chargers << " idle=" << counts.idleChargers
              << " reservation=" << counts.reservations << " fee_line=" << counts.feeLines
              << " work_order=" << counts.workOrders << "\n";
}

class CleanupGuard final {
public:
    explicit CleanupGuard(AdminConnection &admin) : admin_(admin) {}
    ~CleanupGuard()
    {
        if (active_) {
            QString ignored;
            int affected = -1;
            admin_.execute(QStringLiteral("DELETE FROM reservation WHERE plate LIKE 'D2IT-%'"),
                           &affected, ignored);
        }
    }
    bool run(QString &error, int &affected)
    {
        if (!active_) {
            error = QStringLiteral("cleanup already ran");
            return true;
        }
        if (!admin_.execute(QStringLiteral("DELETE FROM reservation WHERE plate LIKE 'D2IT-%'"),
                            &affected, error)) {
            return false;
        }
        active_ = false;
        return true;
    }

private:
    AdminConnection &admin_;
    bool active_ = true;
};

bool matchesRecord(const ReservationRecord &record, qint64 id, qint64 startAt, qint64 endAt,
                   qint64 now, int bufferMinutes)
{
    return record.id == id && record.chargerId == 1 && record.plate == "D2IT-A1"
        && record.startAt == startAt && record.endAt == endAt
        && record.bufferMinutes == bufferMinutes && record.status == ReservationStatus::Pending
        && record.createdAt == now && !record.checkedInAt.has_value()
        && !record.chargingStartedAt.has_value() && !record.closedAt.has_value()
        && !record.closeReason.has_value() && !record.energyWh.has_value()
        && !record.energyCents.has_value() && !record.penaltyCents.has_value()
        && !record.totalCents.has_value() && record.energySnapshotJson.empty();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (argc < 2) {
        std::cerr << "usage: charging_data_d2_mysql_tests <path-to-config/tariff.json>\n";
        return 2;
    }
    const QString password = qEnvironmentVariable("T06_DB_PASSWORD");
    if (password.isEmpty()) {
        std::cout << "[SKIP] T06_DB_PASSWORD is not set; real MySQL integration was not attempted.\n";
        return 77;
    }

    const Result<TariffConfig> loaded = loadTariffConfig(QString::fromLocal8Bit(argv[1]));
    if (!loaded.ok()) {
        std::cerr << "cannot load tariff config: " << loaded.message << "\n";
        return 1;
    }
    const TariffConfig tariff = *loaded;
    const DatabaseConnectionConfig config = DatabaseConnectionConfig::fromEnvironment();
    Checks checks;

    std::cout << "T06 D2 real MySQL integration\n";
    std::cout << "started_at_local=" << QDateTime::currentDateTime().toString(Qt::ISODate).toStdString() << "\n";
    std::cout << "os=" << QSysInfo::prettyProductName().toStdString() << "\n";
    std::cout << "qt=" << qVersion() << "\n";
    std::cout << "target=" << config.host.toStdString() << ":" << config.port << "/"
              << config.databaseName.toStdString() << " user=" << config.userName.toStdString()
              << " password_source=T06_DB_PASSWORD(value not logged)\n";

    AdminConnection admin;
    QString error;
    if (!admin.open(config, password, error)) {
        std::cout << "[FAIL] admin connection: " << error.toStdString() << "\n";
        return 1;
    }
    QString version;
    if (!admin.textScalar(QStringLiteral("SELECT VERSION()"), version, error)) {
        std::cout << "[FAIL] SELECT VERSION(): " << error.toStdString() << "\n";
        return 1;
    }
    std::cout << "mysql_version=" << version.toStdString() << "\n";
    std::cout << "sql_before=SELECT COUNT(*) FROM charger / charger WHERE state='Idle' / reservation / fee_line / work_order\n";

    Counts before;
    if (!readCounts(admin, before, error)) {
        std::cout << "[FAIL] read baseline counts: " << error.toStdString() << "\n";
        return 1;
    }
    printCounts("baseline", before);
    if (!isBaseline(before)) {
        std::cout << "[FAIL] baseline is not 8 Idle chargers plus three empty business tables; refusing to modify it.\n";
        return 1;
    }
    checks.check(true, "baseline: 8 Idle chargers, zero reservation/fee_line/work_order");
    qint64 leftover = -1;
    if (!admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM reservation WHERE plate LIKE 'D2IT-%'"),
                             leftover, error) || leftover != 0) {
        std::cout << "[FAIL] pre-existing D2IT fixture rows found; refusing to modify them.\n";
        return 1;
    }

    CleanupGuard cleanup(admin);
    auto writerResult = MySqlUnitOfWork::create(config, password);
    auto readerResult = MySqlUnitOfWork::create(config, password);
    if (!writerResult.ok() || !readerResult.ok()) {
        std::cout << "[FAIL] MySqlUnitOfWork::create writer="
                  << (writerResult.ok() ? "ok" : writerResult.message)
                  << " reader=" << (readerResult.ok() ? "ok" : readerResult.message) << "\n";
        return 1;
    }
    std::unique_ptr<MySqlUnitOfWork> writer = std::move(*writerResult);
    std::unique_ptr<MySqlUnitOfWork> reader = std::move(*readerResult);
    checks.check(writer->hasActiveTransaction() == false && reader->hasActiveTransaction() == false,
                 "writer and reader are two open connections with no transaction initially");

    ChargingService service(*writer, tariff);
    const auto chargers = service.listChargers();
    checks.check(chargers.ok() && chargers->size() == 8,
                 "MySQL listChargers returns exactly 8 rows on the writer connection");
    if (chargers.ok() && chargers->size() == 8) {
        bool allIdle = true;
        for (const auto &charger : *chargers) allIdle = allIdle && charger.state == t06::ChargerState::Idle;
        checks.check(allIdle, "all 8 MySQL chargers are still Idle");
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch() / 60;
    const qint64 startAt = now + 120;
    const qint64 endAt = now + 180;
    std::cout << "fixture now=" << now << " (" << QDateTime::fromSecsSinceEpoch(now * 60).toString(Qt::ISODate).toStdString()
              << ") start_at=" << startAt << " end_at=" << endAt << "\n";

    const auto first = service.reserve(1, "  D2IT-A1  ", startAt, endAt, now);
    const qint64 firstId = first.ok() ? *first : 0;
    if (!first.ok()) {
        std::cout << "reserve_error: code=" << static_cast<int>(first.error)
                  << " message=" << first.message << "\n";
    }
    checks.check(first.ok() && firstId > 0, "real MySQL reserve inserts one Pending and returns a positive id");
    checks.check(!writer->hasActiveTransaction(), "writer has no active transaction after reserve commit");
    if (first.ok()) {
        std::cout << "first reservation id=" << firstId << "\n";
        const auto readBack = reader->listReservations(1, std::optional<std::string>("D2IT-A1"),
                                                       ReservationStatus::Pending);
        bool fieldsOk = readBack.ok() && readBack->size() == 1;
        if (fieldsOk) {
            const ReservationRecord &record = readBack->front();
            fieldsOk = matchesRecord(record, firstId, startAt, endAt, now, tariff.defaultBufferMinutes);
            std::cout << "read_back_by_second_connection: id=" << record.id << " charger_id=" << record.chargerId
                      << " plate=" << record.plate << " start_at=" << record.startAt << " end_at=" << record.endAt
                      << " buffer_minutes=" << record.bufferMinutes << " status=" << t06::displayName(record.status)
                      << " created_at=" << record.createdAt << "\n";
        }
        checks.check(fieldsOk,
                     "second connection reads back committed Pending with exact plate/range/buffer/createdAt and NULL later fields");
        const auto afterFirst = service.listChargers(std::nullopt, t06::ChargerState::Idle);
        checks.check(afterFirst.ok() && afterFirst->size() == 8,
                     "committed Pending does not change charger state from Idle");

        Counts afterCommit;
        const bool countsOk = readCounts(admin, afterCommit, error);
        printCounts("after_commit", afterCommit);
        checks.check(countsOk && afterCommit.reservations == before.reservations + 1,
                     "third connection SELECT COUNT(*) sees exactly one new reservation row after commit");

        const auto conflict = service.reserve(1, "D2IT-A2", endAt + 5, endAt + 35, now);
        const bool conflictShape = !conflict.ok() && conflict.error == ErrorCode::Conflict
            && conflict.conflictReservationId.has_value() && *conflict.conflictReservationId == firstId
            && conflict.message.find("冲突") != std::string::npos;
        checks.check(conflictShape, "MySQL buffer conflict returns Conflict naming the first reservation id");
        checks.check(!writer->hasActiveTransaction(), "writer transaction is not left active after conflict rollback");
        qint64 rejectedRows = -1;
        const bool rejectedCountOk = admin.integerScalar(
            QStringLiteral("SELECT COUNT(*) FROM reservation WHERE plate = 'D2IT-A2'"), rejectedRows, error);
        std::cout << "conflict_sql_result: plate=D2IT-A2 count=" << rejectedRows << "\n";
        checks.check(rejectedCountOk && rejectedRows == 0,
                     "the conflicting request added zero rows (direct COUNT(*) by plate is 0)");
        Counts afterConflict;
        const bool afterConflictCountsOk = readCounts(admin, afterConflict, error);
        printCounts("after_conflict", afterConflict);
        checks.check(afterConflictCountsOk && afterConflict.reservations == afterCommit.reservations,
                     "total row count is unchanged by the conflicting request");

        const auto atBoundary = service.reserve(1, "D2IT-A3", endAt + tariff.defaultBufferMinutes,
                                                endAt + tariff.defaultBufferMinutes + 30, now);
        checks.check(atBoundary.ok() && *atBoundary > firstId,
                     "after conflict rollback, a valid reservation exactly at endAt+buffer succeeds on MySQL");
        checks.check(!writer->hasActiveTransaction(), "writer has no active transaction after boundary commit");
    }

    // 验证 UnitOfWork 不会偷偷自动提交：在活动事务里插入，另一连接看不到；显式回滚后也没有行。
    std::cout << "sql_manual_rollback=beginTransaction -> lockChargerForUpdate(2) -> expireOverdueForCharger -> insertReservation(D2IT-ROLL) -> rollbackTransaction\n";
    const auto began = writer->beginTransaction();
    checks.check(began.ok() && writer->hasActiveTransaction(), "manual transaction begins");
    if (began.ok()) {
        const auto locked = writer->lockChargerForUpdate(2);
        checks.check(locked.ok() && locked->id == 2, "manual transaction locks charger 2 with SELECT ... FOR UPDATE");
        const auto expired = writer->expireOverdueForCharger(2, now);
        checks.check(expired.ok(), "manual transaction can run overdue expiry in the same transaction");
        ReservationRecord pendingRollback;
        pendingRollback.chargerId = 2;
        pendingRollback.plate = "D2IT-ROLL";
        pendingRollback.startAt = startAt;
        pendingRollback.endAt = endAt;
        pendingRollback.bufferMinutes = tariff.defaultBufferMinutes;
        pendingRollback.status = ReservationStatus::Pending;
        pendingRollback.createdAt = now;
        const auto inserted = writer->insertReservation(pendingRollback);
        if (!inserted.ok()) {
            std::cout << "manual_insert_error: code=" << static_cast<int>(inserted.error)
                      << " message=" << inserted.message << "\n";
        }
        checks.check(inserted.ok(), "manual transaction INSERT ReservationRecord succeeds before rollback");
        if (inserted.ok()) {
            const auto inFlight = reader->listReservations(2, std::optional<std::string>("D2IT-ROLL"),
                                                           ReservationStatus::Pending);
            checks.check(inFlight.ok() && inFlight->empty(),
                         "uncommitted D2IT-ROLL is invisible to the second connection (READ COMMITTED)");
            std::cout << "uncommitted_insert_id=" << *inserted << " (will be rolled back)\n";
        }
        writer->rollbackTransaction();
        checks.check(!writer->hasActiveTransaction(), "rollbackTransaction clears the active transaction flag");
        const auto afterRollback = reader->listReservations(2, std::optional<std::string>("D2IT-ROLL"),
                                                            ReservationStatus::Pending);
        checks.check(afterRollback.ok() && afterRollback->empty(),
                     "after explicit rollback D2IT-ROLL is absent on the reader connection");
        const auto writerAfterRollback = writer->listReservations(2, std::optional<std::string>("D2IT-ROLL"),
                                                                  ReservationStatus::Pending);
        checks.check(writerAfterRollback.ok() && writerAfterRollback->empty(),
                     "after explicit rollback D2IT-ROLL is absent on the writer connection too");
    }

    Counts beforeCleanup;
    const bool beforeCleanupOk = readCounts(admin, beforeCleanup, error);
    printCounts("before_cleanup", beforeCleanup);
    checks.check(beforeCleanupOk && beforeCleanup.reservations == 2,
                 "only the two committed D2IT fixtures exist before cleanup; rollback left no row");
    int deleted = -1;
    const bool cleanupOk = cleanup.run(error, deleted);
    std::cout << "sql_cleanup=DELETE FROM reservation WHERE plate LIKE 'D2IT-%' affected=" << deleted << "\n";
    checks.check(cleanupOk, "cleanup DELETE succeeds");
    Counts afterCleanup;
    const bool afterCleanupOk = readCounts(admin, afterCleanup, error);
    printCounts("after_cleanup", afterCleanup);
    checks.check(afterCleanupOk && isBaseline(afterCleanup) && afterCleanup.chargers == before.chargers
                 && afterCleanup.idleChargers == before.idleChargers,
                 "cleanup restores the baseline: 8 Idle chargers and empty reservation/fee_line/work_order");

    std::cout << "charging_data D2 MySQL integration: " << (checks.failures() == 0 ? "PASS" : "FAIL")
              << " (" << (checks.checks() - checks.failures()) << "/" << checks.checks() << " checks)\n";
    return checks.failures() == 0 ? 0 : 1;
}
