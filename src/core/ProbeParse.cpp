#include "core/ProbeParse.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace tb {

QJsonValue decodeExecuteScriptResult(const QString &jsonText)
{
    const QString trimmed = jsonText.trimmed();
    if (trimmed.isEmpty())
        return QJsonValue::Undefined;

    // QJsonDocument only accepts object/array at the top level; wrapping in an
    // array also carries plain strings/numbers/booleans/null.
    QJsonParseError err{};
    const QJsonDocument outer = QJsonDocument::fromJson(
        QByteArray("[" + trimmed.toUtf8() + "]"), &err);
    if (err.error != QJsonParseError::NoError || !outer.isArray()
        || outer.array().size() != 1)
        return QJsonValue::Undefined;

    const QJsonValue value = outer.array().at(0);
    if (value.isString()) {
        const QString inner = value.toString();
        QJsonParseError innerErr{};
        const QJsonDocument innerDoc = QJsonDocument::fromJson(inner.toUtf8(), &innerErr);
        if (innerErr.error == QJsonParseError::NoError) {
            if (innerDoc.isObject())
                return innerDoc.object();
            if (innerDoc.isArray())
                return innerDoc.array();
        }
    }
    return value;
}

QRect logicalToPhysical(const QRectF &logical, qreal dpr)
{
    const qreal s = dpr > 0.0 ? dpr : 1.0;
    const int left = qRound(logical.x() * s);
    const int top = qRound(logical.y() * s);
    const int right = qRound((logical.x() + logical.width()) * s);
    const int bottom = qRound((logical.y() + logical.height()) * s);
    return QRect(left, top, right - left, bottom - top);
}

} // namespace tb
