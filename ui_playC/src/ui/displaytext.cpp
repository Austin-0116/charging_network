#include "displaytext.h"
#include <QRegularExpression>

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
