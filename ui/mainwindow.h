#pragma once
#include <QMainWindow>
#include "displaytext.h"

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
    void probeDatabase();
    void setupClock();
    QLabel *m_mode = nullptr;
    void updateClock();
    QLabel *m_time = nullptr;
    QTabWidget *m_tabs = nullptr;
    // D1 仅演示显示偏移，接入 B 的服务后统一使用注入的 DemoClock。
    int m_offsetMinutes = 0;
};
