#pragma once
#include <QMainWindow>
#include "displaytext.h"
#include "mapmodel.h"
#include "charging_data/unit_of_work.h"
#include <memory>

class ChargerMapPage;
class QLabel;
class QTabWidget;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(bool inMemory, QWidget *parent = nullptr);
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
    void refreshMap();
    void initialize(QString password = {});

    const bool m_inMemory;
    bool m_demo = false;
    QLabel *m_mode = nullptr;
    QLabel *m_config = nullptr;
    std::unique_ptr<charging::data::IUnitOfWork> m_store;
    std::optional<charging::data::ChargingService> m_service;
    ChargerMapPage *m_map = nullptr;
    QLabel *m_time = nullptr;
    QTabWidget *m_tabs = nullptr;
    // 显示和地图查询共用同一个分钟偏移。
    int m_offsetMinutes = 0;
};
