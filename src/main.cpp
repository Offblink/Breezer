#include "core/DefaultBrowser.h"
#include "core/SuggestProvider.h"
#include "core/download/DownloadEngine.h"
#include "core/route/ProxyConfig.h"
#include "core/route/RouteRules.h"
#include "shell/ShellController.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QNetworkProxyQuery>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <cstdio>

#include <objbase.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shobjidl.h>

namespace {

int runHeadlessDownload(const QUrl &url, const QString &outDir, const QString &jsonPath,
                        int streams, const QString &expectedSha, bool noProxy,
                        const QString &proxyUrl)
{
    QDir().mkpath(outDir);
    tb::SegmentedDownload dl;
    tb::DownloadOptions opts;
    opts.url = url;
    opts.destDir = outDir;
    opts.streams = streams > 0 ? qBound(1, streams, tb::kMaxStreams) : 4;
    opts.expectedSha256 = tb::normalizeSha256(expectedSha);
    opts.resume = true;
    opts.probeFirst = true;
    if (noProxy) {
        opts.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    } else if (!proxyUrl.isEmpty()) {
        const QUrl pu(proxyUrl);
        if (pu.scheme().startsWith(QLatin1String("socks"))) {
            opts.proxy = QNetworkProxy(QNetworkProxy::Socks5Proxy, pu.host(),
                                       pu.port() > 0 ? pu.port() : 1080);
        } else {
            opts.proxy = QNetworkProxy(QNetworkProxy::HttpProxy, pu.host(),
                                       pu.port() > 0 ? pu.port() : 8080);
        }
    } else {
        const QList<QNetworkProxy> proxies =
            QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(url));
        opts.proxy = proxies.isEmpty() ? QNetworkProxy(QNetworkProxy::NoProxy) : proxies.first();
    }
    dl.setOptions(opts);

    int exitCode = 1;
    QString finalPath;
    QString error;
    bool timedOut = false;
    bool stopped = false;
    QEventLoop loop;
    QObject::connect(&dl, &tb::SegmentedDownload::finished,
                     [&](bool, const QString &path, const QString &err, int code) {
                         exitCode = code;
                         finalPath = path;
                         error = err;
                         loop.quit();
                     });
    QObject::connect(&dl, &tb::SegmentedDownload::stopped, [&](bool canceled) {
        Q_UNUSED(canceled);
        stopped = true;
        exitCode = 130;
        error = QStringLiteral("stopped");
        loop.quit();
    });
    QTimer::singleShot(300000, &loop, [&]() {
        timedOut = true;
        exitCode = 1;
        error = QStringLiteral("timeout");
        dl.pause();
        loop.quit();
    });
    dl.start();
    if (dl.isRunning())
        loop.exec();

    const tb::DownloadProbeResult probe = dl.probeResult();
    const tb::DownloadStats stats = dl.stats();
    QJsonObject probeObj;
    probeObj.insert(QStringLiteral("url"), probe.url.toString());
    probeObj.insert(QStringLiteral("file"), probe.filename);
    probeObj.insert(QStringLiteral("size"), double(probe.size));
    probeObj.insert(QStringLiteral("ranges"), probe.ranges);
    probeObj.insert(QStringLiteral("status"), probe.status);
    probeObj.insert(QStringLiteral("contentType"), probe.contentType);
    probeObj.insert(QStringLiteral("ok"), probe.ok);
    if (!probe.error.isEmpty())
        probeObj.insert(QStringLiteral("error"), probe.error);
    QJsonObject statsObj;
    statsObj.insert(QStringLiteral("peakStreams"), stats.peakStreams);
    statsObj.insert(QStringLiteral("additions"), stats.additions);
    statsObj.insert(QStringLiteral("retirements"), stats.retirements);
    statsObj.insert(QStringLiteral("stalls"), stats.stalls);

    QJsonObject report;
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("url"), url.toString());
    report.insert(QStringLiteral("outDir"), outDir);
    report.insert(QStringLiteral("streams"), streams);
    report.insert(QStringLiteral("target"), dl.targetPath());
    report.insert(QStringLiteral("path"), finalPath);
    report.insert(QStringLiteral("exitCode"), exitCode);
    report.insert(QStringLiteral("ok"), exitCode == 0);
    report.insert(QStringLiteral("probe"), probeObj);
    report.insert(QStringLiteral("stats"), statsObj);
    report.insert(QStringLiteral("sha256"), dl.sha256Hex());
    if (!expectedSha.isEmpty())
        report.insert(QStringLiteral("expectedSha256"), tb::normalizeSha256(expectedSha));
    if (!error.isEmpty())
        report.insert(QStringLiteral("error"), error);
    if (timedOut)
        report.insert(QStringLiteral("timedOut"), true);
    if (stopped)
        report.insert(QStringLiteral("stopped"), true);
    report.insert(QStringLiteral("events"), dl.events());
    QDir().mkpath(QFileInfo(jsonPath).absolutePath());
    QFile out(jsonPath);
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        out.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
    return exitCode;
}

QString defaultConfigDir()
{
    QString env = qEnvironmentVariable("BREEZER_CONFIG_DIR");
    if (env.isEmpty())
        env = qEnvironmentVariable("TENDER_BROWSER_CONFIG_DIR"); // legacy rename fallback
    if (!env.isEmpty())
        return QDir::cleanPath(env);
    const QString appData = qEnvironmentVariable("APPDATA");
    const QString fresh = !appData.isEmpty()
        ? QDir(appData).filePath(QStringLiteral("Breezer"))
        : QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
              .filePath(QStringLiteral("Breezer"));
    // One-time migration from the old TenderBrowser profile name. Only the
    // small profile files are copied; the WebView2 cache is rebuilt.
    if (!appData.isEmpty() && !QDir(fresh).exists()) {
        const QDir legacy(QDir(appData).filePath(QStringLiteral("TenderBrowser")));
        if (legacy.exists()) {
            QDir().mkpath(fresh);
            for (const QString &name : {
                     QStringLiteral("config.ini"), QStringLiteral("browser.db"),
                     QStringLiteral("browser.db-wal"), QStringLiteral("browser.db-shm"),
                     QStringLiteral("routing.json"), QStringLiteral("session.json")}) {
                const QString src = legacy.filePath(name);
                if (QFileInfo::exists(src) && !QFileInfo::exists(QDir(fresh).filePath(name)))
                    QFile::copy(src, QDir(fresh).filePath(name));
            }
        }
    }
    return fresh;
}

int runRouteTest(const QString &configDir, const QString &url, const QString &outFile)
{
    const QSettings settings(QDir(configDir).filePath(QStringLiteral("config.ini")),
                             QSettings::IniFormat);
    const bool enabled = settings.value(QStringLiteral("routing.enabled"), true).toBool();
    tb::RouteRules rules;
    rules.setEnabled(enabled);
    QString loadError;
    rules.load(QDir(configDir).filePath(QStringLiteral("routing.json")), &loadError);

    QString input = url.trimmed();
    if (!input.isEmpty() && !input.contains(QLatin1String("://")))
        input = QStringLiteral("https://") + input;
    const tb::RouteTestResult r = rules.test(input, true);

    QJsonObject report;
    report.insert(QStringLiteral("url"), input);
    report.insert(QStringLiteral("routingEnabled"), enabled);
    report.insert(QStringLiteral("matched"), r.matched);
    report.insert(QStringLiteral("ruleId"), r.ruleId);
    report.insert(QStringLiteral("match"), tb::RouteRules::matchTypeName(r.match));
    report.insert(QStringLiteral("pattern"), r.pattern);
    report.insert(QStringLiteral("scope"), tb::RouteRules::scopeName(r.scope));
    report.insert(QStringLiteral("action"), tb::RouteRules::actionName(r.action));
    report.insert(QStringLiteral("actionLabel"), tb::RouteRules::actionLabel(r.action));
    report.insert(QStringLiteral("target"), r.target);
    report.insert(QStringLiteral("fallback"), r.fallback);
    if (!loadError.isEmpty())
        report.insert(QStringLiteral("loadError"), loadError);
    const QByteArray json = QJsonDocument(report).toJson(QJsonDocument::Indented);
    if (!outFile.isEmpty()) {
        QDir().mkpath(QFileInfo(outFile).absolutePath());
        QFile out(outFile);
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            out.write(json);
    }
    std::fwrite(json.constData(), 1, size_t(json.size()), stdout);
    std::fflush(stdout);
    return 0;
}

} // namespace

namespace {

bool readTakeoverHtml(const QString &configDir)
{
    const QSettings settings(QDir(configDir).filePath(QStringLiteral("config.ini")),
                             QSettings::IniFormat);
    return settings.value(QStringLiteral("assoc.takeoverHtml"), false).toBool();
}

QJsonObject assocProbeReport(const QString &configDir)
{
    tb::DefaultBrowser db;
    tb::DefaultBrowserProbe p = db.probe(tb::DefaultBrowser::exePath(), readTakeoverHtml(configDir));
    QJsonObject o = p.toJson();
    o.insert(QStringLiteral("timestamp"), QDateTime::currentDateTime().toString(Qt::ISODate));
    return o;
}

void writeAssocJson(const QString &path, const QJsonObject &object)
{
    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (!path.isEmpty()) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile out(path);
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            out.write(json);
    }
    std::fwrite(json.constData(), 1, size_t(json.size()), stdout);
    std::fflush(stdout);
}

int runSuggestProbe(const QString &configDir, const QString &text, const QString &engineOverride,
                    const QString &baseOverride, bool noProxy, const QString &proxyValue,
                    const QString &outFile)
{
    QSettings settings(QDir(configDir).filePath(QStringLiteral("config.ini")),
                       QSettings::IniFormat);
    QString engine = engineOverride.trimmed().toLower();
    if (engine.isEmpty())
        engine = settings.value(QStringLiteral("browser.searchEngine"), QStringLiteral("bing"))
                     .toString().trimmed().toLower();
    if (engine != QLatin1String("bing") && engine != QLatin1String("baidu")
        && engine != QLatin1String("google") && engine != QLatin1String("duckduckgo"))
        engine = QStringLiteral("bing");
    tb::ProxySettings proxy = tb::ProxySettings::load(settings);
    if (noProxy) {
        proxy.mode = QStringLiteral("direct");
    } else if (!proxyValue.isEmpty()) {
        const QUrl pu(proxyValue);
        proxy.mode = QStringLiteral("custom");
        proxy.host = pu.host();
        proxy.port = pu.port(8080);
    }
    tb::SuggestProvider provider;
    provider.setProxySettings(proxy);
    const QUrl base(baseOverride);
    if (!baseOverride.isEmpty())
        provider.setEndpointBaseOverride(base);

    const QUrl endpoint = baseOverride.isEmpty()
        ? tb::suggestEndpointUrl(engine, text)
        : tb::suggestEndpointUrlWithBase(engine, text, base);

    bool ok = false;
    bool done = false;
    QString error;
    QStringList suggestions;
    QElapsedTimer timer;
    timer.start();
    QEventLoop loop;
    QObject::connect(&provider, &tb::SuggestProvider::suggestionsReady, &loop,
                     [&](const QString &, const QString &, const QStringList &list) {
                         ok = true;
                         suggestions = list;
                         done = true;
                         loop.quit();
                     });
    QObject::connect(&provider, &tb::SuggestProvider::suggestionsFailed, &loop,
                     [&](const QString &, const QString &, const QString &err) {
                         error = err;
                         done = true;
                         loop.quit();
                     });
    QTimer::singleShot(6000, &loop, [&]() {
        error = QStringLiteral("probe timeout");
        done = true;
        loop.quit();
    });
    provider.request(engine, text);
    if (!done)
        loop.exec();

    QJsonArray arr;
    for (const QString &s : suggestions)
        arr.append(s);
    QJsonObject report;
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("engine"), engine);
    report.insert(QStringLiteral("query"), text);
    report.insert(QStringLiteral("endpoint"), endpoint.toString(QUrl::FullyEncoded));
    report.insert(QStringLiteral("elapsedMs"), double(timer.elapsed()));
    report.insert(QStringLiteral("ok"), ok);
    report.insert(QStringLiteral("suggestions"), arr);
    if (!error.isEmpty())
        report.insert(QStringLiteral("error"), error);
    writeAssocJson(outFile, report);
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Breezer"));
    QCoreApplication::setOrganizationName(QStringLiteral("Breezer"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.0"));
    SetCurrentProcessExplicitAppUserModelID(L"Breezer");
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/breezer.ico")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Breezer (M0 engine probe shell)"));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption openUrlOpt(QStringLiteral("open-url"),
                                        QStringLiteral("Open URL on launch"), QStringLiteral("url"));
    const QCommandLineOption newTabOpt(QStringLiteral("new-tab"),
                                       QStringLiteral("Open an extra background tab URL on launch"),
                                       QStringLiteral("url"));
    const QCommandLineOption tabsProbeOpt(QStringLiteral("tabs-probe"),
                                          QStringLiteral("Write tabs/suspend state JSON and exit"),
                                          QStringLiteral("file"));
    const QCommandLineOption tabsProbeDelayOpt(QStringLiteral("tabs-probe-delay"),
                                               QStringLiteral("Delay before --tabs-probe (ms)"),
                                               QStringLiteral("ms"));
    const QCommandLineOption suspendDelayOpt(QStringLiteral("suspend-delay"),
                                             QStringLiteral("Background tab suspend delay (ms, default 300000)"),
                                             QStringLiteral("ms"));
    const QCommandLineOption compatProbeOpt(QStringLiteral("compat-probe"),
                                            QStringLiteral("Run codec/API compat probe, write JSON, exit"),
                                            QStringLiteral("file"));
    const QCommandLineOption probeOpt(QStringLiteral("probe"),
                                      QStringLiteral("Write viewport/DPI/geometry report JSON and exit"),
                                      QStringLiteral("file"));
    const QCommandLineOption evalFileOpt(QStringLiteral("eval-file"),
                                         QStringLiteral("JS file to evaluate after load"),
                                         QStringLiteral("file"));
    const QCommandLineOption evalOutOpt(QStringLiteral("eval-out"),
                                        QStringLiteral("Output JSON for --eval-file"),
                                        QStringLiteral("file"));
    const QCommandLineOption evalDelayOpt(QStringLiteral("eval-delay"),
                                          QStringLiteral("Delay after load before eval (ms)"),
                                          QStringLiteral("ms"));
    const QCommandLineOption evalWaitOpt(QStringLiteral("eval-wait"),
                                         QStringLiteral("After --eval-file, wait N ms and evaluate again"),
                                         QStringLiteral("ms"));
    const QCommandLineOption clickSelectorOpt(QStringLiteral("click-selector"),
                                              QStringLiteral("CDP-click the first element matching CSS selector between evals"),
                                              QStringLiteral("css"));
    const QCommandLineOption grabWindowOpt(QStringLiteral("grab-window"),
                                           QStringLiteral("Window objectName to grab"),
                                           QStringLiteral("name"));
    const QCommandLineOption grabFileOpt(QStringLiteral("grab-file"),
                                         QStringLiteral("Output PNG path for --grab-window"),
                                         QStringLiteral("png"));
    const QCommandLineOption grabDelayOpt(QStringLiteral("grab-delay"),
                                          QStringLiteral("Delay before grab (ms)"),
                                          QStringLiteral("ms"));
    const QCommandLineOption quitAfterOpt(QStringLiteral("quit-after"),
                                          QStringLiteral("Quit after N ms (smoke tests)"),
                                          QStringLiteral("ms"));
    const QCommandLineOption configDirOpt(QStringLiteral("config-dir"),
                                          QStringLiteral("Config/profile root (default %APPDATA%/Breezer or BREEZER_CONFIG_DIR)"),
                                          QStringLiteral("dir"));
    const QCommandLineOption userDataDirOpt(QStringLiteral("user-data-dir"),
                                             QStringLiteral("WebView2 user data dir (default <config-dir>/WebView2)"),
                                             QStringLiteral("dir"));
    const QCommandLineOption proxyOpt(QStringLiteral("proxy"),
                                      QStringLiteral("Upstream proxy for WebView2 (--proxy-server=<url>)"),
                                      QStringLiteral("url"));
    const QCommandLineOption proxyBypassOpt(QStringLiteral("proxy-bypass"),
                                             QStringLiteral("Proxy bypass list (default localhost;127.0.0.1)"),
                                             QStringLiteral("list"));
    const QCommandLineOption noProxyOpt(QStringLiteral("no-proxy"),
                                        QStringLiteral("Force direct connection (--no-proxy-server)"));
    const QCommandLineOption autoplayOpt(QStringLiteral("autoplay"),
                                         QStringLiteral("Allow autoplay without user gesture (probe only)"));
    const QCommandLineOption routeProbeOpt(QStringLiteral("route-probe"),
                                           QStringLiteral("Run WebResourceRequested route probe, write JSON, exit"),
                                           QStringLiteral("file"));
    const QCommandLineOption routeHostOpt(QStringLiteral("route-host"),
                                          QStringLiteral("Intercepted host for --route-probe (default route.test)"),
                                          QStringLiteral("host"));
    const QCommandLineOption routeDirOpt(QStringLiteral("route-dir"),
                                         QStringLiteral("Local site root served for --route-probe"),
                                         QStringLiteral("dir"));
    const QCommandLineOption downloadTestOpt(QStringLiteral("download-test"),
                                             QStringLiteral("Open page and exercise DownloadStarting interception"),
                                             QStringLiteral("url"));
    const QCommandLineOption downloadOutOpt(QStringLiteral("download-out"),
                                            QStringLiteral("Download output directory"),
                                            QStringLiteral("dir"));
    const QCommandLineOption downloadJsonOpt(QStringLiteral("download-json"),
                                             QStringLiteral("Output JSON for --download-test"),
                                             QStringLiteral("file"));
    const QCommandLineOption downloadProbeOpt(QStringLiteral("download-probe"),
                                              QStringLiteral("Headless download probe for URL (no window)"),
                                              QStringLiteral("url"));
    const QCommandLineOption downloadProbeJsonOpt(QStringLiteral("download-probe-json"),
                                                  QStringLiteral("Output JSON for --download-probe"),
                                                  QStringLiteral("file"));
    const QCommandLineOption sha256Opt(QStringLiteral("sha256"),
                                       QStringLiteral("Expected sha256 for --download-probe"),
                                       QStringLiteral("hex"));
    const QCommandLineOption streamsOpt(QStringLiteral("streams"),
                                        QStringLiteral("Streams parameter (skeleton records it; default 4)"),
                                        QStringLiteral("n"));
    const QCommandLineOption openOpt(QStringLiteral("open"),
                                     QStringLiteral("Open a local file (HTML/PDF/etc.) or directory via the local static server"),
                                     QStringLiteral("path"));
    const QCommandLineOption routeTestOpt(QStringLiteral("route-test"),
                                          QStringLiteral("Test routing rules for a URL, print JSON and exit"),
                                          QStringLiteral("url"));
    const QCommandLineOption routeTestOutOpt(QStringLiteral("route-test-out"),
                                             QStringLiteral("Also write --route-test JSON to this file"),
                                             QStringLiteral("file"));
    const QCommandLineOption newWindowOpt(QStringLiteral("new-window"),
                                          QStringLiteral("Open a new window (optionally with URL)"),
                                          QStringLiteral("url"), QStringLiteral(""));
    const QCommandLineOption settingsOpt(QStringLiteral("settings"),
                                         QStringLiteral("Open the settings page"));
    const QCommandLineOption assocProbeOpt(QStringLiteral("assoc-probe"),
                                           QStringLiteral("Write default-browser association state JSON and exit"),
                                           QStringLiteral("file"));
    const QCommandLineOption registerAssocOpt(QStringLiteral("register-assoc"),
                                              QStringLiteral("Register HKCU capability keys, print JSON and exit"));
    const QCommandLineOption uninstallCleanupOpt(QStringLiteral("uninstall-cleanup"),
                                                 QStringLiteral("Remove Breezer HKCU association keys and exit"));
    const QCommandLineOption purgeOpt(QStringLiteral("purge"),
                                      QStringLiteral("With --uninstall-cleanup: also delete the config/user data directory"));
    const QCommandLineOption allowMultipleOpt(QStringLiteral("allow-multiple"),
                                              QStringLiteral("Do not join/forward to the existing instance"));
    const QCommandLineOption tenderPickerIpcOpt(QStringLiteral("tender-picker-ipc"),
                                                QStringLiteral("Tender picker IPC name (default Tender.Picker.v1 or BREEZER_TENDER_PICKER_IPC)"),
                                                QStringLiteral("name"));
    const QCommandLineOption suggestBaseOpt(QStringLiteral("suggest-base"),
                                            QStringLiteral("Override scheme/host/port of search-suggestion endpoints (tests)"),
                                            QStringLiteral("url"));
    const QCommandLineOption suggestProbeOpt(QStringLiteral("suggest-probe"),
                                             QStringLiteral("Query the configured search engine's suggestions, print JSON and exit"),
                                             QStringLiteral("text"));
    const QCommandLineOption suggestProbeOutOpt(QStringLiteral("suggest-probe-out"),
                                                QStringLiteral("Also write --suggest-probe JSON to this file"),
                                                QStringLiteral("file"));
    const QCommandLineOption suggestEngineOpt(QStringLiteral("suggest-engine"),
                                              QStringLiteral("Engine override for --suggest-probe (bing|baidu|google|duckduckgo)"),
                                              QStringLiteral("name"));

    parser.addOption(openUrlOpt);
    parser.addOption(newWindowOpt);
    parser.addOption(settingsOpt);
    parser.addOption(assocProbeOpt);
    parser.addOption(registerAssocOpt);
    parser.addOption(uninstallCleanupOpt);
    parser.addOption(purgeOpt);
    parser.addOption(allowMultipleOpt);
    parser.addOption(tenderPickerIpcOpt);
    parser.addOption(suggestBaseOpt);
    parser.addOption(suggestProbeOpt);
    parser.addOption(suggestProbeOutOpt);
    parser.addOption(suggestEngineOpt);
    parser.addOption(newTabOpt);
    parser.addOption(tabsProbeOpt);
    parser.addOption(tabsProbeDelayOpt);
    parser.addOption(suspendDelayOpt);
    parser.addOption(routeProbeOpt);
    parser.addOption(routeHostOpt);
    parser.addOption(routeDirOpt);
    parser.addOption(downloadTestOpt);
    parser.addOption(downloadOutOpt);
    parser.addOption(downloadJsonOpt);
    parser.addOption(downloadProbeOpt);
    parser.addOption(downloadProbeJsonOpt);
    parser.addOption(sha256Opt);
    parser.addOption(streamsOpt);
    parser.addOption(openOpt);
    parser.addOption(routeTestOpt);
    parser.addOption(routeTestOutOpt);
    parser.addOption(compatProbeOpt);
    parser.addOption(probeOpt);
    parser.addOption(evalFileOpt);
    parser.addOption(evalOutOpt);
    parser.addOption(evalDelayOpt);
    parser.addOption(evalWaitOpt);
    parser.addOption(clickSelectorOpt);
    parser.addOption(grabWindowOpt);
    parser.addOption(grabFileOpt);
    parser.addOption(grabDelayOpt);
    parser.addOption(quitAfterOpt);
    parser.addOption(configDirOpt);
    parser.addOption(userDataDirOpt);
    parser.addOption(proxyOpt);
    parser.addOption(proxyBypassOpt);
    parser.addOption(noProxyOpt);
    parser.addOption(autoplayOpt);
    parser.process(app);

    LaunchOptions options;
    const bool configDirExplicit =
        parser.isSet(configDirOpt) || qEnvironmentVariableIsSet("BREEZER_CONFIG_DIR")
        || qEnvironmentVariableIsSet("TENDER_BROWSER_CONFIG_DIR");
    options.defaultProfile = !configDirExplicit;
    options.configDir = parser.isSet(configDirOpt) ? parser.value(configDirOpt)
                                                   : defaultConfigDir();
    options.configDir = QDir::cleanPath(options.configDir);
    options.userDataDir = parser.isSet(userDataDirOpt)
        ? parser.value(userDataDirOpt)
        : QDir(options.configDir).filePath(QStringLiteral("WebView2"));
    options.userDataDir = QDir::cleanPath(options.userDataDir);

    if (parser.isSet(openUrlOpt))
        options.initialUrl = parser.value(openUrlOpt);
    if (parser.isSet(newWindowOpt)) {
        options.newWindowUrl = parser.value(newWindowOpt).trimmed();
        if (options.initialUrl.isEmpty() && !options.newWindowUrl.isEmpty())
            options.initialUrl = options.newWindowUrl;
    }
    options.showSettings = parser.isSet(settingsOpt);
    if (options.showSettings && options.initialUrl.isEmpty())
        options.initialUrl = QStringLiteral("breezer://settings");
    if (parser.isSet(tenderPickerIpcOpt))
        options.tenderPickerIpc = parser.value(tenderPickerIpcOpt).trimmed();
    if (parser.isSet(suggestBaseOpt))
        options.suggestEndpointBase = parser.value(suggestBaseOpt).trimmed();
    if (parser.isSet(newTabOpt))
        options.extraTabs = parser.values(newTabOpt);
    if (parser.isSet(tabsProbeOpt))
        options.tabsProbeFile = QDir::cleanPath(parser.value(tabsProbeOpt));
    if (parser.isSet(tabsProbeDelayOpt))
        options.tabsProbeDelayMs = parser.value(tabsProbeDelayOpt).toInt();
    if (parser.isSet(suspendDelayOpt))
        options.suspendDelayMs = parser.value(suspendDelayOpt).toInt();
    if (parser.isSet(compatProbeOpt))
        options.compatProbeFile = QDir::cleanPath(parser.value(compatProbeOpt));
    if (parser.isSet(probeOpt))
        options.probeFile = QDir::cleanPath(parser.value(probeOpt));
    if (parser.isSet(evalFileOpt))
        options.evalFile = QDir::cleanPath(parser.value(evalFileOpt));
    if (parser.isSet(evalOutOpt))
        options.evalOutFile = QDir::cleanPath(parser.value(evalOutOpt));
    if (parser.isSet(evalDelayOpt))
        options.evalDelayMs = parser.value(evalDelayOpt).toInt();
    if (parser.isSet(evalWaitOpt))
        options.evalRepeatDelayMs = parser.value(evalWaitOpt).toInt();
    if (parser.isSet(clickSelectorOpt))
        options.clickSelector = parser.value(clickSelectorOpt);
    if (parser.isSet(grabWindowOpt) && parser.isSet(grabFileOpt))
        options.grabFile = QDir::cleanPath(parser.value(grabFileOpt));
    if (parser.isSet(grabDelayOpt))
        options.grabDelayMs = parser.value(grabDelayOpt).toInt();
    if (parser.isSet(quitAfterOpt))
        options.quitAfterMs = parser.value(quitAfterOpt).toInt();
    if (parser.isSet(routeProbeOpt))
        options.routeProbeFile = QDir::cleanPath(parser.value(routeProbeOpt));
    if (parser.isSet(routeHostOpt))
        options.routeHost = parser.value(routeHostOpt);
    if (parser.isSet(routeDirOpt))
        options.routeDir = QDir::cleanPath(parser.value(routeDirOpt));
    if (parser.isSet(openOpt))
        options.openPath = QDir::cleanPath(parser.value(openOpt));
    if (parser.isSet(downloadOutOpt))
        options.downloadOutDir = QDir::cleanPath(parser.value(downloadOutOpt));
    if (parser.isSet(downloadJsonOpt))
        options.downloadJsonFile = QDir::cleanPath(parser.value(downloadJsonOpt));
    if (parser.isSet(downloadTestOpt)) {
        options.downloadTest = true;
        options.initialUrl = parser.value(downloadTestOpt);
    }

    if (parser.isSet(noProxyOpt)) {
        options.browserArguments << QStringLiteral("--no-proxy-server");
    } else if (parser.isSet(proxyOpt)) {
        options.browserArguments
            << (QStringLiteral("--proxy-server=") + parser.value(proxyOpt));
        const QString bypass = parser.isSet(proxyBypassOpt)
            ? parser.value(proxyBypassOpt)
            : QStringLiteral("localhost;127.0.0.1");
        options.browserArguments
            << (QStringLiteral("--proxy-bypass-list=") + bypass);
    }
    if (parser.isSet(autoplayOpt))
        options.browserArguments << QStringLiteral("--autoplay-policy=no-user-gesture-required");

    if (parser.isSet(suggestProbeOpt)) {
        return runSuggestProbe(options.configDir,
                               parser.value(suggestProbeOpt),
                               parser.isSet(suggestEngineOpt) ? parser.value(suggestEngineOpt) : QString(),
                               options.suggestEndpointBase,
                               parser.isSet(noProxyOpt),
                               parser.isSet(proxyOpt) ? parser.value(proxyOpt) : QString(),
                               parser.isSet(suggestProbeOutOpt)
                                   ? QDir::cleanPath(parser.value(suggestProbeOutOpt))
                                   : QString());
    }

    if (parser.isSet(downloadProbeOpt)) {
        const QUrl url(parser.value(downloadProbeOpt));
        if (!url.isValid()) {
            qWarning("Breezer: invalid --download-probe URL");
            return 1;
        }
        const QString outDir = parser.isSet(downloadOutOpt)
            ? QDir::cleanPath(parser.value(downloadOutOpt))
            : QDir(options.configDir).filePath(QStringLiteral("downloads"));
        const QString jsonPath = parser.isSet(downloadProbeJsonOpt)
            ? QDir::cleanPath(parser.value(downloadProbeJsonOpt))
            : QDir(outDir).filePath(QStringLiteral("download-probe.json"));
        const int streams = parser.isSet(streamsOpt) ? parser.value(streamsOpt).toInt() : 4;
        const QString proxyValue = parser.isSet(proxyOpt) ? parser.value(proxyOpt) : QString();
        return runHeadlessDownload(url, outDir, jsonPath, streams,
                                   parser.isSet(sha256Opt) ? parser.value(sha256Opt) : QString(),
                                   parser.isSet(noProxyOpt), proxyValue);
    }

    if (parser.isSet(routeTestOpt)) {
        return runRouteTest(options.configDir, parser.value(routeTestOpt),
                            parser.isSet(routeTestOutOpt)
                                ? QDir::cleanPath(parser.value(routeTestOutOpt))
                                : QString());
    }

    // ---- M6: default-browser registry actions (HKCU only, exit) ----
    if (parser.isSet(assocProbeOpt)) {
        const QJsonObject o = assocProbeReport(options.configDir);
        writeAssocJson(QDir::cleanPath(parser.value(assocProbeOpt)), o);
        return 0;
    }
    if (parser.isSet(registerAssocOpt)) {
        tb::DefaultBrowser db;
        QString err;
        const bool ok = db.registerCapabilities(tb::DefaultBrowser::exePath(),
                                                readTakeoverHtml(options.configDir), &err);
        QJsonObject o = assocProbeReport(options.configDir);
        o.insert(QStringLiteral("registered"), ok);
        if (!err.isEmpty())
            o.insert(QStringLiteral("error"), err);
        writeAssocJson(QString(), o);
        return ok ? 0 : 1;
    }
    if (parser.isSet(uninstallCleanupOpt)) {
        tb::DefaultBrowser db;
        QString err;
        const bool ok = db.unregisterAll(&err);
        bool purged = false;
        if (parser.isSet(purgeOpt))
            purged = QDir(options.configDir).removeRecursively();
        QJsonObject o;
        o.insert(QStringLiteral("cleaned"), ok);
        o.insert(QStringLiteral("purged"), purged);
        o.insert(QStringLiteral("configDir"), options.configDir);
        if (!err.isEmpty())
            o.insert(QStringLiteral("error"), err);
        writeAssocJson(QString(), o);
        return ok ? 0 : 1;
    }

    // ---- M6: single instance (QLocalServer) + forward messages ----
    QList<tb::SecondInstanceMessage> forwardMsgs;
    const bool explicitRequest = parser.isSet(openUrlOpt) || !options.openPath.isEmpty()
        || parser.isSet(newTabOpt) || parser.isSet(newWindowOpt) || options.showSettings;
    if (parser.isSet(openUrlOpt) && tb::isAllowedForwardUrl(options.initialUrl))
        forwardMsgs.append({tb::SecondInstanceMessage::OpenUrl, options.initialUrl});
    if (!options.openPath.isEmpty() && QFileInfo::exists(options.openPath))
        forwardMsgs.append({tb::SecondInstanceMessage::OpenPath, options.openPath});
    for (const QString &url : options.extraTabs) {
        if (tb::isAllowedForwardUrl(url))
            forwardMsgs.append({tb::SecondInstanceMessage::NewTab, url});
    }
    if (parser.isSet(newWindowOpt)) {
        const QString &u = options.newWindowUrl;
        if (u.isEmpty() || tb::isAllowedForwardUrl(u))
            forwardMsgs.append({tb::SecondInstanceMessage::NewWindow, u});
    }
    if (options.showSettings)
        forwardMsgs.append({tb::SecondInstanceMessage::Settings, QString()});
    if (forwardMsgs.isEmpty() && !explicitRequest)
        forwardMsgs.append({tb::SecondInstanceMessage::Activate, QString()});

    const bool uiProbe = parser.isSet(compatProbeOpt) || parser.isSet(probeOpt)
        || parser.isSet(tabsProbeOpt) || parser.isSet(evalFileOpt)
        || parser.isSet(routeProbeOpt) || parser.isSet(downloadTestOpt)
        || parser.isSet(grabWindowOpt) || parser.isSet(routeTestOpt)
        || options.quitAfterMs > 0;
    const bool useSingleInstance = !uiProbe && !parser.isSet(allowMultipleOpt)
        && !(explicitRequest && forwardMsgs.isEmpty());

    QLocalServer server;
    bool serverListening = false;
    if (useSingleInstance) {
        const QString serverName = tb::instanceServerName(options.configDir, options.defaultProfile);
        QLocalSocket probe;
        probe.connectToServer(serverName);
        if (probe.waitForConnected(200)) {
            AllowSetForegroundWindow(ASFW_ANY);
            QString payload;
            for (const tb::SecondInstanceMessage &m : forwardMsgs)
                payload += tb::formatSecondInstanceLine(m.kind, m.value) + QLatin1Char('\n');
            probe.write(payload.toUtf8());
            probe.flush();
            probe.waitForBytesWritten(300);
            return 0;
        }
        server.setSocketOptions(QLocalServer::UserAccessOption);
        QLocalServer::removeServer(serverName);
        serverListening = server.listen(serverName);
        if (!serverListening)
            qWarning().noquote() << "Breezer: single-instance listen failed:"
                                 << server.errorString();
    }

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOwned = SUCCEEDED(comHr);

    ShellController controller(options);
    if (!controller.start()) {
        if (comOwned)
            CoUninitialize();
        return 1;
    }
    if (serverListening) {
        QObject::connect(&server, &QLocalServer::newConnection, &controller,
                         [&server, &controller]() {
                             while (QLocalSocket *sock = server.nextPendingConnection()) {
                                 sock->waitForReadyRead(150);
                                 const QString msg = QString::fromUtf8(sock->readAll());
                                 controller.handleSecondInstance(msg);
                                 sock->deleteLater();
                             }
                         });
    }
    const int rc = app.exec();
    controller.shutdown();
    if (comOwned)
        CoUninitialize();
    return rc;
}
