#pragma once
#include "core.h"
#include <QDateTime>
#include <QString>

namespace DisplayText {
QString yuan(t06::Money amount);
QDateTime businessTime(std::int64_t minute);
QString reservationTime(const t06::ReservationRecord &record, std::int64_t now);

template <typename Enum>
QString name(Enum value)
{
    return QString::fromUtf8(t06::displayName(value));
}

QString failure(t06::ErrorCode code, const std::string &message,
                std::optional<std::int64_t> conflictId);

template <typename T>
QString failure(const t06::Result<T> &result)
{
    return result.ok() ? QString{} : failure(result.error, result.message, result.conflictReservationId);
}
}
