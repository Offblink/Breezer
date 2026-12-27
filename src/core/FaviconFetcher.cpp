#include "core/FaviconFetcher.h"

#include <QBuffer>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>

namespace tb {

namespace {

constexpr int kMaxIconDimension = 128;
constexpr int kMaxIconDataUriBytes = 60 * 1024;
constexpr int kHighResThreshold = 64;
constexpr int kMaxIconBytes = 2 * 1024 * 1024;
constexpr int kMaxHtmlBytes = 384 * 1024;
constexpr int kRequestTimeoutMs = 6000;
constexpr int kHomepageTimeoutMs = 8000;

QUrl originUrl(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return QUrl();
    if (url.host().isEmpty())
        return QUrl();
    QUrl out = url;
    out.setPath(QStringLiteral("/"));
    out.setQuery(QString());
    out.setFragment(QString());
    return out;
}

QUrl resolveIconUrl(const QUrl &pageUrl, const QString &href)
{
    const QString trimmed = href.trimmed();
    if (trimmed.isEmpty())
        return QUrl();
    QUrl u(trimmed);
    if (!u.isValid() || u.isRelative())
        u = QUrl::fromEncoded(trimmed.toUtf8(), QUrl::StrictMode);
    if (!u.isValid())
        return QUrl();
    u = pageUrl.resolved(u);
    const QString scheme = u.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return QUrl();
    if (u.host().isEmpty() || u.path().endsWith(QLatin1String(".svg"), Qt::CaseInsensitive))
        return QUrl();
    return u;
}

int declaredSize(const QJsonObject &obj)
{
    int size = obj.value(QStringLiteral("size")).toInt();
    if (size > 0)
        return size;
    const QString kind = obj.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("apple"))
        return 180; // apple-touch-icon without sizes is normally 180x180
    if (kind == QLatin1String("tile"))
        return 144;
    return 32;
}

QHash<QString, QString> tagAttributes(const QString &tag)
{
    static const QRegularExpression attrRe(
        QStringLiteral("([a-zA-Z_:][-a-zA-Z0-9_:.]*)\\s*=\\s*"
                       "(?:\"([^\"]*)\"|'([^']*)'|([^\\s\"'=<>`]+))"));
    QHash<QString, QString> out;
    auto match = attrRe.globalMatch(tag);
    while (match.hasNext()) {
        const QRegularExpressionMatch m = match.next();
        QString value;
        if (m.capturedStart(2) >= 0)
            value = m.captured(2);
        else if (m.capturedStart(3) >= 0)
            value = m.captured(3);
        else
            value = m.captured(4);
        value.replace(QLatin1String("&amp;"), QLatin1String("&"));
        value.replace(QLatin1String("&quot;"), QLatin1String("\""));
        value.replace(QLatin1String("&#39;"), QLatin1String("'"));
        out.insert(m.captured(1).toLower(), value.trimmed());
    }
    return out;
}

int parseSizesAttr(const QString &sizes)
{
    static const QRegularExpression sizeRe(QStringLiteral("(\\d+)\\s*[xX]\\s*(\\d+)"));
    int best = 0;
    auto it = sizeRe.globalMatch(sizes);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        best = qMax(best, qMax(m.captured(1).toInt(), m.captured(2).toInt()));
    }
    return best;
}

// ICO container: pick the largest directory entry. PNG frames decode
// directly; DIB frames are wrapped into a single-entry ICO for Qt's decoder.
QImage decodeIcoBytes(const QByteArray &bytes, int *pixelDimension)
{
    auto u16 = [&bytes](int o) -> quint16 {
        return quint16(quint8(bytes.at(o))) | (quint16(quint8(bytes.at(o + 1))) << 8);
    };
    auto u32 = [&bytes](int o) -> quint32 {
        return quint32(quint8(bytes.at(o))) | (quint32(quint8(bytes.at(o + 1))) << 8)
            | (quint32(quint8(bytes.at(o + 2))) << 16)
            | (quint32(quint8(bytes.at(o + 3))) << 24);
    };
    if (bytes.size() < 6 || u16(0) != 0 || u16(2) != 1)
        return QImage();
    const int count = u16(4);
    if (count <= 0 || count > 64)
        return QImage();
    int best = -1;
    int bestDim = 0;
    QByteArray payload;
    bool payloadPng = false;
    for (int i = 0; i < count; ++i) {
        const int off = 6 + i * 16;
        if (off + 16 > bytes.size())
            break;
        int w = quint8(bytes.at(off));
        int h = quint8(bytes.at(off + 1));
        if (w == 0)
            w = 256;
        if (h == 0)
            h = 256;
        const quint32 len = u32(off + 8);
        const quint32 pos = u32(off + 12);
        if (len == 0 || qint64(pos) + qint64(len) > bytes.size())
            continue;
        const int dim = qMax(w, h);
        if (dim > bestDim) {
            bestDim = dim;
            best = i;
            payload = bytes.mid(int(pos), int(len));
            payloadPng = payload.startsWith(QByteArray("\x89PNG\r\n\x1a\n"));
        }
    }
    if (best < 0)
        return QImage();
    QImage image;
    if (payloadPng) {
        image = QImage::fromData(payload);
    } else {
        const int off = 6 + best * 16;
        QByteArray entry = bytes.mid(off, 16);
        // Point the single-entry directory at offset 22 (6 header + 16 entry).
        entry[12] = char(22 & 0xff);
        entry[13] = char((22 >> 8) & 0xff);
        entry[14] = 0;
        entry[15] = 0;
        QByteArray single;
        single.reserve(22 + payload.size());
        single.append(char(0));
        single.append(char(0));
        single.append(char(1));
        single.append(char(0));
        single.append(char(1));
        single.append(char(0));
        single.append(entry);
        single.append(payload);
        image = QImage::fromData(single);
        if (image.isNull())
            image = QImage::fromData(bytes);
    }
    if (image.isNull())
        return QImage();
    if (pixelDimension)
        *pixelDimension = qMax(image.width(), image.height());
    return image;
}

} // namespace

QString faviconCandidatesScript()
{
    return QStringLiteral(R"JS(
(function () {
  var out = [];
  function push(href, sizes, type, kind) {
    if (!href) return;
    try {
      var u = new URL(href, document.baseURI).href;
      if (!/^https?:/i.test(u)) return;
      if (/\.svg(\?|#|$)/i.test(u) || /svg/i.test(type || "")) return;
      var sz = 0;
      if (sizes) {
        var m = String(sizes).match(/(\d+)\s*x\s*(\d+)/i);
        if (m) sz = Math.max(parseInt(m[1], 10), parseInt(m[2], 10));
      }
      out.push({ url: u, size: sz, type: type || "", kind: kind });
    } catch (e) {}
  }
  var links = document.querySelectorAll("link[rel]");
  for (var i = 0; i < links.length; ++i) {
    var l = links[i];
    var rel = (l.getAttribute("rel") || "").toLowerCase();
    var href = l.getAttribute("href");
    if (!href) continue;
    var sizes = l.getAttribute("sizes");
    var type = l.getAttribute("type") || "";
    if (rel.indexOf("apple-touch-icon") >= 0) push(href, sizes, type, "apple");
    else if (rel.split(/\s+/).indexOf("icon") >= 0) push(href, sizes, type, "icon");
  }
  var metas = document.querySelectorAll('meta[name="msapplication-TileImage"]');
  for (var j = 0; j < metas.length; ++j)
    push(metas[j].getAttribute("content"), "144x144", "", "tile");
  return JSON.stringify(out);
})()
)JS");
}

QList<QUrl> faviconCandidateUrls(const QUrl &pageUrl, const QJsonArray &declared)
{
    struct Scored {
        QUrl url;
        int score = 0;
        int order = 0;
    };
    QList<Scored> scored;
    int order = 0;
    for (const QJsonValue &v : declared) {
        const QJsonObject o = v.toObject();
        const QUrl page = pageUrl;
        const QUrl u = resolveIconUrl(page, o.value(QStringLiteral("url")).toString());
        if (!u.isValid())
            continue;
        const QString type = o.value(QStringLiteral("type")).toString();
        if (type.contains(QLatin1String("svg"), Qt::CaseInsensitive))
            continue;
        scored.append({u, declaredSize(o), order++});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const Scored &a, const Scored &b) {
        if (a.score != b.score)
            return a.score > b.score;
        return a.order < b.order;
    });

    QList<QUrl> out;
    auto add = [&out](const QUrl &u) {
        if (u.isValid() && !out.contains(u))
            out.append(u);
    };
    for (const Scored &s : scored)
        add(s.url);
    const QUrl base = originUrl(pageUrl);
    if (base.isValid()) {
        add(base.resolved(QUrl(QStringLiteral("/apple-touch-icon.png"))));
        add(base.resolved(QUrl(QStringLiteral("/apple-touch-icon-precomposed.png"))));
        add(base.resolved(QUrl(QStringLiteral("/favicon.ico"))));
    }
    return out;
}

QList<QUrl> faviconCandidateUrlsFromHtml(const QByteArray &html, const QUrl &pageUrl)
{
    QJsonArray declared;
    if (!html.isEmpty()) {
        const QString text = QString::fromUtf8(html.left(kMaxHtmlBytes));
        static const QRegularExpression linkTagRe(
            QStringLiteral("<link\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
        auto links = linkTagRe.globalMatch(text);
        while (links.hasNext()) {
            const QHash<QString, QString> attrs = tagAttributes(links.next().captured(0));
            const QString rel = attrs.value(QStringLiteral("rel")).toLower();
            const QString href = attrs.value(QStringLiteral("href"));
            if (href.isEmpty())
                continue;
            const bool apple = rel.contains(QLatin1String("apple-touch-icon"));
            const bool icon = rel.split(QRegularExpression(QStringLiteral("\\s+")),
                                        Qt::SkipEmptyParts)
                                  .contains(QStringLiteral("icon"));
            if (!apple && !icon)
                continue;
            const QString type = attrs.value(QStringLiteral("type"));
            if (type.contains(QLatin1String("svg"), Qt::CaseInsensitive))
                continue;
            const QUrl u = resolveIconUrl(pageUrl, href);
            if (!u.isValid())
                continue;
            QJsonObject o;
            o.insert(QStringLiteral("url"), u.toString());
            o.insert(QStringLiteral("size"), parseSizesAttr(attrs.value(QStringLiteral("sizes"))));
            o.insert(QStringLiteral("type"), type);
            o.insert(QStringLiteral("kind"), apple ? QStringLiteral("apple")
                                                  : QStringLiteral("icon"));
            declared.append(o);
        }
        static const QRegularExpression metaTagRe(
            QStringLiteral("<meta\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
        auto metas = metaTagRe.globalMatch(text);
        while (metas.hasNext()) {
            const QHash<QString, QString> attrs = tagAttributes(metas.next().captured(0));
            if (attrs.value(QStringLiteral("name")).compare(
                    QLatin1String("msapplication-TileImage"), Qt::CaseInsensitive) != 0)
                continue;
            const QUrl u = resolveIconUrl(pageUrl, attrs.value(QStringLiteral("content")));
            if (!u.isValid())
                continue;
            QJsonObject o;
            o.insert(QStringLiteral("url"), u.toString());
            o.insert(QStringLiteral("size"), 144);
            o.insert(QStringLiteral("kind"), QStringLiteral("tile"));
            declared.append(o);
        }
    }
    return faviconCandidateUrls(pageUrl, declared);
}

QImage decodeFaviconImage(const QByteArray &bytes, int *pixelDimension)
{
    if (pixelDimension)
        *pixelDimension = 0;
    if (bytes.isEmpty() || bytes.size() > 4 * 1024 * 1024)
        return QImage();
    // ICO container: handle explicitly so the largest frame wins.
    if (bytes.size() > 6 && bytes.at(0) == 0 && bytes.at(1) == 0 && bytes.at(2) == 1
        && bytes.at(3) == 0) {
        const QImage ico = decodeIcoBytes(bytes, pixelDimension);
        if (!ico.isNull())
            return ico;
    }
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly))
        return QImage();
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    if (!reader.canRead())
        return QImage();
    const QSize size = reader.size();
    if (size.isValid() && (size.width() > 2048 || size.height() > 2048))
        return QImage();
    const QImage image = reader.read();
    if (image.isNull())
        return QImage();
    if (pixelDimension)
        *pixelDimension = qMax(image.width(), image.height());
    return image;
}

QString encodeFaviconDataUri(const QImage &image, int maxDimension, int maxDataUriBytes)
{
    if (image.isNull())
        return QString();
    QImage frame = image;
    if (frame.format() != QImage::Format_ARGB32
        && frame.format() != QImage::Format_ARGB32_Premultiplied)
        frame = frame.convertToFormat(QImage::Format_ARGB32);
    const int first = qMax(16, maxDimension);
    const int dims[] = {first, 96, 64, 48, 32};
    for (int dim : dims) {
        if (dim > first)
            continue;
        QImage scaled = frame;
        if (qMax(frame.width(), frame.height()) > dim)
            scaled = frame.scaled(dim, dim, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray png;
        QBuffer out(&png);
        if (!out.open(QIODevice::WriteOnly))
            continue;
        if (!scaled.save(&out, "PNG"))
            continue;
        const QString uri = QStringLiteral("data:image/png;base64,")
            + QString::fromLatin1(png.toBase64());
        if (uri.size() <= maxDataUriBytes)
            return uri;
    }
    return QString();
}

QImage roundFaviconCorners(const QImage &image)
{
    if (image.isNull() || image.width() < 2 || image.height() < 2)
        return image;
    QImage out(image.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    const qreal radius = 0.25 * qMin(image.width(), image.height());
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, image.width(), image.height()), radius, radius);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setClipPath(path);
    painter.drawImage(0, 0, image);
    return out;
}

QString roundFaviconDataUri(const QString &dataUri)
{
    const int comma = dataUri.indexOf(QLatin1Char(','));
    if (comma <= 0)
        return dataUri;
    const QString head = dataUri.left(comma).toLower();
    if (!head.startsWith(QLatin1String("data:image/")) || !head.contains(QLatin1String(";base64")))
        return dataUri;
    const QByteArray bytes = QByteArray::fromBase64(dataUri.mid(comma + 1).toLatin1());
    const QImage image = decodeFaviconImage(bytes);
    if (image.isNull())
        return dataUri;
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    const int w = argb.width();
    const int h = argb.height();
    // Transparent corners mean the icon is already rounded (or has a
    // transparent margin); keep the stored bytes instead of re-encoding.
    if (qAlpha(argb.pixel(0, 0)) == 0 && qAlpha(argb.pixel(w - 1, 0)) == 0
        && qAlpha(argb.pixel(0, h - 1)) == 0 && qAlpha(argb.pixel(w - 1, h - 1)) == 0)
        return dataUri;
    const QImage rounded = roundFaviconCorners(argb);
    const QString uri = encodeFaviconDataUri(rounded, qMax(w, h), 63 * 1024);
    return uri.isEmpty() ? dataUri : uri;
}

int faviconPixelDimension(const QString &dataUri)
{
    if (dataUri.isEmpty())
        return 0;
    const int comma = dataUri.indexOf(QLatin1Char(','));
    if (comma <= 0)
        return 0;
    const QString head = dataUri.left(comma).toLower();
    if (!head.startsWith(QLatin1String("data:image/"))
        || !head.contains(QLatin1String(";base64")))
        return 0;
    const QByteArray bytes = QByteArray::fromBase64(dataUri.mid(comma + 1).toLatin1());
    if (bytes.size() >= 24 && bytes.startsWith(QByteArray("\x89PNG\r\n\x1a\n"))) {
        auto be32 = [&bytes](int o) -> quint32 {
            return (quint32(quint8(bytes.at(o))) << 24)
                | (quint32(quint8(bytes.at(o + 1))) << 16)
                | (quint32(quint8(bytes.at(o + 2))) << 8) | quint32(quint8(bytes.at(o + 3)));
        };
        return int(qMax(be32(16), be32(20)));
    }
    if (bytes.size() > 6 && bytes.at(0) == 0 && bytes.at(1) == 0 && bytes.at(2) == 1
        && bytes.at(3) == 0) {
        const int count = quint8(bytes.at(4)) | (quint8(bytes.at(5)) << 8);
        int best = 0;
        for (int i = 0; i < count; ++i) {
            const int off = 6 + i * 16;
            if (off + 16 > bytes.size())
                break;
            int w = quint8(bytes.at(off));
            int h = quint8(bytes.at(off + 1));
            if (w == 0)
                w = 256;
            if (h == 0)
                h = 256;
            best = qMax(best, qMax(w, h));
        }
        return best;
    }
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly))
        return 0;
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    const QSize size = reader.size();
    if (!size.isValid())
        return 0;
    return qMax(size.width(), size.height());
}

bool faviconIsLowRes(const QString &dataUri, int minDimension)
{
    return faviconPixelDimension(dataUri) < minDimension;
}

// ---------------------------------------------------------------------------
// Async fetcher
// ---------------------------------------------------------------------------

FaviconFetcher::FaviconFetcher(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_timeout(new QTimer(this))
{
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this]() {
        if (m_reply)
            m_reply->abort();
    });
}

FaviconFetcher::~FaviconFetcher()
{
    cancelAll();
}

void FaviconFetcher::setProxySettings(const ProxySettings &proxy)
{
    m_proxy = proxy;
}

void FaviconFetcher::cancelAll()
{
    m_timeout->stop();
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    m_jobs.clear();
    m_job = Job();
    m_phase = Phase::Idle;
    m_inProgress = false;
}

void FaviconFetcher::request(const QString &host, const QUrl &pageUrl,
                             const QJsonArray &declared)
{
    const QString h = host.trimmed().toLower();
    const QUrl origin = originUrl(pageUrl);
    if (h.isEmpty() || !origin.isValid())
        return;
    if (m_inProgress && m_job.host == h)
        return;
    for (const Job &j : m_jobs) {
        if (j.host == h)
            return;
    }
    Job job;
    job.host = h;
    job.pageUrl = origin;
    if (!declared.isEmpty()) {
        job.urls = faviconCandidateUrls(origin, declared);
        if (job.urls.isEmpty())
            return;
    }
    // Empty urls => startNext() scans the homepage HTML before trying the
    // conventional root paths (background upgrade of a stored favicon).
    m_jobs.append(job);
    if (!m_inProgress)
        startNext();
}

void FaviconFetcher::startNext()
{
    if (m_inProgress || m_jobs.isEmpty())
        return;
    m_job = m_jobs.takeFirst();
    m_inProgress = true;
    if (m_job.urls.isEmpty() && m_job.pageUrl.isValid()) {
        m_phase = Phase::Homepage;
        startGet(m_job.pageUrl, kHomepageTimeoutMs);
    } else {
        m_phase = Phase::Icons;
        m_job.urlIndex = 0;
        startNextIcon();
    }
}

void FaviconFetcher::startGet(const QUrl &url, int timeoutMs)
{
    m_nam->setProxy(m_proxy.proxyForUrl(url));
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent",
                     "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                     "(KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36 Breezer/0.2");
    req.setRawHeader("Accept",
                     "image/avif,image/png,image/jpeg,image/x-icon,image/*,*/*;q=0.8");
    req.setRawHeader("Accept-Language", "zh-CN,zh;q=0.9,en;q=0.8");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_nam->get(req);
    m_reply = reply;
    m_timeout->start(timeoutMs);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (reply != m_reply)
            return;
        m_timeout->stop();
        m_reply = nullptr;
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok =
            reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        const QByteArray body = ok ? reply->readAll() : QByteArray();
        reply->deleteLater();
        handleReply(ok, body);
    });
}

void FaviconFetcher::startNextIcon()
{
    if (!m_inProgress)
        return;
    while (m_job.urlIndex < m_job.urls.size()) {
        const QUrl url = m_job.urls.at(m_job.urlIndex);
        if (!url.isValid() || url.host().isEmpty()) {
            ++m_job.urlIndex;
            continue;
        }
        startGet(url, kRequestTimeoutMs);
        return;
    }
    finishJob();
}

void FaviconFetcher::handleReply(bool ok, const QByteArray &body)
{
    if (!m_inProgress)
        return;
    if (m_phase == Phase::Homepage) {
        QList<QUrl> urls;
        if (ok && !body.isEmpty())
            urls = faviconCandidateUrlsFromHtml(body, m_job.pageUrl);
        else
            urls = faviconCandidateUrls(m_job.pageUrl, QJsonArray());
        m_job.urls = urls;
        m_phase = Phase::Icons;
        m_job.urlIndex = 0;
        startNextIcon();
        return;
    }
    if (ok && !body.isEmpty() && body.size() <= kMaxIconBytes) {
        int dim = 0;
        const QImage image = decodeFaviconImage(body, &dim);
        if (!image.isNull() && dim > m_job.bestDim) {
            m_job.best = image;
            m_job.bestDim = dim;
            if (dim >= kHighResThreshold) {
                finishJob();
                return;
            }
        }
    }
    ++m_job.urlIndex;
    startNextIcon();
}

void FaviconFetcher::finishJob()
{
    const QString host = m_job.host;
    QString dataUri;
    if (!m_job.best.isNull())
        dataUri = encodeFaviconDataUri(roundFaviconCorners(m_job.best), kMaxIconDimension,
                                       kMaxIconDataUriBytes);
    m_job = Job();
    m_phase = Phase::Idle;
    m_inProgress = false;
    emit fetched(host, dataUri);
    if (!m_jobs.isEmpty())
        QTimer::singleShot(0, this, &FaviconFetcher::startNext);
}

} // namespace tb
