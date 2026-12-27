#pragma once

#include "core/route/ProxyConfig.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace tb {

// JS run in the page (via WebView2 ExecuteScript) to collect declared icon
// sources: apple-touch-icon, rel=icon and msapplication-TileImage, resolved
// to absolute http(s) URLs. SVG icons are skipped (no QtSvg dependency).
// Returns a JSON array of {url, size, type, kind}.
QString faviconCandidatesScript();

// Ordered candidate URLs for a page: declared icons (largest declared size
// first) followed by conventional root fallbacks (/apple-touch-icon.png,
// /apple-touch-icon-precomposed.png, /favicon.ico). Deduplicated.
QList<QUrl> faviconCandidateUrls(const QUrl &pageUrl, const QJsonArray &declared);

// Same, but scans a homepage HTML document for <link rel=icon> / apple-touch
// tags and <meta name="msapplication-TileImage">. Used to upgrade already
// stored low-resolution favicons without visiting the site.
QList<QUrl> faviconCandidateUrlsFromHtml(const QByteArray &html, const QUrl &pageUrl);

// Decode PNG/ICO/JPEG favicon bytes. Multi-frame ICOs pick the largest frame.
// *pixelDimension receives max(width, height) of the decoded image.
QImage decodeFaviconImage(const QByteArray &bytes, int *pixelDimension = nullptr);

// Encode an icon as a bounded PNG data URI, downscaled to maxDimension
// (browser.db ignores rows larger than 64 KiB). Empty on failure.
QString encodeFaviconDataUri(const QImage &image, int maxDimension = 128,
                             int maxDataUriBytes = 60 * 1024);

// Clip an icon to a rounded square (corner radius = 25% of the shorter edge)
// with antialiased transparent corners, preserving its size and aspect ratio.
QImage roundFaviconCorners(const QImage &image);

// Rounded variant of a stored PNG/ICO favicon data URI. Input that is already
// transparent at the corners, not a base64 data URI, or undecodable is
// returned unchanged.
QString roundFaviconDataUri(const QString &dataUri);

// Max(width, height) of a stored favicon data URI; 0 when undecodable.
int faviconPixelDimension(const QString &dataUri);

// True when the icon has no usable high-DPI resolution (default < 64 px,
// which is below 28 logical px at 200% scaling).
bool faviconIsLowRes(const QString &dataUri, int minDimension = 64);

// Fetches high-resolution favicons over Qt Network using the active proxy
// settings. One URL request is in flight at a time; jobs are queued.
class FaviconFetcher : public QObject
{
    Q_OBJECT
public:
    explicit FaviconFetcher(QObject *parent = nullptr);
    ~FaviconFetcher() override;

    void setProxySettings(const ProxySettings &proxy);

    // Queue a lookup for host. `declared` are the page's DOM candidates; when
    // empty, the homepage is fetched and scanned first, then root fallbacks
    // are tried. Emits fetched(host, dataUri) once per request (dataUri is
    // empty when no decodable icon was found).
    void request(const QString &host, const QUrl &pageUrl,
                 const QJsonArray &declared = QJsonArray());
    void cancelAll();
    bool busy() const { return m_reply != nullptr || !m_jobs.isEmpty(); }

signals:
    void fetched(const QString &host, const QString &dataUri);

private:
    enum class Phase {
        Idle,
        Homepage,
        Icons,
    };
    struct Job {
        QString host;
        QUrl pageUrl;
        QList<QUrl> urls;
        int urlIndex = 0;
        QImage best;
        int bestDim = 0;
    };

    void startNext();
    void startGet(const QUrl &url, int timeoutMs);
    void handleReply(bool ok, const QByteArray &body);
    void startNextIcon();
    void finishJob();

    QNetworkAccessManager *m_nam = nullptr;
    QTimer *m_timeout = nullptr;
    QNetworkReply *m_reply = nullptr;
    ProxySettings m_proxy;
    QList<Job> m_jobs;
    Job m_job;
    Phase m_phase = Phase::Idle;
    bool m_inProgress = false;
};

} // namespace tb
