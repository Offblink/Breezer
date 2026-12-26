#pragma once

#include "core/route/ProxyConfig.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace tb {

// ---- Pure helpers (unit-testable) ----

// Search-engine suggest endpoint URL for query (query percent-encoded).
// Engines: bing | baidu | google | duckduckgo (unknown -> bing).
QUrl suggestEndpointUrl(const QString &engine, const QString &query);

// Same endpoint, but with the scheme/host/port swapped for base (tests /
// local fake server); path and query string stay untouched.
QUrl suggestEndpointUrlWithBase(const QString &engine, const QString &query, const QUrl &base);

// Parses the JSON body returned by the engine's suggest endpoint. Returns an
// empty list for malformed input. Order preserved, duplicates dropped.
QStringList parseSuggestResponse(const QString &engine, const QByteArray &body);

// True when omnibox input should produce search suggestions: it resolves to a
// plain search for the current engine (not a URL, local path or internal
// page). On success *query gets the text to send (leading '?' stripped).
bool suggestQueryForInput(const QString &input, const QString &engine, QString *query);

// "Bing" | "百度" | "Google" | "DuckDuckGo"
QString suggestEngineLabel(const QString &engine);

// ---- Async provider ----
class SuggestProvider : public QObject
{
    Q_OBJECT
public:
    explicit SuggestProvider(QObject *parent = nullptr);
    ~SuggestProvider() override;

    void setProxySettings(const ProxySettings &proxy);
    void setEndpointBaseOverride(const QUrl &base);
    void setEnabled(bool enabled);
    bool enabled() const { return m_enabled; }

    // Cancels any in-flight request, then asks the engine for suggestions.
    // Results arrive asynchronously via suggestionsReady / suggestionsFailed.
    void request(const QString &engine, const QString &query);
    void cancel();
    bool busy() const { return m_reply != nullptr; }

signals:
    void suggestionsReady(const QString &engine, const QString &query,
                          const QStringList &suggestions);
    void suggestionsFailed(const QString &engine, const QString &query, const QString &error);

private:
    struct CacheEntry {
        qint64 atMs = 0;
        QStringList items;
    };
    void dropReply();
    void emitFailed(const QString &engine, const QString &query, const QString &error);
    void evictCacheIfNeeded();

    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timeoutTimer = nullptr;
    ProxySettings m_proxy;
    QUrl m_baseOverride;
    bool m_enabled = true;
    quint64 m_seq = 0;
    QString m_engine;
    QString m_query;
    QHash<QString, CacheEntry> m_cache;

    static constexpr int kTimeoutMs = 1200;
    static constexpr int kCacheMax = 200;
    static constexpr qint64 kCacheTtlMs = 5 * 60 * 1000;
    static constexpr int kMaxSuggestions = 5;
};

} // namespace tb
