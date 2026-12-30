#pragma once
#include <QMainWindow>
#include "displaytext.h"
#include "mapmodel.h"
#include "democlock.h"
#include "charging_data/unit_of_work.h"
#include <memory>

class ChargerMapPage;
class ReservationPage;
class BillingPage;
class QLabel;
class QTabWidget;

class MainWindow : public QMainWindow {
public:
    static void configureApplication(QApplication &app);
    explicit MainWindow(bool inMemory, QWidget *parent = nullptr, DemoClock clock = {});
    void showStatus(const QString &message);
    template <typename T>
    void showError(const QString &action, const t06::Result<T> &result)
    {
        if (!result.ok())
            showStatus(action + "失败：" + DisplayText::failure(result));
    }

private:
    void setupHeader(bool inMemory);
    void connectDatabase();
    void setupClock();
    std::int64_t updateClock();
    void setupOrders();
    void refreshPages();
    bool refreshPagesAt(std::int64_t now, qint64 preferred = 0, const t06::Bill *settled = nullptr);
    void clearPages(std::int64_t now, const QString &message);
    using Service = charging::data::ChargingService;
    using Action = t06::Result<void> (Service::*)(std::int64_t, std::int64_t);
    void runAction(const QString &name, Action action, qint64 id);
    void initialize(QString password = {});

    const bool m_inMemory;
    bool m_demo = false;
    QLabel *m_mode = nullptr;
    QLabel *m_config = nullptr;
    std::unique_ptr<charging::data::IUnitOfWork> m_store;
    std::unique_ptr<charging::data::IUnitOfWork> m_otherStore;
    std::optional<Service> m_service;
    ChargerMapPage *m_map = nullptr;
    ReservationPage *m_reservations = nullptr;
    BillingPage *m_billing = nullptr;
    QLabel *m_time = nullptr;
    QTabWidget *m_tabs = nullptr;
    DemoClock m_clock;
};
