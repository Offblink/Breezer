#include "core/download/DownloadEngine.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTimer>

namespace tb {

namespace {

const char *kDefaultUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36 Edg/159.0.0.0";

constexpr int kProgressThrottleMs = 60;

} // namespace

// ---------------------------------------------------------------------------
// Pure scheduling helpers (ported from Flower's engine.py)
// ---------------------------------------------------------------------------

QVector<QPair<qint64, qint64>> downloadWindows(qint64 size, int streams, qint64 minBytes)
{
    QVector<QPair<qint64, qint64>> cuts;
    if (size <= 0)
        return cuts;
    const qint64 safeMin = qMax<qint64>(1, minBytes);
    const qint64 count = qMax<qint64>(1, qMin<qint64>(streams, size / safeMin));
    if (count <= 1) {
        cuts.append(qMakePair(qint64(0), size));
        return cuts;
    }
    const qint64 step = size / count;
    qint64 start = 0;
    for (qint64 i = 0; i < count; ++i) {
        const qint64 end = (i == count - 1) ? size : start + step;
        cuts.append(qMakePair(start, end));
        start = end;
    }
    return cuts;
}

QVector<QPair<qint64, qint64>> downloadPieces(qint64 size, int streams, qint64 minBytes)
{
    return downloadWindows(size, qMax(1, streams) * kChunksPerStream, minBytes);
}

int plannedDownloadStreams(const DownloadProbeResult &probe, int streams)
{
    if (!probe.ranges || probe.size <= 0)
        return 1;
    return qMin(qMax(1, streams), int(downloadPieces(probe.size, streams).size()));
}

QString normalizeSha256(const QString &text)
{
    QString t = text.trimmed().toLower();
    if (t.startsWith(QLatin1String("sha256:")))
        t = t.mid(7).trimmed();
    return t;
}

QString sha256OfFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer(1024 * 1024, Qt::Uninitialized);
    while (!f.atEnd()) {
        const qint64 n = f.read(buffer.data(), buffer.size());
        if (n < 0)
            return QString();
        if (n == 0)
            break;
        hash.addData(QByteArrayView(buffer.constData(), n));
    }
    return QString::fromLatin1(hash.result().toHex());
}

// ---------------------------------------------------------------------------
// SegmentedDownload
// ---------------------------------------------------------------------------

SegmentedDownload::SegmentedDownload(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_prober(new DownloadProber(this))
    , m_adaptTimer(new QTimer(this))
    , m_pollTimer(new QTimer(this))
{
    m_nam->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    m_adaptTimer->setInterval(kAdaptIntervalMsDefault);
    connect(m_adaptTimer, &QTimer::timeout, this, &SegmentedDownload::onAdaptTick);
    connect(m_pollTimer, &QTimer::timeout, this, &SegmentedDownload::onPollTick);
    connect(m_prober, &DownloadProber::finished, this,
            [this](const DownloadProbeResult &result) { onProbed(result); });
}

SegmentedDownload::~SegmentedDownload()
{
    m_adaptTimer->stop();
    m_pollTimer->stop();
    for (Stream *st : m_streams) {
        if (st->reply) {
            st->reply->abort();
            st->reply->deleteLater();
        }
        if (st->file) {
            st->file->close();
            delete st->file;
        }
        delete st;
    }
    m_streams.clear();
    if (m_prober->isRunning())
        m_prober->abort();
}

void SegmentedDownload::setOptions(const DownloadOptions &options)
{
    m_opts = options;
    m_opts.streams = qBound(1, m_opts.streams, kMaxStreams);
    m_opts.minWindowBytes = qMax<qint64>(1, m_opts.minWindowBytes);
    m_opts.streamChunk = qMax<qint64>(4096, m_opts.streamChunk);
    if (m_opts.adaptIntervalMs <= 0)
        m_opts.adaptIntervalMs = kAdaptIntervalMsDefault;
    if (m_opts.pollMs <= 0)
        m_opts.pollMs = 25;
    if (m_opts.rateWindowMs <= 0)
        m_opts.rateWindowMs = kRateWindowMsDefault;
    if (m_opts.windowAttempts <= 0)
        m_opts.windowAttempts = int(kWindowAttemptsDefault);
    if (m_opts.retryWaitMs <= 0)
        m_opts.retryWaitMs = int(kRetryWaitMsDefault);
    if (m_opts.startStreams <= 0)
        m_opts.startStreams = kStartStreamsDefault;
    m_opts.expectedSha256 = normalizeSha256(m_opts.expectedSha256);
    m_dest = m_opts.targetPath.isEmpty()
        ? QString()
        : QDir::cleanPath(m_opts.targetPath);
}

qint64 SegmentedDownload::received() const
{
    return m_land ? m_land->spans().bytes() : 0;
}

bool SegmentedDownload::resumableSidecar() const
{
    return m_opts.resume && m_ranges && m_size >= m_opts.minWindowBytes && m_size > 0;
}

void SegmentedDownload::addEvent(const QString &kind, const QJsonObject &data)
{
    QJsonObject ev = data;
    ev.insert(QStringLiteral("kind"), kind);
    ev.insert(QStringLiteral("t"), double(QDateTime::currentMSecsSinceEpoch()));
    m_events.append(ev);
    emit event(kind, ev);
}

QNetworkRequest SegmentedDownload::makeRequest(const QUrl &url, qint64 rangeStart,
                                               qint64 rangeEnd, bool ranged) const
{
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                     QNetworkRequest::AlwaysNetwork);
    req.setRawHeader("User-Agent",
                     m_opts.userAgent.isEmpty() ? QByteArray(kDefaultUserAgent)
                                                : m_opts.userAgent.toUtf8());
    req.setRawHeader("Accept-Encoding", "identity");
    if (!m_opts.cookieHeader.isEmpty())
        req.setRawHeader("Cookie", m_opts.cookieHeader.toUtf8());
    if (!m_opts.referer.isEmpty())
        req.setRawHeader("Referer", m_opts.referer.toUtf8());
    if (ranged)
        req.setRawHeader("Range",
                         QStringLiteral("bytes=%1-%2").arg(rangeStart).arg(rangeEnd).toUtf8());
    return req;
}

void SegmentedDownload::stopTimers()
{
    m_adaptTimer->stop();
    m_pollTimer->stop();
}

void SegmentedDownload::start()
{
    if (m_running || m_probeInFlight)
        return;
    if (m_pausedBeforeStart) {
        m_stopping = true;
        m_paused = true;
        m_keepPart = true;
        QJsonObject ev;
        ev.insert(QStringLiteral("canceled"), false);
        ev.insert(QStringLiteral("interrupted"), true);
        ev.insert(QStringLiteral("done"), 0);
        addEvent(QStringLiteral("stopped"), ev);
        m_exitCode = 130;
        emit stopped(false);
        return;
    }
    m_running = true;
    m_paused = false;
    m_stopping = false;
    m_canceled = false;
    m_keepPart = true;
    m_failurePending = false;
    m_reprobePending = false;
    m_reprobeWaiting = false;
    m_exitCode = 0;
    m_error.clear();
    m_sha256.clear();
    m_finalPath.clear();
    m_clock.restart();
    m_lastProgressMs = 0;
    m_lastRate = 0;
    if (m_land) {
        m_paused = false;
        attempt();
        return;
    }
    m_reprobeCount = 0;
    if (m_tag.isEmpty()) {
        m_tag = QString::number(QRandomGenerator::global()->generate(), 16).rightJustified(8, '0');
    }
    if (m_opts.probeFirst) {
        m_probeInFlight = true;
        m_prober->start(m_opts.url, m_opts.proxy, m_opts.userAgent.toUtf8(),
                        m_opts.cookieHeader.toUtf8(), m_opts.referer.toUtf8());
    } else {
        onProbed(m_opts.probeResult);
    }
}

void SegmentedDownload::onProbed(const DownloadProbeResult &result)
{
    m_probeInFlight = false;
    if (m_stopping) {
        finishStop();
        return;
    }
    if (!m_running)
        return;
    m_probe = result;
    m_size = result.size;
    m_ranges = result.ranges;
    if (!result.ok) {
        fail(QStringLiteral("probe failed: %1").arg(result.error));
        return;
    }
    if (m_reprobeWaiting) {
        m_reprobeWaiting = false;
        attempt();
        return;
    }
    if (!m_opts.targetPath.isEmpty()) {
        m_dest = QDir::cleanPath(m_opts.targetPath);
    } else {
        const QString name = result.filename.isEmpty() ? QStringLiteral("download.bin")
                                                       : result.filename;
        m_dest = QDir(m_opts.destDir).filePath(name);
    }
    QJsonObject pev;
    pev.insert(QStringLiteral("url"), result.url.toString());
    pev.insert(QStringLiteral("requested"), m_opts.url.toString());
    pev.insert(QStringLiteral("file"), QFileInfo(m_dest).fileName());
    pev.insert(QStringLiteral("size"), double(m_size));
    pev.insert(QStringLiteral("ranges"), m_ranges);
    pev.insert(QStringLiteral("streams"), plannedDownloadStreams(result, m_opts.streams));
    pev.insert(QStringLiteral("dir"), QFileInfo(m_dest).absolutePath());
    pev.insert(QStringLiteral("status"), result.status);
    addEvent(QStringLiteral("probe"), pev);
    emit probed(result);
    attempt();
}

void SegmentedDownload::attempt()
{
    if (m_stopping) {
        finishStop();
        return;
    }
    if (!m_land) {
        m_land = std::make_unique<Landing>(m_dest, m_size, m_tag, m_opts.url.toString(),
                                           m_opts.expectedSha256, resumableSidecar());
        if (m_land->adopt()) {
            const qint64 picked = m_land->spans().bytes();
            QJsonObject ev;
            ev.insert(QStringLiteral("done"), double(picked));
            ev.insert(QStringLiteral("total"), double(m_size));
            addEvent(QStringLiteral("resumed"), ev);
            emit resumed(picked);
        } else {
            m_land->start(true);
        }
    } else {
        m_land->start(false);
    }
    m_failurePending = false;
    m_reprobePending = false;
    m_singleMode = false;
    m_samples.clear();
    m_stallsSeen = 0;
    m_backedOff = false;
    m_growthCap = m_opts.streams;
    m_rateAtAdd = 0;
    m_lastRate = 0;
    m_liveStreams = 0;
    if (m_stopping) {
        finishStop();
        return;
    }
    if (m_ranges && m_size > 0)
        fetchRanged();
    else
        fetchSingle();
}

void SegmentedDownload::fetchRanged()
{
    m_queue = downloadPieces(m_size, m_opts.streams, m_opts.minWindowBytes);
    if (m_queue.isEmpty()) {
        fetchSingle();
        return;
    }
    const QPair<qint64, qint64> first = m_queue.first();
    const qint64 at = m_land->spans().endOfRun(first.first);
    if (at < first.second) {
        startRangeCheck(at, first.second);
        return;
    }
    startPool();
}

void SegmentedDownload::startRangeCheck(qint64 at, qint64 end)
{
    auto *st = new Stream();
    st->checkOnly = true;
    st->alive = true;
    st->leaseStart = at;
    st->leaseEnd = end;
    st->pieceStart = at;
    st->pieceEnd = end;
    st->at = at;
    m_streams.append(st);
    QNetworkReply *reply = m_nam->get(makeRequest(m_probe.url, at, end - 1, true));
    st->reply = reply;
    reply->setParent(this);
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, st]() {
        if (m_streams.contains(st) && st->checkOnly)
            onRangeCheckMeta(st);
        else if (m_streams.contains(st))
            onStreamMeta(st);
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, st]() {
        if (m_streams.contains(st) && !st->checkOnly)
            onStreamReadyRead(st);
    });
    connect(reply, &QNetworkReply::finished, this, [this, st]() { onReplyFinished(st); });
}

void SegmentedDownload::onReplyFinished(Stream *st)
{
    if (!m_streams.contains(st))
        return;
    if (st->checkOnly)
        onRangeCheckFinished(st);
    else
        onStreamFinished(st);
}

void SegmentedDownload::onRangeCheckMeta(Stream *st)
{
    if (st->metaSeen || !st->reply || st->leaseComplete)
        return;
    const int status = st->reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status < 200 || (status >= 300 && status < 400))
        return;
    st->metaSeen = true;
    const QByteArray cr = st->reply->rawHeader("Content-Range");
    const QByteArray expectPrefix = "bytes " + QByteArray::number(st->leaseStart) + "-";
    if (status == 206 && cr.startsWith(expectPrefix)) {
        st->checkPassed = true;
        st->leaseComplete = true; // mark the check finished; the pool does the real work
        st->reply->abort();
    } else if (status == 200) {
        convertCheckToSingle(st);
    } else if (status == 416) {
        st->rangeRefused = true;
        st->leaseComplete = true;
        st->reply->abort();
    } else {
        st->badRange = true;
        st->leaseComplete = true;
        st->reply->abort();
    }
}

void SegmentedDownload::onRangeCheckFinished(Stream *st)
{
    auto *reply = st->reply;
    st->reply = nullptr;
    int status = 0;
    QString errStr;
    QNetworkReply::NetworkError err = QNetworkReply::NoError;
    if (reply) {
        status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        err = reply->error();
        errStr = reply->errorString();
        reply->deleteLater();
    }
    if (st->rangeRefused) {
        releaseStream(st);
        handleRangeRefused();
        return;
    }
    if (st->checkPassed) {
        releaseStream(st);
        startPool();
        return;
    }
    const QString error = st->badRange
        ? QStringLiteral("unexpected answer to the range check (HTTP %1)").arg(status)
        : (err != QNetworkReply::NoError && status == 0
               ? errStr
               : QStringLiteral("range check failed (HTTP %1)").arg(status));
    releaseStream(st);
    fail(error, status);
}

void SegmentedDownload::convertCheckToSingle(Stream *st)
{
    st->checkOnly = false;
    st->single = true;
    st->leaseStart = 0;
    st->pieceStart = 0;
    st->at = 0;
    m_singleMode = true;
    qint64 len = st->reply ? headerInt(st->reply->rawHeader("Content-Length")) : -1;
    if (len > 0) {
        if (m_size <= 0)
            m_size = len;
        st->leaseEnd = len;
        st->pieceEnd = len;
        if (m_land && m_land->expect() < 0)
            m_land->setExpect(len);
    } else {
        st->leaseEnd = m_size > 0 ? m_size : -1;
        st->pieceEnd = st->leaseEnd;
    }
    QString err;
    st->file = m_land->openWriter(0, &err);
    if (!st->file) {
        releaseStream(st);
        fail(QStringLiteral("cannot open part file: %1").arg(err));
        return;
    }
    m_liveStreams = 1;
    m_stats.peakStreams = qMax(m_stats.peakStreams, 1);
    QTimer::singleShot(0, this, [this, st]() {
        if (m_streams.contains(st))
            onStreamReadyRead(st);
    });
}

void SegmentedDownload::fetchSingle()
{
    m_singleMode = true;
    auto *st = new Stream();
    st->single = true;
    st->alive = true;
    st->leaseStart = 0;
    st->leaseEnd = m_size > 0 ? m_size : -1;
    st->pieceStart = 0;
    st->pieceEnd = st->leaseEnd;
    st->at = 0;
    QString err;
    st->file = m_land->openWriter(0, &err);
    if (!st->file) {
        fail(QStringLiteral("cannot open part file: %1").arg(err));
        return;
    }
    m_streams.append(st);
    QNetworkReply *reply = m_nam->get(makeRequest(m_probe.url, 0, 0, false));
    st->reply = reply;
    reply->setParent(this);
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, st]() {
        if (m_streams.contains(st))
            onStreamMeta(st);
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, st]() {
        if (m_streams.contains(st) && !st->checkOnly)
            onStreamReadyRead(st);
    });
    connect(reply, &QNetworkReply::finished, this, [this, st]() { onReplyFinished(st); });
    m_liveStreams = 1;
    m_stats.peakStreams = qMax(m_stats.peakStreams, 1);
    maybeProgress(true);
}

void SegmentedDownload::startPool()
{
    m_singleMode = false;
    m_samples.clear();
    m_stallsSeen = 0;
    m_backedOff = false;
    m_growthCap = m_opts.streams;
    m_rateAtAdd = 0;
    const int initial = qMin(m_opts.startStreams, int(m_queue.size()));
    for (int i = 0; i < initial; ++i)
        spawnWorker();
    m_adaptTimer->start(m_opts.adaptIntervalMs);
    m_pollTimer->start(m_opts.pollMs);
    notePool(0);
}

SegmentedDownload::Stream *SegmentedDownload::spawnWorker()
{
    while (!m_queue.isEmpty()) {
        const QPair<qint64, qint64> piece = m_queue.takeFirst();
        const qint64 at = m_land ? m_land->spans().endOfRun(piece.first) : piece.first;
        if (at >= piece.second)
            continue; // already on disk (resumed run)
        auto *st = new Stream();
        st->alive = true;
        st->leaseStart = piece.first;
        st->leaseEnd = piece.second;
        st->pieceStart = piece.first;
        st->pieceEnd = piece.second;
        st->at = at;
        m_streams.append(st);
        openRangeStream(st);
        return st;
    }
    return nullptr;
}

void SegmentedDownload::openRangeStream(Stream *st)
{
    QString err;
    st->file = m_land->openWriter(st->at, &err);
    if (!st->file) {
        releaseStream(st);
        fail(QStringLiteral("cannot open part file: %1").arg(err));
        return;
    }
    st->metaSeen = false;
    st->badRange = false;
    st->rangeRefused = false;
    st->leaseComplete = false;
    QNetworkReply *reply = m_nam->get(makeRequest(m_probe.url, st->at, st->leaseEnd - 1, true));
    st->reply = reply;
    reply->setParent(this);
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, st]() {
        if (m_streams.contains(st))
            onStreamMeta(st);
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, st]() {
        if (m_streams.contains(st))
            onStreamReadyRead(st);
    });
    connect(reply, &QNetworkReply::finished, this, [this, st]() { onReplyFinished(st); });
}

void SegmentedDownload::onStreamMeta(Stream *st)
{
    if (!st->reply)
        return;
    const int status = st->reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status < 200 || (status >= 300 && status < 400))
        return;
    if (st->single) {
        if (st->metaSeen)
            return;
        st->metaSeen = true;
        if (m_size <= 0) {
            const qint64 len = headerInt(st->reply->rawHeader("Content-Length"));
            if (len > 0) {
                m_size = len;
                st->leaseEnd = len;
                st->pieceEnd = len;
                if (m_land && m_land->expect() < 0)
                    m_land->setExpect(len);
            }
        }
        return;
    }
    if (st->metaSeen)
        return;
    st->metaSeen = true;
    if (status == 416) {
        st->rangeRefused = true;
        st->reply->abort();
        return;
    }
    const QByteArray cr = st->reply->rawHeader("Content-Range");
    // st->at is the offset this request was opened at (the piece's frontier on
    // a retry, not necessarily the piece's start).
    const QByteArray expectPrefix = "bytes " + QByteArray::number(st->at) + "-";
    if (status == 206 && cr.startsWith(expectPrefix)) {
        if (m_size <= 0) {
            const qint64 total = contentRangeTotal(cr);
            if (total >= 0)
                m_size = total;
        }
        return;
    }
    st->badRange = true;
    st->reply->abort();
}

void SegmentedDownload::onStreamReadyRead(Stream *st)
{
    if (!st->reply || !st->file || st->leaseComplete)
        return;
    while (st->reply && st->file && !st->leaseComplete) {
        const qint64 avail = st->reply->bytesAvailable();
        if (avail <= 0)
            break;
        qint64 remaining = st->leaseEnd >= 0 ? st->leaseEnd - st->at : st->leaseEnd;
        if (st->leaseEnd >= 0 && remaining <= 0) {
            st->leaseComplete = true;
            st->reply->abort();
            break;
        }
        qint64 want = qMin(avail, m_opts.streamChunk);
        if (st->leaseEnd >= 0)
            want = qMin(want, remaining);
        if (want <= 0)
            break;
        const QByteArray data = st->reply->read(want);
        if (data.isEmpty())
            break;
        const qint64 wrote = st->file->write(data);
        if (wrote != data.size()) {
            fail(QStringLiteral("disk write failed: %1").arg(st->file->errorString()));
            return;
        }
        st->file->flush();
        const qint64 began = st->at;
        st->at += wrote;
        if (m_land)
            m_land->written(began, st->at);
        if (st->leaseEnd >= 0 && st->at >= st->leaseEnd) {
            st->leaseComplete = true;
            st->reply->abort();
            break;
        }
    }
    if (m_land)
        m_land->persist(false); // at most every 2s; a killed run can resume from the note
    maybeProgress(false);
}

void SegmentedDownload::onStreamFinished(Stream *st)
{
    if (st->reply && st->reply->bytesAvailable() > 0 && !st->checkOnly)
        onStreamReadyRead(st);
    auto *reply = st->reply;
    st->reply = nullptr;
    int status = 0;
    QNetworkReply::NetworkError err = QNetworkReply::NoError;
    QString errStr;
    if (reply) {
        status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        err = reply->error();
        errStr = reply->errorString();
        reply->deleteLater();
    }
    if (st->file) {
        st->file->flush();
        st->file->close();
        delete st->file;
        st->file = nullptr;
    }

    if (m_stopping) {
        releaseStream(st);
        if (aliveCount() == 0)
            finishStop();
        return;
    }
    if (m_reprobePending) {
        releaseStream(st);
        if (aliveCount() == 0)
            beginReprobe();
        return;
    }
    if (m_failurePending) {
        releaseStream(st);
        if (aliveCount() == 0)
            doFail();
        return;
    }
    if (st->rangeRefused || status == 416) {
        releaseStream(st);
        handleRangeRefused();
        return;
    }
    if (st->single) {
        if (err != QNetworkReply::NoError && status == 0) {
            releaseStream(st);
            fail(errStr);
            return;
        }
        if (status < 200 || status >= 300) {
            releaseStream(st);
            fail(QStringLiteral("HTTP %1").arg(status), status);
            return;
        }
        releaseStream(st);
        completeTask();
        return;
    }
    if (st->leaseComplete || st->retiring) {
        const qint64 at = m_land ? m_land->spans().endOfRun(st->pieceStart) : st->pieceStart;
        giveBack(at, st->pieceEnd);
        releaseStream(st);
        updatePoolState();
        return;
    }
    if (st->badRange) {
        handleStreamFailure(st,
                            QStringLiteral("the server ignored the range from %1").arg(st->leaseStart),
                            status);
        return;
    }
    if (err != QNetworkReply::NoError && status == 0) {
        handleStreamFailure(st, errStr);
        return;
    }
    if (status < 200 || status >= 300) {
        handleStreamFailure(st, QStringLiteral("HTTP %1").arg(status), status);
        return;
    }
    // The body ended before the lease did: a stall, retried from the frontier.
    const qint64 at = m_land ? m_land->spans().endOfRun(st->pieceStart) : st->pieceStart;
    if (st->leaseEnd >= 0 && at >= st->leaseEnd) {
        giveBack(at, st->pieceEnd);
        releaseStream(st);
        updatePoolState();
        return;
    }
    m_stats.stalls++;
    handleStreamFailure(st, QStringLiteral("stalled at %1 of %2").arg(at).arg(st->leaseEnd));
}

void SegmentedDownload::handleStreamFailure(Stream *st, const QString &error, int status)
{
    const qint64 at = m_land ? m_land->spans().endOfRun(st->leaseStart) : st->leaseStart;
    if (st->leaseEnd >= 0 && at >= st->leaseEnd) {
        releaseStream(st);
        updatePoolState();
        return;
    }
    ++st->attempt;
    if (st->attempt >= m_opts.windowAttempts) {
        releaseStream(st);
        fail(error, status);
        return;
    }
    const int waitMs = m_opts.retryWaitMs * st->attempt;
    const qint64 start = st->leaseStart;
    const qint64 end = st->leaseEnd;
    const qint64 pieceEnd = st->pieceEnd;
    QTimer::singleShot(waitMs, this, [this, st, start, end, pieceEnd]() {
        if (!m_streams.contains(st))
            return;
        if (m_stopping) {
            releaseStream(st);
            if (aliveCount() == 0)
                finishStop();
            return;
        }
        if (m_reprobePending || m_failurePending) {
            releaseStream(st);
            if (aliveCount() == 0) {
                if (m_reprobePending)
                    beginReprobe();
                else
                    doFail();
            }
            return;
        }
        st->at = m_land ? m_land->spans().endOfRun(start) : start;
        if (st->retiring) {
            const qint64 at = m_land ? m_land->spans().endOfRun(st->pieceStart) : st->pieceStart;
            giveBack(at, pieceEnd);
            releaseStream(st);
            updatePoolState();
            return;
        }
        if (end >= 0 && st->at >= end) {
            releaseStream(st);
            updatePoolState();
            return;
        }
        openRangeStream(st);
    });
}

void SegmentedDownload::releaseStream(Stream *st)
{
    if (!st)
        return;
    if (st->reply) {
        auto *r = st->reply;
        st->reply = nullptr;
        r->abort();
        r->deleteLater();
    }
    if (st->file) {
        st->file->flush();
        st->file->close();
        delete st->file;
        st->file = nullptr;
    }
    m_streams.removeAll(st);
    delete st;
    m_liveStreams = aliveCount();
}

int SegmentedDownload::aliveCount() const
{
    int n = 0;
    for (const Stream *st : m_streams) {
        if (st->alive && !st->checkOnly)
            ++n;
    }
    return n;
}

void SegmentedDownload::retireOne()
{
    for (int i = m_streams.size() - 1; i >= 0; --i) {
        Stream *st = m_streams.at(i);
        if (st->checkOnly || st->retiring || !st->alive)
            continue;
        if (st->leaseEnd < 0)
            continue;
        st->retiring = true;
        const qint64 frontier = m_land ? m_land->spans().endOfRun(st->leaseStart) : st->leaseStart;
        if (frontier < st->leaseEnd)
            st->leaseEnd = frontier;
        if (st->reply && st->at >= st->leaseEnd)
            st->reply->abort();
        return;
    }
}

void SegmentedDownload::giveBack(qint64 start, qint64 end)
{
    if (end > start)
        m_queue.prepend(qMakePair(start, end));
}

void SegmentedDownload::handleRangeRefused()
{
    if (m_reprobeCount >= 1) {
        fail(QStringLiteral("the server refused the range (HTTP 416)"), 416);
        return;
    }
    ++m_reprobeCount;
    m_reprobePending = true;
    if (m_land) {
        m_land->discard();
        m_land.reset();
    }
    m_queue.clear();
    for (Stream *st : m_streams) {
        if (st->reply)
            st->reply->abort();
    }
    if (aliveCount() == 0)
        beginReprobe();
}

void SegmentedDownload::beginReprobe()
{
    m_reprobePending = false;
    m_reprobeWaiting = true;
    m_probeInFlight = true;
    m_prober->start(m_opts.url, m_opts.proxy, m_opts.userAgent.toUtf8(),
                    m_opts.cookieHeader.toUtf8(), m_opts.referer.toUtf8());
}

void SegmentedDownload::updatePoolState()
{
    m_liveStreams = aliveCount();
    m_stats.peakStreams = qMax(m_stats.peakStreams, m_liveStreams);
    if (m_stopping || m_failurePending || m_reprobePending)
        return;
    if (m_queue.isEmpty() && m_liveStreams == 0) {
        completeTask();
        return;
    }
    if (!m_queue.isEmpty() && m_liveStreams == 0) {
        spawnWorker();
        m_liveStreams = aliveCount();
    }
    maybeProgress(false);
}

void SegmentedDownload::onPollTick()
{
    if (!m_running || m_stopping || m_failurePending || m_reprobePending)
        return;
    if (m_singleMode)
        return;
    const int alive = aliveCount();
    if (!m_queue.isEmpty() && alive == 0) {
        spawnWorker();
        m_liveStreams = aliveCount();
        return;
    }
    if (m_queue.isEmpty() && alive == 0)
        completeTask();
}

void SegmentedDownload::onAdaptTick()
{
    if (!m_running || m_stopping || m_failurePending || m_reprobePending || m_singleMode)
        return;
    if (m_queue.isEmpty() && aliveCount() == 0)
        return;
    const qint64 rate = sampleRate();
    notePool(rate);
    const bool stalled = m_stats.stalls > m_stallsSeen;
    m_stallsSeen = m_stats.stalls;
    const int alive = aliveCount();
    if (stalled && alive > 1) {
        retireOne();
        m_stats.retirements++;
        m_backedOff = true; // a link that stalls does not get tried again
        return;
    }
    if (!m_backedOff && alive < m_growthCap) {
        if (m_stats.additions > 0 && double(rate) <= double(m_rateAtAdd) * (1.0 + kAdaptGain)) {
            m_growthCap = alive; // the last addition bought nothing
        } else if (!m_queue.isEmpty()) {
            spawnWorker();
            m_stats.additions++;
            m_rateAtAdd = rate;
            notePool(rate);
        }
    }
}

void SegmentedDownload::notePool(qint64 speedBps)
{
    if (!m_running)
        return;
    m_liveStreams = aliveCount();
    m_stats.peakStreams = qMax(m_stats.peakStreams, m_liveStreams);
    m_lastRate = speedBps;
    const qint64 done = received();
    emit progress(done, m_size, m_liveStreams, speedBps);
    QJsonObject ev;
    ev.insert(QStringLiteral("done"), double(done));
    ev.insert(QStringLiteral("total"), double(m_size));
    ev.insert(QStringLiteral("streams"), m_liveStreams);
    ev.insert(QStringLiteral("speed"), double(speedBps));
    addEvent(QStringLiteral("progress"), ev);
    m_lastProgressMs = m_clock.elapsed();
}

void SegmentedDownload::maybeProgress(bool force)
{
    if (!m_running)
        return;
    const qint64 now = m_clock.isValid() ? m_clock.elapsed() : 0;
    if (!force && now - m_lastProgressMs < kProgressThrottleMs)
        return;
    if (m_failurePending || m_stopping)
        return;
    m_lastProgressMs = now;
    const qint64 done = received();
    emit progress(done, m_size, m_liveStreams, m_lastRate);
    QJsonObject ev;
    ev.insert(QStringLiteral("done"), double(done));
    ev.insert(QStringLiteral("total"), double(m_size));
    ev.insert(QStringLiteral("streams"), m_liveStreams);
    ev.insert(QStringLiteral("speed"), double(m_lastRate));
    addEvent(QStringLiteral("progress"), ev);
}

qint64 SegmentedDownload::sampleRate()
{
    const qint64 now = m_clock.elapsed();
    m_samples.append(qMakePair(now, received()));
    while (m_samples.size() > 2 && now - m_samples.first().first > m_opts.rateWindowMs)
        m_samples.removeFirst();
    if (m_samples.size() < 2)
        return 0;
    const auto &first = m_samples.first();
    const auto &last = m_samples.last();
    const qint64 span = last.first - first.first;
    if (span <= 50)
        return 0;
    return (last.second - first.second) * 1000 / span;
}

void SegmentedDownload::completeTask()
{
    if (!m_running)
        return;
    m_running = false;
    stopTimers();
    m_liveStreams = 0;
    if (!m_land) {
        fail(QStringLiteral("no landing state"));
        return;
    }
    QString path;
    QString err;
    if (!m_land->commit(&path, &err)) {
        m_failureError = err;
        m_failureStatus = 0;
        m_failurePending = true;
        doFail();
        return;
    }
    m_finalPath = path;
    const qint64 bytes = QFileInfo(path).size();
    if (!m_opts.expectedSha256.isEmpty()) {
        const QString digest = sha256OfFile(path);
        m_sha256 = digest;
        if (digest.compare(m_opts.expectedSha256, Qt::CaseInsensitive) != 0) {
            QJsonObject ev;
            ev.insert(QStringLiteral("error"), QStringLiteral("sha256 mismatch"));
            ev.insert(QStringLiteral("file"), path);
            ev.insert(QStringLiteral("bytes"), double(bytes));
            ev.insert(QStringLiteral("expected"), m_opts.expectedSha256);
            ev.insert(QStringLiteral("actual"), digest);
            m_error = QStringLiteral("sha256 mismatch");
            m_exitCode = 2;
            emit progress(bytes, bytes, 0, 0);
            addEvent(QStringLiteral("failed"), ev);
            emit finished(false, path, m_error, 2);
            return;
        }
    }
    QJsonObject ev;
    ev.insert(QStringLiteral("file"), path);
    ev.insert(QStringLiteral("bytes"), double(bytes));
    ev.insert(QStringLiteral("sha256"), m_sha256.isEmpty() ? QJsonValue() : QJsonValue(m_sha256));
    ev.insert(QStringLiteral("seconds"), double(m_clock.elapsed()) / 1000.0);
    ev.insert(QStringLiteral("streams_peak"), m_stats.peakStreams);
    ev.insert(QStringLiteral("additions"), m_stats.additions);
    ev.insert(QStringLiteral("retirements"), m_stats.retirements);
    ev.insert(QStringLiteral("stalls"), m_stats.stalls);
    m_exitCode = 0;
    emit progress(bytes, bytes, 0, 0);
    addEvent(QStringLiteral("done"), ev);
    emit finished(true, path, QString(), 0);
}

void SegmentedDownload::stopAllStreams()
{
    const QVector<Stream *> copy = m_streams;
    for (Stream *st : copy) {
        if (!m_streams.contains(st))
            continue;
        if (st->reply)
            st->reply->abort();
        else
            releaseStream(st);
    }
}

void SegmentedDownload::pause()
{
    if (m_paused || m_pausedBeforeStart)
        return;
    if (!m_running && !m_probeInFlight) {
        m_pausedBeforeStart = true;
        m_stopping = true;
        m_keepPart = true;
        return;
    }
    m_keepPart = true;
    m_canceled = false;
    if (m_land && m_land->spans().bytes() > 0)
        m_land->persist(true);
    m_stopping = true;
    if (m_probeInFlight) {
        m_prober->abort(); // onProbed sees m_stopping and calls finishStop()
        return;
    }
    stopAllStreams();
    if (aliveCount() == 0)
        finishStop();
}

void SegmentedDownload::cancel()
{
    m_pausedBeforeStart = false;
    if (!m_running && !m_probeInFlight) {
        if (m_land) {
            m_land->discard();
            m_land.reset();
        }
        m_paused = false;
        m_stopping = false;
        m_canceled = true;
        QJsonObject ev;
        ev.insert(QStringLiteral("canceled"), true);
        ev.insert(QStringLiteral("done"), double(received()));
        ev.insert(QStringLiteral("total"), double(m_size));
        addEvent(QStringLiteral("stopped"), ev);
        m_exitCode = 130;
        emit stopped(true);
        return;
    }
    m_keepPart = false;
    m_canceled = true;
    m_stopping = true;
    if (m_probeInFlight) {
        m_prober->abort();
        return;
    }
    stopAllStreams();
    if (aliveCount() == 0)
        finishStop();
}

void SegmentedDownload::discard()
{
    m_pausedBeforeStart = false;
    const bool wasStopped = m_paused || (!m_running && !m_probeInFlight);
    if (m_land) {
        m_land->discard();
        m_land.reset();
    }
    if (wasStopped) {
        m_paused = false;
        m_stopping = false;
        m_canceled = true;
        QJsonObject ev;
        ev.insert(QStringLiteral("canceled"), true);
        ev.insert(QStringLiteral("done"), 0);
        ev.insert(QStringLiteral("total"), double(m_size));
        addEvent(QStringLiteral("stopped"), ev);
        m_exitCode = 130;
        emit stopped(true);
    }
}

void SegmentedDownload::resume()
{
    if (m_running || m_probeInFlight)
        return;
    m_paused = false;
    m_pausedBeforeStart = false;
    m_stopping = false;
    m_canceled = false;
    m_keepPart = true;
    m_error.clear();
    m_exitCode = 0;
    m_running = true;
    if (m_land) {
        m_clock.restart();
        attempt();
        return;
    }
    if (m_probe.ok) {
        m_clock.restart();
        attempt();
        return;
    }
    m_running = false;
    m_pausedBeforeStart = false;
    m_stopping = false;
    start();
}

void SegmentedDownload::finishStop()
{
    if (!m_running && !m_probeInFlight)
        return;
    stopTimers();
    m_running = false;
    m_probeInFlight = false;
    m_paused = m_keepPart;
    const qint64 done = received();
    if (m_land) {
        if (m_keepPart) {
            if (m_land->spans().bytes() > 0)
                m_land->persist(true);
        } else {
            m_land->discard();
            m_land.reset();
        }
    }
    m_stopping = false;
    m_canceled = !m_keepPart;
    m_exitCode = 130;
    QJsonObject ev;
    ev.insert(QStringLiteral("canceled"), m_canceled);
    ev.insert(QStringLiteral("interrupted"), true);
    ev.insert(QStringLiteral("done"), double(done));
    ev.insert(QStringLiteral("total"), double(m_size));
    ev.insert(QStringLiteral("seconds"), double(m_clock.elapsed()) / 1000.0);
    if (!m_finalPath.isEmpty())
        ev.insert(QStringLiteral("file"), m_finalPath);
    addEvent(QStringLiteral("stopped"), ev);
    emit progress(done, m_size, 0, 0);
    emit stopped(m_canceled);
}

void SegmentedDownload::fail(const QString &error, int status)
{
    if (m_failurePending)
        return;
    m_failurePending = true;
    m_failureError = error;
    m_failureStatus = status;
    stopTimers();
    if (m_probeInFlight) {
        m_failurePending = false;
        m_running = false;
        m_error = error;
        m_exitCode = 1;
        QJsonObject ev;
        ev.insert(QStringLiteral("error"), error);
        addEvent(QStringLiteral("failed"), ev);
        emit finished(false, m_dest, error, 1);
        return;
    }
    stopAllStreams();
    if (aliveCount() == 0)
        doFail();
}

void SegmentedDownload::doFail()
{
    if (!m_failurePending && m_error.isEmpty())
        return;
    m_failurePending = false;
    stopTimers();
    m_running = false;
    m_paused = false;
    m_stopping = false;
    const QString error = m_failureError.isEmpty() ? m_error : m_failureError;
    const int status = m_failureStatus;
    m_error = error;
    m_exitCode = 1;
    QString keptPath = m_dest;
    if (m_land) {
        const bool paid = m_land->spans().bytes() > 0;
        keptPath = m_land->part();
        if (paid)
            m_land->persist(true); // a failure that already cost bytes keeps them
        else
            m_land->discard();
        m_land.reset();
    }
    QJsonObject ev;
    ev.insert(QStringLiteral("error"), error);
    ev.insert(QStringLiteral("file"), keptPath);
    if (status > 0)
        ev.insert(QStringLiteral("status"), status);
    addEvent(QStringLiteral("failed"), ev);
    emit finished(false, keptPath, error, 1);
}

} // namespace tb
