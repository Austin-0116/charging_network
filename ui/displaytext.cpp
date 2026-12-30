#include "displaytext.h"
#include <QRegularExpression>
#include <QTimeZone>
#include <limits>

QString DisplayText::yuan(t06::Money amount)
{
    const auto cents = amount.cents();
    return QString("%1.%2 元").arg(cents / 100).arg(cents % 100, 2, 10, QChar('0'));
}

QDateTime DisplayText::businessTime(std::int64_t minute)
{
    static const QTimeZone zone("Asia/Shanghai");
    if (minute < 0 || minute > std::numeric_limits<qint64>::max() / 60000)
        return {};
    return QDateTime::fromSecsSinceEpoch(minute * 60, zone);
}

QString DisplayText::reservationTime(const t06::ReservationRecord &record, std::int64_t now)
{
    const auto start = businessTime(record.startAt);
    const auto end = businessTime(record.endAt);
    const auto day = businessTime(now).date();
    const QString from = start.toString(start.date() == day ? "HH:mm" : "MM/dd HH:mm");
    const QString to = end.toString(end.date() == start.date() ? "HH:mm" : "MM/dd HH:mm");
    return QString("#%1  %2–%3").arg(record.id).arg(from, to);
}

QString DisplayText::failure(t06::ErrorCode code, const std::string &message,
                             std::optional<std::int64_t> conflictId)
{
    QString text = QString::fromStdString(message);
    if (text.trimmed().isEmpty())
        text = QString::fromUtf8(t06::errorMessage(code));

    if (code == t06::ErrorCode::Conflict && conflictId) {
        // 区分预约单号与时间、较长数字中的相同片段。
        const QString id = QString::number(*conflictId);
        const QRegularExpression existing(
            QString(R"((?:预约(?:单)?(?:号|编号|ID)?|订单(?:号)?|单号|编号|ID|#|第)\s*[：:#]?\s*%1(?!\d)|(?<![\d:])%1\s*(?:号预约|号单|单))")
                .arg(id), QRegularExpression::CaseInsensitiveOption);
        if (!text.contains(existing))
            text += QString("（冲突预约单号 %1）").arg(id);
    }
    return text;
}
