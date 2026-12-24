#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QFile;

// M0/M4-skeleton single-connection resumable downloader: GET + Range resume,
// .part file, atomic rename, optional sha256 verification, event log.
// (The full segmented engine arrives in M4; this shares the same on-disk
// .part / atomic-rename contract.)
class SimpleDownload : public QObject
{
    Q_OBJECT
public:
    explicit SimpleDownload(QObject *parent = nullptr);
    ~SimpleDownload() override;

    void setProxy(const QNetworkProxy &proxy);
    void setUserAgent(const QString &userAgent);
    void start(const QUrl &url, const QString &targetPath, const QString &cookieHeader = QString(),
               const QString &referer = QString(), const QString &expectedSha256 = QString());

    QJsonArray events() const { return m_events; }
    bool isRunning() const { return m_running; }
    QString targetPath() const { return m_targetPath; }
    QString finalPath() const { return m_finalPath; }
    QString sha256Hex() const { return m_sha256; }
    qint64 bytesWritten() const { return m_bytesWritten; }
    bool shaMatches() const { return m_shaMatches; }

signals:
    void finished(bool ok, const QString &path, const QString &error, int exitCode);
    void progress(qint64 received, qint64 total);

private:
    void onReadyRead();
    void onFinished();
    void runFinalize();
    void addEvent(const QString &kind, const QJsonObject &extra = QJsonObject());

    QNetworkAccessManager *m_manager = nullptr;
    QNetworkReply *m_reply = nullptr;
    QFile *m_file = nullptr;
    QUrl m_url;
    QString m_targetPath;
    QString m_partPath;
    QString m_finalPath;
    QString m_cookie;
    QString m_referer;
    QString m_userAgent;
    QString m_expectedSha;
    QString m_sha256;
    QJsonArray m_events;
    qint64 m_existing = 0;
    qint64 m_bytesWritten = 0;
    qint64 m_total = 0;
    qint64 m_lastProgressMs = 0;
    bool m_running = false;
    bool m_shaMatches = true;
    bool m_probeLogged = false;
    QNetworkProxy m_proxy = QNetworkProxy(QNetworkProxy::NoProxy);
};
