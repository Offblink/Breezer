#pragma once

#include "core/download/DownloadEngine.h"

#include <QJsonObject>
#include <QList>
#include <QNetworkProxy>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>

namespace tb {

struct DownloadRequest {
    QString key;       // UI key (the destination path)
    QUrl url;
    QString targetPath;
    QString cookieHeader;
    QString referer;
    QString userAgent;
    QNetworkProxy proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    QString expectedSha256;
};

// Process-wide download queue: concurrency limit (default 3), per-task pause /
// resume / cancel / retry, and UI-shaped events for ShellController.
class DownloadManager : public QObject
{
    Q_OBJECT
public:
    explicit DownloadManager(QObject *parent = nullptr);
    ~DownloadManager() override;

    void setConcurrency(int n);
    int concurrency() const { return m_concurrency; }
    void setDefaultStreams(int n);
    int defaultStreams() const { return m_defaultStreams; }

    void enqueue(const DownloadRequest &request, int streams = 0);
    bool hasActive() const;
    bool isActive(const QString &key) const;
    QString stateOf(const QString &key) const;
    void pause(const QString &key);
    void resume(const QString &key);
    void cancel(const QString &key);
    void retry(const QString &key);
    void cancelAll();
    void pauseAll();
    int activeCount() const { return m_active; }
    QVector<DownloadRequest> activeRequests() const;

    // Tender-style queue controls for waiting jobs: move by one slot or pin to
    // the front. Active jobs are unaffected; the queue order is what pump()
    // drains as concurrency slots free up.
    bool moveQueued(const QString &key, int delta);
    bool pinQueued(const QString &key);
    QVector<QString> queuedKeys() const;

signals:
    void taskEvent(const QJsonObject &event);

private:
    struct Job {
        DownloadRequest req;
        int streams = 4;
        SegmentedDownload *task = nullptr;
        QString state; // queued | active | paused | done | failed | canceled
    };
    Job *findJob(const QString &key) const;
    void pump();
    void startJob(Job *job);
    void handleFinished(Job *job, bool ok, const QString &path, const QString &error,
                        int exitCode);
    void handleStopped(Job *job, bool canceled);
    SegmentedDownload *makeTask(Job *job);

    QVector<Job *> m_jobs;
    QList<Job *> m_queue;
    int m_concurrency = 3;
    int m_defaultStreams = 4;
    int m_active = 0;
};

} // namespace tb
