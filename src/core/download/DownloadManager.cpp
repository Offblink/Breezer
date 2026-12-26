#include "core/download/DownloadManager.h"

#include <QFileInfo>
#include <QJsonObject>

namespace tb {

DownloadManager::DownloadManager(QObject *parent)
    : QObject(parent)
{
}

DownloadManager::~DownloadManager()
{
    for (Job *job : m_jobs) {
        if (job->task) {
            // Never discard a resumable .part on process exit: pause active
            // tasks synchronously (persists the sidecar) and leave paused or
            // failed-with-part tasks untouched.
            if (job->state == QLatin1String("active") || job->state == QLatin1String("queued"))
                job->task->pause();
            delete job->task;
            job->task = nullptr;
        }
        delete job;
    }
    m_jobs.clear();
    m_queue.clear();
}

void DownloadManager::setConcurrency(int n)
{
    m_concurrency = qBound(1, n, 8);
    pump();
}

void DownloadManager::setDefaultStreams(int n)
{
    m_defaultStreams = qBound(1, n, kMaxStreams);
}

DownloadManager::Job *DownloadManager::findJob(const QString &key) const
{
    for (Job *job : m_jobs) {
        if (job->req.key == key)
            return job;
    }
    return nullptr;
}

bool DownloadManager::hasActive() const
{
    return m_active > 0 || !m_queue.isEmpty();
}

bool DownloadManager::isActive(const QString &key) const
{
    const Job *job = findJob(key);
    return job && (job->state == QLatin1String("active") || job->state == QLatin1String("queued"));
}

QString DownloadManager::stateOf(const QString &key) const
{
    const Job *job = findJob(key);
    return job ? job->state : QString();
}

QVector<DownloadRequest> DownloadManager::activeRequests() const
{
    QVector<DownloadRequest> out;
    for (const Job *job : m_jobs) {
        if (job->state == QLatin1String("active") || job->state == QLatin1String("queued"))
            out.append(job->req);
    }
    return out;
}

void DownloadManager::enqueue(const DownloadRequest &request, int streams)
{
    Job *existing = findJob(request.key);
    if (existing) {
        if (existing->state == QLatin1String("active") || existing->state == QLatin1String("queued"))
            return;
        // Reuse the row for a retry/enqueue of a finished or paused job.
        if (existing->task) {
            existing->task->deleteLater();
            existing->task = nullptr;
        }
        existing->req = request;
        existing->streams = streams > 0 ? qBound(1, streams, kMaxStreams) : m_defaultStreams;
        existing->state = QStringLiteral("queued");
        m_queue.append(existing);
        emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-progress")},
                                   {QStringLiteral("key"), existing->req.key},
                                   {QStringLiteral("state"), QStringLiteral("queued")},
                                   {QStringLiteral("received"), 0},
                                   {QStringLiteral("total"), 0},
                                   {QStringLiteral("via"), QStringLiteral("segmented")}});
        pump();
        return;
    }
    auto *job = new Job();
    job->req = request;
    job->streams = streams > 0 ? qBound(1, streams, kMaxStreams) : m_defaultStreams;
    job->state = QStringLiteral("queued");
    m_jobs.append(job);
    m_queue.append(job);
    emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-progress")},
                               {QStringLiteral("key"), job->req.key},
                               {QStringLiteral("state"), QStringLiteral("queued")},
                               {QStringLiteral("received"), 0},
                               {QStringLiteral("total"), 0},
                               {QStringLiteral("via"), QStringLiteral("segmented")}});
    pump();
}

void DownloadManager::pump()
{
    while (m_active < m_concurrency && !m_queue.isEmpty()) {
        Job *job = m_queue.takeFirst();
        if (!job || job->state != QLatin1String("queued"))
            continue;
        startJob(job);
    }
}

SegmentedDownload *DownloadManager::makeTask(Job *job)
{
    auto *task = new SegmentedDownload(this);
    DownloadOptions opts;
    opts.url = job->req.url;
    opts.destDir = QFileInfo(job->req.targetPath).absolutePath();
    opts.targetPath = job->req.targetPath;
    opts.cookieHeader = job->req.cookieHeader;
    opts.referer = job->req.referer;
    opts.userAgent = job->req.userAgent;
    opts.proxy = job->req.proxy;
    opts.streams = job->streams;
    opts.expectedSha256 = job->req.expectedSha256;
    opts.resume = true;
    opts.probeFirst = true;
    task->setOptions(opts);
    return task;
}

void DownloadManager::startJob(Job *job)
{
    job->state = QStringLiteral("active");
    ++m_active;
    if (!job->task)
        job->task = makeTask(job);
    SegmentedDownload *task = job->task;
    const QString key = job->req.key;
    const QString url = job->req.url.toString();
    connect(task, &SegmentedDownload::probed, this,
            [this, key, url](const DownloadProbeResult &probe) {
                QJsonObject ev;
                ev.insert(QStringLiteral("kind"), QStringLiteral("download-progress"));
                ev.insert(QStringLiteral("key"), key);
                ev.insert(QStringLiteral("url"), url);
                ev.insert(QStringLiteral("state"), QStringLiteral("active"));
                ev.insert(QStringLiteral("received"), 0);
                ev.insert(QStringLiteral("total"), double(probe.size));
                ev.insert(QStringLiteral("streams"), plannedDownloadStreams(probe, 4));
                ev.insert(QStringLiteral("speed"), 0);
                ev.insert(QStringLiteral("via"), QStringLiteral("segmented"));
                emit taskEvent(ev);
            });
    connect(task, &SegmentedDownload::progress, this,
            [this, key, url](qint64 done, qint64 total, int streams, qint64 speed) {
                QJsonObject ev;
                ev.insert(QStringLiteral("kind"), QStringLiteral("download-progress"));
                ev.insert(QStringLiteral("key"), key);
                ev.insert(QStringLiteral("url"), url);
                ev.insert(QStringLiteral("state"), QStringLiteral("active"));
                ev.insert(QStringLiteral("received"), double(done));
                ev.insert(QStringLiteral("total"), double(total));
                ev.insert(QStringLiteral("streams"), streams);
                ev.insert(QStringLiteral("speed"), double(speed));
                ev.insert(QStringLiteral("via"), QStringLiteral("segmented"));
                emit taskEvent(ev);
            });
    connect(task, &SegmentedDownload::finished, this,
            [this, job](bool ok, const QString &path, const QString &error, int exitCode) {
                handleFinished(job, ok, path, error, exitCode);
            });
    connect(task, &SegmentedDownload::stopped, this, [this, job](bool canceled) {
        handleStopped(job, canceled);
    });
    emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-progress")},
                               {QStringLiteral("key"), key},
                               {QStringLiteral("url"), url},
                               {QStringLiteral("state"), QStringLiteral("active")},
                               {QStringLiteral("received"), 0},
                               {QStringLiteral("total"), 0},
                               {QStringLiteral("streams"), job->streams},
                               {QStringLiteral("speed"), 0},
                               {QStringLiteral("via"), QStringLiteral("segmented")}});
    task->start();
}

void DownloadManager::handleFinished(Job *job, bool ok, const QString &path,
                                     const QString &error, int exitCode)
{
    if (m_active > 0)
        --m_active;
    job->state = ok ? QStringLiteral("done") : QStringLiteral("failed");
    SegmentedDownload *task = job->task;
    job->task = nullptr;
    QJsonObject ev;
    ev.insert(QStringLiteral("kind"), ok ? QStringLiteral("done") : QStringLiteral("failed"));
    ev.insert(QStringLiteral("key"), job->req.key);
    ev.insert(QStringLiteral("url"), job->req.url.toString());
    ev.insert(QStringLiteral("path"), path);
    ev.insert(QStringLiteral("via"), QStringLiteral("segmented"));
    ev.insert(QStringLiteral("exitCode"), exitCode);
    if (ok)
        ev.insert(QStringLiteral("size"), QFileInfo::exists(path) ? QFileInfo(path).size() : 0);
    if (task) {
        if (ok) {
            const QString digest = !task->sha256Hex().isEmpty() ? task->sha256Hex()
                                                                 : tb::sha256OfFile(path);
            ev.insert(QStringLiteral("sha256"), digest);
        } else {
            ev.insert(QStringLiteral("size"), 0);
            ev.insert(QStringLiteral("error"), error);
        }
        task->deleteLater();
    } else if (!ok) {
        ev.insert(QStringLiteral("error"), error);
    }
    emit taskEvent(ev);
    pump();
}

void DownloadManager::handleStopped(Job *job, bool canceled)
{
    if (m_active > 0)
        --m_active;
    const qint64 received = job->task ? job->task->received() : 0;
    const qint64 total = job->task ? job->task->total() : 0;
    QJsonObject ev;
    ev.insert(QStringLiteral("kind"), QStringLiteral("download-stopped"));
    ev.insert(QStringLiteral("key"), job->req.key);
    ev.insert(QStringLiteral("url"), job->req.url.toString());
    ev.insert(QStringLiteral("canceled"), canceled);
    ev.insert(QStringLiteral("received"), double(received));
    ev.insert(QStringLiteral("total"), double(total));
    ev.insert(QStringLiteral("via"), QStringLiteral("segmented"));
    if (canceled) {
        job->state = QStringLiteral("canceled");
        if (job->task) {
            job->task->deleteLater();
            job->task = nullptr;
        }
    } else {
        job->state = QStringLiteral("paused");
    }
    emit taskEvent(ev);
    pump();
}

void DownloadManager::pauseAll()
{
    const QVector<Job *> jobs = m_jobs;
    for (Job *job : jobs) {
        if (!job)
            continue;
        if (job->state == QLatin1String("queued") || job->state == QLatin1String("active"))
            pause(job->req.key);
    }
}

void DownloadManager::pause(const QString &key)
{
    Job *job = findJob(key);
    if (!job)
        return;
    if (job->state == QLatin1String("queued")) {
        m_queue.removeAll(job);
        job->state = QStringLiteral("paused");
        emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-stopped")},
                                   {QStringLiteral("key"), key},
                                   {QStringLiteral("canceled"), false},
                                   {QStringLiteral("received"), 0},
                                   {QStringLiteral("total"), 0}});
        return;
    }
    if (job->state == QLatin1String("active") && job->task)
        job->task->pause();
}

void DownloadManager::resume(const QString &key)
{
    Job *job = findJob(key);
    if (!job || job->state != QLatin1String("paused") || !job->task)
        return;
    if (m_active < m_concurrency) {
        job->state = QStringLiteral("active");
        ++m_active;
        emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-progress")},
                                   {QStringLiteral("key"), key},
                                   {QStringLiteral("url"), job->req.url.toString()},
                                   {QStringLiteral("state"), QStringLiteral("active")},
                                   {QStringLiteral("received"), double(job->task->received())},
                                   {QStringLiteral("total"), double(job->task->total())},
                                   {QStringLiteral("streams"), job->streams},
                                   {QStringLiteral("speed"), 0},
                                   {QStringLiteral("via"), QStringLiteral("segmented")}});
        job->task->resume();
    } else {
        job->state = QStringLiteral("queued");
        m_queue.append(job);
        emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-progress")},
                                   {QStringLiteral("key"), key},
                                   {QStringLiteral("state"), QStringLiteral("queued")},
                                   {QStringLiteral("received"), double(job->task->received())},
                                   {QStringLiteral("total"), double(job->task->total())},
                                   {QStringLiteral("via"), QStringLiteral("segmented")}});
    }
}

void DownloadManager::cancel(const QString &key)
{
    Job *job = findJob(key);
    if (!job)
        return;
    if (job->state == QLatin1String("queued")) {
        m_queue.removeAll(job);
        job->state = QStringLiteral("canceled");
        emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-stopped")},
                                   {QStringLiteral("key"), key},
                                   {QStringLiteral("canceled"), true},
                                   {QStringLiteral("received"), 0},
                                   {QStringLiteral("total"), 0}});
        return;
    }
    if (job->state == QLatin1String("active") && job->task) {
        job->task->cancel();
        return;
    }
    if (job->state == QLatin1String("paused")) {
        if (job->task) {
            job->task->cancel();
        } else {
            job->state = QStringLiteral("canceled");
            emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-stopped")},
                                       {QStringLiteral("key"), key},
                                       {QStringLiteral("canceled"), true},
                                       {QStringLiteral("received"), 0},
                                       {QStringLiteral("total"), 0}});
        }
    }
}

void DownloadManager::retry(const QString &key)
{
    Job *job = findJob(key);
    if (!job)
        return;
    if (job->state == QLatin1String("active") || job->state == QLatin1String("queued")
        || job->state == QLatin1String("paused"))
        return;
    if (job->task) {
        job->task->deleteLater();
        job->task = nullptr;
    }
    job->state = QStringLiteral("queued");
    m_queue.append(job);
    emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-progress")},
                               {QStringLiteral("key"), key},
                               {QStringLiteral("url"), job->req.url.toString()},
                               {QStringLiteral("state"), QStringLiteral("queued")},
                               {QStringLiteral("received"), 0},
                               {QStringLiteral("total"), 0},
                               {QStringLiteral("via"), QStringLiteral("segmented")}});
    pump();
}

void DownloadManager::cancelAll()
{
    const QVector<Job *> jobs = m_jobs;
    for (Job *job : jobs) {
        if (job->state == QLatin1String("active") || job->state == QLatin1String("queued")
            || job->state == QLatin1String("paused"))
            cancel(job->req.key);
    }
}

QVector<QString> DownloadManager::queuedKeys() const
{
    QVector<QString> keys;
    for (const Job *job : m_queue) {
        if (job && job->state == QLatin1String("queued"))
            keys.append(job->req.key);
    }
    return keys;
}

bool DownloadManager::moveQueued(const QString &key, int delta)
{
    if (delta != -1 && delta != 1)
        return false;
    int pos = -1;
    for (int i = 0; i < m_queue.size(); ++i) {
        if (m_queue.at(i) && m_queue.at(i)->req.key == key) {
            pos = i;
            break;
        }
    }
    if (pos < 0)
        return false;
    const int target = pos + delta;
    if (target < 0 || target >= m_queue.size())
        return false;
    m_queue.swapItemsAt(pos, target);
    emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-queue")},
                               {QStringLiteral("key"), key}});
    return true;
}

bool DownloadManager::pinQueued(const QString &key)
{
    int pos = -1;
    for (int i = 0; i < m_queue.size(); ++i) {
        if (m_queue.at(i) && m_queue.at(i)->req.key == key) {
            pos = i;
            break;
        }
    }
    if (pos <= 0)
        return false;
    m_queue.move(pos, 0);
    emit taskEvent(QJsonObject{{QStringLiteral("kind"), QStringLiteral("download-queue")},
                               {QStringLiteral("key"), key}});
    return true;
}

} // namespace tb
