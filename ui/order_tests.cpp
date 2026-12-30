#include "mainwindow.h"
#include "pages.h"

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
#include <QTimeZone>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace t06;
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

void capture(QWidget *window, const QString &name)
{
    const auto args = qApp->arguments();
    const auto index = args.indexOf("--screenshots");
    if (index < 0)
        return;
    CHECK(index + 1 < args.size());
    QApplication::processEvents();
    CHECK(window->grab().save(QDir(args.at(index + 1)).filePath("day3-" + name + ".png")));
}

std::int64_t testMinute()
{
    return QDateTime(QDate(2026, 12, 31), QTime(23, 15),
                     QTimeZone("Asia/Shanghai")).toSecsSinceEpoch() / 60;
}

void verifyBill(BillingPage *billing)
{
    auto *table = billing->findChild<QTableWidget *>("slices");
    CHECK(table->isVisible() && table->rowCount() == 2);
    CHECK(table->item(0, 0)->text() == "2026-12-31 23:45 – 2027-01-01 00:00");
    CHECK(table->item(1, 0)->text() == "2027-01-01 00:00 – 00:15");
    for (int i = 0; i < 2; ++i) {
        CHECK(table->item(i, 1)->text() == "谷电");
        CHECK(table->item(i, 2)->text() == "30000" && table->item(i, 3)->text() == "30");
    }
    CHECK(table->item(0, 4)->text() == "100%");
    CHECK(table->item(1, 4)->text().contains("120%") && table->item(1, 4)->text().contains("元旦"));
    CHECK(billing->findChild<QLabel *>("energy")->text().contains("60000 Wh"));
    const auto amounts = billing->findChildren<QLabel *>("amount");
    CHECK(amounts.size() == 3 && amounts[0]->text() == "18.00 元"
          && amounts[1]->text() == "1.80 元" && amounts[2]->text() == "0.05 元");
    CHECK(billing->findChild<QLabel *>("total")->text() == "19.85 元");
    CHECK(!button(billing, "开始充电")->isEnabled() && !button(billing, "结束并结算")->isEnabled());
}

void verifyHistory(MainWindow &window)
{
    window.findChild<QTabWidget *>()->setCurrentIndex(2);
    auto *billing = window.findChild<BillingPage *>();
    auto *orders = billing->findChild<QComboBox *>("billingOrder");
    CHECK(orders->count() == 2 && orders->itemText(0).contains("已完成并结算"));
    CHECK(orders->itemText(1).contains("已取消"));
    orders->setCurrentIndex(0);
    verifyBill(billing);
    button(billing, "刷新账单")->click();
    verifyBill(billing);
    capture(&window, "history");
    std::printf("PASS new process: getBill #%lld, 2 slices, 60000 Wh, 1800 + 180 + 5 = 1985 cents\n",
                static_cast<long long>(billing->selectedId()));
}

void testWindow(MainWindow &window, bool offline)
{
    auto *tabs = window.findChild<QTabWidget *>();
    auto *page = window.findChild<ReservationPage *>();
    auto *billing = window.findChild<BillingPage *>();
    auto *map = window.findChild<ChargerMapPage *>();
    auto *charger = page->findChild<QComboBox *>("charger");
    auto *plate = page->findChild<QLineEdit *>("plate");
    auto *province = page->findChild<QComboBox *>("plateProvince");
    auto *city = page->findChild<QComboBox *>("plateCity");
    auto *start = page->findChild<DateTimePicker *>("startAt");
    auto *end = page->findChild<DateTimePicker *>("endAt");
    auto *table = page->findChild<QTableWidget *>("reservations");
    auto *submit = button(page, "提交预约");
    auto *check = button(page, "签到");
    auto *cancel = button(page, "取消预约");
    auto *charge = button(billing, "开始充电");
    auto *finish = button(billing, "结束并结算");
    auto *orders = billing->findChild<QComboBox *>("billingOrder");
    auto message = [&window] { return window.statusBar()->currentMessage(); };
    auto noBill = [billing] {
        CHECK(billing->findChild<QTableWidget *>("slices")->rowCount() == 0);
        CHECK(billing->findChild<QLabel *>("billMessage")->text().contains("尚无费用"));
        CHECK(billing->findChild<QLabel *>("total")->text() == "—");
    };
    CHECK(charger && plate && province && city && start && end && table && orders);
    CHECK(province->count() == 31 && city->count() == 24);
    auto *startHour = start->findChild<QComboBox *>("hour");
    auto *startMinute = start->findChild<QComboBox *>("minute");
    CHECK(startHour && startMinute && startHour->isEditable() && startMinute->isEditable());
    CHECK(startHour->count() == 24 && startMinute->count() == 60);
    CHECK(startHour->lineEdit()->width() >= startHour->fontMetrics().horizontalAdvance("23"));
    CHECK(startMinute->lineEdit()->width() >= startMinute->fontMetrics().horizontalAdvance("59"));
    CHECK(startHour->itemText(0) == "00" && startHour->itemText(23) == "23"
          && startMinute->itemText(0) == "00" && startMinute->itemText(59) == "59");
    startHour->setCurrentText("23");
    startMinute->setCurrentText("45");
    CHECK(start->dateTime().time() == QTime(23, 45));
    startHour->setEditText("7");
    startMinute->setEditText("5");
    CHECK(start->dateTime().time() == QTime(7, 5));
    tabs->setCurrentIndex(1);
    CHECK(charger->count() == 8 && table->rowCount() == 0);
    CHECK(!check->isEnabled() && !cancel->isEnabled());
    submit->click();
    CHECK(message().contains("选择充电桩"));
    charger->setCurrentIndex(0);
    submit->click();
    CHECK(message().contains("车牌"));
    province->setCurrentText("沪");
    city->setCurrentText("A");
    plate->setText("12345");
    CHECK(province->width() >= province->fontMetrics().horizontalAdvance("沪") + 30);
    CHECK(city->lineEdit()->width() >= city->fontMetrics().horizontalAdvance("A"));
    CHECK(plate->width() >= plate->fontMetrics().horizontalAdvance("12345"));
    start->setTime(QTime(23, 45));
    end->setDateTime(start->dateTime());
    submit->click();
    CHECK(message().contains("结束时间") && !table->rowCount());

    // 23:45 至次日 00:04，00:14 缓冲结束。第二笔恰在这一分钟开始。
    end->setDateTime(start->dateTime().addSecs(19 * 60));
    submit->click();
    CHECK(table->rowCount() == 1 && page->selectedId() > 0);
    const auto id = page->selectedId();
    CHECK(table->item(0, 1)->text() == "GF-F01" && table->item(0, 5)->text() == "待签到");
    CHECK(table->item(0, 3)->text() == "2026-12-31 23:45 – 2027-01-01 00:04");
    CHECK(check->isEnabled() && cancel->isEnabled());
    CHECK(map->findChildren<QLabel *>("Idle").size() == 8);
    const auto order = "#" + QString::number(id);
    CHECK(message().contains(order));
    capture(&window, "reservation");
    submit->click();
    CHECK(message().contains("冲突") && message().count(order) == 1 && table->rowCount() == 1);
    capture(&window, "conflict");
    check->click();
    CHECK(message().contains("签到时间窗") && check->isEnabled());
    capture(&window, "early");
    tabs->setCurrentIndex(2);
    CHECK(billing->selectedId() == id && !charge->isEnabled() && !finish->isEnabled());
    noBill();
    capture(&window, "billing");

    tabs->setCurrentIndex(1);
    city->setCurrentText("B");
    plate->setText("67890");
    start->setDateTime(end->dateTime().addSecs(10 * 60));
    end->setDateTime(start->dateTime().addSecs(30 * 60));
    submit->click();
    CHECK(table->rowCount() == 2 && page->selectedId() != id);
    const auto second = page->selectedId();
    CHECK(billing->selectedId() == second);
    table->selectRow(0);
    CHECK(billing->selectedId() == id);
    button(&window, "+30 分钟")->click();
    CHECK(map->findChildren<QLabel *>("Reserved").size() == 1);
    button(&window, "−1 分钟")->click();
    CHECK(map->findChildren<QLabel *>("Idle").size() == 8);
    check->click();
    CHECK(table->item(0, 5)->text() == "已签到待充" && !check->isEnabled() && !cancel->isEnabled());
    CHECK(map->findChildren<QLabel *>("Reserved").size() == 1);
    capture(&window, "checkin");
    tabs->setCurrentIndex(2);
    CHECK(charge->isEnabled() && !finish->isEnabled());
    charge->click();
    CHECK(message().contains("预约时段") && charge->isEnabled());
    button(&window, "+1 分钟")->click();
    charge->click();
    CHECK(!charge->isEnabled() && finish->isEnabled() && table->item(0, 5)->text() == "充电中");
    CHECK(map->findChildren<QLabel *>("Charging").size() == 1);
    noBill();
    capture(&window, "charging");
    finish->click();
    CHECK(message().contains("同一分钟") && finish->isEnabled());
    noBill();

    // 第一笔仍在充电，第二笔已经到点。由 service 拒绝签到，取消不影响第一笔。
    button(&window, "+30 分钟")->click();
    orders->setCurrentIndex(1);
    tabs->setCurrentIndex(1);
    CHECK(page->selectedId() == second && check->isEnabled());
    check->click();
    CHECK(message().contains("空闲充电桩") && message().contains("充电中"));
    capture(&window, "busy");
    cancel->click();
    CHECK(table->item(1, 5)->text() == "已取消" && !check->isEnabled() && !cancel->isEnabled());
    CHECK(map->findChildren<QLabel *>("Charging").size() == 1);
    capture(&window, "cancel");
    table->selectRow(0);
    tabs->setCurrentIndex(2);
    CHECK(billing->selectedId() == id && finish->isEnabled());
    finish->click();
    CHECK(table->item(0, 5)->text() == "已完成并结算" && message().contains("已结算"));
    CHECK(map->findChildren<QLabel *>("Idle").size() == 8);
    verifyBill(billing);
    capture(&window, "settled");
    orders->setCurrentIndex(1);
    noBill();
    orders->setCurrentIndex(0);
    verifyBill(billing);
    billing->showBill(Bill{});
    CHECK(billing->findChild<QLabel *>("billMessage")->text().contains("不完整"));
    CHECK(billing->findChild<QLabel *>("total")->text() == "—");
    button(billing, "刷新账单")->click();
    verifyBill(billing);
    if (offline) {
        tabs->setCurrentIndex(0);
        auto *sample = map->findChild<QCheckBox *>();
        sample->click();
        CHECK(table->rowCount() == 4);
        sample->click();
        CHECK(table->rowCount() == 2);
        table->selectRow(0);
        tabs->setCurrentIndex(2);
        verifyBill(billing);
        // 同桩下一次成功预约会触发服务端回收。过期单不再提供任何写操作。
        tabs->setCurrentIndex(1);
        charger->setCurrentIndex(1);
        start->setTime(QTime(0, 15));
        end->setTime(QTime(0, 35));
        submit->click();
        CHECK(table->rowCount() == 3 && check->isEnabled());
        button(&window, "+30 分钟")->click();
        start->setTime(QTime(0, 45));
        end->setTime(QTime(1, 15));
        submit->click();
        CHECK(table->rowCount() == 4 && table->item(2, 5)->text() == "已过期");
        table->selectRow(2);
        CHECK(!cancel->isEnabled() && !check->isEnabled());
        tabs->setCurrentIndex(2);
        CHECK(!charge->isEnabled() && !finish->isEnabled());
        noBill();
        std::puts("PASS InMemory: expired order is read-only");
        qunsetenv("T06_DB_PASSWORD");
        MainWindow disconnected(false);
        CHECK(!button(&disconnected, "提交预约")->isEnabled());
    }
    std::printf("PASS %s UI: #%lld reserve, conflict, checkIn, startCharging, finishAndSettle, getBill, Idle\n",
                offline ? "InMemory" : "MySQL", static_cast<long long>(id));
    std::printf("PASS rejected early check-in, early start, same-minute finish and busy check-in; cancelled #%lld\n",
                static_cast<long long>(second));
    std::puts("PASS 60000 Wh, 2 slices, 1800 + 180 + 5 = 1985 cents, bill reload and stale amount clearing");
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    const auto args = app.arguments();
    const bool offline = args.contains("--inmemory");
    const bool history = args.contains("--read-test-db");
    const bool write = args.contains("--write-test-db");
    CHECK(int(offline) + int(history) + int(write) == 1);
    CHECK(offline || qEnvironmentVariable("T06_DB_NAME") == "charging_network_ui_test");
    if (args.contains("--screenshots")) {
        const auto fonts = qEnvironmentVariable("WINDIR") + "/Fonts/";
        for (const auto *file : {"msyh.ttc", "msyhbd.ttc"})
            QFontDatabase::addApplicationFont(fonts + file);
    }
    MainWindow::configureApplication(app);
    CHECK(DisplayText::yuan(Money(5)) == "0.05 元" && DisplayText::yuan(Money(0)) == "0.00 元");
    CHECK(DisplayText::yuan(Money(std::numeric_limits<std::int64_t>::max())) == "92233720368547758.07 元");
    DemoClock clock(testMinute);
    if (history)
        clock.advance(60);
    MainWindow window(offline, nullptr, clock);
    window.show();
    QApplication::processEvents();
    if (history)
        verifyHistory(window);
    else
        testWindow(window, offline);
    return 0;
}
