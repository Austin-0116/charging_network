#pragma once
#include <QMainWindow>

class QLabel;
class QTabWidget;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(bool inMemory, QWidget *parent = nullptr);
    void showStatus(const QString &message);
    void showError(const QString &action, const QString &code, qint64 conflictId = 0);

private:
    void setupHeader(bool inMemory);
    void setupClock();
    void updateClock();
    QLabel *m_time = nullptr;
    QTabWidget *m_tabs = nullptr;
    // D1 仅演示显示偏移，接入 B 的服务后统一使用注入的 DemoClock。
    int m_offsetMinutes = 0;
};
