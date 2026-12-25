#include <QtTest>
#include <QTemporaryDir>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <QNetworkProxy>
#include <QSettings>

#include "core/BrowserStore.h"
#include "core/CompatProbe.h"
#include "core/NavigationRules.h"
#include "core/Omnibox.h"
#include "core/ProbeParse.h"
#include "core/route/LocalStaticServer.h"
#include "core/route/ProxyConfig.h"
#include "core/route/RouteHandler.h"
#include "core/route/RouteProbeHelpers.h"
#include "core/route/RouteRules.h"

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
    void routesMatchAndValidate();
    void routeHandlerActions();
    void routeHandlerLocalSiteRange();
    void proxySettingsArguments();
    void localStaticServerServes();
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

QTEST_MAIN(TestCore)
#include "test_core.moc"
