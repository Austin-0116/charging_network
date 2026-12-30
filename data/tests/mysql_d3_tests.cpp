#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <conio.h>
#endif

#include "charging_data/charging_service.h"
#include "charging_data/database_connection.h"
#include "charging_data/mysql_unit_of_work.h"
#include "charging_data/tariff_config.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QUuid>
#include <QVariant>

#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "errors.h"
#include "penalty.h"
#include "pricing.h"
#include "types.h"

namespace {

using charging::data::ChargingService;
using charging::data::DatabaseConnectionConfig;
using charging::data::IUnitOfWork;
using charging::data::MySqlUnitOfWork;
using charging::data::loadTariffConfig;
using t06::Bill;
using t06::ChargerRecord;
using t06::ChargerState;
using t06::CloseReason;
using t06::ErrorCode;
using t06::FeeKind;
using t06::FeeLine;
using t06::ReservationRecord;
using t06::ReservationStatus;
using t06::Result;
using t06::TariffConfig;
using t06::WorkOrder;

struct Checks {
    int passed = 0;
    int failed = 0;
    void check(bool condition, const std::string &label)
    {
        if (condition) { ++passed; std::cout << "[PASS] " << label << "\n"; }
        else { ++failed; std::cout << "[FAIL] " << label << "\n"; }
    }
};

// 集成测试专用的独立诊断连接；业务代码从不直接执行 SQL。
class AdminConnection final {
public:
    ~AdminConnection()
    {
        if (db_.isValid()) db_.close();
        db_ = QSqlDatabase();
        if (!name_.isEmpty()) QSqlDatabase::removeDatabase(name_);
    }
    bool open(const DatabaseConnectionConfig &config, const QString &password, QString &error)
    {
        name_ = QStringLiteral("t06_d3_it_admin_") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        db_ = QSqlDatabase::addDatabase(QStringLiteral("QMYSQL"), name_);
        if (!db_.isValid()) { error = QStringLiteral("无法加载 QMYSQL 驱动"); return false; }
        db_.setHostName(config.host); db_.setPort(config.port);
        db_.setDatabaseName(config.databaseName); db_.setUserName(config.userName);
        db_.setPassword(password);
        if (!db_.open()) { error = db_.lastError().text(); return false; }
        return true;
    }
    QSqlDatabase &database() { return db_; }
    bool execute(const QString &sql, int *affected, QString &error)
    {
        QSqlQuery query(db_);
        if (!query.exec(sql)) { error = query.lastError().text(); return false; }
        if (affected != nullptr) *affected = query.numRowsAffected();
        return true;
    }
    bool integerScalar(const QString &sql, qint64 &value, QString &error)
    {
        QSqlQuery query(db_);
        if (!query.exec(sql) || !query.next()) { error = query.lastError().text(); return false; }
        bool ok = false; value = query.value(0).toLongLong(&ok);
        if (!ok) { error = QStringLiteral("scalar is not an integer: ") + sql; return false; }
        return true;
    }
private:
    QString name_;
    QSqlDatabase db_;
};

struct Counts { qint64 chargers = -1; qint64 idleChargers = -1; qint64 reservations = -1; qint64 feeLines = -1; qint64 workOrders = -1; };
bool readCounts(AdminConnection &admin, Counts &c, QString &error)
{
    return admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM charger"), c.chargers, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM charger WHERE state='Idle'"), c.idleChargers, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM reservation"), c.reservations, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM fee_line"), c.feeLines, error)
        && admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM work_order"), c.workOrders, error);
}
bool isBaseline(const Counts &c)
{
    return c.chargers == 8 && c.idleChargers == 8 && c.reservations == 0 && c.feeLines == 0 && c.workOrders == 0;
}
void printCounts(const char *label, const Counts &c)
{
    std::cout << label << ": charger=" << c.chargers << " idle=" << c.idleChargers
              << " reservation=" << c.reservations << " fee_line=" << c.feeLines
              << " work_order=" << c.workOrders << "\n";
}

class CleanupGuard final {
public:
    explicit CleanupGuard(AdminConnection &admin) : admin_(admin) {}
    ~CleanupGuard()
    {
        if (!active_) return;
        QString ignored; int affected = 0;
        admin_.execute(QStringLiteral("UPDATE charger SET state='Idle' WHERE id IN (1,2,4) AND state<>'Idle'"), &affected, ignored);
        admin_.execute(QStringLiteral("DELETE fl FROM fee_line fl JOIN reservation r ON r.id=fl.reservation_id WHERE r.plate LIKE 'D3IT-%'"), &affected, ignored);
        admin_.execute(QStringLiteral("DELETE FROM reservation WHERE plate LIKE 'D3IT-%'"), &affected, ignored);
    }
    bool run(QString &error, int &feeAffected, int &reservationAffected)
    {
        if (!active_) { error = QStringLiteral("cleanup already ran"); return true; }
        if (!admin_.execute(QStringLiteral("DELETE fl FROM fee_line fl JOIN reservation r ON r.id=fl.reservation_id WHERE r.plate LIKE 'D3IT-%'"), &feeAffected, error)) return false;
        if (!admin_.execute(QStringLiteral("DELETE FROM reservation WHERE plate LIKE 'D3IT-%'"), &reservationAffected, error)) return false;
        int chargerAffected = 0;
        if (!admin_.execute(QStringLiteral("UPDATE charger SET state='Idle' WHERE id IN (1,2,4) AND state<>'Idle'"), &chargerAffected, error)) return false;
        std::cout << "sql_cleanup=DELETE D3IT fee_line affected=" << feeAffected
                  << " reservation affected=" << reservationAffected << " charger reset=" << chargerAffected << "\n";
        active_ = false;
        return true;
    }
private:
    AdminConnection &admin_;
    bool active_ = true;
};

// A test wrapper around the real MySQL connection that injects a failure after earlier writes
// have already happened, so the browser-visible service rollback can be checked on real SQL.
class FaultUnitOfWork final : public IUnitOfWork {
public:
    explicit FaultUnitOfWork(MySqlUnitOfWork &inner) : inner_(inner) {}
    bool failFeeLines = false;
    bool failCommit = false;

    Result<std::vector<ChargerRecord>> listChargers(std::optional<t06::SiteType> siteType = std::nullopt,
                                                     std::optional<ChargerState> state = std::nullopt) override
    { return inner_.listChargers(siteType, state); }
    Result<std::vector<ReservationRecord>> listReservations(std::optional<std::int64_t> chargerId = std::nullopt,
                                                             std::optional<std::string> plate = std::nullopt,
                                                             std::optional<ReservationStatus> status = std::nullopt) override
    { return inner_.listReservations(chargerId, plate, status); }
    Result<ReservationRecord> getReservation(std::int64_t id) override { return inner_.getReservation(id); }
    Result<void> beginTransaction() override { return inner_.beginTransaction(); }
    Result<void> commitTransaction() override
    {
        if (failCommit) return Result<void>::failure(ErrorCode::DatabaseFailure, "D3 fault: commit failed");
        return inner_.commitTransaction();
    }
    void rollbackTransaction() noexcept override { inner_.rollbackTransaction(); }
    Result<ChargerRecord> lockChargerForUpdate(std::int64_t id) override { return inner_.lockChargerForUpdate(id); }
    Result<ChargerRecord> expireOverdueForCharger(std::int64_t id, std::int64_t now) override { return inner_.expireOverdueForCharger(id, now); }
    Result<std::vector<ReservationRecord>> listActiveReservationsForChargerForUpdate(std::int64_t id) override
    { return inner_.listActiveReservationsForChargerForUpdate(id); }
    Result<std::int64_t> insertReservation(const ReservationRecord &record) override { return inner_.insertReservation(record); }
    Result<void> updateReservation(const ReservationRecord &record) override { return inner_.updateReservation(record); }
    Result<void> updateChargerState(std::int64_t id, ChargerState state) override { return inner_.updateChargerState(id, state); }
    Result<void> insertFeeLines(std::int64_t id, const std::vector<FeeLine> &lines) override
    {
        if (failFeeLines) return Result<void>::failure(ErrorCode::DatabaseFailure, "D3 fault: fee-line insert failed");
        return inner_.insertFeeLines(id, lines);
    }
    Result<std::vector<FeeLine>> listFeeLines(std::int64_t id) override { return inner_.listFeeLines(id); }
    Result<std::vector<WorkOrder>> listWorkOrders() override { return inner_.listWorkOrders(); }
private:
    MySqlUnitOfWork &inner_;
};

bool sameBill(const Bill &a, const Bill &b)
{
    if (a.energyWh != b.energyWh || a.energyCents != b.energyCents || a.penaltyCents != b.penaltyCents
        || a.totalCents != b.totalCents || a.slices.size() != b.slices.size()
        || a.feeLines.size() != b.feeLines.size()) return false;
    for (std::size_t i = 0; i < a.slices.size(); ++i) {
        const auto &x = a.slices[i]; const auto &y = b.slices[i];
        if (x.startAt != y.startAt || x.endAt != y.endAt || x.wh != y.wh
            || x.rateCentsPerKwh != y.rateCentsPerKwh || x.holidayPercent != y.holidayPercent
            || x.holidayName != y.holidayName || x.bandName != y.bandName) return false;
    }
    for (std::size_t i = 0; i < a.feeLines.size(); ++i) {
        const auto &x = a.feeLines[i]; const auto &y = b.feeLines[i];
        if (x.lineNo != y.lineNo || x.kind != y.kind || x.description != y.description
            || x.amountCents != y.amountCents) return false;
    }
    return true;
}

std::optional<ChargerRecord> chargerOf(ChargingService &service, std::int64_t id)
{
    const auto rows = service.listChargers();
    if (!rows.ok()) return std::nullopt;
    for (const ChargerRecord &c : *rows) if (c.id == id) return c;
    return std::nullopt;
}

QString resolveD3ConfigPath(int argc, char **argv)
{
    if (argc >= 2) return QString::fromLocal8Bit(argv[1]);
    QDir directory(QCoreApplication::applicationDirPath());
    for (int level = 0; level < 6; ++level) {
        const QString candidate = directory.absoluteFilePath(QStringLiteral("config/tariff.json"));
        if (QFileInfo::exists(candidate)) return candidate;
        if (!directory.cdUp()) break;
    }
    const QString fromCwd = QDir::current().absoluteFilePath(QStringLiteral("config/tariff.json"));
    if (QFileInfo::exists(fromCwd)) return fromCwd;
    return {};
}

int pauseOnlyForDoubleClick(int exitCode, int argc)
{
    if (argc < 2) {
        std::cout << "\n按回车键退出...";
        std::cin.get();
    }
    return exitCode;
}

QString promptPasswordFromConsole()
{
#ifdef _WIN32
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (input == INVALID_HANDLE_VALUE || !GetConsoleMode(input, &mode)) return {};
    std::cout << "Enter t06_app MySQL password (input hidden): ";
    std::cout.flush();
    std::string typed;
    for (;;) {
        const int ch = _getch();
        if (ch == '\r' || ch == '\n' || ch == -1) break;
        if (ch == '\b') {
            if (!typed.empty()) typed.pop_back();
            continue;
        }
        if (ch >= 32) typed.push_back(static_cast<char>(ch));
    }
    std::cout << "\n";
    return QString::fromLocal8Bit(typed.c_str());
#else
    return {};
#endif
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    const QString configPath = resolveD3ConfigPath(argc, argv);
    if (configPath.isEmpty()) {
        std::cerr << "[SKIP] cannot find config/tariff.json for the D3 MySQL test.\n";
        return pauseOnlyForDoubleClick(2, argc);
    }
    QString password = qEnvironmentVariable("T06_DB_PASSWORD");
    if (password.isEmpty()) password = promptPasswordFromConsole();
    if (password.isEmpty()) {
        std::cout << "[SKIP] T06_DB_PASSWORD is not set and no interactive console is available; real MySQL D3 integration was not attempted.\n";
        return pauseOnlyForDoubleClick(77, argc);
    }
    const auto loaded = loadTariffConfig(configPath);
    if (!loaded.ok()) {
        std::cerr << "cannot load tariff config: " << loaded.message << "\n";
        return pauseOnlyForDoubleClick(1, argc);
    }
    const TariffConfig tariff = *loaded;
    const DatabaseConnectionConfig config = DatabaseConnectionConfig::fromEnvironment();
    Checks checks;
    QString error;
    AdminConnection admin;
    if (!admin.open(config, password, error)) { std::cerr << "admin connection failed: " << error.toStdString() << "\n"; return pauseOnlyForDoubleClick(1, argc); }

    std::cout << "T06 D3 real MySQL integration\n";
    Counts before;
    checks.check(readCounts(admin, before, error), "admin connection can count four tables");
    printCounts("baseline", before);
    const bool baselineShapeOk = before.chargers == 8 && before.idleChargers == 8;
    checks.check(baselineShapeOk, "baseline has 8 chargers and all 8 are Idle");
    qint64 targetReservations = -1;
    checks.check(admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM reservation WHERE charger_id IN (1,2,4)"), targetReservations, error) && targetReservations == 0,
                 "target chargers 1/2/4 have no pre-existing reservations to disturb");
    if (!baselineShapeOk || targetReservations != 0) { std::cerr << "baseline shape unsafe; D3 test refuses to modify data\n"; return 1; }
    if (!isBaseline(before)) {
        std::cout << "NOTE: pre-existing reservations remain untouched (baseline reservation=" << before.reservations << "); only D3IT rows are cleaned\n";
    }
    CleanupGuard cleanup(admin);

    const std::int64_t now = QDateTime::currentSecsSinceEpoch() / 60;
    const std::int64_t start = now + 10;
    const std::int64_t end = start + 120;
    const std::int64_t chargingStart = start + 5;
    const std::int64_t finish = end + tariff.graceMinutes + 5;
    std::cout << "fixed_now=" << now << " start=" << start << " end=" << end
              << " charging_start=" << chargingStart << " finish=" << finish
              << " grace=" << tariff.graceMinutes << "\n";

    Bill expected;
    {
        auto writerResult = MySqlUnitOfWork::create(config, password);
        if (!writerResult.ok()) { std::cerr << "writer connection failed: " << writerResult.message << "\n"; return 1; }
        std::unique_ptr<MySqlUnitOfWork> writer = std::move(*writerResult);
        FaultUnitOfWork fault(*writer);
        ChargingService service(fault, tariff);
        const auto beforeCharge = service.listChargers();
        ChargerRecord charger1;
        if (beforeCharge.ok()) {
            for (const ChargerRecord &c : *beforeCharge) if (c.id == 1) charger1 = c;
        }
        checks.check(beforeCharge.ok() && charger1.id == 1 && charger1.state == ChargerState::Idle,
                     "charger 1 is the seed Idle fast charger before the run");

        const auto slices = t06::buildEnergySlices(chargingStart, finish, charger1.ratedPowerW, tariff);
        const auto penalty = t06::computeOvertimePenalty(finish, end, tariff.graceMinutes,
                                                          tariff.overtimeCentsPerMinute, false);
        const t06::TimeOfUsePricingStrategy pricing;
        const auto expectedBill = slices.ok() && penalty.ok() ? t06::buildBill(*slices, *penalty, pricing)
                                                               : Result<Bill>::failure(ErrorCode::InvalidInput, "expected bill setup failed");
        checks.check(expectedBill.ok() && expectedBill->penaltyCents.cents() > 0,
                     "core expected bill has a positive overstay penalty after grace");
        if (expectedBill.ok()) expected = *expectedBill;

        const auto created = service.reserve(1, "D3IT-A1", start, end, now);
        checks.check(created.ok(), "real MySQL reserve creates the D3 reservation id");
        if (!created.ok()) return 1;
        const std::int64_t id = *created;
        std::cout << "created_reservation_id=" << id << "\n";
        auto rows = writer->getReservation(id);
        checks.check(rows.ok() && rows->status == ReservationStatus::Pending && rows->bufferMinutes == 10
                         && rows->createdAt == now && chargerOf(service, 1)
                         && chargerOf(service, 1)->state == ChargerState::Idle,
                     "reserved reservation is Pending; charger remains Idle before check-in");

        const auto checkIn = service.checkIn(id, now);
        checks.check(checkIn.ok(), "real MySQL checkIn at now succeeds");
        rows = writer->getReservation(id);
        checks.check(rows.ok() && rows->status == ReservationStatus::CheckedIn
                         && rows->checkedInAt && *rows->checkedInAt == now
                         && chargerOf(service, 1) && chargerOf(service, 1)->state == ChargerState::Reserved,
                     "checkIn commits CheckedIn/checked_in_at and charger Reserved");

        const auto started = service.startCharging(id, chargingStart);
        checks.check(started.ok(), "real MySQL startCharging succeeds");
        rows = writer->getReservation(id);
        checks.check(rows.ok() && rows->status == ReservationStatus::Charging
                         && rows->chargingStartedAt && *rows->chargingStartedAt == chargingStart
                         && chargerOf(service, 1) && chargerOf(service, 1)->state == ChargerState::Charging,
                     "startCharging commits Charging/charging_started_at and charger Charging");

        fault.failFeeLines = true;
        const auto failedLines = service.finishAndSettle(id, finish);
        fault.failFeeLines = false;
        checks.check(!failedLines.ok() && failedLines.error == ErrorCode::DatabaseFailure
                         && !writer->hasActiveTransaction(),
                     "fee-line insert failure rolls back a real MySQL transaction");
        rows = writer->getReservation(id);
        qint64 feeCount = -1;
        QString ignored;
        checks.check(admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM fee_line WHERE reservation_id = %1").arg(id), feeCount, ignored),
                     "admin can count fee lines after injected fee-line failure");
        checks.check(rows.ok() && rows->status == ReservationStatus::Charging && !rows->closedAt
                         && !rows->energyWh && !rows->totalCents && rows->energySnapshotJson.empty()
                         && feeCount == 0 && chargerOf(service, 1)
                         && chargerOf(service, 1)->state == ChargerState::Charging,
                     "after fee-line failure reservation stays Charging, charger Charging and no fee lines exist");

        fault.failCommit = true;
        const auto failedCommit = service.finishAndSettle(id, finish);
        fault.failCommit = false;
        checks.check(!failedCommit.ok() && failedCommit.error == ErrorCode::DatabaseFailure
                         && !writer->hasActiveTransaction(),
                     "commit failure returns DatabaseFailure and leaves no active transaction");
        rows = writer->getReservation(id);
        checks.check(admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM fee_line WHERE reservation_id = %1").arg(id), feeCount, ignored),
                     "admin can count fee lines after injected commit failure");
        checks.check(rows.ok() && rows->status == ReservationStatus::Charging && !rows->closedAt
                         && !rows->energyWh && !rows->totalCents && rows->energySnapshotJson.empty()
                         && feeCount == 0 && chargerOf(service, 1)
                         && chargerOf(service, 1)->state == ChargerState::Charging,
                     "commit failure rolls back Completed/Idle/fee-line writes on real MySQL");

        const auto settled = service.finishAndSettle(id, finish);
        checks.check(settled.ok(), "finishAndSettle succeeds on real MySQL after rollback retry");
        if (!settled.ok()) return 1;
        checks.check(sameBill(*settled, expected),
                     "real MySQL settlement equals the core-computed bill with penalty");

        rows = writer->getReservation(id);
        checks.check(rows.ok() && rows->status == ReservationStatus::Completed
                         && rows->closedAt && *rows->closedAt == finish
                         && rows->closeReason && *rows->closeReason == CloseReason::UserFinish
                         && rows->energyWh && *rows->energyWh == expected.energyWh
                         && rows->energyCents && rows->energyCents->cents() == expected.energyCents.cents()
                         && rows->penaltyCents && rows->penaltyCents->cents() == expected.penaltyCents.cents()
                         && rows->totalCents && rows->totalCents->cents() == expected.totalCents.cents()
                         && !rows->energySnapshotJson.empty(),
                     "real reservation row stores Completed/UserFinish totals and JSON snapshot");
        checks.check(chargerOf(service, 1) && chargerOf(service, 1)->state == ChargerState::Idle,
                     "successful settlement sets charger 1 to Idle in the same transaction");
        const auto gotBill = service.getBill(id);
        checks.check(gotBill.ok() && sameBill(*gotBill, *settled),
                     "getBill reads back the same three fee lines and slices from MySQL");

        qint64 feeSum = -1, sqlTotal = -1;
        checks.check(admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM fee_line WHERE reservation_id = %1").arg(id), feeCount, ignored)
                         && admin.integerScalar(QStringLiteral("SELECT COALESCE(SUM(amount_cents),0) FROM fee_line WHERE reservation_id = %1").arg(id), feeSum, ignored)
                         && admin.integerScalar(QStringLiteral("SELECT total_cents FROM reservation WHERE id = %1").arg(id), sqlTotal, ignored),
                     "admin SELECT COUNT/SUM/total succeeds for the settled bill");
        checks.check(feeCount == 3 && feeSum == sqlTotal && sqlTotal == expected.totalCents.cents(),
                     "SQL check: 3 fee_line rows, SUM(amount_cents) equals reservation.total_cents");
        std::cout << "sql_after_settle: reservation_total=" << sqlTotal << " fee_line_count=" << feeCount
                  << " fee_line_sum=" << feeSum << " energy_wh=" << expected.energyWh
                  << " energy_cents=" << expected.energyCents.cents()
                  << " penalty_cents=" << expected.penaltyCents.cents() << "\n";
        for (const FeeLine &line : expected.feeLines) {
            std::cout << "sql_expected_line: line_no=" << line.lineNo << " kind=" << t06::displayName(line.kind)
                      << " amount_cents=" << line.amountCents.cents() << "\n";
        }
        for (const auto &slice : expected.slices) {
            std::cout << "expected_slice: [" << slice.startAt << "," << slice.endAt << ") wh=" << slice.wh
                      << " rate=" << slice.rateCentsPerKwh << " percent=" << slice.holidayPercent
                      << " band=" << slice.bandName << "\n";
        }
        writer.reset();

        auto restartedResult = MySqlUnitOfWork::create(config, password);
        if (!restartedResult.ok()) { std::cerr << "restart connection failed: " << restartedResult.message << "\n"; return 1; }
        std::unique_ptr<MySqlUnitOfWork> restarted = std::move(*restartedResult);
        ChargingService again(*restarted, tariff);
        const auto persisted = again.getBill(id);
        checks.check(persisted.ok() && sameBill(*persisted, expected),
                     "after reconnecting with a fresh unit of work, saved bill totals/lines/slices are readable");

        const auto cancelled = again.reserve(2, "D3IT-C1", start, end, now);
        checks.check(cancelled.ok(), "reserve charger 2 for the real MySQL cancel flow");
        if (!cancelled.ok()) return 1;
        const std::int64_t cid = *cancelled;
        const auto cancel = again.cancel(cid, now);
        rows = restarted->getReservation(cid);
        checks.check(cancel.ok() && rows.ok() && rows->status == ReservationStatus::Cancelled
                         && rows->closedAt && *rows->closedAt == now && rows->closeReason
                         && *rows->closeReason == CloseReason::UserCancel && !rows->totalCents
                         && chargerOf(again, 2) && chargerOf(again, 2)->state == ChargerState::Idle,
                     "cancel on MySQL writes Cancelled/UserCancel, leaves charger 2 Idle and no charges");
        const auto secondCancel = again.cancel(cid, now);
        checks.check(!secondCancel.ok() && secondCancel.error == ErrorCode::IllegalReservationState,
                     "second cancel of the MySQL Cancelled row returns IllegalReservationState");
        qint64 cancelFees = -1;
        checks.check(admin.integerScalar(QStringLiteral("SELECT COUNT(*) FROM fee_line WHERE reservation_id = %1").arg(cid), cancelFees, ignored)
                         && cancelFees == 0, "cancelled MySQL reservation writes zero fee lines");

        const auto expiredReserve = again.reserve(4, "D3IT-E1", now - 90, now - 30, now);
        checks.check(expiredReserve.ok(), "reserve charger 4 with an already-ended window for expiry");
        if (!expiredReserve.ok()) return 1;
        const std::int64_t eid = *expiredReserve;
        const auto expired = again.expireOverdue(now);
        rows = restarted->getReservation(eid);
        checks.check(expired.ok() && rows.ok() && rows->status == ReservationStatus::Expired
                         && rows->closedAt && *rows->closedAt == now && rows->closeReason
                         && *rows->closeReason == CloseReason::Expired
                         && chargerOf(again, 4) && chargerOf(again, 4)->state == ChargerState::Idle,
                     "expireOverdue on MySQL expires the overdue Pending and keeps charger 4 Idle");
        const auto cancelExpired = again.cancel(eid, now);
        checks.check(!cancelExpired.ok() && cancelExpired.error == ErrorCode::IllegalReservationState,
                     "cancel after committed expiry rejects the expired reservation");
    }

    QString err; int feeAffected = 0, reservationAffected = 0;
    checks.check(cleanup.run(err, feeAffected, reservationAffected), "cleanup deletes D3IT fee lines then reservations and resets charger states");
    Counts after;
    checks.check(readCounts(admin, after, error), "admin can count tables after cleanup");
    const bool cleanedToBaseline = after.chargers == before.chargers && after.idleChargers == before.idleChargers
        && after.reservations == before.reservations && after.feeLines == before.feeLines
        && after.workOrders == before.workOrders;
    checks.check(cleanedToBaseline, "after cleanup all counts equal the original baseline; pre-existing rows are untouched");
    printCounts("after_cleanup", after);
    if (checks.failed != 0) {
        std::cout << "charging_data D3 MySQL integration: FAIL (" << checks.failed << " failed, " << checks.passed << " passed)\n";
        return pauseOnlyForDoubleClick(1, argc);
    }
    std::cout << "charging_data D3 MySQL integration: PASS (" << checks.passed << "/" << checks.passed << " checks)\n";
    return pauseOnlyForDoubleClick(0, argc);
}
