#include <QtTest>
#include <QTemporaryDir>

#include "core/BrowserStore.h"
#include "core/CompatProbe.h"
#include "core/NavigationRules.h"
#include "core/Omnibox.h"
#include "core/ProbeParse.h"
#include "core/route/RouteProbeHelpers.h"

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
    void mapsInternalPages();
    void storesBookmarksAndZoom();
    void classifiesSchemesAndErrors();
    void mapsPermissionNames();
    void storesPermissionDecisions();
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
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("tenderbrowser://settings")),
             QStringLiteral("tenderbrowser://settings"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("?rust")),
             QStringLiteral("https://www.bing.com/search?q=rust"));
    QCOMPARE(tb::normalizeOmniboxInput(QStringLiteral("rust"), QStringLiteral("baidu")),
             QStringLiteral("https://www.baidu.com/s?wd=rust"));
    QVERIFY(tb::normalizeOmniboxInput(QStringLiteral("")).isEmpty());
}

void TestCore::mapsInternalPages()
{
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("tenderbrowser://newtab")),
             QStringLiteral("newtab"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("tenderbrowser://settings")),
             QStringLiteral("settings"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("tenderbrowser://downloads")),
             QStringLiteral("downloads"));
    QCOMPARE(tb::internalPageFromUrl(QStringLiteral("https://example.com")), QString());
    QCOMPARE(tb::internalUrlForPage(QStringLiteral("settings")),
             QStringLiteral("tenderbrowser://settings"));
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
    QVERIFY(tb::isHandledScheme(QStringLiteral("tenderbrowser")));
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

QTEST_MAIN(TestCore)
#include "test_core.moc"
