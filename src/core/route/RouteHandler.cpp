#include "core/route/RouteHandler.h"

#include "core/route/RouteProbeHelpers.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

namespace tb {

namespace {

QString escapeHtml(const QString &text)
{
    QString out = text;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    out.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
    out.replace(QLatin1Char('\''), QStringLiteral("&#39;"));
    return out;
}

RouteResponse textResponse(int status, const QString &reason, const QString &message,
                           const QString &contentType, bool head)
{
    RouteResponse resp;
    resp.handled = true;
    resp.status = status;
    resp.reason = reason;
    resp.contentType = contentType;
    resp.body = message.toUtf8();
    resp.contentLength = resp.body.size();
    if (head)
        resp.body.clear();
    return resp;
}

} // namespace

RouteResponse RouteHandler::handle(const RouteRules &rules, const RouteHttpRequest &req)
{
    RouteResponse resp;
    if (!rules.enabled() || rules.rules().isEmpty())
        return resp;
    const RouteRule *rule = rules.match(req.url, req.document);
    if (!rule)
        return resp;

    resp.handled = true;
    resp.ruleId = rule->id;
    resp.action = RouteRules::actionName(rule->action);
    resp.scope = RouteRules::scopeName(rule->scope);

    const QUrl url(req.url);
    const QString method = req.method.toUpper();
    const bool head = method == QLatin1String("HEAD");

    switch (rule->action) {
    case RouteAction::Redirect: {
        if (!req.document) {
            resp.handled = false;
            return resp;
        }
        resp.redirect = true;
        resp.redirectUrl = RouteRules::expandPlaceholders(rule->target, req.url, rule->id, false);
        return resp;
    }
    case RouteAction::Block: {
        if (req.document) {
            const QString html = blockedHtml(url.host(), req.url, rule->id);
            const QByteArray body = html.toUtf8();
            resp.status = 200;
            resp.reason = QStringLiteral("OK");
            resp.contentType = QStringLiteral("text/html; charset=utf-8");
            resp.contentLength = body.size();
            resp.body = head ? QByteArray() : body;
        } else {
            // Subresource block: 403 with an empty body.
            resp.status = 403;
            resp.reason = QStringLiteral("Forbidden");
            resp.contentType = QStringLiteral("text/plain; charset=utf-8");
            resp.contentLength = 0;
        }
        return resp;
    }
    case RouteAction::LocalPage: {
        QFile file(rule->target);
        if (!file.open(QIODevice::ReadOnly)) {
            RouteResponse err = textResponse(404, QStringLiteral("Not Found"),
                                             QStringLiteral("404 localPage target not found"),
                                             QStringLiteral("text/plain; charset=utf-8"), head);
            err.ruleId = resp.ruleId;
            err.action = resp.action;
            err.scope = resp.scope;
            return err;
        }
        QString html = QString::fromUtf8(file.readAll());
        html = RouteRules::expandPlaceholders(html, req.url, rule->id, true);
        const QByteArray body = html.toUtf8();
        resp.status = 200;
        resp.reason = QStringLiteral("OK");
        resp.contentType = QStringLiteral("text/html; charset=utf-8");
        resp.contentLength = body.size();
        resp.body = head ? QByteArray() : body;
        return resp;
    }
    case RouteAction::LocalSite: {
        auto fail = [&](int code, const QString &reason, const QString &message) {
            RouteResponse err = textResponse(code, reason, message,
                                             QStringLiteral("text/plain; charset=utf-8"), head);
            err.ruleId = resp.ruleId;
            err.action = resp.action;
            err.scope = resp.scope;
            return err;
        };

        const QString decodedPath = QUrl::fromPercentEncoding(url.path(QUrl::FullyEncoded).toUtf8());
        if (!isSafeRelativePath(decodedPath))
            return fail(403, QStringLiteral("Forbidden"),
                        QStringLiteral("403 forbidden: path escapes route root"));

        const QFileInfo rootInfo(rule->target);
        if (!rootInfo.exists() || !rootInfo.isDir())
            return fail(404, QStringLiteral("Not Found"), QStringLiteral("404 route root missing"));
        const QString root = QDir::cleanPath(rootInfo.canonicalFilePath());
        if (root.isEmpty())
            return fail(404, QStringLiteral("Not Found"), QStringLiteral("404 route root missing"));
        const QString rootWithSlash = root + QLatin1Char('/');

        const QString fallback =
            rule->fallback.isEmpty() ? QStringLiteral("index.html") : rule->fallback;
        QString relative = decodedPath;
        while (relative.startsWith(QLatin1Char('/')))
            relative.remove(0, 1);

        auto resolve = [&](const QString &rel) {
            return QDir::cleanPath(root + QLatin1Char('/') + rel);
        };

        QString candidate;
        if (relative.isEmpty()) {
            candidate = resolve(fallback);
        } else {
            candidate = resolve(relative);
            const QFileInfo fi(candidate);
            if (fi.isDir()) {
                candidate = resolve(relative + QLatin1Char('/') + fallback);
            } else if (!fi.exists() && !fi.fileName().contains(QLatin1Char('.'))) {
                // Extensionless route (SPA path): fall back to the site fallback.
                candidate = resolve(fallback);
            }
        }

        if (candidate != root && !candidate.startsWith(rootWithSlash, Qt::CaseInsensitive))
            return fail(403, QStringLiteral("Forbidden"),
                        QStringLiteral("403 forbidden: path escapes route root"));

        const QFileInfo fi(candidate);
        if (!fi.exists() || !fi.isFile())
            return fail(404, QStringLiteral("Not Found"), QStringLiteral("404 not found"));

        const QString canonical = fi.canonicalFilePath();
        if (!canonical.startsWith(rootWithSlash, Qt::CaseInsensitive))
            return fail(403, QStringLiteral("Forbidden"),
                        QStringLiteral("403 forbidden: symlink escapes route root"));

        QFile file(candidate);
        if (!file.open(QIODevice::ReadOnly))
            return fail(403, QStringLiteral("Forbidden"),
                        QStringLiteral("403 cannot read file"));
        const qint64 size = file.size();

        resp.contentType = mimeForPath(candidate);
        resp.totalSize = size;

        if (head) {
            resp.status = 200;
            resp.reason = QStringLiteral("OK");
            resp.contentLength = size;
            resp.fileLength = size;
            resp.filePath.clear(); // headers only
            return resp;
        }

        const SingleRange range = parseSingleRange(req.rangeHeader, size);
        if (range.mode == SingleRange::Unsatisfiable) {
            resp.status = 416;
            resp.reason = QStringLiteral("Range Not Satisfiable");
            resp.contentLength = 0;
            resp.extraHeaders = QStringLiteral("Content-Range: bytes */%1\r\n").arg(size);
            return resp;
        }
        if (range.mode == SingleRange::Partial) {
            const qint64 len = range.end - range.start + 1;
            resp.status = 206;
            resp.reason = QStringLiteral("Partial Content");
            resp.contentLength = len;
            resp.extraHeaders =
                QStringLiteral("Content-Range: bytes %1-%2/%3\r\n")
                    .arg(range.start)
                    .arg(range.end)
                    .arg(size);
            file.seek(range.start);
            resp.body = file.read(len);
            return resp;
        }
        resp.status = 200;
        resp.reason = QStringLiteral("OK");
        resp.contentLength = size;
        resp.filePath = canonical;
        resp.fileOffset = 0;
        resp.fileLength = size;
        return resp;
    }
    }
    return resp;
}

QString RouteHandler::blockedHtml(const QString &host, const QString &url, const QString &ruleId)
{
    const QString hostHtml = escapeHtml(host);
    const QString urlHtml = escapeHtml(url);
    const QString ruleHtml = escapeHtml(ruleId);
    return QStringLiteral(R"HTML(<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>已被路由规则阻止</title>
<style>
:root {
  --surface: #FEF7FF; --surface-container: #F3EDF7; --surface-high: #ECE6F0;
  --content: #1D1B20; --content-variant: #49454F; --outline-variant: #CAC4D0;
  --primary: #6750A4; --primary-container: #EADDFF; --on-primary-container: #21005D;
}
@media (prefers-color-scheme: dark) {
  :root {
    --surface: #141218; --surface-container: #211F26; --surface-high: #2B2930;
    --content: #E6E0E9; --content-variant: #CAC4D0; --outline-variant: #49454F;
    --primary: #D0BCFF; --primary-container: #4F378B; --on-primary-container: #EADDFF;
  }
}
* { box-sizing: border-box; }
html, body { height: 100%; margin: 0; }
body {
  background: var(--surface); color: var(--content);
  font-family: "Segoe UI", "Microsoft YaHei UI", system-ui, sans-serif;
  display: flex; align-items: center; justify-content: center;
}
main { width: min(640px, calc(100% - 48px)); text-align: center; }
.icon { width: 48px; height: 48px; color: var(--content-variant); margin: 0 auto 12px; }
h1 { font-size: 28px; line-height: 36px; font-weight: 400; margin: 0 0 16px; }
.chips { display: flex; gap: 8px; justify-content: center; flex-wrap: wrap; margin-bottom: 12px; }
.chip {
  display: inline-flex; align-items: center; gap: 6px; height: 28px; padding: 0 10px;
  border-radius: 8px; background: var(--surface-high); color: var(--content-variant);
  font-size: 12px; font-weight: 500; letter-spacing: .4px;
}
p { font-size: 14px; line-height: 20px; color: var(--content-variant); margin: 0 0 20px; }
.actions { display: flex; gap: 8px; justify-content: center; }
a.btn, button.btn {
  display: inline-flex; align-items: center; justify-content: center; height: 40px;
  padding: 0 20px; border-radius: 16px; font: 500 14px/20px "Segoe UI", "Microsoft YaHei UI", sans-serif;
  letter-spacing: .1px; cursor: pointer; text-decoration: none;
}
.btn.primary { background: var(--primary-container); color: var(--on-primary-container); border: 0; }
.btn.secondary { background: transparent; color: var(--content); border: 1px solid var(--outline-variant); }
.url { margin-top: 16px; font-size: 12px; color: var(--content-variant); word-break: break-all; opacity: .8; }
</style>
</head>
<body>
<main>
  <svg class="icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
    <path d="M12 3l7 3v5.5c0 4.4-2.9 8.3-7 9.5-4.1-1.2-7-5.1-7-9.5V6l7-3z"></path>
    <path d="M9 9l6 6M15 9l-6 6"></path>
  </svg>
  <h1>已被路由规则阻止</h1>
  <div class="chips">
    <span class="chip">%1</span>
    <span class="chip">规则：%2</span>
  </div>
  <p>此页面命中本地路由屏蔽规则，未向网络发出请求。</p>
  <div class="actions">
    <button class="btn secondary" onclick="history.back()">返回</button>
    <a class="btn primary" href="tenderbrowser://routing">编辑规则</a>
  </div>
  <div class="url">%3</div>
</main>
</body>
</html>
)HTML")
        .arg(hostHtml, ruleHtml, urlHtml);
}

} // namespace tb
