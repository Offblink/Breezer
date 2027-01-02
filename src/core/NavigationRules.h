#pragma once

#include <QString>

// Pure helpers for navigation decisions, error pages, permissions and
// external protocols. Kept engine-agnostic so they can be unit tested.
namespace tb {

struct ErrorInfo {
    QString title;
    QString detail;
    bool proxyHint = false;
};

// Schemes the engine handles natively (never delegated to an external app).
bool isHandledScheme(const QString &scheme);
// Any non-empty scheme that is not handled natively (mailto:, magnet:, ...).
bool isExternalScheme(const QString &scheme);
// WebView2 web error status codes (mirrors COREWEBVIEW2_WEB_ERROR_STATUS).
// 14 = OPERATION_CANCELED (user stop / download / external protocol): no error page.
bool shouldShowErrorPage(int webErrorStatus);
// WebView2 reports a navigation that a newer navigation superseded, or that
// turned into a download, as CONNECTION_ABORTED (9) or UNKNOWN (0) instead of
// OPERATION_CANCELED (14). Such failures need a brief grace window so the
// follow-up NavigationStarting / DownloadStarting can cancel the error page.
bool isAbortLikeWebError(int webErrorStatus);
ErrorInfo errorInfoForStatus(int webErrorStatus);

// Permission kinds (mirrors COREWEBVIEW2_PERMISSION_KIND).
// Kinds we prompt the user for; the rest keep WebView2's default behaviour.
bool shouldPromptPermission(int kind);
QString permissionKindName(int kind);
QString permissionDescription(int kind);
QString permissionOrigin(const QString &uri);

QString externalSchemeName(const QString &scheme);
bool isSafeExternalUrl(const QString &url);

// New-window requests with no navigable target (empty URI, about:blank,
// javascript:) must not become blank tabs. Covers sites that poke
// window.open()/Document Picture-in-Picture APIs the engine cannot host
// (Bilibili's watch-later PIP request arrives as about:blank).
bool isIgnorablePopupUrl(const QString &url);

// Normalized URL found in selected page text (for the context menu's
// "跳转到 …" action, separate from "搜索选中内容"). Accepts explicit
// http(s):// URLs, www.-prefixed hosts, bare domains and localhost/IP[:port]
// forms; surrounding whitespace and sentence punctuation are ignored. A
// selection may contain surrounding prose, in which case the first URL token
// is returned. Returns an empty string when the text has no URL.
QString urlFromSelectedText(const QString &text);

} // namespace tb
