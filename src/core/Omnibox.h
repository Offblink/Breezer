#pragma once

#include <QString>

namespace tb {

// Turns omnibox text into a navigable URL (or a breezer:// internal URL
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

// L1 keyword search: "<keyword> <query>" (e.g. "gh react", "bili 原神") maps to
// a site's own search URL. Returns an empty string when the input is not a
// keyword search. label/queryOut receive the site label and search terms.
QString keywordSearchUrl(const QString &input, QString *label = nullptr,
                         QString *queryOut = nullptr);

// True when normalizeOmniboxInput would treat the text as a web search (not an
// explicit URL/internal page/file path); queryOut receives the search terms.
bool searchQueryForInput(const QString &text, const QString &searchEngine,
                         QString *queryOut = nullptr);

// L2/new-tab helpers: registrable parent site of a host ("space.bilibili.com"
// -> "bilibili.com", "news.sina.com.cn" -> "sina.com.cn", IPs unchanged) and a
// short display name for familiar sites ("bilibili.com" -> "B站").
QString parentSiteDomain(const QString &host);
QString siteDisplayName(const QString &siteDomain);

// Search-engine hosts (bing.com, baidu.com, duckduckgo.com, google.* and their
// subdomains). Top sites skip these so search pages never fill the new-tab
// shortlist; history itself is left untouched.
bool isSearchEngineDomain(const QString &host);

} // namespace tb
