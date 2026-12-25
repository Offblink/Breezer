#pragma once

#include "core/route/RouteRules.h"

namespace tb {

struct RouteHttpRequest {
    QString url;
    QString method = QStringLiteral("GET"); // GET / HEAD
    QString rangeHeader;
    bool document = true;
};

struct RouteResponse {
    bool handled = false;
    bool redirect = false;
    QString redirectUrl;
    QString ruleId;
    QString action; // RouteRules::actionName
    QString scope;  // RouteRules::scopeName
    int status = 0;
    QString reason;
    QString contentType;
    QByteArray body;
    // Full-body file response: stream from disk (fileLength bytes at
    // fileOffset). Partial (Range) responses are delivered via body.
    QString filePath;
    qint64 fileOffset = 0;
    qint64 fileLength = 0;
    qint64 contentLength = -1; // explicit Content-Length (>= 0) overrides body size
    qint64 totalSize = 0;
    QString extraHeaders; // CRLF terminated (Content-Range, ...)
};

// Pure-ish route decision engine shared by WebView2Engine's
// WebResourceRequested handler and the unit tests. File reads happen here;
// callers run it off the GUI thread when serving requests.
class RouteHandler
{
public:
    static RouteResponse handle(const RouteRules &rules, const RouteHttpRequest &req);
    // Tender-style blocked page (inline CSS values matching qml/Expressive.qml,
    // light/dark via prefers-color-scheme, no external requests).
    static QString blockedHtml(const QString &host, const QString &url, const QString &ruleId);
};

} // namespace tb
