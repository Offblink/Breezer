#include <QtTest>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QUrl>

#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#undef small
#undef near
#undef far

#include "core/BrowserStore.h"
#include "core/CompatProbe.h"
#include "core/Crypto.h"
#include "core/DefaultBrowser.h"
#include "core/EdgeImport.h"
#include "core/FaviconFetcher.h"
#include "core/FileAccept.h"
#include "core/FileDragData.h"
#include "shell/FileDragSource.h"
#include "core/NavigationRules.h"
#include "core/Omnibox.h"
#include "core/ProbeParse.h"
#include "core/SuggestProvider.h"
#include "core/download/DownloadEngine.h"
#include "core/download/DownloadLanding.h"
#include "core/download/DownloadManager.h"
#include "core/download/DownloadProbe.h"
#include "core/route/LocalStaticServer.h"
#include "core/route/ProxyConfig.h"
#include "core/route/RouteHandler.h"
#include "core/route/RouteProbeHelpers.h"
#include "core/route/RouteRules.h"
#include "core/TenderPickerClient.h"

namespace {

template <typename Pred>
bool waitUntil(Pred predicate, int timeoutMs = 15000)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (predicate())
            return true;
        QTest::qWait(10);
    }
    return predicate();
}

// A host that can be told to behave badly, ported from Flower's
// tests/fake_server.py: ranges, ranges ignored, a body that dies half way,
// a range refused outright, slow dripping, and a request log.
class FakeHttpServer
{
public:
    explicit FakeHttpServer(QByteArray data)
        : payload(std::move(data))
    {
        m_server = new QTcpServer();
        QObject::connect(m_server, &QTcpServer::newConnection, m_server, [this]() {
            while (QTcpSocket *sock = m_server->nextPendingConnection()) {
                sock->setProperty("tbBuf", QByteArray());
                sock->setProperty("tbDone", false);
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock]() {
                    if (sock->property("tbDone").toBool())
                        return;
                    QByteArray buf = sock->property("tbBuf").toByteArray() + sock->readAll();
                    sock->setProperty("tbBuf", buf);
                    const int idx = buf.indexOf("\r\n\r\n");
                    if (idx < 0)
                        return;
                    sock->setProperty("tbDone", true);
                    handleRequest(sock, buf.left(idx));
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
    }

    ~FakeHttpServer() { stop(); }

    bool start() { return m_server && m_server->listen(QHostAddress::LocalHost, 0); }
    void stop()
    {
        if (m_server)
            m_server->close();
    }
    int port() const { return m_server ? m_server->serverPort() : 0; }
    QUrl url() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/blob.bin").arg(port()));
    }
    QStringList requestsOf(const QString &method) const
    {
        QStringList out;
        for (const auto &r : requests) {
            if (r.first == method)
                out << r.second;
        }
        return out;
    }
    QList<qint64> rangeStarts(const QString &method = QStringLiteral("GET")) const
    {
        QList<qint64> out;
        for (const QString &h : requestsOf(method)) {
            if (!h.startsWith(QLatin1String("bytes=")))
                continue;
            out << h.mid(6).section(QLatin1Char('-'), 0, 0).toLongLong();
        }
        return out;
    }

    QByteArray payload;
    bool ranges = true;
    QSet<qint64> dropRanges;
    bool dropWhole = false;
    bool refuseRanges = false;
    int headStatus = 0; // 0 = 200
    QString disposition = QStringLiteral("attachment; filename=\"blob.bin\"");
    int flowChunk = 0;
    int flowDelayMs = 0;
    QVector<QPair<QString, QString>> requests; // method, Range header

private:
    void handleRequest(QTcpSocket *sock, const QByteArray &head)
    {
        const QList<QByteArray> lines = head.split('\n');
        const QList<QByteArray> firstLine = lines.value(0).trimmed().split(' ');
        const QString method = QString::fromLatin1(firstLine.value(0)).toUpper();
        QString range;
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines.at(i).trimmed();
            const int colon = line.indexOf(':');
            if (colon <= 0)
                continue;
            if (line.left(colon).trimmed().toLower() == "range")
                range = QString::fromLatin1(line.mid(colon + 1).trimmed());
        }
        requests.append(qMakePair(method, range));
        const qint64 size = payload.size();
        QByteArray out;
        auto addHeader = [&out](const QByteArray &k, const QByteArray &v) {
            out += k + ": " + v + "\r\n";
        };
        auto finishHead = [&out](int status, const QByteArray &reason) {
            out.prepend("HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n");
            out += "Connection: close\r\n\r\n";
        };

        if (method == QLatin1String("HEAD")) {
            if (headStatus != 0) {
                addHeader("Content-Length", "0");
                finishHead(headStatus, "ERR");
            } else {
                addHeader("Content-Length", QByteArray::number(size));
                if (ranges)
                    addHeader("Accept-Ranges", "bytes");
                if (!disposition.isEmpty())
                    addHeader("Content-Disposition", disposition.toUtf8());
                finishHead(200, "OK");
            }
            sock->write(out);
            sock->flush();
            sock->disconnectFromHost();
            return;
        }

        qint64 firstByte = -1;
        qint64 lastByte = -1;
        if (range.startsWith(QLatin1String("bytes="))) {
            const QString spec = range.mid(6);
            firstByte = spec.section(QLatin1Char('-'), 0, 0).toLongLong();
            const QString lastStr = spec.section(QLatin1Char('-'), 1, 1);
            lastByte = lastStr.isEmpty() ? size - 1 : lastStr.toLongLong();
        }
        bool ranged = false;
        bool isPeek = false;
        QByteArray body;
        if (firstByte < 0 || !ranges) {
            addHeader("Content-Length", QByteArray::number(size));
            addHeader("Accept-Ranges", "bytes");
            if (!disposition.isEmpty())
                addHeader("Content-Disposition", disposition.toUtf8());
            finishHead(200, "OK");
            body = payload;
        } else if (firstByte == 0 && lastByte == 0 && !refuseRanges) {
            ranged = true;
            isPeek = true;
            addHeader("Content-Length", "1");
            addHeader("Accept-Ranges", "bytes");
            addHeader("Content-Range", "bytes 0-0/" + QByteArray::number(size));
            finishHead(206, "Partial Content");
            body = payload.left(1);
        } else if (refuseRanges || firstByte >= size) {
            body = "range not satisfiable";
            addHeader("Content-Length", QByteArray::number(body.size()));
            addHeader("Content-Range", "bytes */" + QByteArray::number(size));
            finishHead(416, "Range Not Satisfiable");
        } else {
            ranged = true;
            const qint64 start = firstByte;
            const qint64 end = qMin(lastByte, size - 1) + 1;
            const qint64 len = end - start;
            addHeader("Content-Length", QByteArray::number(len));
            addHeader("Accept-Ranges", "bytes");
            addHeader("Content-Range", "bytes " + QByteArray::number(start) + "-"
                                          + QByteArray::number(end - 1) + "/"
                                          + QByteArray::number(size));
            finishHead(206, "Partial Content");
            body = payload.mid(int(start), int(len));
        }

        const bool dying = !isPeek
            && ((!ranged && dropWhole) || (ranged && dropRanges.contains(firstByte)));
        if (dying) {
            dropRanges.remove(firstByte);
            const int half = int(qMax<qint64>(1, body.size() / 2));
            sock->write(out + body.left(half));
            sock->flush();
            sock->disconnectFromHost();
            return;
        }
        if (flowChunk > 0 && body.size() > flowChunk) {
            sock->write(out);
            sock->flush();
            drip(QPointer<QTcpSocket>(sock), body, flowChunk, flowDelayMs);
            return;
        }
        sock->write(out + body);
        sock->flush();
        sock->disconnectFromHost();
    }

    void drip(QPointer<QTcpSocket> sock, QByteArray rest, int chunk, int delay)
    {
        if (!sock || sock->state() != QAbstractSocket::ConnectedState)
            return;
        if (rest.isEmpty()) {
            sock->disconnectFromHost();
            return;
        }
        sock->write(rest.left(chunk));
        sock->flush();
        rest = rest.mid(chunk);
        if (rest.isEmpty()) {
            sock->disconnectFromHost();
            return;
        }
        QTimer::singleShot(delay > 0 ? delay : 1, sock,
                           [this, sock, rest, chunk, delay]() { drip(sock, rest, chunk, delay); });
    }

    QTcpServer *m_server = nullptr;
};

QByteArray patternPayload(int size)
{
    QByteArray data(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        data[i] = char(i & 0xff);
    return data;
}

// In-memory HKCU substitute for DefaultBrowser tests.
class FakeAssocRegistry : public tb::AssocRegistry
{
public:
    QSet<QString> keys;
    QHash<QString, QString> values; // subKey + '\0' + value name

    bool keyExists(const QString &subKey) const override { return keys.contains(subKey); }
    bool readString(const QString &subKey, const QString &name, QString *value) const override
    {
        const QString id = subKey + QChar('\0') + name;
        if (!values.contains(id))
            return false;
        if (value)
            *value = values.value(id);
        return true;
    }
    bool writeString(const QString &subKey, const QString &name, const QString &value) override
    {
        QString cur = subKey;
        while (!cur.isEmpty()) {
            keys.insert(cur);
            const int idx = cur.lastIndexOf(QLatin1Char('\\'));
            cur = idx > 0 ? cur.left(idx) : QString();
        }
        values.insert(subKey + QChar('\0') + name, value);
        return true;
    }
    bool deleteValue(const QString &subKey, const QString &name) override
    {
        values.remove(subKey + QChar('\0') + name);
        return true;
    }
    bool deleteTree(const QString &subKey) override
    {
        const QString prefix = subKey + QLatin1Char('\\');
        for (auto it = values.begin(); it != values.end();) {
            if (it.key().startsWith(prefix))
                it = values.erase(it);
            else
                ++it;
        }
        for (auto it = keys.begin(); it != keys.end();) {
            if (*it == subKey || it->startsWith(prefix))
                it = keys.erase(it);
            else
                ++it;
        }
        return true;
    }
};

} // namespace

class TestCore : public QObject
{
    Q_OBJECT

private slots:
    void decodesDoubleEncodedJson();
    void decodesPlainJsonValues();
    void rejectsGarbage();
    void mapsLogicalToPhysical();
    void mimeByExtension();
    void rejectsEscapingPaths();
    void parsesSingleRange();
    void normalizesOmniboxInput();
    void extractsSelectedTextUrls();
    void mapsInternalPages();
    void storesBookmarksAndZoom();
    void classifiesSchemesAndErrors();
    void mapsPermissionNames();
    void storesPermissionDecisions();
    void storesHistoryVisits();
    void storesPermissionListAndDownloadRemoval();
    void storesFavicons();
    void defaultBrowserRegistrationAndProbe();
    void secondInstanceMessages();
    void storesNestedFolders();
    void storesPasswords();
    void cryptoDpapiAndV10();
    void edgeImportParsers();
    void omniboxSuggestionHelpers();
    void routesMatchAndValidate();
    void routeHandlerActions();
    void routeHandlerLocalSiteRange();
    void proxySettingsArguments();
    void localStaticServerServes();
    void downloadWindowsAndPieces();
    void downloadNames();
    void downloadProbeHosts();
    void spansAndLandingCommit();
    void landingRecordsAndLocks();
    void downloadDroppedPieceResumesFromFrontier();
    void downloadServerIgnoresRangeUsedAsSingleStream();
    void downloadPauseResumeAndCancel();
    void downloadDeadProcessResume();
    void downloadStallRetiresAndHealthyGrows();
    void downloadPauseBeforeStart();
    void downloadRefusedRangeReprobe();
    void downloadShaMismatchExitCode2();
    void downloadProxyErrorNoDirect();
    void downloadManagerQueueAndStates();
    void storeDownloadRecords();
    void tenderPickerClientProtocol();
    void suggestProviderParsesAndRequests();
    void filtersSearchEngineDomains();
    void ignoresBlankPopupUrls();
    void fileAcceptHelpers();
    void fileDragPayloads();
    void fileDragDataObjectFormats();
    void faviconHighResHelpers();
};

void TestCore::normalizesOmniboxInput()
{
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("https://example.com/a")),
             QStringLiteral("https://example.com/a"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("example.com")),
             QStringLiteral("https://example.com"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("localhost:3000/x")),
             QStringLiteral("http://localhost:3000/x"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("127.0.0.1:8080")),
             QStringLiteral("http://127.0.0.1:8080"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("hello world")),
             tb::searchUrl(QStringLiteral("hello world"), QStringLiteral("bing")));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("breezer://settings")),
             QStringLiteral("breezer://settings"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("?rust")),
             QStringLiteral("https://www.bing.com/search?q=rust"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("rust"), QStringLiteral("baidu")),
             QStringLiteral("https://www.baidu.com/s?wd=rust"));
    QVERIFY(tb::normalizeOmniboxInput(QStringLiteral("")).isEmpty());

    // L1 keyword search: "<keyword> <query>" targets the site's own search.
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("gh react")),
             QStringLiteral("https://github.com/search?q=react"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("bili 原神")),
             QStringLiteral("https://search.bilibili.com/all?keyword=%E5%8E%9F%E7%A5%9E"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("zh 深度学习")),
             QStringLiteral("https://www.zhihu.com/search?q=%E6%B7%B1%E5%BA%A6%E5%AD%A6%E4%B9%A0"));
    // Keyword without a query, or with a URL first token, stays a normal input.
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("gh")),
             tb::searchUrl(QStringLiteral("gh"), QStringLiteral("bing")));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("example.com foo")),
             tb::searchUrl(QStringLiteral("example.com foo"), QStringLiteral("bing")));

    QString label;
    QString query;
    QCOMPARE(tb::keywordSearchUrl(QStringLiteral("gh react"), &label, &query),
             QStringLiteral("https://github.com/search?q=react"));
    QCOMPARE(label, QStringLiteral("GitHub"));
    QCOMPARE(query, QStringLiteral("react"));
    QVERIFY(tb::keywordSearchUrl(QStringLiteral("no-such-keyword foo")).isEmpty());

    // Search-query classification (used to record L2 search history).
    QString sq;
    QVERIFY(tb::searchQueryForInput(QStringLiteral("hello world"), QStringLiteral("bing"), &sq));
    QCOMPARE(sq, QStringLiteral("hello world"));
    QVERIFY(tb::searchQueryForInput(QStringLiteral("?rust"), QStringLiteral("bing"), &sq));
    QCOMPARE(sq, QStringLiteral("rust"));
    QVERIFY(tb::searchQueryForInput(QStringLiteral("gh react"), QStringLiteral("bing"), &sq));
    QCOMPARE(sq, QStringLiteral("react"));
    QVERIFY(!tb::searchQueryForInput(QStringLiteral("https://example.com"), QStringLiteral("bing"), &sq));
    QVERIFY(!tb::searchQueryForInput(QStringLiteral("example.com"), QStringLiteral("bing"), &sq));
    QVERIFY(!tb::searchQueryForInput(QStringLiteral("breezer://settings"), QStringLiteral("bing"), &sq));
}

void TestCore::extractsSelectedTextUrls()
{
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("https://example.com/a?b=1")),
             QStringLiteral("https://example.com/a?b=1"));
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("  http://example.com  ")),
             QStringLiteral("http://example.com"));
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("example.com/path?x=1")),
             QStringLiteral("https://example.com/path?x=1"));
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("www.bilibili.com/video/BV1xx")),
             QStringLiteral("https://www.bilibili.com/video/BV1xx"));
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("localhost:3000/x")),
             QStringLiteral("http://localhost:3000/x"));
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("127.0.0.1:8080")),
             QStringLiteral("http://127.0.0.1:8080"));
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("(https://example.com/x).")),
             QStringLiteral("https://example.com/x"));
    QCOMPARE(tb::urlFromSelectedText(QStringLiteral("访问 https://example.com/abc 看看")),
             QStringLiteral("https://example.com/abc"));
    // Not URLs: plain words, emails, other schemes, version numbers.
    QVERIFY(tb::urlFromSelectedText(QStringLiteral("hello world")).isEmpty());
    QVERIFY(tb::urlFromSelectedText(QStringLiteral("gh react")).isEmpty());
    QVERIFY(tb::urlFromSelectedText(QStringLiteral("foo@bar.com")).isEmpty());
    QVERIFY(tb::urlFromSelectedText(QStringLiteral("javascript:alert(1)")).isEmpty());
    QVERIFY(tb::urlFromSelectedText(QStringLiteral("mailto:a@b.com")).isEmpty());
    QVERIFY(tb::urlFromSelectedText(QStringLiteral("3.14")).isEmpty());
    QVERIFY(tb::urlFromSelectedText(QStringLiteral("http://")).isEmpty());
    QVERIFY(tb::urlFromSelectedText(QString()).isEmpty());
}

void TestCore::mapsInternalPages()
{
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("breezer://newtab")),
             QStringLiteral("newtab"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("breezer://settings")),
             QStringLiteral("settings"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("breezer://downloads")),
             QStringLiteral("downloads"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("breezer://history")),
             QStringLiteral("history"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("breezer://bookmarks")),
             QStringLiteral("bookmarks"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("breezer://diagnostics")),
             QStringLiteral("diagnostics"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("https://example.com")), QString());
    QCOMPARE(tb::internalUrlForPage(QStringLiteral("settings")),
             QStringLiteral("breezer://settings"));
    QCOMPARE(tb::internalUrlForPage(QStringLiteral("history")),
             QStringLiteral("breezer://history"));
    QCOMPARE(tb::internalUrlForPage(QStringLiteral("bookmarks")),
             QStringLiteral("breezer://bookmarks"));
    QCOMPARE(tb::internalUrlForPage(QStringLiteral("diagnostics")),
             QStringLiteral("breezer://diagnostics"));
    QVERIFY(tb::isInternalQmlPage(QStringLiteral("diagnostics")));
    QVERIFY(!tb::isInternalQmlPage(QStringLiteral("nope")));
}

void TestCore::storesBookmarksAndZoom()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QString error;
    QVERIFY2(store.open(dir.filePath(QStringLiteral("browser.db")), &error), qPrintable(error));

    const int fid = store.addFolder(QStringLiteral("学习"));
    QVERIFY(fid > 0);
    QCOMPARE(store.folders().size(), 1);
    QCOMPARE(store.folders().first().name, QStringLiteral("学习"));

    const int id = store.upsertBookmark(QStringLiteral("Example"), QStringLiteral("https://example.com/"), fid);
    QVERIFY(id > 0);
    QCOMPARE(store.bookmarksInFolder(fid).size(), 1);
    QCOMPARE(store.bookmarksInFolder(0).size(), 0);
    QVERIFY(store.bookmarkForUrl(QStringLiteral("https://example.com/")).has_value());

    // Upsert by URL moves folder / updates title, does not duplicate.
    const int sameId = store.upsertBookmark(QStringLiteral("Example 2"), QStringLiteral("https://example.com/"), 0);
    QCOMPARE(sameId, id);
    QCOMPARE(store.bookmarksInFolder(0).size(), 1);
    QCOMPARE(store.bookmarksInFolder(fid).size(), 0);
    QCOMPARE(store.bookmarkForUrl(QStringLiteral("https://example.com/"))->title,
             QStringLiteral("Example 2"));

    QVERIFY(store.updateBookmark(id, QStringLiteral("Example 3"), QStringLiteral("https://example.com/"), fid));
    QCOMPARE(store.bookmarksInFolder(fid).first().title, QStringLiteral("Example 3"));

    // Zoom persists per host; 1.0 clears the row.
    QCOMPARE(store.zoomForHost(QStringLiteral("example.com")), 1.0);
    store.setZoomForHost(QStringLiteral("Example.com"), 1.5);
    QCOMPARE(store.zoomForHost(QStringLiteral("example.com")), 1.5);
    store.setZoomForHost(QStringLiteral("example.com"), 1.0);
    QCOMPARE(store.zoomForHost(QStringLiteral("example.com")), 1.0);

    QVERIFY(store.removeBookmark(id));
    QVERIFY(!store.bookmarkForUrl(QStringLiteral("https://example.com/")).has_value());
    store.close();
}

void TestCore::mimeByExtension()
{
    QCOMPARE(tb::mimeForPath(QStringLiteral("a/index.html")), QStringLiteral("text/html; charset=utf-8"));
    QCOMPARE(tb::mimeForPath(QStringLiteral("app.MJS")), QStringLiteral("text/javascript; charset=utf-8"));
    QCOMPARE(tb::mimeForPath(QStringLiteral("v.mp4")), QStringLiteral("video/mp4"));
    QCOMPARE(tb::mimeForPath(QStringLiteral("x.wasm")), QStringLiteral("application/wasm"));
    QCOMPARE(tb::mimeForPath(QStringLiteral("noext")), QStringLiteral("application/octet-stream"));
}

void TestCore::rejectsEscapingPaths()
{
    QVERIFY(tb::isSafeRelativePath(QStringLiteral("/index.html")));
    QVERIFY(tb::isSafeRelativePath(QStringLiteral("/a/b/../c.js")) == false);
    QVERIFY(tb::isSafeRelativePath(QStringLiteral("/..")) == false);
    QVERIFY(tb::isSafeRelativePath(QStringLiteral("/a\\b")) == false);
    QVERIFY(tb::isSafeRelativePath(QStringLiteral("C:/Windows/win.ini")) == false);
    QVERIFY(tb::isSafeRelativePath(QStringLiteral("/a/..b/c"))); // "..b" is a normal name
}

void TestCore::parsesSingleRange()
{
    auto r = tb::parseSingleRange(QStringLiteral("bytes=10-19"), 100);
    QCOMPARE(r.mode, tb::SingleRange::Partial);
    QCOMPARE(r.start, 10);
    QCOMPARE(r.end, 19);

    r = tb::parseSingleRange(QStringLiteral("bytes=90-"), 100);
    QCOMPARE(r.mode, tb::SingleRange::Partial);
    QCOMPARE(r.start, 90);
    QCOMPARE(r.end, 99);

    r = tb::parseSingleRange(QStringLiteral("bytes=95-200"), 100); // clamped
    QCOMPARE(r.mode, tb::SingleRange::Partial);
    QCOMPARE(r.end, 99);

    r = tb::parseSingleRange(QStringLiteral("bytes=-10"), 100);
    QCOMPARE(r.mode, tb::SingleRange::Partial);
    QCOMPARE(r.start, 90);
    QCOMPARE(r.end, 99);

    r = tb::parseSingleRange(QStringLiteral("bytes=100-"), 100); // past EOF
    QCOMPARE(r.mode, tb::SingleRange::Unsatisfiable);

    r = tb::parseSingleRange(QStringLiteral("bytes=5-2"), 100); // inverted -> ignored
    QCOMPARE(r.mode, tb::SingleRange::None);

    r = tb::parseSingleRange(QStringLiteral("bytes=0-1,5-6"), 100); // multi -> full body
    QCOMPARE(r.mode, tb::SingleRange::None);

    r = tb::parseSingleRange(QString(), 100);
    QCOMPARE(r.mode, tb::SingleRange::None);
}

void TestCore::decodesDoubleEncodedJson()
{
    // ExecuteScriptAsync JSON-encodes the JS return value; when the script
    // returns JSON.stringify(obj) the payload arrives as a quoted JSON string.
    const QString raw = QStringLiteral("\"{\\\"msAvc\\\":true,\\\"ua\\\":\\\"x\\\"}\"");
    const QJsonValue value = tb::decodeExecuteScriptResult(raw);
    QVERIFY(value.isObject());
    const QJsonObject obj = value.toObject();
    QCOMPARE(obj.value(QStringLiteral("msAvc")).toBool(), true);
    QCOMPARE(obj.value(QStringLiteral("ua")).toString(), QStringLiteral("x"));
}

void TestCore::decodesPlainJsonValues()
{
    QCOMPARE(tb::decodeExecuteScriptResult(QStringLiteral("\"hello\"")).toString(),
             QStringLiteral("hello"));
    QCOMPARE(tb::decodeExecuteScriptResult(QStringLiteral("42")).toInt(), 42);
    QCOMPARE(tb::decodeExecuteScriptResult(QStringLiteral("true")).toBool(), true);
    QCOMPARE(tb::decodeExecuteScriptResult(QStringLiteral("null")).type(), QJsonValue::Null);
    const QJsonValue obj = tb::decodeExecuteScriptResult(QStringLiteral("{\"a\":1}"));
    QVERIFY(obj.isObject());
    QCOMPARE(obj.toObject().value(QStringLiteral("a")).toInt(), 1);
}

void TestCore::rejectsGarbage()
{
    QVERIFY(tb::decodeExecuteScriptResult(QString()).isUndefined());
    QVERIFY(tb::decodeExecuteScriptResult(QStringLiteral("not json")).isUndefined());
}

void TestCore::mapsLogicalToPhysical()
{
    // 150% DPI: edges are rounded, not sizes, so adjacent regions share seams.
    QCOMPARE(tb::logicalToPhysical(QRectF(0, 96, 1280, 724), 1.5),
             QRect(0, 144, 1920, 1086));
    // Fractional edge: x=1.3 -> 2, x+w=3.3 -> 5 => width 3 (size rounding would give 3 here,
    // but the edge rounding keeps x=1.3..2.3 at left=2, right=3 => width 1).
    QCOMPARE(tb::logicalToPhysical(QRectF(1.3, 0.2, 1.0, 10.0), 1.5),
             QRect(2, 0, 1, 15));
    // Non-positive dpr falls back to 1.0 instead of collapsing bounds.
    QCOMPARE(tb::logicalToPhysical(QRectF(0, 44, 760, 436), 0.0),
             QRect(0, 44, 760, 436));
}

void TestCore::classifiesSchemesAndErrors()
{
    QVERIFY(tb::isHandledScheme(QStringLiteral("https")));
    QVERIFY(tb::isHandledScheme(QStringLiteral("breezer")));
    QVERIFY(!tb::isExternalScheme(QStringLiteral("http")));
    QVERIFY(tb::isExternalScheme(QStringLiteral("mailto")));
    QVERIFY(tb::isExternalScheme(QStringLiteral("magnet")));
    QVERIFY(!tb::isExternalScheme(QString()));
    QVERIFY(!tb::isSafeExternalUrl(QStringLiteral("file:///C:/Windows/win.ini")));
    QVERIFY(!tb::isSafeExternalUrl(QStringLiteral("javascript:alert(1)")));
    QVERIFY(tb::isSafeExternalUrl(QStringLiteral("mailto:test@example.com")));

    // 14 = OPERATION_CANCELED: no error page (stop / download / external protocol).
    QVERIFY(!tb::shouldShowErrorPage(14));
    QVERIFY(tb::shouldShowErrorPage(13));
    QVERIFY(tb::shouldShowErrorPage(9));
    // Aborted/superseded navigations arrive as 9 or 0 and must be held briefly.
    QVERIFY(tb::isAbortLikeWebError(9));
    QVERIFY(tb::isAbortLikeWebError(0));
    QVERIFY(!tb::isAbortLikeWebError(14));
    QVERIFY(!tb::isAbortLikeWebError(13));
    QCOMPARE(tb::errorInfoForStatus(13).title, QStringLiteral("找不到服务器"));
    QVERIFY(tb::errorInfoForStatus(9).proxyHint);
    QCOMPARE(tb::errorInfoForStatus(0).title, QStringLiteral("无法访问此网站"));
}

void TestCore::mapsPermissionNames()
{
    QVERIFY(tb::shouldPromptPermission(2));  // camera
    QVERIFY(tb::shouldPromptPermission(1));  // microphone
    QVERIFY(!tb::shouldPromptPermission(9)); // autoplay stays default
    QCOMPARE(tb::permissionKindName(2), QStringLiteral("摄像头"));
    QCOMPARE(tb::permissionOrigin(QStringLiteral("https://Example.com:8443/path?q=1")),
             QStringLiteral("https://example.com:8443"));
    QCOMPARE(tb::externalSchemeName(QStringLiteral("mailto")), QStringLiteral("邮件"));
}

void TestCore::storesPermissionDecisions()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QString error;
    QVERIFY2(store.open(dir.filePath(QStringLiteral("browser.db")), &error), qPrintable(error));
    QCOMPARE(store.permissionDecision(QStringLiteral("https://example.com"), 2), 0);
    store.setPermissionDecision(QStringLiteral("https://Example.com"), 2, 1);
    QCOMPARE(store.permissionDecision(QStringLiteral("https://example.com"), 2), 1);
    QCOMPARE(store.permissionDecision(QStringLiteral("https://example.com"), 1), 0);
    store.setPermissionDecision(QStringLiteral("https://example.com"), 2, 0);
    QCOMPARE(store.permissionDecision(QStringLiteral("https://example.com"), 2), 0);
    store.close();
}

void TestCore::storesHistoryVisits()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QString error;
    QVERIFY2(store.open(dir.filePath(QStringLiteral("browser.db")), &error), qPrintable(error));
    QCOMPARE(store.historyCount(), 0);

    store.addHistoryVisit(QStringLiteral("https://example.com/a"), QStringLiteral("Example A"));
    QTest::qWait(3);
    store.addHistoryVisit(QStringLiteral("https://example.com/b"), QStringLiteral("Example B"));
    QTest::qWait(3);
    store.addHistoryVisit(QStringLiteral("https://example.com/a"), QStringLiteral("Example A2"));

    auto rows = store.history(10);
    QCOMPARE(rows.size(), 2);
    // Most recently visited first.
    QCOMPARE(rows[0].url, QStringLiteral("https://example.com/a"));
    QCOMPARE(rows[0].title, QStringLiteral("Example A2"));
    QCOMPARE(rows[0].visitCount, 2);
    QVERIFY(rows[0].firstVisit > 0);
    QVERIFY(rows[0].lastVisit >= rows[0].firstVisit);
    QCOMPARE(rows[1].url, QStringLiteral("https://example.com/b"));

    // An empty title never clobbers the stored title.
    QTest::qWait(3);
    store.addHistoryVisit(QStringLiteral("https://example.com/a"), QString());
    rows = store.history(10);
    QCOMPARE(rows[0].title, QStringLiteral("Example A2"));
    QCOMPARE(rows[0].visitCount, 3);

    // Trim keeps the newest N by last_visit.
    QTest::qWait(3);
    store.addHistoryVisit(QStringLiteral("https://example.com/c"), QStringLiteral("C"));
    QTest::qWait(3);
    store.addHistoryVisit(QStringLiteral("https://example.com/d"), QStringLiteral("D"));
    QCOMPARE(store.historyCount(), 4);
    store.trimHistory(2);
    QCOMPARE(store.historyCount(), 2);
    rows = store.history(10);

    // L2 search history: case-insensitive dedupe, use count increments, newest first.
    store.addSearchTerm(QStringLiteral("Rust"));
    QTest::qWait(3);
    store.addSearchTerm(QStringLiteral("qt"));
    QTest::qWait(3);
    store.addSearchTerm(QStringLiteral("rust"));
    auto terms = store.searchHistory(10);
    QCOMPARE(terms.size(), 2);
    QCOMPARE(terms[0].term, QStringLiteral("rust"));
    QCOMPARE(terms[0].useCount, 2);
    QCOMPARE(terms[1].term, QStringLiteral("qt"));
    // Per-term removal is case-insensitive and leaves other terms alone.
    QVERIFY(!store.removeSearchTerm(QStringLiteral("missing")));
    QVERIFY(store.removeSearchTerm(QStringLiteral("QT")));
    terms = store.searchHistory(10);
    QCOMPARE(terms.size(), 1);
    QCOMPARE(terms[0].term, QStringLiteral("rust"));
    store.clearSearchHistory();
    QVERIFY(store.searchHistory(10).isEmpty());
    QCOMPARE(rows[0].url, QStringLiteral("https://example.com/d"));
    QCOMPARE(rows[1].url, QStringLiteral("https://example.com/c"));

    QVERIFY(store.removeHistory(QStringLiteral("https://example.com/d")));
    QCOMPARE(store.historyCount(), 1);
    store.clearHistory();
    QCOMPARE(store.historyCount(), 0);
    store.close();
}

void TestCore::storesPermissionListAndDownloadRemoval()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QString error;
    QVERIFY2(store.open(dir.filePath(QStringLiteral("browser.db")), &error), qPrintable(error));
    store.setPermissionDecision(QStringLiteral("https://a.test"), 2, 1);
    store.setPermissionDecision(QStringLiteral("https://b.test"), 1, 2);
    auto perms = store.permissions();
    QCOMPARE(perms.size(), 2);
    bool sawA = false;
    for (const PermissionEntry &p : perms) {
        if (p.origin == QLatin1String("https://a.test") && p.kind == 2) {
            sawA = true;
            QCOMPARE(p.decision, 1);
            QVERIFY(p.updatedAt > 0);
        }
    }
    QVERIFY(sawA);
    QVERIFY(store.removePermission(QStringLiteral("https://a.test"), 2));
    QCOMPARE(store.permissions().size(), 1);
    store.setPermissionDecision(QStringLiteral("https://b.test"), 1, 0); // 0 removes
    QCOMPARE(store.permissions().size(), 0);

    store.recordDownload(QStringLiteral("http://x/a.bin"), QStringLiteral("C:/out/a.bin"), 10, 10,
                         QStringLiteral("done"), QStringLiteral("segmented"), QString(), 123);
    store.recordDownload(QStringLiteral("http://x/b.bin"), QStringLiteral("C:/out/b.bin"), 10, 5,
                         QStringLiteral("paused"), QStringLiteral("segmented"));
    QCOMPARE(store.downloads().size(), 2);
    QVERIFY(store.removeDownloadRecord(QStringLiteral("C:/out/a.bin")));
    QCOMPARE(store.downloads().size(), 1);
    QCOMPARE(store.downloads().first().value(QStringLiteral("targetPath")).toString(),
             QStringLiteral("C:/out/b.bin"));
    store.close();
}

void TestCore::omniboxSuggestionHelpers()
{
    const qint64 now = 1700000000000LL;
    const qint64 day = 86400000LL;
    const double fresh = tb::historyFrecency(3, now - day / 2, now);
    const double week = tb::historyFrecency(3, now - 3 * day, now);
    const double month = tb::historyFrecency(3, now - 20 * day, now);
    const double old = tb::historyFrecency(3, now - 60 * day, now);
    QCOMPARE(fresh, 3.0);
    QVERIFY(week < fresh);
    QVERIFY(month < week);
    QVERIFY(old < month);
    QCOMPARE(tb::historyFrecency(0, now, now), 0.0);
    QVERIFY(tb::omniboxTextMatches(QStringLiteral("rust"), QStringLiteral("Rust Docs"),
                                   QStringLiteral("https://doc.rust-lang.org")));
    QVERIFY(tb::omniboxTextMatches(QStringLiteral("example.com"), QStringLiteral("Hi"),
                                   QStringLiteral("https://example.com/x")));
    QVERIFY(!tb::omniboxTextMatches(QStringLiteral("rust"), QStringLiteral("Python"),
                                    QStringLiteral("https://python.org")));
    QVERIFY(tb::omniboxTextMatches(QString(), QStringLiteral("anything"), QStringLiteral("any")));

    // New-tab top sites group by registrable parent site.
    QCOMPARE(tb::parentSiteDomain(QStringLiteral("space.bilibili.com")),
             QStringLiteral("bilibili.com"));
    QCOMPARE(tb::parentSiteDomain(QStringLiteral("www.bilibili.com")),
             QStringLiteral("bilibili.com"));
    QCOMPARE(tb::parentSiteDomain(QStringLiteral("news.sina.com.cn")),
             QStringLiteral("sina.com.cn"));
    QCOMPARE(tb::parentSiteDomain(QStringLiteral("github.com")), QStringLiteral("github.com"));
    QCOMPARE(tb::parentSiteDomain(QStringLiteral("127.0.0.1")), QStringLiteral("127.0.0.1"));
    QCOMPARE(tb::parentSiteDomain(QStringLiteral("localhost")), QStringLiteral("localhost"));
    QCOMPARE(tb::parentSiteDomain(QString()), QString());
    QCOMPARE(tb::siteDisplayName(QStringLiteral("bilibili.com")), QStringLiteral("B站"));
    QCOMPARE(tb::siteDisplayName(QStringLiteral("github.com")), QStringLiteral("GitHub"));
    QCOMPARE(tb::siteDisplayName(QStringLiteral("example.org")), QStringLiteral("example.org"));
}

void TestCore::routesMatchAndValidate()
{
    tb::RouteRule hostRule;
    hostRule.id = QStringLiteral("r1");
    hostRule.match = tb::RouteMatchType::Host;
    hostRule.pattern = QStringLiteral("Example.com");
    hostRule.scope = tb::RouteScope::Document;
    hostRule.action = tb::RouteAction::Block;

    tb::RouteRule suffixRule = hostRule;
    suffixRule.id = QStringLiteral("r2");
    suffixRule.match = tb::RouteMatchType::HostSuffix;
    suffixRule.pattern = QStringLiteral(".static.test");
    suffixRule.scope = tb::RouteScope::All;
    suffixRule.action = tb::RouteAction::LocalSite;
    suffixRule.target = QStringLiteral(".");

    tb::RouteRule kw = hostRule;
    kw.id = QStringLiteral("r3");
    kw.match = tb::RouteMatchType::Keyword;
    kw.pattern = QStringLiteral("/ads/");
    kw.scope = tb::RouteScope::Subresource;

    tb::RouteRule glob = hostRule;
    glob.id = QStringLiteral("r4");
    glob.match = tb::RouteMatchType::Glob;
    glob.pattern = QStringLiteral("https://*.example.org/*");
    glob.action = tb::RouteAction::Redirect;
    glob.target = QStringLiteral("https://new.test/");

    tb::RouteRule regex = hostRule;
    regex.id = QStringLiteral("r5");
    regex.match = tb::RouteMatchType::Regex;
    regex.pattern = QStringLiteral("example\\.net/track");
    regex.scope = tb::RouteScope::All;

    tb::RouteRules rules;
    rules.setEnabled(true);
    rules.setRules({hostRule, suffixRule, kw, glob, regex});
    QVERIFY(rules.hasActiveRules());

    const tb::RouteRule *r = rules.match(QStringLiteral("https://example.com/login"), true);
    QVERIFY(r);
    QCOMPARE(r->id, QStringLiteral("r1"));

    // Keyword rule is subresource-only.
    QVERIFY(rules.match(QStringLiteral("https://other.test/ads/x.js"), true) == nullptr);
    r = rules.match(QStringLiteral("https://other.test/ads/x.js"), false);
    QVERIFY(r);
    QCOMPARE(r->id, QStringLiteral("r3"));

    // hostSuffix matches apex and subdomains (case-insensitive).
    r = rules.match(QStringLiteral("https://STATIC.test/a"), true);
    QVERIFY(r && r->id == QStringLiteral("r2"));
    r = rules.match(QStringLiteral("https://a.b.static.test/a"), true);
    QVERIFY(r && r->id == QStringLiteral("r2"));
    QVERIFY(rules.match(QStringLiteral("https://notstatic.test/a"), true) == nullptr);

    // Glob + redirect only applies to documents.
    r = rules.match(QStringLiteral("https://x.example.org/path"), true);
    QVERIFY(r && r->id == QStringLiteral("r4"));
    QVERIFY(rules.match(QStringLiteral("https://x.example.org/path"), false) == nullptr);

    // Regex.
    r = rules.match(QStringLiteral("https://example.net/track?id=1"), true);
    QVERIFY(r && r->id == QStringLiteral("r5"));

    // Disabled rules are skipped; global switch off disables everything.
    tb::RouteRule disabled = hostRule;
    disabled.enabled = false;
    rules.setRules({disabled, kw});
    QVERIFY(rules.match(QStringLiteral("https://example.com/"), true) == nullptr);
    rules.setRules({hostRule});
    rules.setEnabled(false);
    QVERIFY(rules.match(QStringLiteral("https://example.com/"), true) == nullptr);
    QVERIFY(!rules.hasActiveRules());

    // test() reports the action and expands redirect placeholders.
    rules.setEnabled(true);
    rules.setRules({glob});
    const tb::RouteTestResult t = rules.test(QStringLiteral("https://x.example.org/a"), true);
    QVERIFY(t.matched);
    QVERIFY(t.action == tb::RouteAction::Redirect);
    QCOMPARE(t.target, QStringLiteral("https://new.test/"));

    // Validation.
    QString err;
    QVERIFY2(tb::RouteRules::validateRule(hostRule, &err, false), qPrintable(err));
    tb::RouteRule badRegex = regex;
    badRegex.pattern = QStringLiteral("(");
    QVERIFY(!tb::RouteRules::validateRule(badRegex, &err, false));
    tb::RouteRule badNested = regex;
    badNested.pattern = QStringLiteral("(a+)+b");
    QVERIFY(!tb::RouteRules::validateRule(badNested, &err, false));
    tb::RouteRule missingTarget = suffixRule;
    missingTarget.target.clear();
    QVERIFY(!tb::RouteRules::validateRule(missingTarget, &err, false));
    tb::RouteRule hostWildcard = hostRule;
    hostWildcard.pattern = QStringLiteral("*.example.com");
    QVERIFY(!tb::RouteRules::validateRule(hostWildcard, &err, false));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    tb::RouteRule dirRule = suffixRule;
    dirRule.target = dir.path();
    QVERIFY2(tb::RouteRules::validateRule(dirRule, &err, true), qPrintable(err));
    tb::RouteRule missingDir = suffixRule;
    missingDir.target = dir.filePath(QStringLiteral("nope"));
    QVERIFY(!tb::RouteRules::validateRule(missingDir, &err, true));

    // Placeholders + utilities.
    QCOMPARE(tb::RouteRules::expandPlaceholders(QStringLiteral("{{HOST}}|{{URL}}|{{RULE}}"),
                                                QStringLiteral("https://a.test/p?q=1"),
                                                QStringLiteral("r9"), false),
             QStringLiteral("a.test|https://a.test/p?q=1|r9"));
    QVERIFY(tb::RouteRules::expandPlaceholders(QStringLiteral("{{URL}}<x>"),
                                              QStringLiteral("https://a.test/?a=1&b=<2>"),
                                              QStringLiteral("r"), true)
                .contains(QStringLiteral("&amp;")));
    QCOMPARE(tb::RouteRules::stripQuery(QStringLiteral("https://a.test/p?q=1#f")),
             QStringLiteral("https://a.test/p"));

    // JSON round trip + save/load.
    tb::RouteRules saved;
    saved.setRules({hostRule, kw});
    const QString path = dir.filePath(QStringLiteral("routing.json"));
    QVERIFY2(saved.save(path, &err), qPrintable(err));
    tb::RouteRules loaded;
    QVERIFY2(loaded.load(path, &err), qPrintable(err));
    QCOMPARE(loaded.rules().size(), 2);
    QVERIFY(loaded.rules().at(1).match == tb::RouteMatchType::Keyword);
    QVERIFY(loaded.rules().at(1).scope == tb::RouteScope::Subresource);
}

void TestCore::routeHandlerActions()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString pagePath = dir.filePath(QStringLiteral("page.html"));
    {
        QFile f(pagePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("<h1>{{HOST}} {{RULE}} {{URL}}</h1>");
    }

    tb::RouteRules rules;
    rules.setEnabled(true);
    tb::RouteRule blocked;
    blocked.id = QStringLiteral("r-block");
    blocked.match = tb::RouteMatchType::Host;
    blocked.pattern = QStringLiteral("blocked.test");
    blocked.scope = tb::RouteScope::All;
    blocked.action = tb::RouteAction::Block;
    tb::RouteRule page;
    page.id = QStringLiteral("r-page");
    page.match = tb::RouteMatchType::Host;
    page.pattern = QStringLiteral("page.test");
    page.scope = tb::RouteScope::All;
    page.action = tb::RouteAction::LocalPage;
    page.target = pagePath;
    rules.setRules({blocked, page});

    tb::RouteHttpRequest req;
    req.url = QStringLiteral("https://blocked.test/x");
    req.document = true;
    tb::RouteResponse resp = tb::RouteHandler::handle(rules, req);
    QVERIFY(resp.handled);
    QVERIFY(!resp.redirect);
    QCOMPARE(resp.status, 200);
    QVERIFY(resp.contentType.contains(QStringLiteral("text/html")));
    QString body = QString::fromUtf8(resp.body);
    QVERIFY(body.contains(QStringLiteral("blocked.test")));
    QVERIFY(body.contains(QStringLiteral("r-block")));
    QVERIFY(body.contains(QStringLiteral("已被路由规则阻止")));
    QCOMPARE(resp.contentLength, qint64(resp.body.size()));

    // Subresource block: 403 with empty body.
    req.document = false;
    resp = tb::RouteHandler::handle(rules, req);
    QVERIFY(resp.handled);
    QCOMPARE(resp.status, 403);
    QVERIFY(resp.body.isEmpty());
    QCOMPARE(resp.contentLength, qint64(0));

    // localPage with placeholders.
    req = tb::RouteHttpRequest();
    req.url = QStringLiteral("https://page.test/any/page?x=1");
    resp = tb::RouteHandler::handle(rules, req);
    QVERIFY(resp.handled);
    QCOMPARE(resp.status, 200);
    body = QString::fromUtf8(resp.body);
    QVERIFY(body.contains(QStringLiteral("page.test")));
    QVERIFY(body.contains(QStringLiteral("r-page")));
    QVERIFY(body.contains(QStringLiteral("https://page.test/any/page?x=1")));

    // HEAD keeps Content-Length but sends no body.
    req.method = QStringLiteral("HEAD");
    resp = tb::RouteHandler::handle(rules, req);
    QVERIFY(resp.body.isEmpty());
    QVERIFY(resp.contentLength > 0);

    // No rules: pass through.
    tb::RouteRules empty;
    resp = tb::RouteHandler::handle(empty, req);
    QVERIFY(!resp.handled);
}

void TestCore::routeHandlerLocalSiteRange()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir root(dir.path());
    {
        QFile f(root.filePath(QStringLiteral("index.html")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("<html>root</html>");
    }
    {
        QFile f(root.filePath(QStringLiteral("app.js")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("console.log('hi');");
    }
    {
        QFile f(root.filePath(QStringLiteral("data.bin")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("0123456789");
    }
    QVERIFY(root.mkpath(QStringLiteral("sub")));
    {
        QFile f(root.filePath(QStringLiteral("sub/index.html")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("sub page");
    }

    tb::RouteRules rules;
    rules.setEnabled(true);
    tb::RouteRule r;
    r.id = QStringLiteral("r-site");
    r.match = tb::RouteMatchType::Host;
    r.pattern = QStringLiteral("site.test");
    r.scope = tb::RouteScope::All;
    r.action = tb::RouteAction::LocalSite;
    r.target = dir.path();
    r.fallback = QStringLiteral("index.html");
    rules.setRules({r});

    auto get = [&](const QString &url, const QString &range = QString(),
                   const QString &method = QStringLiteral("GET")) {
        tb::RouteHttpRequest req;
        req.url = url;
        req.rangeHeader = range;
        req.method = method;
        req.document = true;
        return tb::RouteHandler::handle(rules, req);
    };

    const qint64 indexSize = QFileInfo(root.filePath(QStringLiteral("index.html"))).size();
    tb::RouteResponse resp = get(QStringLiteral("https://site.test/"));
    QVERIFY(resp.handled);
    QCOMPARE(resp.status, 200);
    QVERIFY(resp.contentType.contains(QStringLiteral("text/html")));
    QCOMPARE(resp.fileLength, indexSize);
    QVERIFY(resp.filePath.endsWith(QStringLiteral("index.html")));

    // Extensionless route falls back to index.html.
    resp = get(QStringLiteral("https://site.test/some/route"));
    QCOMPARE(resp.status, 200);
    QVERIFY(resp.filePath.endsWith(QStringLiteral("index.html")));

    // Directory index.
    resp = get(QStringLiteral("https://site.test/sub/"));
    QCOMPARE(resp.status, 200);
    QVERIFY(resp.filePath.contains(QStringLiteral("sub")));
    QVERIFY(resp.filePath.endsWith(QStringLiteral("index.html")));

    // Script MIME.
    resp = get(QStringLiteral("https://site.test/app.js"));
    QVERIFY(resp.contentType.contains(QStringLiteral("javascript")));
    QVERIFY(resp.filePath.endsWith(QStringLiteral("app.js")));

    // Range 206.
    resp = get(QStringLiteral("https://site.test/data.bin"), QStringLiteral("bytes=2-5"));
    QCOMPARE(resp.status, 206);
    QCOMPARE(resp.body, QByteArray("2345"));
    QVERIFY(resp.extraHeaders.contains(QStringLiteral("Content-Range: bytes 2-5/10")));
    QCOMPARE(resp.contentLength, qint64(4));

    // Unsatisfiable range 416.
    resp = get(QStringLiteral("https://site.test/data.bin"), QStringLiteral("bytes=50-"));
    QCOMPARE(resp.status, 416);
    QVERIFY(resp.extraHeaders.contains(QStringLiteral("bytes */10")));

    // Traversal 403 (encoded ".." reaches us verbatim).
    resp = get(QStringLiteral("https://site.test/%2e%2e/secret.txt"));
    QCOMPARE(resp.status, 403);

    // Missing file 404.
    resp = get(QStringLiteral("https://site.test/nope.js"));
    QCOMPARE(resp.status, 404);

    // HEAD: headers only.
    resp = get(QStringLiteral("https://site.test/data.bin"), QString(),
               QStringLiteral("HEAD"));
    QCOMPARE(resp.status, 200);
    QVERIFY(resp.body.isEmpty());
    QCOMPARE(resp.contentLength, qint64(10));
}

void TestCore::proxySettingsArguments()
{
    tb::ProxySettings p;
    QCOMPARE(p.mode, QStringLiteral("system"));
    QVERIFY(p.browserArguments().isEmpty());

    p.mode = QStringLiteral("direct");
    QCOMPARE(p.browserArguments(), QStringList{QStringLiteral("--no-proxy-server")});
    QVERIFY(p.proxyForUrl(QUrl(QStringLiteral("https://example.com/"))).type()
            == QNetworkProxy::NoProxy);

    p.mode = QStringLiteral("custom");
    p.host = QStringLiteral("127.0.0.1");
    p.port = 7897;
    p.bypass = QStringLiteral("example.org");
    QString err;
    QVERIFY2(p.isValid(&err), qPrintable(err));
    const QStringList args = p.browserArguments();
    QCOMPARE(args.size(), 2);
    QVERIFY(args.at(0) == QStringLiteral("--proxy-server=http://127.0.0.1:7897"));
    QVERIFY(args.at(1).contains(QStringLiteral("example.org")));
    QVERIFY(args.at(1).contains(QStringLiteral("localhost")));
    QVERIFY(args.at(1).contains(QStringLiteral("127.0.0.1")));
    QVERIFY(p.bypassHost(QStringLiteral("sub.example.org")));
    QVERIFY(p.bypassHost(QStringLiteral("localhost")));
    QVERIFY(!p.bypassHost(QStringLiteral("other.test")));
    QVERIFY(p.proxyForUrl(QUrl(QStringLiteral("https://localhost/x"))).type()
            == QNetworkProxy::NoProxy);
    const QNetworkProxy proxied = p.proxyForUrl(QUrl(QStringLiteral("https://other.test/x")));
    QVERIFY(proxied.type() == QNetworkProxy::HttpProxy);
    QCOMPARE(proxied.hostName(), QStringLiteral("127.0.0.1"));
    QCOMPARE(proxied.port(), quint16(7897));

    p.port = 0;
    QVERIFY(!p.isValid(&err));
    p.port = 7897;
    p.host = QStringLiteral("http://x");
    QVERIFY(!p.isValid(&err));

    // QSettings load/save round trip.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        QSettings s(dir.filePath(QStringLiteral("config.ini")), QSettings::IniFormat);
        tb::ProxySettings out;
        out.mode = QStringLiteral("custom");
        out.host = QStringLiteral("10.0.0.1");
        out.port = 8080;
        out.bypass = QStringLiteral("localhost,a.test");
        out.save(s);
    }
    {
        QSettings s(dir.filePath(QStringLiteral("config.ini")), QSettings::IniFormat);
        const tb::ProxySettings in = tb::ProxySettings::load(s);
        QCOMPARE(in.mode, QStringLiteral("custom"));
        QCOMPARE(in.host, QStringLiteral("10.0.0.1"));
        QCOMPARE(in.port, 8080);
        QCOMPARE(in.bypass, QStringLiteral("localhost,a.test"));
    }
}

void TestCore::localStaticServerServes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString htmlPath = dir.filePath(QStringLiteral("hello.html"));
    {
        QFile f(htmlPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("<h1>local</h1>");
    }
    const QString binPath = dir.filePath(QStringLiteral("blob.bin"));
    {
        QFile f(binPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("0123456789");
    }

    LocalStaticServer server;
    QString err;
    QVERIFY2(server.start(&err), qPrintable(err));
    QVERIFY(server.isRunning());
    QVERIFY(server.port() > 0);
    QVERIFY(server.token().size() >= 16);

    QString abs;
    const QString url = server.urlForLocalPath(htmlPath, &abs);
    QVERIFY(url.startsWith(QStringLiteral("http://127.0.0.1:%1/t/%2/")
                               .arg(server.port())
                               .arg(server.token())));
    QVERIFY(abs.endsWith(QStringLiteral("hello.html")));
    QCOMPARE(server.localFilePathForUrl(url), QDir::fromNativeSeparators(abs));

    auto httpGet = [](const QString &fullUrl, const QByteArray &rangeHeader) {
        const QUrl u(fullUrl);
        QTcpSocket sock;
        sock.connectToHost(u.host(), quint16(u.port()));
        if (!sock.waitForConnected(2000))
            return qMakePair(QByteArray("CONNECT-FAIL"), QByteArray());
        QByteArray req = "GET " + u.path(QUrl::FullyEncoded).toLatin1() + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
        if (!rangeHeader.isEmpty())
            req += "Range: " + rangeHeader + "\r\n";
        req += "Connection: close\r\n\r\n";
        sock.write(req);
        QByteArray all;
        QElapsedTimer timer;
        timer.start();
        while (sock.state() != QAbstractSocket::UnconnectedState && timer.elapsed() < 3000) {
            QCoreApplication::processEvents();
            if (sock.bytesAvailable() > 0)
                all += sock.readAll();
            QTest::qWait(5);
        }
        all += sock.readAll();
        const int idx = all.indexOf("\r\n\r\n");
        if (idx < 0)
            return qMakePair(QByteArray("BAD-RESPONSE"), QByteArray());
        const QByteArray head = all.left(idx);
        return qMakePair(head.left(head.indexOf("\r\n")), all.mid(idx + 4));
    };

    auto res = httpGet(url, QByteArray());
    QVERIFY2(res.first.contains("200"), res.first.constData());
    QCOMPARE(res.second, QByteArray("<h1>local</h1>"));

    const QString binUrl = server.urlForLocalPath(binPath);
    res = httpGet(binUrl, QByteArray("bytes=2-5"));
    QVERIFY2(res.first.contains("206"), res.first.constData());
    QCOMPARE(res.second, QByteArray("2345"));

    // Wrong token -> 403.
    res = httpGet(QStringLiteral("http://127.0.0.1:%1/t/wrong/1/hello.html")
                      .arg(server.port()),
                  QByteArray());
    QVERIFY2(res.first.contains("403"), res.first.constData());

    // Traversal -> 403.
    res = httpGet(url.left(url.lastIndexOf(QLatin1Char('/')) + 1)
                      + QStringLiteral("%2e%2e%2fhello.html"),
                  QByteArray());
    QVERIFY2(res.first.contains("403"), res.first.constData());

    // Unknown file -> 404.
    res = httpGet(url.left(url.lastIndexOf(QLatin1Char('/')) + 1) + QStringLiteral("nope.html"),
                  QByteArray());
    QVERIFY2(res.first.contains("404"), res.first.constData());

    server.stop();
    QVERIFY(!server.isRunning());
}

void TestCore::downloadWindowsAndPieces()
{
    const qint64 W = 64 * 1024;
    const auto one = tb::downloadWindows(100, 4, W);
    QCOMPARE(one.size(), 1);
    QCOMPARE(one[0].first, qint64(0));
    QCOMPARE(one[0].second, qint64(100));
    const auto cuts = tb::downloadWindows(8 * W, 4, W);
    QCOMPARE(cuts.size(), 4);
    QCOMPARE(cuts[0].first, qint64(0));
    QCOMPARE(cuts[0].second, 2 * W);
    QCOMPARE(cuts[3].first, 6 * W);
    QCOMPARE(cuts[3].second, 8 * W);
    QVERIFY(tb::downloadWindows(8 * W, 16, W) == tb::downloadWindows(8 * W, 8, W));
    QCOMPARE(tb::downloadPieces(32 * 1024 * 1024, 16, 4 * 1024 * 1024).size(), 8);

    tb::DownloadProbeResult p;
    p.url = QUrl(QStringLiteral("http://x/blob.bin"));
    p.filename = QStringLiteral("blob.bin");
    p.size = 32 * 1024 * 1024;
    p.ranges = true;
    QCOMPARE(tb::plannedDownloadStreams(p, 4), 4);
    QCOMPARE(tb::plannedDownloadStreams(p, 1), 1);
    QCOMPARE(tb::plannedDownloadStreams(p, 16), 8);
    p.size = 8 * 1024 * 1024;
    QCOMPARE(tb::plannedDownloadStreams(p, 4), 2);
    p.ranges = false;
    QCOMPARE(tb::plannedDownloadStreams(p, 4), 1);
    p.ranges = true;
    p.size = -1;
    QCOMPARE(tb::plannedDownloadStreams(p, 4), 1);
}

void TestCore::downloadNames()
{
    QCOMPARE(tb::safeDownloadName(QStringLiteral("a<b>c:d\"e|f?g*h")), QStringLiteral("abcdefgh"));
    QCOMPARE(tb::safeDownloadName(QStringLiteral("a<b>c:d\"e/f\\g|h?i*j")), QStringLiteral("ghij"));
    QCOMPARE(tb::safeDownloadName(QStringLiteral("   ")), QString());
    QCOMPARE(tb::safeDownloadName(QStringLiteral("report.pdf")), QStringLiteral("report.pdf"));
    QCOMPARE(tb::filenameFromDisposition(
                 QStringLiteral("attachment; filename*=UTF-8''%E6%B5%8B%E8%AF%95.bin")),
             QStringLiteral("测试.bin"));
    QCOMPARE(tb::filenameFromHeaders(QByteArrayLiteral("attachment; filename=\"../../etc/passwd\""),
                                     QUrl(QStringLiteral("http://x/blob.bin"))),
             QStringLiteral("passwd"));
    QCOMPARE(tb::filenameFromHeaders(QByteArray(),
                                     QUrl(QStringLiteral("http://x/dir/a%20b.txt"))),
             QStringLiteral("a b.txt"));
    QCOMPARE(tb::normalizeSha256(QStringLiteral("sha256:ABC")), QStringLiteral("abc"));
}

void TestCore::downloadProbeHosts()
{
    const QByteArray payload(300000, 'x');
    auto runProbe = [](FakeHttpServer &srv, tb::DownloadProbeResult *out) {
        tb::DownloadProber prober;
        bool done = false;
        QObject::connect(&prober, &tb::DownloadProber::finished,
                         [&](const tb::DownloadProbeResult &r) {
                             *out = r;
                             done = true;
                         });
        prober.start(srv.url(), QNetworkProxy(QNetworkProxy::NoProxy));
        return waitUntil([&]() { return done; }, 10000);
    };

    FakeHttpServer cooperative(payload);
    QVERIFY(cooperative.start());
    tb::DownloadProbeResult r;
    QVERIFY(runProbe(cooperative, &r));
    QCOMPARE(r.size, qint64(payload.size()));
    QVERIFY(r.ranges);
    QCOMPARE(r.filename, QStringLiteral("blob.bin"));
    QVERIFY(r.ok);
    QCOMPARE(cooperative.requestsOf(QStringLiteral("HEAD")).size(), 1);
    QCOMPARE(cooperative.requestsOf(QStringLiteral("GET")).size(), 0);

    FakeHttpServer noRanges(payload);
    noRanges.ranges = false;
    QVERIFY(noRanges.start());
    QVERIFY(runProbe(noRanges, &r));
    QVERIFY(!r.ranges);
    QCOMPARE(r.size, qint64(payload.size()));
    QCOMPARE(noRanges.requestsOf(QStringLiteral("GET")),
             QStringList{QStringLiteral("bytes=0-0")});

    FakeHttpServer headBad(payload);
    headBad.headStatus = 405;
    QVERIFY(headBad.start());
    QVERIFY(runProbe(headBad, &r));
    QVERIFY(r.ranges);
    QCOMPARE(r.size, qint64(payload.size()));
}

void TestCore::spansAndLandingCommit()
{
    tb::Spans spans;
    spans.add(10, 20);
    spans.add(20, 30);
    spans.add(0, 5);
    QCOMPARE(spans.bytes(), qint64(25));
    QVERIFY(!spans.covers(0, 30));
    QVERIFY(spans.covers(10, 30));
    QCOMPARE(spans.endOfRun(0), qint64(5));
    QCOMPARE(spans.endOfRun(10), qint64(30));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dest = dir.filePath(QStringLiteral("hole.bin"));
    {
        tb::Landing land(dest, 64, QStringLiteral("t"), QStringLiteral("http://x/hole.bin"),
                         QString());
        land.start(true);
        QFile *f = land.openWriter(0);
        QVERIFY(f);
        f->write(QByteArray(32, 'a'));
        f->close();
        delete f;
        land.written(0, 32);
        f = land.openWriter(32);
        QVERIFY(f);
        f->write(QByteArray(32, 'b'));
        f->close();
        delete f;
        land.written(40, 64); // 32..40 was never reported, yet the file is the announced size
        QString fp;
        QString err;
        QVERIFY(!land.commit(&fp, &err));
        QVERIFY(!QFileInfo::exists(dest));
        land.discard();
        QVERIFY(!QFileInfo::exists(land.part()));
    }
    {
        const QString gone = dir.filePath(QStringLiteral("gone.bin"));
        tb::Landing doomed(gone, 4, QStringLiteral("t"), QStringLiteral("http://x/gone.bin"),
                           QString());
        doomed.start(true);
        QFile *f = doomed.openWriter(0);
        f->write("half");
        f->close();
        delete f;
        doomed.discard();
        QVERIFY(!QFileInfo::exists(doomed.part()));
    }
    {
        const QString kept = dir.filePath(QStringLiteral("kept.bin"));
        tb::Landing land(kept, 4, QStringLiteral("t"), QStringLiteral("http://x/kept.bin"),
                         QString());
        land.start(true);
        QFile *f = land.openWriter(0);
        f->write("full");
        f->close();
        delete f;
        land.written(0, 4);
        QString fp;
        QString err;
        QVERIFY2(land.commit(&fp, &err), qPrintable(err));
        QCOMPARE(fp, kept);
        QVERIFY(!QFileInfo::exists(land.part()));
    }
    {
        const QString taken = dir.filePath(QStringLiteral("report.pdf"));
        QFile t(taken);
        QVERIFY(t.open(QIODevice::WriteOnly));
        t.write("mine");
        t.close();
        for (int i = 2; i <= 3; ++i) {
            const QString fresh = tb::downloadFreeName(taken);
            QCOMPARE(QFileInfo(fresh).fileName(), QStringLiteral("report (%1).pdf").arg(i));
            QFile f(fresh);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.close();
        }
        const QString free = dir.filePath(QStringLiteral("free.pdf"));
        QCOMPARE(tb::downloadFreeName(free), free);
    }
}

void TestCore::landingRecordsAndLocks()
{
    QTemporaryDir base;
    QVERIFY(base.isValid());
    auto deadRun = [](const QString &destPath, int written, const QString &source, qint64 size,
                      const QString &tag, const QString &sha) {
        tb::Landing land(destPath, size, tag, source, sha);
        land.lock().take();
        land.start(true);
        QFile *f = land.openWriter(0);
        if (f) {
            f->write(QByteArray(written, 'a'));
            f->close();
            delete f;
        }
        land.written(0, written);
        land.persist(true);
        land.lock().release(false);
    };

    // A note from an earlier run lets a later one keep writing where the bytes are.
    {
        const QString dest = base.filePath(QStringLiteral("a/blob.bin"));
        deadRun(dest, 24, QStringLiteral("http://x/blob.bin"), 64, QStringLiteral("aaa"),
                QString());
        tb::Landing again(dest, 64, QStringLiteral("bbb"), QStringLiteral("http://x/blob.bin"),
                          QString());
        QVERIFY(again.adopt());
        QCOMPARE(again.spans().bytes(), qint64(24));
        QCOMPARE(again.spans().endOfRun(0), qint64(24));
        QCOMPARE(QFileInfo(again.part()).fileName(), QStringLiteral("blob.bin.aaa.part"));
    }
    // A note from another link is dropped with the part it names.
    {
        const QString dest = base.filePath(QStringLiteral("b/blob.bin"));
        deadRun(dest, 24, QStringLiteral("http://x/other.bin"), 64, QStringLiteral("aaa"),
                QString());
        tb::Landing stale(dest, 64, QStringLiteral("bbb"), QStringLiteral("http://x/blob.bin"),
                          QString());
        QVERIFY(!stale.adopt());
        QCOMPARE(stale.spans().bytes(), qint64(0));
        QVERIFY(!QFileInfo::exists(tb::downloadPartPath(dest, QStringLiteral("aaa"))));
        QVERIFY(!QFileInfo::exists(tb::downloadRecordPath(dest)));
    }
    // Length and digest mismatches are not believed; a matching digest is.
    {
        const QString dest = base.filePath(QStringLiteral("c/blob.bin"));
        deadRun(dest, 24, QStringLiteral("http://x/blob.bin"), 64, QStringLiteral("aaa"),
                QString());
        {
            tb::Landing otherLen(dest, 99, QStringLiteral("b"), QStringLiteral("http://x/blob.bin"),
                                 QString());
            QVERIFY(!otherLen.adopt());
            otherLen.lock().release(false);
        }
        deadRun(dest, 24, QStringLiteral("http://x/blob.bin"), 64, QStringLiteral("aaa"),
                QString(64, 'a'));
        {
            tb::Landing wrong(dest, 64, QStringLiteral("c"), QStringLiteral("http://x/blob.bin"),
                              QString(64, 'b'));
            QVERIFY(!wrong.adopt());
            wrong.lock().release(false);
        }
        deadRun(dest, 24, QStringLiteral("http://x/blob.bin"), 64, QStringLiteral("aaa"),
                QString(64, 'a'));
        {
            tb::Landing right(dest, 64, QStringLiteral("d"), QStringLiteral("http://x/blob.bin"),
                              QString(64, 'a'));
            QVERIFY(right.adopt());
            right.lock().release(false);
        }
    }
    // A note that reaches past the part is clipped to what is there.
    {
        const QString dest = base.filePath(QStringLiteral("d/blob.bin"));
        deadRun(dest, 24, QStringLiteral("http://x/blob.bin"), 64, QStringLiteral("aaa"),
                QString());
        {
            QFile f(tb::downloadPartPath(dest, QStringLiteral("aaa")));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QByteArray(16, 'a'));
            f.close();
        }
        tb::Landing again(dest, 64, QStringLiteral("bbb"), QStringLiteral("http://x/blob.bin"),
                          QString());
        QVERIFY(again.adopt());
        QCOMPARE(again.spans().bytes(), qint64(16));
    }
    // A second live run may not touch the first one's part.
    {
        const QString dest = base.filePath(QStringLiteral("e/blob.bin"));
        deadRun(dest, 24, QStringLiteral("http://x/blob.bin"), 64, QStringLiteral("aaa"),
                QString());
        tb::PartLock held(dest);
        QVERIFY(held.take());
        {
            tb::Landing other(dest, 64, QStringLiteral("bbb"),
                              QStringLiteral("http://x/blob.bin"), QString());
            QVERIFY(!other.adopt());
            QVERIFY(QFileInfo::exists(tb::downloadPartPath(dest, QStringLiteral("aaa"))));
            QVERIFY(QFileInfo::exists(tb::downloadRecordPath(dest)));
        }
        held.release(false);
    }
    // Fresh (resumable=false) throws away what an earlier run left.
    {
        const QString dest = base.filePath(QStringLiteral("f/blob.bin"));
        deadRun(dest, 24, QStringLiteral("http://x/blob.bin"), 64, QStringLiteral("aaa"),
                QString());
        tb::Landing fresh(dest, 64, QStringLiteral("bbb"), QStringLiteral("http://x/blob.bin"),
                          QString(), false);
        QVERIFY(!fresh.adopt());
        QVERIFY(!QFileInfo::exists(tb::downloadPartPath(dest, QStringLiteral("aaa"))));
        QVERIFY(!QFileInfo::exists(tb::downloadRecordPath(dest)));
    }
    // The note and the claim go when the download lands.
    {
        const QString dest = base.filePath(QStringLiteral("g/blob.bin"));
        tb::Landing land(dest, 4, QStringLiteral("t"), QStringLiteral("http://x/blob.bin"),
                         QString());
        QVERIFY(!land.adopt());
        land.start(true);
        QFile *f = land.openWriter(0);
        f->write("full");
        f->close();
        delete f;
        land.written(0, 4);
        land.persist(true);
        QVERIFY(QFileInfo::exists(tb::downloadRecordPath(dest)));
        QVERIFY(QFileInfo::exists(tb::downloadLockPath(dest)));
        QString fp;
        QString err;
        QVERIFY2(land.commit(&fp, &err), qPrintable(err));
        QCOMPARE(fp, dest);
        QVERIFY(!QFileInfo::exists(tb::downloadRecordPath(dest)));
        QVERIFY(!QFileInfo::exists(tb::downloadLockPath(dest)));
    }
}

void TestCore::downloadDroppedPieceResumesFromFrontier()
{
    const qint64 W = 64 * 1024;
    const QByteArray payload = patternPayload(512 * 1024);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeHttpServer server(payload);
    server.dropRanges.insert(2 * W);
    QVERIFY(server.start());

    tb::SegmentedDownload dl;
    tb::DownloadOptions o;
    o.url = server.url();
    o.destDir = dir.path();
    o.streams = 4;
    o.minWindowBytes = W;
    o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    dl.setOptions(o);
    bool done = false, ok = false;
    QString path, err;
    int code = -1;
    QObject::connect(&dl, &tb::SegmentedDownload::finished,
                     [&](bool o2, const QString &p, const QString &e, int c) {
                         done = true;
                         ok = o2;
                         path = p;
                         err = e;
                         code = c;
                     });
    dl.start();
    QVERIFY2(waitUntil([&]() { return done; }, 15000), qPrintable(err));
    QVERIFY2(ok, qPrintable(err));
    QCOMPARE(code, 0);
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), payload);
    QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("blob.bin.part"))));
    QVERIFY(!QFileInfo::exists(tb::downloadRecordPath(path)));
    const QList<qint64> starts = server.rangeStarts();
    QVERIFY(starts.contains(2 * W));
    QVERIFY(starts.contains(2 * W + W / 2)); // the retry asked from where the disk got to
}

void TestCore::downloadServerIgnoresRangeUsedAsSingleStream()
{
    const qint64 W = 64 * 1024;
    const QByteArray payload = patternPayload(int(64 * W)); // 4 MiB
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeHttpServer server(payload);
    server.ranges = false;
    QVERIFY(server.start());

    tb::SegmentedDownload dl;
    tb::DownloadOptions o;
    o.url = server.url();
    o.destDir = dir.path();
    o.streams = 4;
    o.minWindowBytes = W;
    o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    o.probeFirst = false;
    o.probeResult.url = server.url();
    o.probeResult.size = payload.size();
    o.probeResult.ranges = true; // stale: as a cooperative host looks
    o.probeResult.filename = QStringLiteral("blob.bin");
    o.probeResult.ok = true;
    o.probeResult.status = 200;
    dl.setOptions(o);
    bool done = false, ok = false;
    QString path, err;
    QObject::connect(&dl, &tb::SegmentedDownload::finished,
                     [&](bool o2, const QString &p, const QString &e, int) {
                         done = true;
                         ok = o2;
                         path = p;
                         err = e;
                     });
    dl.start();
    QVERIFY2(waitUntil([&]() { return done; }, 15000), qPrintable(err));
    QVERIFY2(ok, qPrintable(err));
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), payload);
    // The check request itself became the whole-file answer: asked once, from zero.
    QCOMPARE(server.rangeStarts(), QList<qint64>{0});
}

void TestCore::downloadPauseResumeAndCancel()
{
    const QByteArray payload = patternPayload(2 * 1024 * 1024);
    const qint64 W = 64 * 1024;
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeHttpServer server(payload);
        server.flowChunk = 8192;
        server.flowDelayMs = 4;
        QVERIFY(server.start());
        tb::SegmentedDownload dl;
        tb::DownloadOptions o;
        o.url = server.url();
        o.destDir = dir.path();
        o.streams = 2;
        o.minWindowBytes = W;
        o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
        dl.setOptions(o);
        qint64 lastSeen = 0;
        bool stopped = false, canceled = true;
        QObject::connect(&dl, &tb::SegmentedDownload::progress,
                         [&](qint64 d, qint64, int, qint64) { lastSeen = d; });
        QObject::connect(&dl, &tb::SegmentedDownload::stopped, [&](bool c) {
            stopped = true;
            canceled = c;
        });
        dl.start();
        QVERIFY(waitUntil([&]() { return lastSeen >= 200 * 1024; }, 15000));
        dl.pause();
        QVERIFY(waitUntil([&]() { return stopped; }, 15000));
        QVERIFY(!canceled);
        const QString target = QDir(dir.path()).filePath(QStringLiteral("blob.bin"));
        QVERIFY(!QFileInfo::exists(target));
        QVERIFY(!QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files)
                     .isEmpty());

        server.flowChunk = 0;
        server.flowDelayMs = 0;
        const int before = server.rangeStarts().size();
        bool done = false, ok = false;
        QString path, err;
        QObject::connect(&dl, &tb::SegmentedDownload::finished,
                         [&](bool o2, const QString &p, const QString &e, int) {
                             done = true;
                             ok = o2;
                             path = p;
                             err = e;
                         });
        dl.resume();
        QVERIFY2(waitUntil([&]() { return done; }, 15000), qPrintable(err));
        QVERIFY2(ok, qPrintable(err));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), payload);
        const QList<qint64> after = server.rangeStarts().mid(before);
        QVERIFY(!after.isEmpty());
        QVERIFY(!after.contains(0)); // the resumed download did not ask for byte zero again
        QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files)
                    .isEmpty());
    }
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeHttpServer server(payload);
        server.flowChunk = 8192;
        server.flowDelayMs = 4;
        QVERIFY(server.start());
        tb::SegmentedDownload dl;
        tb::DownloadOptions o;
        o.url = server.url();
        o.destDir = dir.path();
        o.streams = 2;
        o.minWindowBytes = W;
        o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
        dl.setOptions(o);
        qint64 lastSeen = 0;
        bool stopped = false, canceled = false;
        QObject::connect(&dl, &tb::SegmentedDownload::progress,
                         [&](qint64 d, qint64, int, qint64) { lastSeen = d; });
        QObject::connect(&dl, &tb::SegmentedDownload::stopped, [&](bool c) {
            stopped = true;
            canceled = c;
        });
        dl.start();
        QVERIFY(waitUntil([&]() { return lastSeen >= 100 * 1024; }, 15000));
        dl.pause();
        QVERIFY(waitUntil([&]() { return stopped; }, 15000));
        QVERIFY(!canceled);
        stopped = false;
        dl.cancel();
        QVERIFY(waitUntil([&]() { return stopped; }, 15000));
        QVERIFY(canceled);
        QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("blob.bin"))));
        QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files)
                    .isEmpty());
        QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("blob.bin.part.json"))));
    }
}

void TestCore::downloadDeadProcessResume()
{
    const QByteArray payload = patternPayload(2 * 1024 * 1024);
    const qint64 W = 64 * 1024;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dest = QDir(dir.path()).filePath(QStringLiteral("blob.bin"));
    FakeHttpServer server(payload);
    server.flowChunk = 8192;
    server.flowDelayMs = 4;
    QVERIFY(server.start());
    {
        tb::SegmentedDownload first;
        tb::DownloadOptions o;
        o.url = server.url();
        o.destDir = dir.path();
        o.streams = 1;
        o.minWindowBytes = W;
        o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
        first.setOptions(o);
        qint64 lastSeen = 0;
        bool stopped = false;
        QObject::connect(&first, &tb::SegmentedDownload::progress,
                         [&](qint64 d, qint64, int, qint64) { lastSeen = d; });
        QObject::connect(&first, &tb::SegmentedDownload::stopped,
                         [&](bool) { stopped = true; });
        first.start();
        QVERIFY(waitUntil([&]() { return lastSeen >= 300 * 1024; }, 15000));
        first.pause();
        QVERIFY(waitUntil([&]() { return stopped; }, 15000));
    } // task destroyed = process died: the lock is released, part + note remain
    QVERIFY(QFileInfo::exists(tb::downloadRecordPath(dest)));
    bool noteOk = false;
    const tb::PartRecord note = tb::PartRecord::read(dest, &noteOk);
    QVERIFY(noteOk);
    qint64 frontier = 0;
    for (const auto &sp : note.spans) {
        if (sp.first > frontier)
            break;
        frontier = qMax(frontier, sp.second);
    }
    QVERIFY(frontier > 0);

    server.flowChunk = 0;
    server.flowDelayMs = 0;
    const int beforeGets = server.requestsOf(QStringLiteral("GET")).size();
    tb::SegmentedDownload second;
    tb::DownloadOptions o2;
    o2.url = server.url();
    o2.destDir = dir.path();
    o2.streams = 1;
    o2.minWindowBytes = W;
    o2.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    second.setOptions(o2);
    bool done = false, ok = false;
    QString path, err;
    qint64 resumed = 0;
    QObject::connect(&second, &tb::SegmentedDownload::resumed,
                     [&](qint64 b) { resumed = b; });
    QObject::connect(&second, &tb::SegmentedDownload::finished,
                     [&](bool o3, const QString &p, const QString &e, int) {
                         done = true;
                         ok = o3;
                         path = p;
                         err = e;
                     });
    second.start();
    QVERIFY2(waitUntil([&]() { return done; }, 20000), qPrintable(err));
    QVERIFY2(ok, qPrintable(err));
    QVERIFY(resumed > 0);
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), payload);
    const QList<qint64> after = server.rangeStarts().mid(beforeGets);
    QVERIFY(!after.isEmpty());
    QCOMPARE(after.first(), frontier); // asked from the note's frontier, not zero
    QVERIFY(!after.contains(0));
    qint64 fetched = 0;
    const QStringList gets = server.requestsOf(QStringLiteral("GET")).mid(beforeGets);
    for (const QString &h : gets) {
        if (!h.startsWith(QLatin1String("bytes=")))
            continue;
        const QString spec = h.mid(6);
        const qint64 a = spec.section(QLatin1Char('-'), 0, 0).toLongLong();
        const qint64 b = spec.section(QLatin1Char('-'), 1, 1).toLongLong();
        fetched += b - a + 1;
    }
    QVERIFY(fetched < payload.size());
    QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files).isEmpty());
}

void TestCore::downloadStallRetiresAndHealthyGrows()
{
    const qint64 W = 64 * 1024;
    {
        const QByteArray payload = patternPayload(2 * 1024 * 1024);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeHttpServer server(payload);
        server.dropRanges = {128 * 1024, 384 * 1024, 640 * 1024};
        server.flowChunk = 32768;
        server.flowDelayMs = 5;
        QVERIFY(server.start());
        tb::SegmentedDownload dl;
        tb::DownloadOptions o;
        o.url = server.url();
        o.destDir = dir.path();
        o.streams = 4;
        o.minWindowBytes = W;
        o.adaptIntervalMs = 50;
        o.adaptSettleMs = 100;
        o.pollMs = 10;
        o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
        dl.setOptions(o);
        bool done = false, ok = false;
        QString path, err;
        QObject::connect(&dl, &tb::SegmentedDownload::finished,
                         [&](bool o2, const QString &p, const QString &e, int) {
                             done = true;
                             ok = o2;
                             path = p;
                             err = e;
                         });
        dl.start();
        QVERIFY2(waitUntil([&]() { return done; }, 20000), qPrintable(err));
        QVERIFY2(ok, qPrintable(err));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), payload);
        QVERIFY(dl.stats().stalls > 0);
        QVERIFY(dl.stats().retirements >= 1);
        QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files)
                    .isEmpty());
    }
    {
        const QByteArray payload = patternPayload(8 * 1024 * 1024);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeHttpServer server(payload);
        server.flowChunk = 65536;
        server.flowDelayMs = 20;
        QVERIFY(server.start());
        tb::SegmentedDownload dl;
        tb::DownloadOptions o;
        o.url = server.url();
        o.destDir = dir.path();
        o.streams = 4;
        o.minWindowBytes = W;
        o.adaptIntervalMs = 50;
        o.adaptSettleMs = 100;
        o.pollMs = 10;
        o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
        dl.setOptions(o);
        bool done = false, ok = false;
        QString path, err;
        QObject::connect(&dl, &tb::SegmentedDownload::finished,
                         [&](bool o2, const QString &p, const QString &e, int) {
                             done = true;
                             ok = o2;
                             path = p;
                             err = e;
                         });
        dl.start();
        QVERIFY2(waitUntil([&]() { return done; }, 30000), qPrintable(err));
        QVERIFY2(ok, qPrintable(err));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), payload);
        QVERIFY(dl.stats().additions >= 1);
        QVERIFY(dl.stats().peakStreams > 2);
        QCOMPARE(dl.stats().retirements, 0);
    }
}

void TestCore::downloadPauseBeforeStart()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeHttpServer server(QByteArray(2 * 64 * 1024, 'q'));
    QVERIFY(server.start());
    tb::SegmentedDownload dl;
    tb::DownloadOptions o;
    o.url = server.url();
    o.destDir = dir.path();
    o.streams = 1;
    o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    dl.setOptions(o);
    bool stopped = false;
    QObject::connect(&dl, &tb::SegmentedDownload::stopped, [&](bool) { stopped = true; });
    dl.pause();
    dl.start();
    QVERIFY(stopped);
    QVERIFY(dl.isPaused());
    QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("blob.bin"))));
    QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files).isEmpty());
    QCOMPARE(server.requestsOf(QStringLiteral("GET")).size(), 0);
    QCOMPARE(server.requestsOf(QStringLiteral("HEAD")).size(), 0);
}

void TestCore::downloadRefusedRangeReprobe()
{
    const qint64 W = 64 * 1024;
    const QByteArray payload = patternPayload(int(64 * W));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeHttpServer server(payload);
    server.refuseRanges = true;
    QVERIFY(server.start());
    tb::SegmentedDownload dl;
    tb::DownloadOptions o;
    o.url = server.url();
    o.destDir = dir.path();
    o.streams = 4;
    o.minWindowBytes = W;
    o.retryWaitMs = 20;
    o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    dl.setOptions(o);
    bool done = false, ok = true;
    QString path, err;
    int code = 0;
    QObject::connect(&dl, &tb::SegmentedDownload::finished,
                     [&](bool o2, const QString &p, const QString &e, int c) {
                         done = true;
                         ok = o2;
                         path = p;
                         err = e;
                         code = c;
                     });
    dl.start();
    QVERIFY2(waitUntil([&]() { return done; }, 15000), qPrintable(err));
    QVERIFY(!ok);
    QCOMPARE(code, 1);
    QCOMPARE(server.requestsOf(QStringLiteral("HEAD")).size(), 2); // probe, then one re-probe
    QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("blob.bin"))));
    QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files).isEmpty());
}

void TestCore::downloadShaMismatchExitCode2()
{
    const QByteArray payload = patternPayload(1024 * 1024);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeHttpServer server(payload);
    QVERIFY(server.start());
    tb::SegmentedDownload dl;
    tb::DownloadOptions o;
    o.url = server.url();
    o.destDir = dir.path();
    o.streams = 2;
    o.minWindowBytes = 64 * 1024;
    o.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    o.expectedSha256 = QString(64, '0');
    dl.setOptions(o);
    bool done = false, ok = true;
    QString path, err;
    int code = 0;
    QObject::connect(&dl, &tb::SegmentedDownload::finished,
                     [&](bool o2, const QString &p, const QString &e, int c) {
                         done = true;
                         ok = o2;
                         path = p;
                         err = e;
                         code = c;
                     });
    dl.start();
    QVERIFY2(waitUntil([&]() { return done; }, 15000), qPrintable(err));
    QVERIFY(!ok);
    QCOMPARE(code, 2);
    QVERIFY(QFileInfo::exists(path)); // the file is kept; the verdict is the exit code
    QCOMPARE(path, QDir(dir.path()).filePath(QStringLiteral("blob.bin")));
    QVERIFY(dl.sha256Hex() != QString(64, '0'));
    bool sawFailed = false;
    const QJsonArray events = dl.events();
    for (const QJsonValue &v : events) {
        const QJsonObject ev = v.toObject();
        if (ev.value(QStringLiteral("kind")).toString() == QLatin1String("failed")
            && ev.value(QStringLiteral("error")).toString() == QLatin1String("sha256 mismatch"))
            sawFailed = true;
    }
    QVERIFY(sawFailed);
}

void TestCore::downloadProxyErrorNoDirect()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    tb::SegmentedDownload dl;
    tb::DownloadOptions o;
    o.url = QUrl(QStringLiteral("http://probe.invalid/blob.bin"));
    o.destDir = dir.path();
    o.streams = 2;
    o.proxy = QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), 9);
    dl.setOptions(o);
    bool done = false, ok = true;
    QString path, err;
    int code = 0;
    QObject::connect(&dl, &tb::SegmentedDownload::finished,
                     [&](bool o2, const QString &p, const QString &e, int c) {
                         done = true;
                         ok = o2;
                         path = p;
                         err = e;
                         code = c;
                     });
    dl.start();
    QVERIFY2(waitUntil([&]() { return done; }, 15000), qPrintable(err));
    QVERIFY(!ok);
    QCOMPARE(code, 1);
    QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("blob.bin"))));
    QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files).isEmpty());
}

void TestCore::downloadManagerQueueAndStates()
{
    const QByteArray payload = patternPayload(2 * 1024 * 1024);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeHttpServer server(payload);
    server.flowChunk = 16384;
    server.flowDelayMs = 4;
    QVERIFY(server.start());
    tb::DownloadManager manager;
    manager.setConcurrency(1);
    QVector<QJsonObject> events;
    QObject::connect(&manager, &tb::DownloadManager::taskEvent,
                     [&](const QJsonObject &ev) { events.append(ev); });
    auto req = [&](const QString &name) {
        tb::DownloadRequest r;
        r.key = QDir(dir.path()).filePath(name);
        r.url = server.url();
        r.targetPath = r.key;
        r.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
        return r;
    };
    auto hasDone = [&](const QString &key) {
        for (const QJsonObject &e : events) {
            if (e.value(QStringLiteral("kind")).toString() == QLatin1String("done")
                && e.value(QStringLiteral("key")).toString() == key)
                return true;
        }
        return false;
    };
    const tb::DownloadRequest ra = req(QStringLiteral("a.bin"));
    const tb::DownloadRequest rb = req(QStringLiteral("b.bin"));
    manager.enqueue(ra, 2);
    manager.enqueue(rb, 2);
    QVERIFY(waitUntil([&]() { return hasDone(ra.key) && hasDone(rb.key); }, 30000));
    int idxDoneA = -1;
    int idxActiveB = -1;
    for (int i = 0; i < events.size(); ++i) {
        const QJsonObject &e = events.at(i);
        if (e.value(QStringLiteral("kind")).toString() == QLatin1String("done")
            && e.value(QStringLiteral("key")).toString() == ra.key)
            idxDoneA = i;
        if (idxActiveB < 0
            && e.value(QStringLiteral("kind")).toString() == QLatin1String("download-progress")
            && e.value(QStringLiteral("key")).toString() == rb.key
            && e.value(QStringLiteral("state")).toString() == QLatin1String("active"))
            idxActiveB = i;
    }
    QVERIFY(idxDoneA >= 0);
    QVERIFY(idxActiveB > idxDoneA); // concurrency 1: b waits for a
    QVERIFY(QFileInfo::exists(ra.key) && QFileInfo::exists(rb.key));

    const tb::DownloadRequest rc = req(QStringLiteral("c.bin"));
    manager.enqueue(rc, 2);
    QVERIFY(waitUntil([&]() {
        for (const QJsonObject &e : events) {
            if (e.value(QStringLiteral("kind")).toString() == QLatin1String("download-progress")
                && e.value(QStringLiteral("key")).toString() == rc.key
                && e.value(QStringLiteral("state")).toString() == QLatin1String("active")
                && e.value(QStringLiteral("received")).toDouble() >= 100 * 1024)
                return true;
        }
        return false;
    }, 15000));
    manager.pause(rc.key);
    QVERIFY(waitUntil([&]() { return manager.stateOf(rc.key) == QLatin1String("paused"); }, 15000));
    QVERIFY(!QFileInfo::exists(rc.key));
    manager.resume(rc.key);
    QVERIFY(waitUntil([&]() { return hasDone(rc.key); }, 30000));
    QFile fc(rc.key);
    QVERIFY(fc.open(QIODevice::ReadOnly));
    QCOMPARE(fc.readAll(), payload);

    const tb::DownloadRequest rd = req(QStringLiteral("d.bin"));
    manager.enqueue(rd, 2);
    QVERIFY(waitUntil([&]() {
        for (const QJsonObject &e : events) {
            if (e.value(QStringLiteral("kind")).toString() == QLatin1String("download-progress")
                && e.value(QStringLiteral("key")).toString() == rd.key
                && e.value(QStringLiteral("state")).toString() == QLatin1String("active"))
                return true;
        }
        return false;
    }, 15000));
    manager.cancel(rd.key);
    QVERIFY(waitUntil([&]() { return manager.stateOf(rd.key) == QLatin1String("canceled"); }, 15000));
    QVERIFY(!QFileInfo::exists(rd.key));
    QVERIFY(QDir(dir.path()).entryList(QStringList{QStringLiteral("*.part")}, QDir::Files).isEmpty());

    // Queue ordering: waiting jobs can be moved or pinned, and the pinned job
    // becomes the next one pumped when the active slot frees up.
    {
        tb::DownloadManager qm;
        qm.setConcurrency(1);
        FakeHttpServer qs(payload);
        qs.flowChunk = 16384;
        qs.flowDelayMs = 4;
        QVERIFY(qs.start());
        QVector<QJsonObject> qevents;
        QObject::connect(&qm, &tb::DownloadManager::taskEvent,
                         [&](const QJsonObject &ev) { qevents.append(ev); });
        auto qreq = [&](const QString &name) {
            tb::DownloadRequest r;
            r.key = QDir(dir.path()).filePath(name);
            r.url = qs.url();
            r.targetPath = r.key;
            r.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
            return r;
        };
        const tb::DownloadRequest qa = qreq(QStringLiteral("q1.bin"));
        const tb::DownloadRequest qb = qreq(QStringLiteral("q2.bin"));
        const tb::DownloadRequest qc = qreq(QStringLiteral("q3.bin"));
        qm.enqueue(qa, 2);
        qm.enqueue(qb, 2);
        qm.enqueue(qc, 2);
        QCOMPARE(qm.queuedKeys(), QVector<QString>({qb.key, qc.key}));
        QVERIFY(qm.moveQueued(qc.key, -1));
        QCOMPARE(qm.queuedKeys(), QVector<QString>({qc.key, qb.key}));
        QVERIFY(!qm.moveQueued(qc.key, -1)); // already first -> rejected
        QVERIFY(qm.moveQueued(qc.key, 1));
        QCOMPARE(qm.queuedKeys(), QVector<QString>({qb.key, qc.key}));
        QVERIFY(qm.pinQueued(qc.key));
        QCOMPARE(qm.queuedKeys(), QVector<QString>({qc.key, qb.key}));
        QVERIFY(!qm.pinQueued(qc.key));
        QVERIFY(waitUntil([&]() {
            bool doneB = false, doneC = false;
            for (const QJsonObject &e : qevents) {
                if (e.value(QStringLiteral("kind")).toString() != QLatin1String("done"))
                    continue;
                if (e.value(QStringLiteral("key")).toString() == qb.key)
                    doneB = true;
                if (e.value(QStringLiteral("key")).toString() == qc.key)
                    doneC = true;
            }
            return doneB && doneC;
        }, 30000));
        int firstActiveC = -1;
        int firstActiveB = -1;
        for (int i = 0; i < qevents.size(); ++i) {
            const QJsonObject &e = qevents.at(i);
            if (e.value(QStringLiteral("kind")).toString() != QLatin1String("download-progress")
                || e.value(QStringLiteral("state")).toString() != QLatin1String("active"))
                continue;
            const QString key = e.value(QStringLiteral("key")).toString();
            if (key == qc.key && firstActiveC < 0)
                firstActiveC = i;
            if (key == qb.key && firstActiveB < 0)
                firstActiveB = i;
        }
        QVERIFY(firstActiveC >= 0 && firstActiveB >= 0);
        QVERIFY2(firstActiveC < firstActiveB, "pinned job must start before the other queued job");
    }
}

void TestCore::storeDownloadRecords()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QString err;
    QVERIFY2(store.open(dir.filePath(QStringLiteral("browser.db")), &err), qPrintable(err));
    store.recordDownload(QStringLiteral("http://x/a.bin"), QStringLiteral("C:/out/a.bin"), 1000,
                         300, QStringLiteral("active"), QStringLiteral("segmented"));
    store.recordDownload(QStringLiteral("http://x/a.bin"), QStringLiteral("C:/out/a.bin"), 1000,
                         500, QStringLiteral("paused"), QStringLiteral("segmented"));
    store.recordDownload(QStringLiteral("http://x/a.bin"), QStringLiteral("C:/out/a.bin"), 1000,
                         1000, QStringLiteral("done"), QStringLiteral("segmented"), QString(),
                         12345);
    store.recordDownload(QStringLiteral("http://x/b.bin"), QStringLiteral("C:/out/b.bin"), 2000,
                         100, QStringLiteral("active"), QStringLiteral("segmented"));
    auto rows = store.downloads();
    QCOMPARE(rows.size(), 2);
    bool foundA = false;
    for (const QVariantMap &r : rows) {
        if (r.value(QStringLiteral("targetPath")).toString() == QLatin1String("C:/out/a.bin")) {
            foundA = true;
            QCOMPARE(r.value(QStringLiteral("state")).toString(), QStringLiteral("done"));
            QCOMPARE(r.value(QStringLiteral("received")).toLongLong(), qint64(1000));
            QCOMPARE(r.value(QStringLiteral("finishedAt")).toLongLong(), qint64(12345));
        }
    }
    QVERIFY(foundA);
    store.markUnfinishedDownloadsPaused();
    rows = store.downloads();
    for (const QVariantMap &r : rows) {
        if (r.value(QStringLiteral("targetPath")).toString() == QLatin1String("C:/out/b.bin"))
            QCOMPARE(r.value(QStringLiteral("state")).toString(), QStringLiteral("paused"));
    }
    store.clearDownloads();
    rows = store.downloads();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows[0].value(QStringLiteral("targetPath")).toString(), QStringLiteral("C:/out/b.bin"));
    store.close();
}

void TestCore::storesFavicons()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QString err;
    QVERIFY2(store.open(dir.filePath(QStringLiteral("browser.db")), &err), qPrintable(err));
    const QString png = QStringLiteral("data:image/png;base64,AAAA");
    store.setFavicon(QStringLiteral("Example.COM"), png);
    store.setFavicon(QStringLiteral("example.com"), QStringLiteral("data:image/png;base64,BBBB"));
    store.setFavicon(QStringLiteral("big.test"), QStringLiteral("data:image/png;base64,")
                                                     + QString(70 * 1024, QLatin1Char('A')));
    store.setFavicon(QString(), png);
    const QHash<QString, QString> all = store.favicons(10);
    QCOMPARE(all.size(), 1);
    QCOMPARE(all.value(QStringLiteral("example.com")),
             QStringLiteral("data:image/png;base64,BBBB"));
    store.clearFavicons();
    QVERIFY(store.favicons(10).isEmpty());
    store.close();
}

void TestCore::defaultBrowserRegistrationAndProbe()
{
    FakeAssocRegistry reg;
    // Existing user choice for https must never be touched by cleanup.
    reg.writeString(QStringLiteral("Software\\Microsoft\\Windows\\Shell\\Associations\\"
                                   "UrlAssociations\\https\\UserChoice"),
                    QStringLiteral("ProgId"), QStringLiteral("MSEdgeHTM"));
    tb::DefaultBrowser db(&reg);
    const QString exe = QStringLiteral("C:\\Apps\\Breezer\\Breezer.exe");
    tb::DefaultBrowserProbe before = db.probe(exe, false);
    QVERIFY(!before.urlProgIdExists);
    QVERIFY(!before.isDefault());
    QCOMPARE(before.defaultHttpsProgId, QStringLiteral("MSEdgeHTM"));

    QString err;
    QVERIFY2(db.registerCapabilities(exe, false, &err), qPrintable(err));
    tb::DefaultBrowserProbe after = db.probe(exe, false);
    QVERIFY(after.urlProgIdExists);
    QVERIFY(after.urlCommandMatches);
    QCOMPARE(after.urlCommand,
             QStringLiteral("\"C:\\Apps\\Breezer\\Breezer.exe\" --open-url \"%1\""));
    QVERIFY(after.htmlProgIdExists);
    QVERIFY(after.htmlCommandMatches);
    QVERIFY(after.pdfProgIdExists);
    QVERIFY(after.pdfCommandMatches);
    QCOMPARE(after.pdfCommand,
             QStringLiteral("\"C:\\Apps\\Breezer\\Breezer.exe\" --open \"%1\""));
    QVERIFY(after.capabilitiesExists);
    QVERIFY(after.pdfAssociationDeclared);
    QVERIFY(after.registeredAppExists);
    QVERIFY(!after.htmlAssociationDeclared);
    QVERIFY(!after.isDefault());
    QVERIFY(!after.pdfDefault);

    // Capabilities declare both protocols.
    QString assoc;
    QVERIFY(reg.readString(QStringLiteral("Software\\Breezer\\Capabilities\\URLAssociations"),
                           QStringLiteral("https"), &assoc));
    QCOMPARE(assoc, QStringLiteral("Breezer.URL"));

    // Optional .html takeover declaration toggles on and off.
    QVERIFY(db.setTakeoverHtml(true, exe, &err));
    after = db.probe(exe, true);
    QVERIFY(after.htmlAssociationDeclared);
    QVERIFY(reg.readString(QStringLiteral("Software\\Classes\\.html\\OpenWithProgids"),
                           QStringLiteral("Breezer.html"), &assoc));
    QVERIFY(db.setTakeoverHtml(false, exe, &err));
    QVERIFY(!db.probe(exe, false).htmlAssociationDeclared);

    // PDF default status comes from UserChoiceLatest (when present) or legacy
    // UserChoice; the handler declaration itself never changes the default.
    reg.writeString(QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\"
                                   "FileExts\\.pdf\\UserChoiceLatest\\ProgId"),
                    QStringLiteral("ProgId"), QStringLiteral("MSEdgePDF"));
    QVERIFY(!db.probe(exe, false).pdfDefault);
    QCOMPARE(db.probe(exe, false).pdfDefaultProgId, QStringLiteral("MSEdgePDF"));
    reg.writeString(QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\"
                                   "FileExts\\.pdf\\UserChoiceLatest\\ProgId"),
                    QStringLiteral("ProgId"), QStringLiteral("Breezer.pdf"));
    QVERIFY(db.probe(exe, false).pdfDefault);
    reg.deleteTree(QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\"
                                  "FileExts\\.pdf"));

    // Simulate the user choosing Breezer as default.
    reg.writeString(QStringLiteral("Software\\Microsoft\\Windows\\Shell\\Associations\\"
                                   "UrlAssociations\\http\\UserChoice"),
                    QStringLiteral("ProgId"), QStringLiteral("Breezer.URL"));
    reg.writeString(QStringLiteral("Software\\Microsoft\\Windows\\Shell\\Associations\\"
                                   "UrlAssociations\\https\\UserChoice"),
                    QStringLiteral("ProgId"), QStringLiteral("Breezer.URL"));
    QVERIFY(db.probe(exe, false).isDefault());

    // Cleanup removes only self-created keys; UserChoice stays.
    QVERIFY(db.unregisterAll(&err));
    tb::DefaultBrowserProbe cleaned = db.probe(exe, false);
    QVERIFY(!cleaned.urlProgIdExists);
    QVERIFY(!cleaned.htmlProgIdExists);
    QVERIFY(!cleaned.pdfProgIdExists);
    QVERIFY(!cleaned.pdfAssociationDeclared);
    QVERIFY(!cleaned.capabilitiesExists);
    QVERIFY(!cleaned.registeredAppExists);
    QCOMPARE(cleaned.defaultHttpsProgId, QStringLiteral("Breezer.URL"));
    QVERIFY(!reg.keys.contains(QStringLiteral("Software\\Breezer")));
    QVERIFY(!reg.keys.contains(QStringLiteral("Software\\Classes\\Breezer.URL")));
    QVERIFY(!reg.keys.contains(QStringLiteral("Software\\Classes\\Breezer.pdf")));
}

void TestCore::secondInstanceMessages()
{
    using Kind = tb::SecondInstanceMessage::Kind;
    QVERIFY(tb::isAllowedForwardUrl(QStringLiteral("http://example.com/a")));
    QVERIFY(tb::isAllowedForwardUrl(QStringLiteral("https://example.com/")));
    QVERIFY(tb::isAllowedForwardUrl(QStringLiteral("breezer://settings")));
    QVERIFY(!tb::isAllowedForwardUrl(QStringLiteral("javascript:alert(1)")));
    QVERIFY(!tb::isAllowedForwardUrl(QStringLiteral("file:///C:/x.html")));
    QVERIFY(!tb::isAllowedForwardUrl(QStringLiteral("http://")));
    QVERIFY(!tb::isAllowedForwardUrl(QStringLiteral("https://example.com/a")
                                     + QChar('\n') + QStringLiteral("open:C:/x")));

    QCOMPARE(tb::formatSecondInstanceLine(Kind::OpenUrl, QStringLiteral("https://a.test/x")),
             QStringLiteral("open-url:https://a.test/x"));
    QCOMPARE(tb::formatSecondInstanceLine(Kind::Activate, QString()),
             QStringLiteral("activate"));

    const QString payload = QStringLiteral(
        "activate\n"
        "open-url:https://example.com/a\n"
        "new-tab:http://example.org/b\n"
        "new-window:\n"
        "open:C:\\Docs\\a.html\n"
        "settings\n"
        "open-url:javascript:alert(1)\n"
        "bogus:line\n");
    const QList<tb::SecondInstanceMessage> msgs = tb::parseSecondInstanceMessages(payload);
    QCOMPARE(msgs.size(), 6);
    QCOMPARE(int(msgs.at(0).kind), int(Kind::Activate));
    QCOMPARE(msgs.at(1).value, QStringLiteral("https://example.com/a"));
    QCOMPARE(int(msgs.at(2).kind), int(Kind::NewTab));
    QCOMPARE(int(msgs.at(3).kind), int(Kind::NewWindow));
    QVERIFY(msgs.at(3).value.isEmpty());
    QCOMPARE(int(msgs.at(4).kind), int(Kind::OpenPath));
    QCOMPARE(msgs.at(4).value, QStringLiteral("C:\\Docs\\a.html"));
    QCOMPARE(int(msgs.at(5).kind), int(Kind::Settings));

    QCOMPARE(tb::instanceServerName(QStringLiteral("C:/x"), true),
             QStringLiteral("Breezer.SingleInstance"));
    const QString a = tb::instanceServerName(QStringLiteral("C:/tmp/a"), false);
    const QString b = tb::instanceServerName(QStringLiteral("C:/tmp/b"), false);
    QVERIFY(a != b);
    QVERIFY(a.startsWith(QStringLiteral("Breezer.SingleInstance.")));
    QCOMPARE(a, tb::instanceServerName(QStringLiteral("C:/tmp/a"), false));
}

void TestCore::storesNestedFolders()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QVERIFY(store.open(dir.filePath(QStringLiteral("nested.db"))));

    const int a = store.addFolder(QStringLiteral("学习"));
    QVERIFY(a > 0);
    const int b = store.addFolder(QStringLiteral("英语"), a);
    QVERIFY(b > 0);
    const int c = store.addFolder(QStringLiteral("听力"), b);
    QVERIFY(c > 0);
    QCOMPARE(store.childFolders(0).size(), 1);
    QCOMPARE(store.childFolders(a).size(), 1);
    QCOMPARE(store.childFolders(a).first().name, QStringLiteral("英语"));
    QCOMPARE(store.folderPath(c), QStringLiteral("学习 / 英语 / 听力"));
    QCOMPARE(store.folderDepth(c), 2);
    QVERIFY(store.folderInSubtree(c, a));
    QVERIFY(!store.folderInSubtree(a, c));

    // Cycle and invalid moves are rejected.
    QVERIFY(!store.moveFolder(a, c));
    QVERIFY(!store.moveFolder(a, a));
    QVERIFY(!store.moveFolder(a, 9999));
    // Valid move re-parents the subtree.
    QVERIFY(store.moveFolder(b, 0));
    QCOMPARE(store.folderPath(c), QStringLiteral("英语 / 听力"));
    QCOMPARE(store.childFolders(0).size(), 2);
    QCOMPARE(store.folderDepth(c), 1);

    // Rename keeps children attached.
    QVERIFY(store.renameFolder(b, QStringLiteral("English")));
    QCOMPARE(store.folderPath(c), QStringLiteral("English / 听力"));
    QVERIFY(!store.renameFolder(b, QStringLiteral("   ")));

    // Recursive delete removes bookmarks in the whole subtree.
    store.upsertBookmark(QStringLiteral("Nested"), QStringLiteral("https://nested.test/"), c);
    store.upsertBookmark(QStringLiteral("Root"), QStringLiteral("https://root.test/"), 0);
    QCOMPARE(store.bookmarksInFolder(c).size(), 1);
    QVERIFY(store.removeFolder(b));
    QCOMPARE(store.bookmarksInFolder(c).size(), 0);
    QVERIFY(store.childFolders(b).isEmpty());
    QCOMPARE(store.childFolders(0).size(), 1); // sibling 学习 remains
    QCOMPARE(store.childFolders(0).first().name, QStringLiteral("学习"));
    QCOMPARE(store.bookmarksInFolder(0).size(), 1); // root bookmark untouched
}

void TestCore::storesPasswords()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    BrowserStore store;
    QVERIFY(store.open(dir.filePath(QStringLiteral("password.db"))));

    QVERIFY(store.upsertPassword(QStringLiteral("Example.COM"), QStringLiteral("alice"),
                                 QStringLiteral("enc-1"), QStringLiteral("work")) > 0);
    QList<PasswordEntry> list = store.passwords();
    QCOMPARE(list.size(), 1);
    QCOMPARE(list.first().host, QStringLiteral("example.com"));
    QCOMPARE(list.first().username, QStringLiteral("alice"));
    QCOMPARE(list.first().encryptedPassword, QStringLiteral("enc-1"));

    // Same host+user updates in place (no duplicate row).
    QVERIFY(store.upsertPassword(QStringLiteral("example.com"), QStringLiteral("alice"),
                                 QStringLiteral("enc-2"), QStringLiteral("updated")) > 0);
    list = store.passwords();
    QCOMPARE(list.size(), 1);
    QCOMPARE(list.first().encryptedPassword, QStringLiteral("enc-2"));
    QCOMPARE(list.first().note, QStringLiteral("updated"));

    // Second user on the same host.
    QVERIFY(store.upsertPassword(QStringLiteral("example.com"), QStringLiteral("bob"),
                                 QStringLiteral("enc-3")) > 0);
    QCOMPARE(store.passwordsForHost(QStringLiteral("example.com")).size(), 2);
    QCOMPARE(store.passwordsForHost(QStringLiteral("www.example.com")).size(), 2);
    QCOMPARE(store.passwordsForHost(QStringLiteral("other.test")).size(), 0);
    // Empty password / host are refused.
    QCOMPARE(store.upsertPassword(QStringLiteral("x.test"), QStringLiteral("u"), QString()), 0);
    QCOMPARE(store.upsertPassword(QString(), QStringLiteral("u"), QStringLiteral("enc")), 0);

    QVERIFY(store.removePassword(list.first().id));
    QCOMPARE(store.passwords().size(), 1);
    store.clearPasswords();
    QCOMPARE(store.passwords().size(), 0);
}

void TestCore::cryptoDpapiAndV10()
{
    const QByteArray plain = QByteArray("s3cret-") + QString::fromUtf8("密码").toUtf8() + "-123";
    const QByteArray entropy("BreezerPasswords");
    const QByteArray blob = tb::dpapiProtect(plain, entropy);
    QVERIFY(!blob.isEmpty());
    const auto back = tb::dpapiUnprotect(blob, entropy);
    QVERIFY(back.has_value());
    QCOMPARE(*back, plain);
    // Wrong entropy must fail to decrypt.
    QVERIFY(!tb::dpapiUnprotect(blob, QByteArray("other")).has_value());

    // AES-256-GCM round trip with Chromium v10 framing.
    QByteArray key(32, '\0');
    QByteArray nonce(12, '\0');
    for (int i = 0; i < 32; ++i)
        key[i] = char(i * 7 + 1);
    for (int i = 0; i < 12; ++i)
        nonce[i] = char(i * 3 + 5);
    const QByteArray secret("hunter2");
    const QByteArray v10 = tb::aesGcmEncryptV10(secret, key, nonce);
    QVERIFY(v10.startsWith("v10"));
    QString err;
    const auto dec = tb::decryptChromiumV10(v10, key, &err);
    QVERIFY2(dec.has_value(), qPrintable(err));
    QCOMPARE(*dec, secret);
    // Tampered ciphertext / tag must be rejected.
    QByteArray tampered = v10;
    tampered[tampered.size() - 1] = char(tampered.at(tampered.size() - 1) ^ 0x01);
    QVERIFY(!tb::decryptChromiumV10(tampered, key, &err).has_value());
    // v20 (App-Bound) is explicitly unsupported.
    QVERIFY(!tb::decryptChromiumV10(QByteArray("v20") + v10.mid(3), key, &err).has_value());
    QVERIFY(err.contains(QStringLiteral("v20")));

    const QString pw = tb::generatePassword(20);
    QCOMPARE(pw.size(), 20);
    QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[a-z]"))));
    QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[A-Z]"))));
    QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[0-9]"))));
    QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9]"))));
    QVERIFY(tb::generatePassword(20) != tb::generatePassword(20));
    QCOMPARE(tb::generatePassword(4).size(), 8); // clamped to minimum 8
}

void TestCore::edgeImportParsers()
{
    // Netscape cookies.txt with HttpOnly marker, comment, session + persistent.
    const QByteArray txt =
        "# Netscape HTTP Cookie File\n"
        "# comment line\n"
        ".example.com\tTRUE\t/\tTRUE\t1893456000\tsid\tabc123\n"
        "#HttpOnly_.example.com\tTRUE\t/\tFALSE\t0\ttoken\txyz\n"
        "other.test\tFALSE\t/app\tFALSE\t1700000000\ta\tb=c\n";
    const QList<tb::ImportedCookie> cookies = tb::parseNetscapeCookies(txt);
    QCOMPARE(cookies.size(), 3);
    QCOMPARE(cookies.at(0).domain, QStringLiteral(".example.com"));
    QCOMPARE(cookies.at(0).path, QStringLiteral("/"));
    QVERIFY(cookies.at(0).secure);
    QVERIFY(!cookies.at(0).httpOnly);
    QCOMPARE(cookies.at(0).expires, qint64(1893456000));
    QCOMPARE(cookies.at(0).name, QStringLiteral("sid"));
    QCOMPARE(cookies.at(0).value, QStringLiteral("abc123"));
    QVERIFY(cookies.at(1).httpOnly);
    QCOMPARE(cookies.at(1).expires, qint64(-1)); // session cookie
    QCOMPARE(cookies.at(2).path, QStringLiteral("/app"));
    QCOMPARE(cookies.at(2).value, QStringLiteral("b=c"));

    // Edge/Chrome CSV export with quoted fields, embedded comma and header.
    const QByteArray csv =
        "name,url,username,password,note\n"
        "\"My, Site\",https://example.com/login,alice,\"p,a\"\"ss\",n\n"
        "Other,https://sub.other.test/,bob,secret,\n"
        "Bad,,,nopass,\n";
    const QList<tb::ImportedCredential> creds = tb::parsePasswordCsv(csv);
    QCOMPARE(creds.size(), 2);
    QCOMPARE(creds.at(0).host, QStringLiteral("example.com"));
    QCOMPARE(creds.at(0).username, QStringLiteral("alice"));
    QCOMPARE(creds.at(0).password, QStringLiteral("p,a\"ss"));
    QCOMPARE(creds.at(1).host, QStringLiteral("sub.other.test"));
    QCOMPARE(creds.at(1).username, QStringLiteral("bob"));
    QCOMPARE(creds.at(1).password, QStringLiteral("secret"));
}

void TestCore::suggestProviderParsesAndRequests()
{
    // Endpoints: percent-encoded query, no double-encoding.
    const QString bingUrl = tb::suggestEndpointUrl(QStringLiteral("bing"), QStringLiteral("原神 a&b"))
                                .toString(QUrl::FullyEncoded);
    QVERIFY(bingUrl.startsWith(QStringLiteral("https://api.bing.com/qsonhs.aspx?")));
    QVERIFY(bingUrl.contains(QStringLiteral("q=%E5%8E%9F%E7%A5%9E%20a%26b")));
    const QString baiduUrl = tb::suggestEndpointUrl(QStringLiteral("baidu"), QStringLiteral("hello"))
                                 .toString(QUrl::FullyEncoded);
    QVERIFY(baiduUrl.startsWith(QStringLiteral("https://www.baidu.com/sugrec?")));
    QVERIFY(baiduUrl.contains(QStringLiteral("prod=pc")));
    QVERIFY(baiduUrl.contains(QStringLiteral("wd=hello")));
    const QString googleUrl = tb::suggestEndpointUrl(QStringLiteral("google"), QStringLiteral("原神"))
                                  .toString(QUrl::FullyEncoded);
    QVERIFY(googleUrl.contains(QStringLiteral("client=firefox")));
    QVERIFY(googleUrl.contains(QStringLiteral("q=%E5%8E%9F%E7%A5%9E")));
    const QString ddgUrl = tb::suggestEndpointUrl(QStringLiteral("duckduckgo"), QStringLiteral("hello world"))
                               .toString(QUrl::FullyEncoded);
    QVERIFY(ddgUrl.contains(QStringLiteral("type=list")));
    QVERIFY(ddgUrl.contains(QStringLiteral("q=hello%20world")));
    const QString overridden =
        tb::suggestEndpointUrlWithBase(QStringLiteral("baidu"), QStringLiteral("hello"),
                                       QUrl(QStringLiteral("http://127.0.0.1:32123")))
            .toString(QUrl::FullyEncoded);
    QVERIFY(overridden.startsWith(QStringLiteral("http://127.0.0.1:32123/sugrec?")));
    QVERIFY(overridden.contains(QStringLiteral("wd=hello")));
    QCOMPARE(tb::suggestEngineLabel(QStringLiteral("baidu")), QStringLiteral("百度"));
    QCOMPARE(tb::suggestEngineLabel(QStringLiteral("bing")), QStringLiteral("Bing"));

    // Response parsers against real response shapes.
    const QStringList bing = tb::parseSuggestResponse(QStringLiteral("bing"), QByteArray(
        "{\"AS\":{\"Query\":\"原神\",\"FullResults\":1,\"Results\":["
        "{\"Type\":\"VS\",\"Suggests\":[{\"Txt\":\"原神\"},{\"Txt\":\"原神云游戏\"}]},"
        "{\"Type\":\"AS\",\"Suggests\":[{\"Txt\":\"原神wiki\"},{\"Txt\":\"原神\"}]}]}}"));
    QCOMPARE(bing, QStringList({QStringLiteral("原神"), QStringLiteral("原神云游戏"),
                                QStringLiteral("原神wiki")}));
    const QStringList baidu = tb::parseSuggestResponse(QStringLiteral("baidu"), QByteArray(
        "{\"q\":\"hello\",\"p\":false,\"g\":[{\"type\":\"sug\",\"q\":\"hello Kitty\"},"
        "{\"type\":\"sug\",\"q\":\"hellotalk\"}]}"));
    QCOMPARE(baidu, QStringList({QStringLiteral("hello Kitty"), QStringLiteral("hellotalk")}));
    const QStringList google = tb::parseSuggestResponse(QStringLiteral("google"), QByteArray(
        "[\"hello\",[\"hello world\",\"hello ai\"],[],{\"google:suggestsubtypes\":[[512]]}]"));
    QCOMPARE(google, QStringList({QStringLiteral("hello world"), QStringLiteral("hello ai")}));
    const QStringList ddg = tb::parseSuggestResponse(QStringLiteral("duckduckgo"), QByteArray(
        "[{\"phrase\":\"hello world\"},{\"phrase\":\"hello kitty\"}]"));
    QCOMPARE(ddg, QStringList({QStringLiteral("hello world"), QStringLiteral("hello kitty")}));
    QVERIFY(tb::parseSuggestResponse(QStringLiteral("bing"), QByteArray("not json")).isEmpty());
    QVERIFY(tb::parseSuggestResponse(QStringLiteral("baidu"), QByteArray()).isEmpty());

    // Search-like predicate: URLs, internal pages and empty/`?` never ask.
    QString query;
    QVERIFY(tb::suggestQueryForInput(QStringLiteral("hello world"), QStringLiteral("bing"), &query));
    QCOMPARE(query, QStringLiteral("hello world"));
    QVERIFY(tb::suggestQueryForInput(QStringLiteral("?hello"), QStringLiteral("bing"), &query));
    QCOMPARE(query, QStringLiteral("hello"));
    QVERIFY(tb::suggestQueryForInput(QStringLiteral("原神"), QStringLiteral("bing"), &query));
    QCOMPARE(query, QStringLiteral("原神"));
    QVERIFY(!tb::suggestQueryForInput(QStringLiteral("github.com"), QStringLiteral("bing"), &query));
    QVERIFY(!tb::suggestQueryForInput(QStringLiteral("https://a.example/x"), QStringLiteral("bing"), &query));
    QVERIFY(!tb::suggestQueryForInput(QStringLiteral("breezer://settings"), QStringLiteral("bing"), &query));
    QVERIFY(!tb::suggestQueryForInput(QStringLiteral("localhost:3000"), QStringLiteral("bing"), &query));
    QVERIFY(!tb::suggestQueryForInput(QString(), QStringLiteral("bing"), &query));
    QVERIFY(!tb::suggestQueryForInput(QStringLiteral("?"), QStringLiteral("bing"), &query));

    // Async provider against a tiny local HTTP server.
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QByteArray lastRequest;
    int requestCount = 0;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            sock->setProperty("tbBuf", QByteArray());
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                QByteArray buf = sock->property("tbBuf").toByteArray() + sock->readAll();
                sock->setProperty("tbBuf", buf);
                if (!buf.contains("\r\n\r\n"))
                    return;
                lastRequest = buf;
                ++requestCount;
                // "stalled" / "never" queries: accept but never answer.
                if (buf.contains("stalled") || buf.contains("never"))
                    return;
                QByteArray body;
                if (buf.contains("/sugrec"))
                    body = QByteArray("{\"g\":[{\"q\":\"hello world\"},{\"q\":\"hellotalk\"},"
                                      "{\"q\":\"a\"},{\"q\":\"b\"},{\"q\":\"c\"},{\"q\":\"d\"}]}");
                else
                    body = QByteArray("[\"x\",[\"one\"]]");
                const QByteArray response =
                    "HTTP/1.1 200 OK\r\nContent-Type: application/json; charset=utf-8\r\n"
                    "Content-Length: " + QByteArray::number(body.size())
                    + "\r\nConnection: close\r\n\r\n" + body;
                sock->write(response);
                sock->flush();
                sock->disconnectFromHost();
            });
            QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        }
    });
    const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));

    tb::SuggestProvider provider;
    provider.setProxySettings(tb::ProxySettings{});
    provider.setEndpointBaseOverride(base);
    QSignalSpy ready(&provider, &tb::SuggestProvider::suggestionsReady);
    QSignalSpy failed(&provider, &tb::SuggestProvider::suggestionsFailed);

    provider.request(QStringLiteral("baidu"), QStringLiteral("hello"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 5000);
    QCOMPARE(ready.at(0).at(0).toString(), QStringLiteral("baidu"));
    QCOMPARE(ready.at(0).at(1).toString(), QStringLiteral("hello"));
    const QStringList items = ready.at(0).at(2).toStringList();
    QCOMPARE(items.size(), 5); // capped to kMaxSuggestions
    QCOMPARE(items.first(), QStringLiteral("hello world"));
    QVERIFY(lastRequest.contains("GET /sugrec?"));
    QVERIFY(lastRequest.contains("wd=hello"));
    QCOMPARE(requestCount, 1);

    // Identical query is served from cache: no second HTTP request.
    provider.request(QStringLiteral("baidu"), QStringLiteral("hello"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 2, 2000);
    QCOMPARE(requestCount, 1);

    // New query while previous is in flight: stale reply is dropped.
    provider.request(QStringLiteral("baidu"), QStringLiteral("stalled"));
    QTest::qWait(100);
    provider.request(QStringLiteral("google"), QStringLiteral("fresh"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 3, 5000);
    QCOMPARE(ready.at(2).at(0).toString(), QStringLiteral("google"));
    QCOMPARE(ready.at(2).at(1).toString(), QStringLiteral("fresh"));
    QTest::qWait(300);
    QCOMPARE(ready.count(), 3);
    QCOMPARE(failed.count(), 0);

    // Timeout: server accepts but never answers -> suggestionsFailed("timeout").
    provider.request(QStringLiteral("bing"), QStringLiteral("never"));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 5000);
    QCOMPARE(failed.at(0).at(2).toString(), QStringLiteral("timeout"));

    // Disabled provider sends nothing.
    provider.setEnabled(false);
    const int beforeRequests = requestCount;
    provider.request(QStringLiteral("baidu"), QStringLiteral("off"));
    QTest::qWait(200);
    QCOMPARE(ready.count(), 3);
    QCOMPARE(failed.count(), 1);
    QCOMPARE(requestCount, beforeRequests);
}

void TestCore::tenderPickerClientProtocol()
{
    // Request serialization carries all protocol fields.
    TenderPickerClient::Request req;
    req.mode = QStringLiteral("save");
    req.title = QStringLiteral("另存到");
    req.filter = QStringLiteral("*.png");
    req.startDir = QStringLiteral("C:/tmp");
    req.suggestedName = QStringLiteral("pic.png");
    req.defaultExt = QStringLiteral("png");
    req.ownerHwnd = quintptr(0x1234);
    req.ownerRect = QRect(10, 20, 800, 600);
    const QByteArray payload = TenderPickerClient::buildRequestJson(req, QStringLiteral("id-1"));
    const QJsonObject obj = QJsonDocument::fromJson(payload.trimmed()).object();
    QCOMPARE(obj.value(QStringLiteral("v")).toInt(), 1);
    QCOMPARE(obj.value(QStringLiteral("id")).toString(), QStringLiteral("id-1"));
    QCOMPARE(obj.value(QStringLiteral("mode")).toString(), QStringLiteral("save"));
    QCOMPARE(obj.value(QStringLiteral("title")).toString(), QStringLiteral("另存到"));
    QCOMPARE(obj.value(QStringLiteral("filter")).toString(), QStringLiteral("*.png"));
    QCOMPARE(obj.value(QStringLiteral("suggestedName")).toString(), QStringLiteral("pic.png"));
    QCOMPARE(obj.value(QStringLiteral("defaultExt")).toString(), QStringLiteral("png"));
    QCOMPARE(obj.value(QStringLiteral("ownerHwnd")).toString(), QStringLiteral("4660"));
    QCOMPARE(obj.value(QStringLiteral("ownerRect")).toArray().size(), 4);

    QString id;
    QString result;
    QStringList paths;
    QString error;
    QVERIFY(TenderPickerClient::parseResponse(
        QByteArray("{\"v\":1,\"id\":\"id-1\",\"result\":\"ok\","
                   "\"paths\":[\"C:/tmp/chosen.csv\"],\"error\":\"\"}"),
        &id, &result, &paths, &error));
    QCOMPARE(id, QStringLiteral("id-1"));
    QCOMPARE(result, QStringLiteral("ok"));
    QCOMPARE(paths, QStringList({QStringLiteral("C:/tmp/chosen.csv")}));
    QVERIFY(!TenderPickerClient::parseResponse("not json", nullptr, nullptr, nullptr, nullptr));

    // Fake Tender IPC endpoint round trip.
    const QString serverName = QStringLiteral("Breezer.TenderPicker.Test.%1")
                                   .arg(QCoreApplication::applicationPid());
    QLocalServer::removeServer(serverName);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QVERIFY(server.listen(serverName));
    QByteArray receivedLine;
    QObject::connect(&server, &QLocalServer::newConnection, &server, [&]() {
        while (QLocalSocket *sock = server.nextPendingConnection()) {
            QObject::connect(sock, &QLocalSocket::readyRead, sock, [&, sock]() {
                QByteArray buf = sock->property("buf").toByteArray() + sock->readAll();
                sock->setProperty("buf", buf);
                const int nl = buf.indexOf('\n');
                if (nl < 0)
                    return;
                receivedLine = buf.left(nl);
                const QJsonObject request = QJsonDocument::fromJson(receivedLine).object();
                const QString reqTitle = request.value(QStringLiteral("title")).toString();
                QString respResult = QStringLiteral("ok");
                QString respId = request.value(QStringLiteral("id")).toString();
                QString respError;
                QJsonArray respPaths({QStringLiteral("C:/tmp/out.csv")});
                if (reqTitle == QLatin1String("cancel-case")) {
                    respResult = QStringLiteral("cancelled");
                    respPaths = QJsonArray();
                } else if (reqTitle == QLatin1String("busy-case")) {
                    respResult = QStringLiteral("busy");
                    respPaths = QJsonArray();
                    respError = QStringLiteral("picker busy");
                } else if (reqTitle == QLatin1String("mismatch-case")) {
                    respId = QStringLiteral("someone-else");
                } else if (reqTitle == QLatin1String("multi-case")) {
                    respPaths = QJsonArray({QStringLiteral("C:/tmp/a.txt"),
                                            QStringLiteral("C:/tmp/b.txt")});
                }
                const QByteArray response = QJsonDocument(QJsonObject{
                    {QStringLiteral("v"), 1},
                    {QStringLiteral("id"), respId},
                    {QStringLiteral("result"), respResult},
                    {QStringLiteral("paths"), respPaths},
                    {QStringLiteral("error"), respError}
                }).toJson(QJsonDocument::Compact) + "\n";
                sock->write(response);
                sock->flush();
                sock->disconnectFromServer();
            });
            QObject::connect(sock, &QLocalSocket::disconnected, sock, &QObject::deleteLater);
        }
    });

    TenderPickerClient client;
    client.setServerName(serverName);
    QSignalSpy spy(&client, &TenderPickerClient::finished);
    TenderPickerClient::Request openReq;
    openReq.mode = QStringLiteral("open");
    openReq.title = QStringLiteral("导入密码 CSV");
    openReq.filter = QStringLiteral("*.csv");
    openReq.startDir = QStringLiteral("C:/tmp");
    client.pick(openReq);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 3000);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("ok"));
    QCOMPARE(spy.at(0).at(1).toStringList(), QStringList({QStringLiteral("C:/tmp/out.csv")}));
    QVERIFY(!receivedLine.isEmpty());
    const QJsonObject received = QJsonDocument::fromJson(receivedLine).object();
    QCOMPARE(received.value(QStringLiteral("mode")).toString(), QStringLiteral("open"));
    QCOMPARE(received.value(QStringLiteral("title")).toString(), QStringLiteral("导入密码 CSV"));
    QCOMPARE(received.value(QStringLiteral("filter")).toString(), QStringLiteral("*.csv"));

    // cancelled is reported as cancelled (caller must not fall back).
    TenderPickerClient::Request cancelReq = openReq;
    cancelReq.title = QStringLiteral("cancel-case");
    client.pick(cancelReq);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 3000);
    QCOMPARE(spy.at(1).at(0).toString(), QStringLiteral("cancelled"));

    // busy is surfaced so the caller can fall back to its local picker.
    TenderPickerClient::Request busyReq = openReq;
    busyReq.title = QStringLiteral("busy-case");
    client.pick(busyReq);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 3, 3000);
    QCOMPARE(spy.at(2).at(0).toString(), QStringLiteral("busy"));

    // Response id must match the request id.
    TenderPickerClient::Request mismatchReq = openReq;
    mismatchReq.title = QStringLiteral("mismatch-case");
    client.pick(mismatchReq);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 4, 3000);
    QCOMPARE(spy.at(3).at(0).toString(), QStringLiteral("error"));
    QVERIFY(spy.at(3).at(2).toString().contains(QStringLiteral("id mismatch")));

    // Multi-select responses keep the full paths list in order.
    TenderPickerClient::Request multiReq = openReq;
    multiReq.title = QStringLiteral("multi-case");
    multiReq.multi = true;
    client.pick(multiReq);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 5, 3000);
    QCOMPARE(spy.at(4).at(0).toString(), QStringLiteral("ok"));
    QCOMPARE(spy.at(4).at(1).toStringList(),
             QStringList({QStringLiteral("C:/tmp/a.txt"), QStringLiteral("C:/tmp/b.txt")}));
    QCOMPARE(QJsonDocument::fromJson(receivedLine).object()
                 .value(QStringLiteral("multi")).toBool(),
             true);

    // Over-long request strings are clamped to the v1 field limits.
    TenderPickerClient::Request longReq = openReq;
    longReq.title = QString(300, QLatin1Char('x'));
    longReq.filter = QString(600, QLatin1Char('y'));
    longReq.requester = QString(200, QLatin1Char('z'));
    const QJsonObject longObj = QJsonDocument::fromJson(
        TenderPickerClient::buildRequestJson(longReq, QStringLiteral("id-long")).trimmed()).object();
    QCOMPARE(longObj.value(QStringLiteral("title")).toString().size(), 200);
    QCOMPARE(longObj.value(QStringLiteral("filter")).toString().size(), 500);
    QCOMPARE(longObj.value(QStringLiteral("requester")).toString().size(), 128);

    // No Tender listening: the client must fail fast so the caller can fall
    // back to the local dialog.
    TenderPickerClient offline;
    offline.setServerName(QStringLiteral("Breezer.TenderPicker.Missing.%1")
                              .arg(QCoreApplication::applicationPid()));
    QSignalSpy offlineSpy(&offline, &TenderPickerClient::finished);
    offline.pick(openReq);
    QTRY_COMPARE_WITH_TIMEOUT(offlineSpy.count(), 1, 3000);
    const QString offlineResult = offlineSpy.at(0).at(0).toString();
    QVERIFY(offlineResult == QLatin1String("unavailable")
            || offlineResult == QLatin1String("error"));

    server.close();
}

void TestCore::filtersSearchEngineDomains()
{
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("www.bing.com")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("cn.bing.com")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("BING.COM")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("www.baidu.com")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("m.baidu.com")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("duckduckgo.com")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("google.com")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("www.google.com.hk")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("google.co.jp")));
    QVERIFY(tb::isSearchEngineDomain(QStringLiteral("google.de")));
    QVERIFY(!tb::isSearchEngineDomain(QStringLiteral("bilibili.com")));
    QVERIFY(!tb::isSearchEngineDomain(QStringLiteral("mybing.com")));
    QVERIFY(!tb::isSearchEngineDomain(QStringLiteral("google.evil.com")));
    QVERIFY(!tb::isSearchEngineDomain(QStringLiteral("127.0.0.1")));
    QVERIFY(!tb::isSearchEngineDomain(QString()));
}

void TestCore::ignoresBlankPopupUrls()
{
    QVERIFY(tb::isIgnorablePopupUrl(QString()));
    QVERIFY(tb::isIgnorablePopupUrl(QStringLiteral("   ")));
    QVERIFY(tb::isIgnorablePopupUrl(QStringLiteral("about:blank")));
    QVERIFY(tb::isIgnorablePopupUrl(QStringLiteral(" ABOUT:BLANK ")));
    QVERIFY(tb::isIgnorablePopupUrl(QStringLiteral("javascript:;")));
    QVERIFY(!tb::isIgnorablePopupUrl(QStringLiteral("https://www.bilibili.com/video/BV1")));
    QVERIFY(!tb::isIgnorablePopupUrl(QStringLiteral("about:srcdoc")));
}

void TestCore::fileAcceptHelpers()
{
    QCOMPARE(tb::acceptToFilter(QString()), QStringLiteral("*.*"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("  ")), QStringLiteral("*.*"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("*/*")), QStringLiteral("*.*"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("application/octet-stream")),
             QStringLiteral("*.*"));

    QCOMPARE(tb::acceptToFilter(QStringLiteral(".png,.jpg")),
             QStringLiteral("*.png;*.jpg"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("*.PDF;*.TXT")),
             QStringLiteral("*.pdf;*.txt"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("csv")), QStringLiteral("*.csv"));
    // Duplicates collapse; aliases share one extension.
    QCOMPARE(tb::acceptToFilter(QStringLiteral("image/png,.PNG,image/jpeg")),
             QStringLiteral("*.png;*.jpg;*.jpeg"));
    // Wildcard MIME groups expand.
    QCOMPARE(tb::acceptToFilter(QStringLiteral("image/*")),
             QStringLiteral("*.png;*.jpg;*.jpeg;*.gif;*.webp;*.bmp;*.svg;*.avif"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("video/*")),
             QStringLiteral("*.mp4;*.webm;*.mkv;*.mov;*.avi"));
    // Unknown MIME tokens are ignored; recognized ones remain.
    QCOMPARE(tb::acceptToFilter(QStringLiteral("application/x-unknown,text/plain")),
             QStringLiteral("*.txt"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("application/x-unknown")),
             QStringLiteral("*.*"));
    QCOMPARE(tb::acceptToFilter(QStringLiteral("application/pdf,image/*,.pdf")),
             QStringLiteral("*.pdf;*.png;*.jpg;*.jpeg;*.gif;*.webp;*.bmp;*.svg;*.avif"));

    QCOMPARE(tb::mimeForFileName(QStringLiteral("a.PNG")), QStringLiteral("image/png"));
    QCOMPARE(tb::mimeForFileName(QStringLiteral("photo.jpeg")), QStringLiteral("image/jpeg"));
    QCOMPARE(tb::mimeForFileName(QStringLiteral("clip.mp4")), QStringLiteral("video/mp4"));
    QCOMPARE(tb::mimeForFileName(QStringLiteral("song.mp3")), QStringLiteral("audio/mpeg"));
    QCOMPARE(tb::mimeForFileName(QStringLiteral("data.json")), QStringLiteral("application/json"));
    QCOMPARE(tb::mimeForFileName(QStringLiteral("noext")),
             QStringLiteral("application/octet-stream"));
    QCOMPARE(tb::mimeForFileName(QStringLiteral("x.weird")),
             QStringLiteral("application/octet-stream"));
}

void TestCore::faviconHighResHelpers()
{
    // Declared candidates are ordered by size; SVG and fallbacks are handled.
    const QUrl page(QStringLiteral("https://www.example.com/dir/page.html"));
    QJsonArray declared;
    QJsonObject small;
    small.insert(QStringLiteral("url"), QStringLiteral("/favicon-32.png"));
    small.insert(QStringLiteral("size"), 32);
    small.insert(QStringLiteral("kind"), QStringLiteral("icon"));
    declared.append(small);
    QJsonObject svg;
    svg.insert(QStringLiteral("url"), QStringLiteral("/favicon.svg"));
    svg.insert(QStringLiteral("size"), 512);
    svg.insert(QStringLiteral("kind"), QStringLiteral("icon"));
    declared.append(svg);
    QJsonObject apple;
    apple.insert(QStringLiteral("url"), QStringLiteral("https://cdn.example.com/apple.png"));
    apple.insert(QStringLiteral("size"), 180);
    apple.insert(QStringLiteral("kind"), QStringLiteral("apple"));
    declared.append(apple);
    const QList<QUrl> urls = tb::faviconCandidateUrls(page, declared);
    QVERIFY(urls.size() >= 4);
    QCOMPARE(urls.at(0), QUrl(QStringLiteral("https://cdn.example.com/apple.png")));
    QCOMPARE(urls.at(1), QUrl(QStringLiteral("https://www.example.com/favicon-32.png")));
    QCOMPARE(urls.at(2), QUrl(QStringLiteral("https://www.example.com/apple-touch-icon.png")));
    QCOMPARE(urls.at(3), QUrl(QStringLiteral("https://www.example.com/apple-touch-icon-precomposed.png")));
    QVERIFY(!urls.contains(QUrl(QStringLiteral("https://www.example.com/favicon.svg"))));
    QVERIFY(urls.contains(QUrl(QStringLiteral("https://www.example.com/favicon.ico"))));

    // Homepage HTML parsing finds declared icons and resolves relative paths.
    const QByteArray html =
        "<html><head>"
        "<link rel=\"apple-touch-icon\" sizes=\"152x152\" href=\"/assets/touch.png\">"
        "<link rel=\"shortcut icon\" href=\"favicon.ico\">"
        "<meta name=\"msapplication-TileImage\" content=\"/tile.png\">"
        "</head></html>";
    const QList<QUrl> fromHtml =
        tb::faviconCandidateUrlsFromHtml(html, QUrl(QStringLiteral("https://site.test/")));
    QVERIFY(!fromHtml.isEmpty());
    QCOMPARE(fromHtml.at(0), QUrl(QStringLiteral("https://site.test/assets/touch.png")));
    QCOMPARE(fromHtml.at(1), QUrl(QStringLiteral("https://site.test/tile.png")));
    QCOMPARE(fromHtml.at(2), QUrl(QStringLiteral("https://site.test/favicon.ico")));

    // Encoding downsizes to the cap and stays within the 64 KiB DB limit.
    QImage big(256, 256, QImage::Format_ARGB32);
    big.fill(Qt::transparent);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
            big.setPixel(x, y, qRgba(20, 120, 200, 255));
    const QString uri = tb::encodeFaviconDataUri(big, 128, 60 * 1024);
    QVERIFY(!uri.isEmpty());
    QVERIFY(uri.size() <= 60 * 1024);
    QCOMPARE(tb::faviconPixelDimension(uri), 128);
    QVERIFY(!tb::faviconIsLowRes(uri));
    QByteArray smallPng;
    {
        QBuffer out(&smallPng);
        QVERIFY(out.open(QIODevice::WriteOnly));
        QImage small(16, 16, QImage::Format_ARGB32);
        small.fill(Qt::red);
        QVERIFY(small.save(&out, "PNG"));
    }
    const QString smallUri = QStringLiteral("data:image/png;base64,")
        + QString::fromLatin1(smallPng.toBase64());
    QCOMPARE(tb::faviconPixelDimension(smallUri), 16);
    QVERIFY(tb::faviconIsLowRes(smallUri));

    // Decode: PNG returns its size; multi-frame ICO picks the largest frame.
    int dim = 0;
    const QImage decoded = tb::decodeFaviconImage(smallPng, &dim);
    QVERIFY(!decoded.isNull());
    QCOMPARE(dim, 16);

    QImage frame64(64, 64, QImage::Format_ARGB32);
    frame64.fill(Qt::blue);
    QByteArray png64;
    {
        QBuffer out(&png64);
        QVERIFY(out.open(QIODevice::WriteOnly));
        QVERIFY(frame64.save(&out, "PNG"));
    }
    QByteArray ico;
    auto put16 = [&ico](quint16 v) {
        ico.append(char(v & 0xff));
        ico.append(char((v >> 8) & 0xff));
    };
    auto put32 = [&ico](quint32 v) {
        ico.append(char(v & 0xff));
        ico.append(char((v >> 8) & 0xff));
        ico.append(char((v >> 16) & 0xff));
        ico.append(char((v >> 24) & 0xff));
    };
    put16(0);
    put16(1);
    put16(2);
    // Entry 0: 16x16 PNG
    ico.append(char(16));
    ico.append(char(16));
    ico.append(char(0));
    ico.append(char(0));
    put16(1);
    put16(32);
    put32(quint32(smallPng.size()));
    put32(6 + 2 * 16);
    // Entry 1: 64x64 PNG
    ico.append(char(64));
    ico.append(char(64));
    ico.append(char(0));
    ico.append(char(0));
    put16(1);
    put16(32);
    put32(quint32(png64.size()));
    put32(6 + 2 * 16 + quint32(smallPng.size()));
    ico.append(smallPng);
    ico.append(png64);
    int icoDim = 0;
    const QImage icoImage = tb::decodeFaviconImage(ico, &icoDim);
    QVERIFY(!icoImage.isNull());
    QCOMPARE(icoDim, 64);
    QCOMPARE(icoImage.size(), QSize(64, 64));

    // Async fetch against a local HTTP server: homepage HTML is scanned, the
    // declared 128px icon is fetched, and the result is a PNG data URI.
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QImage icon128(128, 128, QImage::Format_ARGB32);
    icon128.fill(Qt::green);
    QByteArray png128;
    {
        QBuffer out(&png128);
        QVERIFY(out.open(QIODevice::WriteOnly));
        QVERIFY(icon128.save(&out, "PNG"));
    }
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            sock->setProperty("tbBuf", QByteArray());
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                QByteArray buf = sock->property("tbBuf").toByteArray() + sock->readAll();
                sock->setProperty("tbBuf", buf);
                if (!buf.contains("\r\n\r\n"))
                    return;
                QByteArray body;
                QByteArray type = "text/html; charset=utf-8";
                if (buf.startsWith("GET /apple-touch-icon.png")) {
                    body = png128;
                    type = "image/png";
                } else if (buf.startsWith("GET / ")) {
                    body = "<html><head><link rel=\"apple-touch-icon\" sizes=\"128x128\" "
                           "href=\"/apple-touch-icon.png\"></head></html>";
                }
                const QByteArray response =
                    "HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\nContent-Length: "
                    + QByteArray::number(body.size())
                    + "\r\nConnection: close\r\n\r\n" + body;
                sock->write(response);
                sock->flush();
                sock->disconnectFromHost();
            });
            QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        }
    });
    const QUrl base(QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort()));
    tb::FaviconFetcher fetcher;
    fetcher.setProxySettings(tb::ProxySettings{});
    QSignalSpy spy(&fetcher, &tb::FaviconFetcher::fetched);
    fetcher.request(QStringLiteral("127.0.0.1"), base);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 5000);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("127.0.0.1"));
    const QString fetchedUri = spy.at(0).at(1).toString();
    QVERIFY(fetchedUri.startsWith(QStringLiteral("data:image/png;base64,")));
    QCOMPARE(tb::faviconPixelDimension(fetchedUri), 128);
    server.close();
}

void TestCore::fileDragPayloads()
{
    const QByteArray hdrop = tb::buildDropFilesPayload(
        QStringList{QStringLiteral("C:/tmp/报告 a.txt"), QStringLiteral("D:\\data\\b.bin")});
    QVERIFY(hdrop.size() > int(sizeof(DROPFILES)) + 2);
    DROPFILES header{};
    memcpy(&header, hdrop.constData(), sizeof(header));
    QCOMPARE(int(header.pFiles), int(sizeof(DROPFILES)));
    QCOMPARE(header.fWide, TRUE);
    QCOMPARE(header.fNC, FALSE);

    QStringList paths;
    QString current;
    const int chars = (hdrop.size() - int(sizeof(DROPFILES))) / 2;
    for (int i = 0; i < chars; ++i) {
        ushort ch = 0;
        memcpy(&ch, hdrop.constData() + int(sizeof(DROPFILES)) + i * 2, sizeof(ch));
        if (ch == 0) {
            if (!current.isEmpty()) {
                paths.append(current);
                current.clear();
            }
        } else {
            current.append(QChar(ch));
        }
    }
    QCOMPARE(paths, QStringList({QStringLiteral("C:\\tmp\\报告 a.txt"),
                                 QStringLiteral("D:\\data\\b.bin")}));
    QVERIFY(hdrop.endsWith(QByteArray(2, '\0')));

    tb::FileDragEntry one;
    one.path = QStringLiteral("C:\\tmp\\报告 a.txt");
    one.name = QStringLiteral("报告 a.txt");
    one.size = (quint64(1) << 32) + 5;
    tb::FileDragEntry two;
    two.path = QStringLiteral("C:\\tmp\\b.bin");
    two.name = QStringLiteral("b.bin");
    two.size = 12345;
    const QByteArray fgd = tb::buildFileGroupDescriptorPayload({one, two});
    UINT count = 0;
    memcpy(&count, fgd.constData(), sizeof(count));
    QCOMPARE(count, 2u);
    const int stride = int(sizeof(FILEDESCRIPTORW));
    QCOMPARE(fgd.size(), int(sizeof(UINT)) + stride * 2);
    FILEDESCRIPTORW fdOne{};
    memcpy(&fdOne, fgd.constData() + sizeof(UINT), sizeof(fdOne));
    QVERIFY((fdOne.dwFlags & FD_FILESIZE) != 0);
    QVERIFY((fdOne.dwFlags & FD_ATTRIBUTES) != 0);
    QCOMPARE(fdOne.dwFileAttributes, DWORD(FILE_ATTRIBUTE_NORMAL));
    QCOMPARE(fdOne.nFileSizeHigh, DWORD(1));
    QCOMPARE(fdOne.nFileSizeLow, DWORD(5));
    QCOMPARE(QString::fromWCharArray(fdOne.cFileName), QStringLiteral("报告 a.txt"));
    FILEDESCRIPTORW fdTwo{};
    memcpy(&fdTwo, fgd.constData() + sizeof(UINT) + stride, sizeof(fdTwo));
    QCOMPARE(fdTwo.nFileSizeHigh, DWORD(0));
    QCOMPARE(fdTwo.nFileSizeLow, DWORD(12345));
    QCOMPARE(QString::fromWCharArray(fdTwo.cFileName), QStringLiteral("b.bin"));
}

void TestCore::fileDragDataObjectFormats()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("拖出 测试.txt"));
    const QByteArray payload("hello breezer drop payload 0123456789");
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(payload), qint64(payload.size()));
    file.close();

    QVERIFY(tb::createFileDragDataObject(QStringList{}) == nullptr);
    QVERIFY(tb::createFileDragDataObject(QStringList{dir.filePath("missing.bin")}) == nullptr);

    IDataObject *data = tb::createFileDragDataObject(QStringList{filePath});
    QVERIFY(data != nullptr);

    auto formatFor = [](CLIPFORMAT cf, DWORD tymed, LONG lindex = -1) {
        FORMATETC fe{};
        fe.cfFormat = cf;
        fe.dwAspect = DVASPECT_CONTENT;
        fe.lindex = lindex;
        fe.tymed = tymed;
        return fe;
    };
    const CLIPFORMAT cfEffect =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"Preferred DropEffect"));
    const CLIPFORMAT cfFgd =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"FileGroupDescriptorW"));
    const CLIPFORMAT cfContents =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"FileContents"));
    const CLIPFORMAT cfUnknown =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"Breezer.NoSuchFormat"));

    FORMATETC unknownFe = formatFor(cfUnknown, TYMED_HGLOBAL);
    QCOMPARE(data->QueryGetData(&unknownFe), DV_E_FORMATETC);

    // CF_HDROP: shell file list, wide paths, native separators.
    FORMATETC hdropFe = formatFor(CF_HDROP, TYMED_HGLOBAL);
    QCOMPARE(data->QueryGetData(&hdropFe), S_OK);
    STGMEDIUM hdropSt{};
    QCOMPARE(data->GetData(&hdropFe, &hdropSt), S_OK);
    QCOMPARE(hdropSt.tymed, TYMED_HGLOBAL);
    QVERIFY(hdropSt.hGlobal != nullptr);
    const char *hdropPtr = static_cast<const char *>(GlobalLock(hdropSt.hGlobal));
    QVERIFY(hdropPtr != nullptr);
    DROPFILES df{};
    memcpy(&df, hdropPtr, sizeof(df));
    QCOMPARE(df.fWide, TRUE);
    QStringList hdropPaths;
    QString cur;
    const wchar_t *w = reinterpret_cast<const wchar_t *>(hdropPtr + df.pFiles);
    while (w && *w) {
        int len = 0;
        while (w[len] != 0)
            ++len;
        QString path;
        path.resize(len);
        for (int i = 0; i < len; ++i)
            path[i] = QChar(static_cast<ushort>(w[i]));
        hdropPaths.append(path);
        w += len + 1;
    }
    const QString expectedNative =
        QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath());
    QCOMPARE(hdropPaths, QStringList{expectedNative});
    GlobalUnlock(hdropSt.hGlobal);
    ReleaseStgMedium(&hdropSt);

    // Preferred DropEffect is COPY, never MOVE.
    FORMATETC effectFe = formatFor(cfEffect, TYMED_HGLOBAL);
    STGMEDIUM effectSt{};
    QCOMPARE(data->GetData(&effectFe, &effectSt), S_OK);
    const DWORD *effectPtr = static_cast<const DWORD *>(GlobalLock(effectSt.hGlobal));
    QVERIFY(effectPtr != nullptr);
    QCOMPARE(*effectPtr, DWORD(DROPEFFECT_COPY));
    GlobalUnlock(effectSt.hGlobal);
    ReleaseStgMedium(&effectSt);

    // FileGroupDescriptorW carries name, size and attributes.
    FORMATETC fgdFe = formatFor(cfFgd, TYMED_HGLOBAL);
    QCOMPARE(data->QueryGetData(&fgdFe), S_OK);
    STGMEDIUM fgdSt{};
    QCOMPARE(data->GetData(&fgdFe, &fgdSt), S_OK);
    const char *fgdPtr = static_cast<const char *>(GlobalLock(fgdSt.hGlobal));
    QVERIFY(fgdPtr != nullptr);
    UINT items = 0;
    memcpy(&items, fgdPtr, sizeof(items));
    QCOMPARE(items, 1u);
    FILEDESCRIPTORW fd{};
    memcpy(&fd, fgdPtr + sizeof(UINT), sizeof(fd));
    QVERIFY((fd.dwFlags & FD_FILESIZE) != 0);
    QCOMPARE((quint64(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow, quint64(payload.size()));
    QCOMPARE(QString::fromWCharArray(fd.cFileName), QFileInfo(filePath).fileName());
    GlobalUnlock(fgdSt.hGlobal);
    ReleaseStgMedium(&fgdSt);

    // FileContents: real bytes through a fresh stream for each GetData call.
    FORMATETC contentsFe = formatFor(cfContents, TYMED_ISTREAM, 0);
    QCOMPARE(data->QueryGetData(&contentsFe), S_OK);
    FORMATETC wrongTymed = formatFor(cfContents, TYMED_HGLOBAL, 0);
    QCOMPARE(data->QueryGetData(&wrongTymed), DV_E_TYMED);
    FORMATETC badIndex = formatFor(cfContents, TYMED_ISTREAM, 7);
    QCOMPARE(data->QueryGetData(&badIndex), DV_E_LINDEX);

    auto readStream = [](IStream *stream, bool *ok) {
        QByteArray out;
        char buf[64];
        *ok = true;
        for (;;) {
            ULONG got = 0;
            const HRESULT hr = stream->Read(buf, sizeof(buf), &got);
            if (got > 0)
                out.append(buf, int(got));
            if (FAILED(hr)) {
                *ok = false;
                break;
            }
            if (hr == S_FALSE || got == 0)
                break;
        }
        return out;
    };

    for (int round = 0; round < 2; ++round) {
        STGMEDIUM contentSt{};
        QCOMPARE(data->GetData(&contentsFe, &contentSt), S_OK);
        QCOMPARE(contentSt.tymed, TYMED_ISTREAM);
        QVERIFY(contentSt.pstm != nullptr);
        bool ok = false;
        QCOMPARE(readStream(contentSt.pstm, &ok), payload);
        QVERIFY(ok);
        ReleaseStgMedium(&contentSt);
    }

    STGMEDIUM invalidSt{};
    QCOMPARE(data->GetData(&badIndex, &invalidSt), DV_E_LINDEX);

    IEnumFORMATETC *enumerator = nullptr;
    QCOMPARE(data->EnumFormatEtc(DATADIR_GET, &enumerator), S_OK);
    QVERIFY(enumerator != nullptr);
    FORMATETC formats[8]{};
    ULONG fetched = 0;
    QCOMPARE(enumerator->Next(8, formats, &fetched), S_FALSE);
    QCOMPARE(int(fetched), 4);
    QSet<CLIPFORMAT> seen;
    for (ULONG i = 0; i < fetched; ++i)
        seen.insert(formats[i].cfFormat);
    QVERIFY(seen.contains(CF_HDROP));
    QVERIFY(seen.contains(cfEffect));
    QVERIFY(seen.contains(cfFgd));
    QVERIFY(seen.contains(cfContents));
    enumerator->Release();

    data->Release();
}

QTEST_MAIN(TestCore)
#include "test_core.moc"
