#include <QtTest>

#include "core/CompatProbe.h"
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
};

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

QTEST_MAIN(TestCore)
#include "test_core.moc"
