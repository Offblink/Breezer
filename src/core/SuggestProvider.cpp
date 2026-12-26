#include "core/SuggestProvider.h"

#include "core/Omnibox.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>

namespace tb {

QUrl suggestEndpointUrl(const QString &engine, const QString &query)
{
    const QString enc = QString::fromLatin1(QUrl::toPercentEncoding(query));
    const QString e = engine.trimmed().toLower();
    if (e == QLatin1String("baidu"))
        return QUrl(QStringLiteral("https://www.baidu.com/sugrec?prod=pc&wd=") + enc);
    if (e == QLatin1String("google"))
        return QUrl(QStringLiteral("https://suggestqueries.google.com/complete/search"
                                   "?client=firefox&hl=zh-CN&q=")
                    + enc);
    if (e == QLatin1String("duckduckgo"))
        return QUrl(QStringLiteral("https://duckduckgo.com/ac/?type=list&q=") + enc);
    return QUrl(QStringLiteral("https://api.bing.com/qsonhs.aspx?type=cb&q=") + enc
                + QStringLiteral("&cb="));
}

QUrl suggestEndpointUrlWithBase(const QString &engine, const QString &query, const QUrl &base)
{
    QUrl url = suggestEndpointUrl(engine, query);
    if (base.isValid() && !base.scheme().isEmpty() && !base.host().isEmpty()) {
        url.setScheme(base.scheme());
        url.setHost(base.host());
        url.setPort(base.port());
    }
    return url;
}

QStringList parseSuggestResponse(const QString &engine, const QByteArray &body)
{
    QStringList out;
    auto push = [&out](const QString &s) {
        const QString t = s.trimmed();
        if (!t.isEmpty() && !out.contains(t))
            out << t;
    };
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    const QString e = engine.trimmed().toLower();
    if (e == QLatin1String("bing")) {
        if (!doc.isObject())
            return out;
        const QJsonArray results =
            doc.object().value(QStringLiteral("AS")).toObject()
                .value(QStringLiteral("Results")).toArray();
        for (const QJsonValue &rv : results) {
            const QJsonArray suggests =
                rv.toObject().value(QStringLiteral("Suggests")).toArray();
            for (const QJsonValue &sv : suggests)
                push(sv.toObject().value(QStringLiteral("Txt")).toString());
        }
        return out;
    }
    if (e == QLatin1String("baidu")) {
        if (!doc.isObject())
            return out;
        const QJsonArray groups = doc.object().value(QStringLiteral("g")).toArray();
        for (const QJsonValue &gv : groups)
            push(gv.toObject().value(QStringLiteral("q")).toString());
        return out;
    }
    if (e == QLatin1String("google")) {
        if (!doc.isArray())
            return out;
        const QJsonArray arr = doc.array();
        if (arr.size() < 2)
            return out;
        for (const QJsonValue &v : arr.at(1).toArray())
            push(v.toString());
        return out;
    }
    if (e == QLatin1String("duckduckgo")) {
        if (!doc.isArray())
            return out;
        for (const QJsonValue &v : doc.array())
            push(v.toObject().value(QStringLiteral("phrase")).toString());
        return out;
    }
    return out;
}

bool suggestQueryForInput(const QString &input, const QString &engine, QString *query)
{
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty())
        return false;
    QString q = trimmed;
    if (q.startsWith(QLatin1Char('?')))
        q = q.mid(1).trimmed();
    if (q.isEmpty())
        return false;
    const QString normalized = normalizeOmniboxInput(trimmed, engine);
    if (normalized.isEmpty() || normalized != searchUrl(q, engine))
        return false;
    if (query)
        *query = q;
    return true;
}

QString suggestEngineLabel(const QString &engine)
{
    const QString e = engine.trimmed().toLower();
    if (e == QLatin1String("baidu"))
        return QStringLiteral("百度");
    if (e == QLatin1String("google"))
        return QStringLiteral("Google");
    if (e == QLatin1String("duckduckgo"))
        return QStringLiteral("DuckDuckGo");
    return QStringLiteral("Bing");
}

SuggestProvider::SuggestProvider(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_timeoutTimer(new QTimer(this))
{
    m_timeoutTimer->setSingleShot(true);
    m_timeoutTimer->setInterval(kTimeoutMs);
    connect(m_timeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_reply)
            return;
        ++m_seq;
        dropReply();
        emitFailed(m_engine, m_query, QStringLiteral("timeout"));
    });
}

SuggestProvider::~SuggestProvider()
{
    cancel();
}

void SuggestProvider::setProxySettings(const ProxySettings &proxy)
{
    m_proxy = proxy;
}

void SuggestProvider::setEndpointBaseOverride(const QUrl &base)
{
    m_baseOverride = base;
}

void SuggestProvider::setEnabled(bool enabled)
{
    m_enabled = enabled;
    if (!enabled)
        cancel();
}

void SuggestProvider::dropReply()
{
    m_timeoutTimer->stop();
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        QObject::disconnect(r, nullptr, this, nullptr);
        r->abort();
        r->deleteLater();
    }
}

void SuggestProvider::cancel()
{
    ++m_seq;
    dropReply();
}

void SuggestProvider::emitFailed(const QString &engine, const QString &query,
                                 const QString &error)
{
    emit suggestionsFailed(engine, query, error);
}

void SuggestProvider::evictCacheIfNeeded()
{
    if (m_cache.size() <= kCacheMax)
        return;
    QString oldestKey;
    qint64 oldest = 0;
    bool first = true;
    for (auto it = m_cache.constBegin(); it != m_cache.constEnd(); ++it) {
        if (first || it->atMs < oldest) {
            first = false;
            oldest = it->atMs;
            oldestKey = it.key();
        }
    }
    if (!oldestKey.isEmpty())
        m_cache.remove(oldestKey);
}

void SuggestProvider::request(const QString &engine, const QString &query)
{
    if (!m_enabled)
        return;
    const QString e = engine.trimmed().toLower();
    const QString q = query.trimmed();
    if (q.isEmpty() || e.isEmpty())
        return;
    cancel();
    m_engine = e;
    m_query = q;

    const QString key = e + QLatin1Char('\n') + q;
    const auto cached = m_cache.constFind(key);
    if (cached != m_cache.constEnd()) {
        if (QDateTime::currentMSecsSinceEpoch() - cached->atMs <= kCacheTtlMs) {
            const quint64 mySeq = m_seq;
            const QStringList items = cached->items;
            QTimer::singleShot(0, this, [this, mySeq, e, q, items]() {
                if (mySeq == m_seq)
                    emit suggestionsReady(e, q, items);
            });
            return;
        }
        m_cache.erase(cached);
    }

    const QUrl url = m_baseOverride.isValid()
        ? suggestEndpointUrlWithBase(e, q, m_baseOverride)
        : suggestEndpointUrl(e, q);
    if (!url.isValid() || url.host().isEmpty()) {
        emitFailed(e, q, QStringLiteral("invalid endpoint"));
        return;
    }
    m_nam->setProxy(m_proxy.proxyForUrl(url));
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent",
                     "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                     "(KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36 Breezer/0.2");
    req.setRawHeader("Accept", "application/json,text/plain,*/*");
    req.setRawHeader("Accept-Language", "zh-CN,zh;q=0.9,en;q=0.8");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    const quint64 mySeq = m_seq;
    QNetworkReply *reply = m_nam->get(req);
    m_reply = reply;
    m_timeoutTimer->start();
    connect(reply, &QNetworkReply::finished, this, [this, reply, mySeq, e, q, key]() {
        if (reply != m_reply) {
            reply->deleteLater();
            return;
        }
        m_reply = nullptr;
        m_timeoutTimer->stop();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QNetworkReply::NetworkError err = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (mySeq != m_seq)
            return;
        if (err != QNetworkReply::NoError) {
            emitFailed(e, q, errStr);
            return;
        }
        if (status != 200) {
            emitFailed(e, q, QStringLiteral("http %1").arg(status));
            return;
        }
        QStringList items = parseSuggestResponse(e, body);
        if (items.size() > kMaxSuggestions)
            items = items.mid(0, kMaxSuggestions);
        CacheEntry ce;
        ce.atMs = QDateTime::currentMSecsSinceEpoch();
        ce.items = items;
        m_cache.insert(key, ce);
        evictCacheIfNeeded();
        emit suggestionsReady(e, q, items);
    });
}

} // namespace tb
