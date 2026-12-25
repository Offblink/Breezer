#include "core/download/DownloadProbe.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>

namespace tb {

namespace {

const char *kDefaultUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36 Edg/159.0.0.0";

} // namespace

QString safeDownloadName(const QString &raw)
{
    QString base = raw;
    base.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const int slash = base.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0)
        base = base.mid(slash + 1);
    QString kept;
    kept.reserve(base.size());
    static const QString forbidden = QStringLiteral("<>:\"/\\|?*");
    for (const QChar c : base) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
            continue;
        if (forbidden.contains(c))
            continue;
        kept.append(c);
    }
    while (kept.endsWith(QLatin1Char(' ')) || kept.endsWith(QLatin1Char('.')))
        kept.chop(1);
    while (kept.startsWith(QLatin1Char(' ')) || kept.startsWith(QLatin1Char('.')))
        kept.remove(0, 1);
    return kept;
}

QString filenameFromDisposition(const QString &value)
{
    if (value.isEmpty())
        return QString();
    static const QRegularExpression extended(
        QStringLiteral("filename\\*\\s*=\\s*([\\w-]*)'[^']*'([^;]+)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch ext = extended.match(value);
    if (ext.hasMatch()) {
        const QString charset = ext.captured(1).trimmed().toLower();
        const QString encoded = ext.captured(2).trimmed();
        if (charset.isEmpty() || charset == QLatin1String("utf-8")
            || charset == QLatin1String("utf8")) {
            return QUrl::fromPercentEncoding(encoded.toUtf8());
        }
        if (charset == QLatin1String("iso-8859-1") || charset == QLatin1String("latin1")) {
            const QByteArray bytes = QByteArray::fromPercentEncoding(encoded.toLatin1());
            return QString::fromLatin1(bytes);
        }
        // Unknown charset: the bytes are still percent-encoded; try UTF-8.
        return QUrl::fromPercentEncoding(encoded.toUtf8());
    }
    static const QRegularExpression plain(
        QStringLiteral("filename\\s*=\\s*\"?([^\";]+)\"?"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = plain.match(value);
    if (m.hasMatch())
        return m.captured(1).trimmed();
    return QString();
}

QString filenameFromHeaders(const QByteArray &contentDisposition, const QUrl &url)
{
    QString raw = filenameFromDisposition(QString::fromLatin1(contentDisposition));
    if (raw.isEmpty()) {
        const QString path = url.path(QUrl::FullyEncoded);
        const int slash = path.lastIndexOf(QLatin1Char('/'));
        const QString last = slash >= 0 ? path.mid(slash + 1) : path;
        raw = QUrl::fromPercentEncoding(last.toUtf8());
    }
    const QString safe = safeDownloadName(raw);
    return safe.isEmpty() ? QStringLiteral("download.bin") : safe;
}

qint64 contentRangeTotal(const QByteArray &value)
{
    const int slash = value.lastIndexOf('/');
    if (slash < 0)
        return -1;
    bool ok = false;
    const qint64 total = value.mid(slash + 1).trimmed().toLongLong(&ok);
    return ok && total >= 0 ? total : -1;
}

qint64 headerInt(const QByteArray &value)
{
    bool ok = false;
    const qint64 n = value.trimmed().toLongLong(&ok);
    return ok ? n : -1;
}

bool mimeLooksLikeHtml(const QString &contentType)
{
    return contentType.toLower().contains(QLatin1String("text/html"));
}

bool urlLooksLikeHtml(const QUrl &url, const QString &filename)
{
    QString name = filename.toLower();
    if (name.isEmpty())
        name = url.fileName().toLower();
    return name.endsWith(QLatin1String(".html")) || name.endsWith(QLatin1String(".htm"))
        || name.endsWith(QLatin1String(".xhtml"));
}

DownloadProber::DownloadProber(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_timeout(new QTimer(this))
{
    m_nam->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this]() {
        if (m_stage == 0 || m_emitted)
            return;
        if (m_reply) {
            auto *r = m_reply;
            m_reply = nullptr;
            r->abort();
            r->deleteLater();
        }
        m_result.ok = false;
        m_result.error = QStringLiteral("probe timeout");
        finishWithResult();
    });
}

DownloadProber::~DownloadProber()
{
    if (m_reply)
        m_reply->abort();
}

QNetworkRequest DownloadProber::makeRequest(bool rangePeek) const
{
    QNetworkRequest req(m_requestUrl);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                     QNetworkRequest::AlwaysNetwork);
    req.setRawHeader("User-Agent", m_userAgent.isEmpty() ? QByteArray(kDefaultUserAgent)
                                                         : m_userAgent);
    req.setRawHeader("Accept-Encoding", "identity");
    if (!m_cookie.isEmpty())
        req.setRawHeader("Cookie", m_cookie);
    if (!m_referer.isEmpty())
        req.setRawHeader("Referer", m_referer);
    if (rangePeek)
        req.setRawHeader("Range", "bytes=0-0");
    return req;
}

void DownloadProber::start(const QUrl &url, const QNetworkProxy &proxy,
                           const QByteArray &userAgent, const QByteArray &cookie,
                           const QByteArray &referer, int timeoutMs)
{
    if (m_reply) {
        auto *r = m_reply;
        m_reply = nullptr;
        r->abort();
        r->deleteLater();
    }
    m_requestUrl = url;
    m_proxy = proxy;
    m_userAgent = userAgent;
    m_cookie = cookie;
    m_referer = referer;
    m_result = DownloadProbeResult();
    m_result.url = url;
    m_emitted = false;
    m_peekAborted = false;
    m_nam->setProxy(proxy);
    m_timeout->start(timeoutMs > 0 ? timeoutMs : 30000);
    startHead();
}

void DownloadProber::abort()
{
    if (m_emitted)
        return;
    m_emitted = true;
    m_timeout->stop();
    m_stage = 0;
    if (m_reply) {
        auto *r = m_reply;
        m_reply = nullptr;
        r->abort();
        r->deleteLater();
    }
    m_result.ok = false;
    m_result.error = QStringLiteral("aborted");
    emit finished(m_result);
}

void DownloadProber::applyReplyHeaders(QNetworkReply *reply)
{
    if (!reply)
        return;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status > 0)
        m_result.status = status;
    const QUrl finalUrl = reply->url();
    if (finalUrl.isValid() && !finalUrl.isEmpty())
        m_result.url = finalUrl;
    const QByteArray ct = reply->rawHeader("Content-Type").trimmed();
    if (!ct.isEmpty())
        m_result.contentType = QString::fromLatin1(ct);
    const QByteArray disposition = reply->rawHeader("Content-Disposition");
    m_result.filename = filenameFromHeaders(disposition, m_result.url);
    const bool acceptBytes =
        reply->rawHeader("Accept-Ranges").trimmed().toLower() == QByteArrayLiteral("bytes");
    if (acceptBytes)
        m_result.ranges = true;
    const qint64 len = headerInt(reply->rawHeader("Content-Length"));
    if (len > 0 && status != 206)
        m_result.size = len;
    const QByteArray cr = reply->rawHeader("Content-Range");
    if (cr.startsWith("bytes */")) {
        const qint64 total = contentRangeTotal(cr);
        if (total >= 0 && m_result.size <= 0)
            m_result.size = total;
    }
}

void DownloadProber::startHead()
{
    m_stage = 1;
    QNetworkReply *reply = m_nam->head(makeRequest(false));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, &DownloadProber::onHead);
}

void DownloadProber::onHead()
{
    if (m_emitted)
        return;
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply || reply != m_reply)
        return;
    m_reply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status > 0) {
        applyReplyHeaders(reply);
        reply->deleteLater();
        if (status >= 200 && status < 300 && m_result.size > 0 && m_result.ranges) {
            m_result.ok = true;
            finishWithResult();
            return;
        }
        startPeek();
        return;
    }
    // HEAD refused or transport error: that is not a verdict; try the peek.
    reply->deleteLater();
    startPeek();
}

void DownloadProber::startPeek()
{
    m_stage = 2;
    m_peekAborted = false;
    QNetworkReply *reply = m_nam->get(makeRequest(true));
    m_reply = reply;
    connect(reply, &QNetworkReply::metaDataChanged, this, &DownloadProber::onPeekMeta);
    connect(reply, &QNetworkReply::finished, this, &DownloadProber::onPeekFinished);
}

void DownloadProber::onPeekMeta()
{
    if (m_emitted || m_peekAborted || !m_reply)
        return;
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status < 200 || (status >= 300 && status < 400))
        return; // provisional headers or a redirect hop; the final response decides
    applyReplyHeaders(m_reply);
    m_result.status = status;
    const QByteArray cr = m_reply->rawHeader("Content-Range");
    if (status == 206) {
        const qint64 total = contentRangeTotal(cr);
        if (total >= 0)
            m_result.size = total;
        m_result.ranges = true;
    } else if (status == 200) {
        // The host ignored the range and is sending the whole file; its
        // Content-Length speaks for the size.
        m_result.ranges = false;
    } else {
        m_result.ranges = false;
        if (status == 416) {
            const qint64 total = contentRangeTotal(cr);
            if (total >= 0 && m_result.size <= 0)
                m_result.size = total;
        }
    }
    m_result.ok = true;
    m_peekAborted = true;
    m_reply->abort();
}

void DownloadProber::onPeekFinished()
{
    if (m_emitted)
        return;
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply)
        return;
    if (reply == m_reply)
        m_reply = nullptr;
    if (!m_peekAborted) {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status > 0) {
            applyReplyHeaders(reply);
            m_result.status = status;
            if (status == 206) {
                const qint64 total = contentRangeTotal(reply->rawHeader("Content-Range"));
                if (total >= 0)
                    m_result.size = total;
                m_result.ranges = true;
            } else if (status == 200) {
                m_result.ranges = false;
            } else {
                m_result.ranges = false;
            }
            m_result.ok = true;
        } else {
            m_result.ok = false;
            m_result.error = reply->errorString();
        }
    }
    reply->deleteLater();
    finishWithResult();
}

void DownloadProber::finishCurrent()
{
    m_timeout->stop();
    if (m_reply) {
        auto *r = m_reply;
        m_reply = nullptr;
        r->abort();
        r->deleteLater();
    }
}

void DownloadProber::finishWithResult()
{
    if (m_emitted)
        return;
    m_emitted = true;
    m_stage = 0;
    m_timeout->stop();
    if (m_result.filename.isEmpty())
        m_result.filename = filenameFromHeaders(QByteArray(), m_result.url);
    if (m_result.filename.isEmpty())
        m_result.filename = QStringLiteral("download.bin");
    emit finished(m_result);
}

} // namespace tb
