#pragma once
#include "mapmodel.h"
#include <QWidget>

class QScrollArea;
class QLabel;

class ChargerMapPage : public QWidget {
    Q_OBJECT
public:
    explicit ChargerMapPage(bool offline, QWidget *parent = nullptr);
    void showMap(const MapResult &result, std::int64_t now);

signals:
    void refreshRequested();
    void demoChanged(bool enabled);

private:
    QScrollArea *m_scroll = nullptr;
    QLabel *m_summary = nullptr;
};

class ReservationPage : public QWidget {
public:
    explicit ReservationPage(QWidget *parent = nullptr);
};

class BillingPage : public QWidget {
public:
    explicit BillingPage(QWidget *parent = nullptr);
};

class WorkOrderPage : public QWidget {
public:
    explicit WorkOrderPage(QWidget *parent = nullptr);
};
