#pragma once

#include <QString>

namespace tb {

// Turns omnibox text into a navigable URL (or a tenderbrowser:// internal URL
// or search URL). Accepts explicit schemes, localhost/IP/host-with-dot, file
// paths, and otherwise falls back to the selected search engine. A leading '?'
// forces a search.
QString normalizeOmniboxInput(const QString &text, const QString &searchEngine = QStringLiteral("bing"));

// "bing" | "baidu" | "google" | "duckduckgo" (unknown engines fall back to bing).
QString searchUrl(const QString &query, const QString &searchEngine);

// Internal QML pages: "newtab" | "settings" | "downloads" | "routing" |
// "history" | "bookmarks" | "diagnostics" | "error" | "view-source".
QString internalPageFromUrl(const QString &url);
QString internalUrlForPage(const QString &page);
bool isInternalQmlPage(const QString &page);

// Local omnibox suggestions (M5): history frecency (visit count weighted by
// recency decay) and case-insensitive substring matching on title/url.
double historyFrecency(int visitCount, qint64 lastVisitMs, qint64 nowMs);
bool omniboxTextMatches(const QString &query, const QString &title, const QString &url);

} // namespace tb
