#pragma once
#include "mapmodel.h"
#include <QDateTime>
#include <QWidget>

class QScrollArea;
class QLabel;
class QComboBox;
class QDateEdit;
class QLineEdit;
class QPushButton;
class QTableWidget;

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

class DateTimePicker : public QWidget {
    Q_OBJECT
public:
    explicit DateTimePicker(QWidget *parent = nullptr);
    QDateTime dateTime() const;
    void setDateTime(const QDateTime &value);
    void setTime(const QTime &value);
    void setDate(const QDate &value);

signals:
    void dateTimeChanged();

private:
    QDateEdit *m_date = nullptr;
    QComboBox *m_hour = nullptr;
    QComboBox *m_minute = nullptr;
};

class ReservationPage : public QWidget {
    Q_OBJECT
public:
    explicit ReservationPage(QWidget *parent = nullptr);
    void showOrders(const std::vector<ChargerCard> &cards,
                    const std::vector<t06::ReservationRecord> &orders,
                    std::int64_t now, qint64 preferred);
    qint64 selectedId() const;

signals:
    void reserveRequested(qint64 charger, QString plate, qint64 start, qint64 end);
    void checkInRequested(qint64 id);
    void cancelRequested(qint64 id);
    void refreshRequested();
    void selectionChanged(qint64 id);
    void validationFailed(QString message);

private:
    void updateActions();
    QComboBox *m_charger;
    QLineEdit *m_plate;
    QComboBox *m_plateProvince;
    QComboBox *m_plateCity;
    DateTimePicker *m_start;
    DateTimePicker *m_end;
    QTableWidget *m_table;
    QPushButton *m_submit;
    QPushButton *m_checkIn;
    QPushButton *m_cancel;
    QLabel *m_hint;
    bool m_edited = false;
};

class BillingPage : public QWidget {
    Q_OBJECT
public:
    explicit BillingPage(QWidget *parent = nullptr);
    void showOrders(const std::vector<ChargerCard> &cards,
                    const std::vector<t06::ReservationRecord> &orders,
                    qint64 preferred, const t06::Bill *settled = nullptr);
    void selectOrder(qint64 id);
    qint64 selectedId() const;
    void showBill(const t06::Bill &bill);
    void clearBill(const QString &message);

signals:
    void startRequested(qint64 id);
    void settleRequested(qint64 id);
    void billRequested(qint64 id);
    void refreshRequested();

private:
    void updateActions(const t06::Bill *settled = nullptr);
    QComboBox *m_orders;
    QPushButton *m_start;
    QPushButton *m_settle;
    QLabel *m_energy;
    QLabel *m_hint;
    QTableWidget *m_slices;
    QLabel *m_amounts[4];
};

class WorkOrderPage : public QWidget {
public:
    explicit WorkOrderPage(QWidget *parent = nullptr);
};
