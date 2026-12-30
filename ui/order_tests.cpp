#include "mainwindow.h"
#include "pages.h"
#include "charging_data/in_memory_unit_of_work.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDir>
#include <QFontDatabase>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QTimeZone>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace t06;
using Status = ReservationStatus;
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

QPushButton *button(QWidget *page, const QString &name)
{
    for (auto *candidate : page->findChildren<QPushButton *>())
        if (candidate->text() == name)
            return candidate;
    CHECK(false);
    return nullptr;
}

void capture(QWidget *window, QString name)
{
    const auto args = qApp->arguments();
    const auto index = args.indexOf("--screenshots");
    if (index < 0)
        return;
    QApplication::processEvents();
    CHECK(window->grab().save(QDir(args.at(index + 1)).filePath("day3-" + name + ".png")));
}

// 只用于验证冻结接口的信号、返回值和金额展示。没有持久化，也不参与主程序构建。
struct Fixture {
    Bill bill;
    int checks = 0, cancels = 0, starts = 0, finishes = 0, reads = 0;
    Result<void> checkIn(qint64 id, qint64 now) {
        CHECK(id == 42 && now == 120);
        ++checks;
        return Result<void>::failure(ErrorCode::OutsideCheckInWindow, "尚未到签到时间");
    }
    Result<void> cancel(qint64 id, qint64 now) {
        CHECK(id == 42 && now == 120);
        ++cancels;
        return Result<void>::success();
    }
    Result<void> startCharging(qint64 id, qint64 now) {
        CHECK(id == 42 && now == 120);
        ++starts;
        return Result<void>::success();
    }
    Result<Bill> finishAndSettle(qint64 id, qint64 now) {
        CHECK(id == 42 && now == 150);
        ++finishes;
        return Result<Bill>::success(bill);
    }
    Result<Bill> getBill(qint64 id) {
        CHECK(id == 42);
        ++reads;
        return Result<Bill>::success(bill);
    }
};

void testContract()
{
    CHECK(DisplayText::yuan(Money(5)) == "0.05 元");
    CHECK(DisplayText::yuan(Money(0)) == "0.00 元");
    CHECK(DisplayText::yuan(Money(std::numeric_limits<std::int64_t>::max())) == "92233720368547758.07 元");
    CHECK(DisplayText::failure(Result<int>::conflict(25, "时段冲突")).contains("25"));
    Fixture fixture;
    auto actions = OrderActions::from(fixture);
    CHECK(actions.cancel && actions.checkIn && actions.startCharging && actions.finishAndSettle && actions.getBill);
    auto cards = buildMap(charging::data::makeSeedChargerRecords(), {}, 120);
    CHECK(cards.ok());
    ReservationRecord r;
    r.id = 42;
    r.chargerId = 1;
    r.plate = "沪A12345";
    r.startAt = QDateTime(QDate(2026, 12, 31), QTime(23, 45), QTimeZone("Asia/Shanghai")).toSecsSinceEpoch() / 60;
    r.endAt = r.startAt + 30;
    auto &bill = fixture.bill;
    bill.energyWh = 60000;
    bill.slices = {{r.startAt, r.startAt + 15, 30000, 30, 100, "", "谷电"},
                   {r.startAt + 15, r.endAt, 30000, 30, 120, "元旦", "谷电"}};
    bill.feeLines = {{3, FeeKind::OvertimePenalty, "", Money(0)},
                     {1, FeeKind::EnergyBase, "", Money(1800)},
                     {2, FeeKind::HolidayPremium, "", Money(180)}};
    bill.totalCents = Money(1980);
    bill.energyCents = bill.totalCents;
    ReservationPage reservations;
    BillingPage billing;
    auto *cancel = button(&reservations, "取消预约");
    auto *check = button(&reservations, "签到");
    auto *start = button(&billing, "开始充电");
    auto *finish = button(&billing, "结束并结算");
    QObject::connect(&reservations, &ReservationPage::checkInRequested, [&](qint64 id) {
        CHECK(DisplayText::failure(actions.checkIn(id, 120)) == "尚未到签到时间");
    });
    QObject::connect(&reservations, &ReservationPage::cancelRequested, [&](qint64 id) {
        CHECK(actions.cancel(id, 120).ok());
    });
    QObject::connect(&billing, &BillingPage::startRequested, [&](qint64 id) {
        CHECK(actions.startCharging(id, 120).ok());
    });
    QObject::connect(&billing, &BillingPage::settleRequested, [&](qint64 id) {
        const auto result = actions.finishAndSettle(id, 150);
        CHECK(result.ok());
        r.status = Status::Completed;
        billing.showOrders(*cards, {r}, id, true, true, &*result);
    });
    QObject::connect(&billing, &BillingPage::billRequested, [&](qint64 id) {
        const auto result = actions.getBill(id);
        CHECK(result.ok());
        billing.showBill(*result);
    });
    for (const auto state : {Status::Pending, Status::CheckedIn, Status::Charging,
                             Status::Completed, Status::Cancelled, Status::Expired}) {
        r.status = state;
        reservations.showOrders(*cards, {r}, 120, r.id, true, true);
        billing.showOrders(*cards, {r}, r.id, true, true);
        CHECK(cancel->isEnabled() == (state == Status::Pending));
        CHECK(check->isEnabled() == (state == Status::Pending));
        CHECK(start->isEnabled() == (state == Status::CheckedIn));
        CHECK(finish->isEnabled() == (state == Status::Charging));
        cancel->click();
        check->click();
        start->click();
        finish->click();
        auto *table = billing.findChild<QTableWidget *>("slices");
        const auto *total = billing.findChild<QLabel *>("total");
        if (state == Status::Charging || state == Status::Completed) {
            CHECK(!start->isEnabled() && !finish->isEnabled());
            CHECK(table->rowCount() == 2 && table->item(0, 0)->text().contains("2027-01-01"));
            CHECK(table->item(1, 2)->text() == "30000" && table->item(1, 3)->text() == "30");
            CHECK(table->item(1, 4)->text().contains("120%"));
            CHECK(total->text() == "19.80 元");
            const auto amounts = billing.findChildren<QLabel *>("amount");
            CHECK(amounts.size() == 3 && amounts[0]->text() == "18.00 元"
                && amounts[1]->text() == "1.80 元" && amounts[2]->text() == "0.00 元");
            CHECK(billing.findChild<QLabel *>("energy")->text().contains("60000 Wh"));
        } else {
            CHECK(table->rowCount() == 0 && total->text() == "—");
            CHECK(billing.findChild<QLabel *>("billMessage")->text().contains("尚无费用"));
        }
    }
    CHECK(fixture.checks == 1 && fixture.cancels == 1 && fixture.starts == 1
          && fixture.finishes == 1 && fixture.reads == 1);
    r.status = Status::Completed;
    billing.showOrders(*cards, {r}, r.id, true, true);
    billing.findChild<QLabel *>("title")->setText("计费明细（界面测试样例）");
    billing.resize(1152, 526);
    billing.setStyleSheet("BillingPage { background: #f2f6fa; }");
    billing.show();
    capture(&billing, "bill-fixture");
    bill.feeLines.pop_back();
    billing.showBill(bill);
    CHECK(billing.findChild<QLabel *>("total")->text() == "—");
    CHECK(billing.findChild<QLabel *>("billMessage")->text().contains("不完整"));
    std::puts("PASS UI contract fixture: six statuses, action ids, error, settlement, bill lookup, missing lines, integer cents");
}

void testWindow()
{
    const bool offline = qApp->arguments().contains("--inmemory");
    CHECK(offline || (qApp->arguments().contains("--write-test-db")
          && qEnvironmentVariable("T06_DB_NAME") == "charging_network_ui_test"));
    MainWindow *window = nullptr;
    for (auto *widget : QApplication::topLevelWidgets())
        if (widget->findChild<ChargerMapPage *>())
            window = static_cast<MainWindow *>(widget);
    CHECK(window);
    auto *tabs = window->findChild<QTabWidget *>();
    auto *page = window->findChild<ReservationPage *>();
    auto *billing = window->findChild<BillingPage *>();
    auto *map = window->findChild<ChargerMapPage *>();
    auto *charger = page->findChild<QComboBox *>("charger");
    auto *plate = page->findChild<QLineEdit *>("plate");
    auto *start = page->findChild<QDateTimeEdit *>("startAt");
    auto *end = page->findChild<QDateTimeEdit *>("endAt");
    auto *table = page->findChild<QTableWidget *>("reservations");
    auto *submit = button(page, "提交预约");
    auto message = [window] { return window->statusBar()->currentMessage(); };
    CHECK(charger && plate && start && end && table);
    tabs->setCurrentIndex(1);
    CHECK(charger->count() == 8 && table->rowCount() == 0);
    CHECK(!button(page, "签到")->isEnabled() && !button(page, "取消预约")->isEnabled());
    submit->click();
    CHECK(message().contains("选择充电桩"));
    charger->setCurrentIndex(0);
    submit->click();
    CHECK(message().contains("车牌"));
    plate->setText("沪A12345");
    end->setDateTime(start->dateTime());
    submit->click();
    CHECK(message().contains("结束时间") && !table->rowCount());
    end->setDateTime(start->dateTime().addSecs(3600));
    submit->click();
    CHECK(table->rowCount() == 1 && page->selectedId() > 0);
    const auto id = page->selectedId();
    CHECK(table->item(0, 1)->text() == "GF-F01" && table->item(0, 5)->text() == "待签到");
    CHECK(table->item(0, 3)->text().startsWith(start->text()));
    CHECK(map->findChildren<QLabel *>("Reserved").size() == 1);
    const auto order = "#" + QString::number(id);
    CHECK(message().contains(order));
    capture(window, "reservation");
    submit->click();
    CHECK(message().contains("冲突") && message().count(order) == 1 && table->rowCount() == 1);
    capture(window, "conflict");
    tabs->setCurrentIndex(2);
    CHECK(billing->selectedId() == id);
    CHECK(!button(billing, "开始充电")->isEnabled() && !button(billing, "结束并结算")->isEnabled());
    CHECK(billing->findChild<QLabel *>("billMessage")->text().contains("尚无费用"));
    capture(window, "billing");
    tabs->setCurrentIndex(1);
    charger->setCurrentIndex(2);
    const auto tomorrow = start->date().addDays(1);
    start->setDate(tomorrow);
    start->setTime(QTime(23, 45));
    end->setDate(tomorrow.addDays(1));
    end->setTime(QTime(0, 15));
    submit->click();
    CHECK(table->rowCount() == 2 && table->item(1, 3)->text().endsWith("00:15"));
    CHECK(page->selectedId() != id && billing->selectedId() == page->selectedId());
    table->selectRow(0);
    CHECK(billing->selectedId() == id);
    tabs->setCurrentIndex(2);
    billing->findChild<QComboBox *>("billingOrder")->setCurrentIndex(1);
    tabs->setCurrentIndex(1);
    CHECK(page->selectedId() != id && page->selectedId() == billing->selectedId());
    if (offline) {
        tabs->setCurrentIndex(0);
        auto *sample = map->findChild<QCheckBox *>();
        sample->click();
        CHECK(table->rowCount() == 4);
        sample->click();
        CHECK(table->rowCount() == 2);
        qunsetenv("T06_DB_PASSWORD");
        MainWindow disconnected(false);
        CHECK(!button(&disconnected, "提交预约")->isEnabled());
    }
    std::printf("PASS %s UI: validation, reserve, conflict #%lld, map, billing selection, overnight booking\n",
                offline ? "InMemory" : "MySQL", static_cast<long long>(id));
    testContract();
    qApp->quit();
}

void startTest()
{
    // Windows 离屏插件不一定会枚举系统字体，截图时显式加载本机字体。
    if (qApp->arguments().contains("--screenshots")) {
        const auto fonts = qEnvironmentVariable("WINDIR") + "/Fonts/";
        for (const auto *file : {"msyh.ttc", "msyhbd.ttc"})
            QFontDatabase::addApplicationFont(fonts + file);
    }
    QTimer::singleShot(150, testWindow);
}
}
Q_COREAPP_STARTUP_FUNCTION(startTest)
