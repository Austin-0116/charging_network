#pragma once

#include <QString>

// D1 先用契约里的名字做显示映射。分表避免 Charging、Expired 等同名项混淆。
namespace DisplayText {
QString charger(const QString &key);
QString reservation(const QString &key);
QString fee(const QString &key);
QString closeReason(const QString &key);
QString workOrder(const QString &key);
QString error(const QString &code, qint64 conflictId = 0);
}
