#pragma once

#include "core/download/DownloadLanding.h"
#include "core/download/DownloadProbe.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUrl>
#include <QVector>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace tb {

// Constants mirror Flower's engine.py / landing.py.
constexpr qint64 kWindowAttemptsDefault = 3;
constexpr int kRetryWaitMsDefault = 500;
constexpr qint64 kMinWindowBytesDefault = 4 * 1024 * 1024;
constexpr qint64 kStreamChunkDefault = 256 * 1024;
constexpr int kMaxStreams = 16;
constexpr int kChunksPerStream = 4;
constexpr int kStartStreamsDefault = 2;
constexpr int kAdaptIntervalMsDefault = 1000;
constexpr int kAdaptSettleMsDefault = 5000;
constexpr double kAdaptGain = 0.05;
constexpr int kRateWindowMsDefault = 5000;

struct DownloadOptions {
    QUrl url;                       // user-requested URL (matched across runs)
    QString destDir;                // where the file lands
    QString targetPath;             // explicit final path; empty => destDir/probe.filename
    QString cookieHeader;
    QString referer;
    QString userAgent;
    QNetworkProxy proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    int streams = 4;                // 1..16
    qint64 minWindowBytes = kMinWindowBytesDefault;
    int adaptIntervalMs = kAdaptIntervalMsDefault;
    int adaptSettleMs = kAdaptSettleMsDefault;
    int startStreams = kStartStreamsDefault;
    qint64 streamChunk = kStreamChunkDefault;
    int windowAttempts = static_cast<int>(kWindowAttemptsDefault);
    int retryWaitMs = kRetryWaitMsDefault;
    int pollMs = 25;
    int rateWindowMs = kRateWindowMsDefault;
    QString expectedSha256;
    bool resume = true;             // adopt a leftover part from an earlier run
    bool probeFirst = true;         // false => use probeResult supplied by the caller
    DownloadProbeResult probeResult;
};

struct DownloadStats {
    int peakStreams = 1;
    int additions = 0;
    int retirements = 0;
    int stalls = 0;
};

// Portable pieces (unit tested): Flower's windows()/pieces()/planned_streams().
QVector<QPair<qint64, qint64>> downloadWindows(qint64 size, int streams,
                                               qint64 minBytes = kMinWindowBytesDefault);
QVector<QPair<qint64, qint64>> downloadPieces(qint64 size, int streams,
                                              qint64 minBytes = kMinWindowBytesDefault);
int plannedDownloadStreams(const DownloadProbeResult &probe, int streams);
QString normalizeSha256(const QString &text);
QString sha256OfFile(const QString &path);

// Flower Task + AdaptivePool ported to async Qt networking on the event loop:
// pieces in a queue, workers are QNetworkReply streams, adaptation is a timer.
// pause() keeps the part (resumable), cancel() deletes it; killed processes
// leave .part + .part.json which the next run adopts after identity checks.
class SegmentedDownload : public QObject
{
    Q_OBJECT
public:
    explicit SegmentedDownload(QObject *parent = nullptr);
    ~SegmentedDownload() override;

    void setOptions(const DownloadOptions &options);
    const DownloadOptions &options() const { return m_opts; }
    DownloadOptions &options() { return m_opts; }
    DownloadProbeResult probeResult() const { return m_probe; }

    void start();   // probe (when enabled) then fetch
    void pause();   // stop and keep the part; usable before start() too
    void cancel();  // stop and delete the part
    void resume();  // continue after pause / failure (adopts from disk)
    void discard(); // throw a paused task's part away without fetching

    bool isRunning() const { return m_running; }
    bool isPaused() const { return m_paused; }
    qint64 received() const;
    qint64 total() const { return m_size; }
    QString targetPath() const { return m_dest; }
    QString finalPath() const { return m_finalPath; }
    QString sha256Hex() const { return m_sha256; }
    QString errorString() const { return m_error; }
    int liveStreams() const { return m_liveStreams; }
    DownloadStats stats() const { return m_stats; }
    QJsonArray events() const { return m_events; }
    int exitCode() const { return m_exitCode; }

signals:
    void probed(const tb::DownloadProbeResult &probe);
    void resumed(qint64 bytes);
    void progress(qint64 done, qint64 total, int streams, qint64 speedBps);
    // Terminal for a completed/failed run (exitCode: 0 ok, 1 failed, 2 sha mismatch).
    void finished(bool ok, const QString &path, const QString &error, int exitCode);
    // Terminal for pause/cancel (exitCode 130); paused tasks can be resumed().
    void stopped(bool canceled);
    // Raw event trace (probe / resumed / progress / done / stopped / failed).
    void event(const QString &kind, const QJsonObject &data);

private:
    struct Stream {
        QNetworkReply *reply = nullptr;
        QFile *file = nullptr;
        qint64 leaseStart = 0;
        qint64 leaseEnd = -1; // -1 = to the end of the body (unknown length)
        qint64 pieceStart = 0;
        qint64 pieceEnd = -1;
        qint64 at = 0;
        int attempt = 0;
        bool alive = false;
        bool retiring = false;
        bool leaseComplete = false;
        bool single = false;       // whole-file response (no ranges)
        bool checkOnly = false;    // first-piece range check before the pool runs
        bool checkPassed = false;
        bool rangeRefused = false; // 416
        bool badRange = false;
        bool metaSeen = false;
    };

    void addEvent(const QString &kind, const QJsonObject &data = QJsonObject());
    void onProbed(const DownloadProbeResult &result);
    void attempt();
    void fetchRanged();
    void fetchSingle();
    void startRangeCheck(qint64 at, qint64 end);
    void onReplyFinished(Stream *st);
    void onRangeCheckMeta(Stream *st);
    void onRangeCheckFinished(Stream *st);
    void convertCheckToSingle(Stream *st);
    void startPool();
    Stream *spawnWorker();
    void openRangeStream(Stream *st);
    void onStreamMeta(Stream *st);
    void onStreamReadyRead(Stream *st);
    void onStreamFinished(Stream *st);
    void handleStreamFailure(Stream *st, const QString &error, int status = 0);
    void releaseStream(Stream *st);
    int aliveCount() const;
    void retireOne();
    void giveBack(qint64 start, qint64 end);
    void handleRangeRefused();
    void beginReprobe();
    void onAdaptTick();
    void onPollTick();
    void updatePoolState();
    void notePool(qint64 speedBps);
    void maybeProgress(bool force = false);
    qint64 sampleRate();
    void completeTask();
    void finishStop();
    void fail(const QString &error, int status = 0);
    void doFail();
    void stopAllStreams();
    void stopTimers();
    QNetworkRequest makeRequest(const QUrl &url, qint64 rangeStart, qint64 rangeEnd,
                                bool ranged) const;
    bool resumableSidecar() const;

    DownloadOptions m_opts;
    DownloadProbeResult m_probe;
    QNetworkAccessManager *m_nam = nullptr;
    DownloadProber *m_prober = nullptr;
    std::unique_ptr<Landing> m_land;
    QString m_dest;
    QString m_finalPath;
    QString m_sha256;
    QString m_error;
    QString m_tag;
    qint64 m_size = -1;
    bool m_ranges = false;

    bool m_running = false;
    bool m_paused = false;
    bool m_pausedBeforeStart = false;
    bool m_stopping = false;
    bool m_keepPart = true;
    bool m_canceled = false;
    bool m_probeInFlight = false;
    bool m_reprobePending = false;
    bool m_reprobeWaiting = false;
    int m_reprobeCount = 0;
    bool m_singleMode = false;
    int m_liveStreams = 0;
    int m_exitCode = 0;
    bool m_failurePending = false;
    QString m_failureError;
    int m_failureStatus = 0;

    QVector<Stream *> m_streams;
    QVector<QPair<qint64, qint64>> m_queue;
    QTimer *m_adaptTimer = nullptr;
    QTimer *m_pollTimer = nullptr;
    QElapsedTimer m_clock;

    DownloadStats m_stats;
    qint64 m_stallsSeen = 0;
    bool m_backedOff = false;
    int m_growthCap = 4;
    qint64 m_rateAtAdd = 0;
    QVector<QPair<qint64, qint64>> m_samples; // (elapsedMs, bytes)
    qint64 m_lastProgressMs = 0;
    qint64 m_lastRate = 0;

    QJsonArray m_events;
};

} // namespace tb
