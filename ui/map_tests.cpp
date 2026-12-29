#include "mainwindow.h"
#include "pages.h"
#include "charging_data/in_memory_unit_of_work.h"

#include <QApplication>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

namespace {
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

void testModel()
{
    using namespace t06;
    using namespace charging::data;
    const auto chargers = makeSeedChargerRecords();
    const auto empty = buildMap(chargers, {}, 100);
    CHECK(empty.ok() && empty->size() == 8);
    CHECK(!empty->at(0).current && !empty->at(0).next);
    CHECK(!buildMap({}, {}, 100).ok());
    CHECK(!buildMap({chargers[0], chargers[0]}, {}, 100).ok());

    auto order = [](int id, int charger, int start, int end, ReservationStatus status) {
        ReservationRecord r;
        r.id = id;
        r.chargerId = charger;
        r.startAt = start;
        r.endAt = end;
        r.status = status;
        return r;
    };
    using State = ReservationStatus;
    CHECK(!buildMap(chargers, {order(1, 99, 1, 2, State::Pending)}, 0).ok());
    CHECK(!buildMap(chargers, {order(1, 1, 2, 2, State::Pending)}, 0).ok());

    InMemoryUnitOfWork store(chargers, {
        order(4, 1, 135, 150, State::Pending),
        order(3, 1, 110, 120, State::Pending),
        order(2, 1, 95, 105, State::Cancelled),
        order(1, 1, 80, 100, State::Pending),
        order(5, 2, 110, 120, State::CheckedIn),
        order(6, 3, 10, 70, State::Charging),
        order(7, 3, 85, 120, State::Pending),
        order(8, 4, 90, 120, State::Completed),
        order(9, 4, 125, 135, State::Expired)
    });
    ChargingService service(store, {});
    auto id = [](const std::optional<ReservationRecord> &record) {
        return record ? record->id : 0;
    };
    const auto map = loadMap(service, 100);
    CHECK(map.ok() && !map->at(0).current && id(map->at(0).next) == 3);
    CHECK(map->at(0).displayState() == ChargerState::Idle);
    CHECK(id(map->at(1).current) == 5 && !map->at(1).next);
    CHECK(map->at(1).displayState() == ChargerState::Reserved);
    CHECK(id(map->at(2).current) == 6 && id(map->at(2).next) == 7);
    CHECK(map->at(2).displayState() == ChargerState::Charging);
    CHECK(!map->at(3).current && !map->at(3).next);
    const auto later = loadMap(service, 110);
    CHECK(later.ok() && id(later->at(0).current) == 3 && id(later->at(0).next) == 4);
    CHECK(later->at(0).charger.state == ChargerState::Idle);
    CHECK(later->at(0).displayState() == ChargerState::Reserved);
    const auto ended = loadMap(service, 120);
    CHECK(ended.ok() && !ended->at(1).current);
    CHECK(ended->at(0).displayState() == ChargerState::Idle && id(ended->at(0).next) == 4);
    auto occupied = later->at(0);
    for (auto state : {ChargerState::Charging, ChargerState::FaultMaintenance}) {
        occupied.charger.state = state;
        CHECK(occupied.displayState() == state);
    }
    CHECK(DisplayText::reservationTime(order(10, 1, 950, 980, State::Pending), 900)
              == "#10  23:50–01/02 00:20");
}

void testPendingReservation()
{
    using namespace charging::data;
    using t06::ChargerState;
    InMemoryUnitOfWork store;
    ChargingService service(store, {});
    const auto reserved = service.reserve(1, "UI-D2", 110, 140, 100);
    CHECK(reserved.ok());
    for (int now : {109, 110, 139, 140}) {
        const auto map = loadMap(service, now);
        CHECK(map.ok());
        const auto &card = map->at(0);
        CHECK(card.charger.state == ChargerState::Idle);
        if (now == 110 || now == 139) {
            CHECK(card.current && card.current->id == *reserved);
            CHECK(card.displayState() == ChargerState::Reserved);
        } else {
            CHECK(!card.current && card.displayState() == ChargerState::Idle);
        }
    }
}

void testWindow()
{
    testModel();
    testPendingReservation();
    QWidget *window = nullptr;
    for (auto *widget : QApplication::topLevelWidgets()) {
        if (widget->findChild<ChargerMapPage *>())
            window = widget;
    }
    CHECK(window);
    auto *page = window->findChild<ChargerMapPage *>();
    auto *tabs = window->findChild<QTabWidget *>();
    CHECK(page && tabs && tabs->count() == 4);
    auto count = [page](const QString &text) {
        int found = 0;
        for (auto *item : page->findChildren<QLabel *>())
            found += item->text().contains(text);
        return found;
    };
    auto *mode = window->findChild<QLabel *>("mode");
    auto *demo = page->findChild<QCheckBox *>();
    auto *refresh = page->findChild<QPushButton *>("refreshMap");
    CHECK(mode && refresh);
    const bool offline = qApp->arguments().contains("--inmemory");
    CHECK(offline ? (demo && mode->text().contains("InMemory"))
                  : (!demo && mode->text().contains("MySQL") && mode->text().contains("已连接")));
    CHECK(page->findChildren<QLabel *>("chargerCode").size() == 8);
    CHECK(count("GF-F01") == 1 && count("CU-S02") == 1 && count("暂无") == 16);
    if (offline) {
        demo->click();
        CHECK(count("充电中") == 1 && count("故障维修") == 1 && count("已预约") == 1);
        CHECK(count("#101 ") == 1 && count("#104 ") == 1);
        auto slotFor = [page](const QString &number) {
            for (auto *time : page->findChildren<QLabel *>("slotTime")) {
                if (time->text().startsWith(number))
                    return time->accessibleName();
            }
            return QString{};
        };
        auto adjust = [window](const QString &action) {
            for (auto *button : window->findChildren<QPushButton *>()) {
                if (button->text() == action) {
                    button->click();
                    return;
                }
            }
            CHECK(false);
        };
        auto hasState = [page](const QString &code, const QString &state) {
            for (auto *item : page->findChildren<QLabel *>("chargerCode")) {
                if (item->text() == code)
                    return item->parentWidget()->findChild<QLabel *>(state) != nullptr;
            }
            return false;
        };
        CHECK(slotFor("#103 ").startsWith("下一预约"));
        CHECK(hasState("GF-S01", "Idle") && count("空闲 3 / 4") == 1);
        adjust("+30 分钟");
        CHECK(slotFor("#103 ").startsWith("当前预约"));
        CHECK(slotFor("#101 ").startsWith("当前预约"));
        CHECK(hasState("GF-S01", "Reserved"));
        CHECK(count("已预约") == 2 && count("空闲 2 / 4") == 2);
        refresh->click();
        CHECK(hasState("GF-S01", "Reserved") && count("空闲 2 / 4") == 2);
        const auto pendingImage = qApp->arguments().indexOf("--pending-snapshot");
        if (pendingImage > 0) {
            QApplication::processEvents();
            CHECK(window->grab().save(qApp->arguments().value(pendingImage + 1)));
        }
        adjust("回到现在");
        CHECK(slotFor("#103 ").startsWith("下一预约"));
        CHECK(hasState("GF-S01", "Idle") && count("空闲 3 / 4") == 1);
    }
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    refresh->click();
    QApplication::processEvents();
    CHECK(page->findChildren<QLabel *>("chargerCode").size() == 8);
    const auto output = qApp->arguments().indexOf("--snapshot");
    if (output > 0)
        CHECK(window->grab().save(qApp->arguments().value(output + 1)));
    page->showMap(buildMap({}, {}, 100), 100);
    CHECK(count("未找到充电桩") == 1 && count("GF-F01") == 0);
    refresh->click();
    CHECK(count("GF-F01") == 1);
    if (offline) {
        qunsetenv("T06_DB_PASSWORD");
        MainWindow disconnected(false);
        CHECK(disconnected.findChild<QLabel *>("mode")->text().contains("未连接"));
        CHECK(disconnected.findChildren<QLabel *>("chargerCode").isEmpty());
    }
    std::puts("PASS map model, 8 chargers, refresh, error recovery and window");
    qApp->quit();
}

// 使用与主程序相同的入口和资源，只给测试目标添加启动回调。
void startTest()
{
    QTimer::singleShot(150, testWindow);
}
}
Q_COREAPP_STARTUP_FUNCTION(startTest)
