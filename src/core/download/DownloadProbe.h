#pragma once

#include <QByteArray>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace tb {

// What the server will give for a download URL: size, range support, filename.
// Mirrors Flower's probe.py (HEAD first, then a one-byte Range GET when the
// HEAD answer is unusable), but async on the Qt event loop.
struct DownloadProbeResult {
    QUrl url; // final URL after redirects
    qint64 size = -1;
    bool ranges = false;
    QString filename;
    int status = 0;
    QString contentType;
    bool ok = false; // got an HTTP answer (error empty)
    QString error;
};

// Pure helpers (ported from Flower's probe.py; unit tested).
QString safeDownloadName(const QString &raw);
QString filenameFromDisposition(const QString &value);
QString filenameFromHeaders(const QByteArray &contentDisposition, const QUrl &url);
qint64 contentRangeTotal(const QByteArray &value);
qint64 headerInt(const QByteArray &value);
bool mimeLooksLikeHtml(const QString &contentType);
bool urlLooksLikeHtml(const QUrl &url, const QString &filename);

class DownloadProber : public QObject
{
    Q_OBJECT
public:
    explicit DownloadProber(QObject *parent = nullptr);
    ~DownloadProber() override;

    void start(const QUrl &url, const QNetworkProxy &proxy, const QByteArray &userAgent = {},
               const QByteArray &cookie = {}, const QByteArray &referer = {},
               int timeoutMs = 30000);
    void abort();
    bool isRunning() const { return m_stage != 0; }

signals:
    void finished(const tb::DownloadProbeResult &result);

private:
    void startHead();
    void onHead();
    void startPeek();
    void onPeekMeta();
    void onPeekFinished();
    void finishCurrent();
    void finishWithResult();
    void applyReplyHeaders(QNetworkReply *reply);
    QNetworkRequest makeRequest(bool rangePeek) const;

    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timeout = nullptr;
    QUrl m_requestUrl;
    QNetworkProxy m_proxy;
    QByteArray m_userAgent;
    QByteArray m_cookie;
    QByteArray m_referer;
    DownloadProbeResult m_result;
    int m_stage = 0; // 0 idle, 1 HEAD, 2 Range peek
    bool m_emitted = false;
    bool m_peekAborted = false;
};

} // namespace tb
