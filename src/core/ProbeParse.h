#pragma once

#include <QJsonValue>
#include <QRect>
#include <QRectF>
#include <QString>

namespace tb {

// WebView2 ExecuteScriptAsync hands back the JSON encoding of the script's
// return value. Scripts here return JSON.stringify(...) so the payload arrives
// double-encoded ("\"{...}\""); unwrap one layer when it parses as JSON.
QJsonValue decodeExecuteScriptResult(const QString &jsonText);

// QML/content logical geometry -> physical pixels, rounding edges (not sizes)
// so adjacent regions never leave or overlap a 1px seam at fractional scaling.
QRect logicalToPhysical(const QRectF &logical, qreal dpr);

} // namespace tb
