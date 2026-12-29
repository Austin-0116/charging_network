#include "charging_data/tariff_config.h"

#include <QDate>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <limits>

namespace charging::data {
namespace {

using t06::ErrorCode;
using t06::HolidayRule;
using t06::Result;
using t06::TariffBand;
using t06::TariffConfig;

Result<TariffConfig> invalid(const QString &message)
{
    return Result<TariffConfig>::failure(ErrorCode::InvalidInput, message.toStdString());
}

QString childPath(const QString &prefix, const QString &key)
{
    return prefix.isEmpty() ? key : prefix + QLatin1Char('.') + key;
}

// 对象必须恰好包含 expected：缺一个键与多一个键都报错，并带上字段路径。
bool checkExactKeys(const QJsonObject &object, const QStringList &expected,
                    const QString &prefix, QString &error)
{
    for (const QString &key : expected) {
        if (!object.contains(key)) {
            error = QStringLiteral("配置缺少必填字段：%1").arg(childPath(prefix, key));
            return false;
        }
    }
    for (const QString &key : object.keys()) {
        if (!expected.contains(key)) {
            const QString full = childPath(prefix, key);
            error = prefix.isEmpty()
                ? QStringLiteral("配置包含未知字段：%1").arg(full)
                : QStringLiteral("配置字段 %1 未知").arg(full);
            return false;
        }
    }
    return true;
}

// QJson 的数字都是 double；只接受可精确转成 int 的有限整数。
bool jsonToInt(const QJsonValue &value, int &out)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number) {
        return false;
    }
    if (number < static_cast<double>(std::numeric_limits<int>::min())
        || number > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = static_cast<int>(number);
    return true;
}

bool readIntField(const QJsonObject &object, const QString &key, const QString &prefix,
                  int &out, QString &error)
{
    const QString full = childPath(prefix, key);
    if (!jsonToInt(object.value(key), out)) {
        error = QStringLiteral("配置字段 %1 必须为整数").arg(full);
        return false;
    }
    return true;
}

bool readNonNegativeIntField(const QJsonObject &object, const QString &key,
                             const QString &prefix, int &out, QString &error)
{
    if (!readIntField(object, key, prefix, out, error)) {
        return false;
    }
    if (out < 0) {
        error = QStringLiteral("配置字段 %1 必须为非负整数").arg(childPath(prefix, key));
        return false;
    }
    return true;
}

bool isValidCalendarDate(const QString &text)
{
    if (text.size() != 10 || text.at(4) != QLatin1Char('-') || text.at(7) != QLatin1Char('-')) {
        return false;
    }
    for (int i = 0; i < text.size(); ++i) {
        if (i == 4 || i == 7) {
            continue;
        }
        const QChar ch = text.at(i);
        if (ch < QLatin1Char('0') || ch > QLatin1Char('9')) {
            return false;
        }
    }
    const QDate date = QDate::fromString(text, QStringLiteral("yyyy-MM-dd"));
    return date.isValid() && date.toString(QStringLiteral("yyyy-MM-dd")) == text;
}

bool readNonEmptyName(const QJsonObject &object, const QString &prefix, std::string &out,
                      QString &error)
{
    const QJsonValue value = object.value(QStringLiteral("name"));
    if (!value.isString()) {
        error = QStringLiteral("配置字段 %1 必须为非空字符串").arg(childPath(prefix, QStringLiteral("name")));
        return false;
    }
    const QString name = value.toString().trimmed();
    if (name.isEmpty()) {
        error = QStringLiteral("配置字段 %1 不能为空").arg(childPath(prefix, QStringLiteral("name")));
        return false;
    }
    out = name.toStdString();
    return true;
}

} // namespace

Result<TariffConfig> parseTariffConfig(const QByteArray &jsonText)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(jsonText, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return invalid(QStringLiteral("费率配置不是合法 JSON（偏移 %1）：%2")
                       .arg(parseError.offset)
                       .arg(parseError.errorString()));
    }
    if (!document.isObject()) {
        return invalid(QStringLiteral("费率配置顶层必须为 JSON 对象"));
    }

    const QJsonObject root = document.object();
    const QStringList topLevelKeys = {
        QStringLiteral("bands"), QStringLiteral("holidays"),
        QStringLiteral("checkInLeadMinutes"), QStringLiteral("defaultBufferMinutes"),
        QStringLiteral("graceMinutes"), QStringLiteral("overtimeCentsPerMinute"),
        QStringLiteral("highwayPriorityWeight"), QStringLiteral("vipPriorityWeight")};
    QString error;
    if (!checkExactKeys(root, topLevelKeys, QString(), error)) {
        return invalid(error);
    }

    if (!root.value(QStringLiteral("bands")).isArray()) {
        return invalid(QStringLiteral("配置字段 bands 必须为数组"));
    }
    const QJsonArray bandArray = root.value(QStringLiteral("bands")).toArray();
    if (bandArray.isEmpty()) {
        return invalid(QStringLiteral("配置字段 bands 不能为空，必须覆盖 [0,1440)"));
    }

    std::vector<TariffBand> bands;
    bands.reserve(static_cast<std::size_t>(bandArray.size()));
    const QStringList bandKeys = {QStringLiteral("startMinuteOfDay"), QStringLiteral("endMinuteOfDay"),
                                  QStringLiteral("rateCentsPerKwh"), QStringLiteral("name")};
    for (int i = 0; i < bandArray.size(); ++i) {
        const QString prefix = QStringLiteral("bands[%1]").arg(i);
        if (!bandArray.at(i).isObject()) {
            return invalid(QStringLiteral("配置字段 %1 必须为对象").arg(prefix));
        }
        const QJsonObject object = bandArray.at(i).toObject();
        if (!checkExactKeys(object, bandKeys, prefix, error)) {
            return invalid(error);
        }
        TariffBand band;
        if (!readIntField(object, QStringLiteral("startMinuteOfDay"), prefix, band.startMinuteOfDay, error)) {
            return invalid(error);
        }
        if (!readIntField(object, QStringLiteral("endMinuteOfDay"), prefix, band.endMinuteOfDay, error)) {
            return invalid(error);
        }
        if (band.startMinuteOfDay < 0 || band.startMinuteOfDay > 1440) {
            return invalid(QStringLiteral("配置字段 %1.startMinuteOfDay 必须在 0 到 1440 之间").arg(prefix));
        }
        if (band.endMinuteOfDay < 0 || band.endMinuteOfDay > 1440) {
            return invalid(QStringLiteral("配置字段 %1.endMinuteOfDay 必须在 0 到 1440 之间").arg(prefix));
        }
        if (band.startMinuteOfDay >= band.endMinuteOfDay) {
            return invalid(QStringLiteral("配置字段 %1 必须满足 startMinuteOfDay < endMinuteOfDay").arg(prefix));
        }
        if (!readNonNegativeIntField(object, QStringLiteral("rateCentsPerKwh"), prefix,
                                     band.rateCentsPerKwh, error)) {
            return invalid(error);
        }
        if (!readNonEmptyName(object, prefix, band.name, error)) {
            return invalid(error);
        }
        bands.push_back(std::move(band));
    }

    // 允许 JSON 中段的书写顺序任意，但校验的是排序后的实际时间轴。
    std::sort(bands.begin(), bands.end(), [](const TariffBand &left, const TariffBand &right) {
        if (left.startMinuteOfDay != right.startMinuteOfDay) {
            return left.startMinuteOfDay < right.startMinuteOfDay;
        }
        return left.endMinuteOfDay < right.endMinuteOfDay;
    });
    int cursor = 0;
    for (const TariffBand &band : bands) {
        if (band.startMinuteOfDay < cursor) {
            return invalid(QStringLiteral("配置字段 bands 存在重叠时段：第 %1 段与前一段重叠")
                           .arg(band.startMinuteOfDay));
        }
        if (band.startMinuteOfDay > cursor) {
            return invalid(QStringLiteral("配置字段 bands 未覆盖全天：[%1,%2) 有空缺")
                           .arg(cursor).arg(band.startMinuteOfDay));
        }
        cursor = band.endMinuteOfDay;
    }
    if (cursor != 1440) {
        return invalid(QStringLiteral("配置字段 bands 未覆盖全天：[%1,1440) 有空缺").arg(cursor));
    }

    if (!root.value(QStringLiteral("holidays")).isArray()) {
        return invalid(QStringLiteral("配置字段 holidays 必须为数组"));
    }
    const QJsonArray holidayArray = root.value(QStringLiteral("holidays")).toArray();
    std::vector<HolidayRule> holidays;
    holidays.reserve(static_cast<std::size_t>(holidayArray.size()));
    QSet<QString> seenDates;
    const QStringList holidayKeys = {QStringLiteral("date"), QStringLiteral("percent"), QStringLiteral("name")};
    for (int i = 0; i < holidayArray.size(); ++i) {
        const QString prefix = QStringLiteral("holidays[%1]").arg(i);
        if (!holidayArray.at(i).isObject()) {
            return invalid(QStringLiteral("配置字段 %1 必须为对象").arg(prefix));
        }
        const QJsonObject object = holidayArray.at(i).toObject();
        if (!checkExactKeys(object, holidayKeys, prefix, error)) {
            return invalid(error);
        }
        const QJsonValue dateValue = object.value(QStringLiteral("date"));
        if (!dateValue.isString()) {
            return invalid(QStringLiteral("配置字段 %1.date 必须为 YYYY-MM-DD 字符串").arg(prefix));
        }
        const QString dateText = dateValue.toString();
        if (!isValidCalendarDate(dateText)) {
            return invalid(QStringLiteral("配置字段 %1.date 不是合法日期（YYYY-MM-DD）：%2")
                           .arg(prefix, dateText));
        }
        if (seenDates.contains(dateText)) {
            return invalid(QStringLiteral("配置字段 %1.date 重复：%2").arg(prefix, dateText));
        }
        seenDates.insert(dateText);
        HolidayRule rule;
        rule.date = dateText.toStdString();
        if (!readIntField(object, QStringLiteral("percent"), prefix, rule.percent, error)) {
            return invalid(error);
        }
        if (rule.percent < 100) {
            return invalid(QStringLiteral("配置字段 %1.percent 必须为大于等于 100 的整数").arg(prefix));
        }
        if (!readNonEmptyName(object, prefix, rule.name, error)) {
            return invalid(error);
        }
        holidays.push_back(std::move(rule));
    }

    TariffConfig config;
    config.bands = std::move(bands);
    config.holidays = std::move(holidays);
    if (!readNonNegativeIntField(root, QStringLiteral("checkInLeadMinutes"), QString(),
                                 config.checkInLeadMinutes, error)
        || !readNonNegativeIntField(root, QStringLiteral("defaultBufferMinutes"), QString(),
                                    config.defaultBufferMinutes, error)
        || !readNonNegativeIntField(root, QStringLiteral("graceMinutes"), QString(),
                                    config.graceMinutes, error)
        || !readNonNegativeIntField(root, QStringLiteral("overtimeCentsPerMinute"), QString(),
                                    config.overtimeCentsPerMinute, error)
        || !readNonNegativeIntField(root, QStringLiteral("highwayPriorityWeight"), QString(),
                                    config.highwayPriorityWeight, error)
        || !readNonNegativeIntField(root, QStringLiteral("vipPriorityWeight"), QString(),
                                    config.vipPriorityWeight, error)) {
        return invalid(error);
    }
    return Result<TariffConfig>::success(std::move(config));
}

Result<TariffConfig> loadTariffConfig(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return invalid(QStringLiteral("无法读取费率配置文件 %1：%2")
                       .arg(filePath, file.errorString()));
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        return invalid(QStringLiteral("读取费率配置文件 %1 失败：%2")
                       .arg(filePath, file.errorString()));
    }
    return parseTariffConfig(bytes);
}

} // namespace charging::data
