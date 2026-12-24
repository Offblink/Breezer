#include "shell/ShellController.h"

#include "core/CompatProbe.h"
#include "core/ProbeParse.h"
#include "engine/WebView2Engine.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QScreen>
#include <QSet>
#include <QTimer>
#include <QWindow>

#include <dwmapi.h>
#include <windows.h>

namespace {

QJsonArray rectArray(const QRect &r)
{
    return QJsonArray{r.x(), r.y(), r.width(), r.height()};
}

QJsonArray rectFArray(const QRectF &r)
{
    return QJsonArray{r.x(), r.y(), r.width(), r.height()};
}

bool imageLooksBlank(const QImage &img)
{
    if (img.isNull())
        return true;
    int lit = 0;
    int samples = 0;
    const int stepX = qMax(1, img.width() / 64);
    const int stepY = qMax(1, img.height() / 64);
    for (int y = 0; y < img.height(); y += stepY) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += stepX) {
            ++samples;
            const QRgb c = row[x];
            if (qRed(c) > 4 || qGreen(c) > 4 || qBlue(c) > 4)
                ++lit;
        }
    }
    return samples == 0 || lit * 100 < samples;
}

QImage copyDib(const void *bits, int w, int h)
{
    QImage img(w, h, QImage::Format_RGB32);
    const auto *src = static_cast<const uchar *>(bits);
    for (int row = 0; row < h; ++row) {
        memcpy(img.scanLine(row), src + static_cast<size_t>(row) * w * 4,
               static_cast<size_t>(w) * 4);
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(row));
        for (int x = 0; x < w; ++x)
            line[x] |= 0xFF000000u;
    }
    return img;
}

QRect extendedFrame(HWND hwnd)
{
    RECT r{};
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) {
        if (r.right > r.left && r.bottom > r.top)
            return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
    }
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    return QRect(wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top);
}

QImage captureScreenRect(const QRect &r)
{
    if (r.width() <= 0 || r.height() <= 0)
        return QImage();
    HDC screen = GetDC(nullptr);
    if (!screen)
        return QImage();
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = r.width();
    bmi.bmiHeader.biHeight = -r.height();
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    QImage result;
    if (mem && bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        BitBlt(mem, 0, 0, r.width(), r.height(), screen, r.x(), r.y(), SRCCOPY);
        GdiFlush();
        result = copyDib(bits, r.width(), r.height());
        SelectObject(mem, old);
    }
    if (bmp)
        DeleteObject(bmp);
    if (mem)
        DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return result;
}

QImage capturePrintWindow(HWND hwnd, const QRect &frame)
{
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr))
        return QImage();
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    if (w <= 0 || h <= 0)
        return QImage();
    HDC screen = GetDC(nullptr);
    if (!screen)
        return QImage();
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    QImage result;
    if (mem && bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        const BOOL ok = PrintWindow(hwnd, mem, PW_RENDERFULLCONTENT);
        GdiFlush();
        if (ok) {
            QImage shot = copyDib(bits, w, h);
            if (!imageLooksBlank(shot)) {
                const QPoint offset = frame.topLeft() - QPoint(wr.left, wr.top);
                result = shot.copy(QRect(offset, frame.size()).intersected(shot.rect()));
            }
        }
        SelectObject(mem, old);
    }
    if (bmp)
        DeleteObject(bmp);
    if (mem)
        DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return result;
}

} // namespace

ShellController::ShellController(const LaunchOptions &options, QObject *parent)
    : QObject(parent)
    , m_options(options)
{
}

ShellController::~ShellController()
{
    shutdown();
    delete m_qml;
    m_qml = nullptr;
}

bool ShellController::start()
{
    m_qml = new QQmlApplicationEngine(this);
    m_qml->rootContext()->setContextProperty(QStringLiteral("browser"), this);
    m_qml->loadFromModule(QStringLiteral("TenderBrowser"), QStringLiteral("BrowserWindow"));
    if (m_qml->rootObjects().isEmpty()) {
        qWarning() << "TenderBrowser: failed to load BrowserWindow.qml";
        return false;
    }
    m_window = qobject_cast<QQuickWindow *>(m_qml->rootObjects().constFirst());
    if (!m_window) {
        qWarning() << "TenderBrowser: root object is not a QQuickWindow";
        return false;
    }

    m_window->show();
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    // QML surface draws the 28px corner (same as Tender FileWindow); disable
    // DWM's own 8px rounding and border so no second outline appears.
    const DWORD cornerPref = 1; // DWMWCP_DONOTROUND
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref,
                          sizeof(cornerPref));
    const DWORD borderColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &borderColor, sizeof(borderColor));

    connect(m_window, &QQuickWindow::screenChanged, this, [this](QScreen *) {
        applyBounds();
        applyWindowRegion();
    });
    connect(m_window, &QQuickWindow::widthChanged, this, [this](int) { applyWindowRegion(); });
    connect(m_window, &QQuickWindow::heightChanged, this, [this](int) { applyWindowRegion(); });
    connect(m_window, &QQuickWindow::windowStateChanged, this,
            [this](Qt::WindowState) { applyWindowRegion(); });
    applyWindowRegion();

    m_engine = new WebView2Engine(this);
    connect(m_engine, &BrowserEngine::ready, this, &ShellController::onEngineReady);
    connect(m_engine, &BrowserEngine::urlChanged, this, &ShellController::onUrlChanged);
    connect(m_engine, &BrowserEngine::titleChanged, this, &ShellController::onTitleChanged);
    connect(m_engine, &BrowserEngine::loadingChanged, this, [this](bool loading) {
        if (m_loading == loading)
            return;
        m_loading = loading;
        emit loadingChanged();
    });
    connect(m_engine, &BrowserEngine::historyChanged, this,
            [this](bool back, bool forward) {
                if (m_canGoBack == back && m_canGoForward == forward)
                    return;
                m_canGoBack = back;
                m_canGoForward = forward;
                emit historyChanged();
            });
    connect(m_engine, &BrowserEngine::navigationCompleted, this,
            &ShellController::onNavigationCompleted);
    connect(m_engine, &BrowserEngine::failed, this, [this](const QString &message) {
        qWarning().noquote() << "TenderBrowser engine error:" << message;
    });

    if (!m_options.routeProbeFile.isEmpty())
        m_engine->configureRouteProbe(m_options.routeHost, m_options.routeDir);
    if (m_options.downloadTest)
        m_engine->enableDownloadProbe(m_options.downloadOutDir);

    QTimer::singleShot(0, this, [this, hwnd]() {
        m_engine->initialize(reinterpret_cast<void *>(hwnd), m_options.userDataDir,
                             m_options.browserArguments);
    });

    if (m_options.quitAfterMs > 0) {
        QTimer::singleShot(m_options.quitAfterMs, this, [this]() { finishAndQuit(); });
    }
    if (!m_options.grabFile.isEmpty()) {
        QTimer::singleShot(m_options.grabDelayMs, this, [this]() { runGrab(); });
    }
    return true;
}

void ShellController::shutdown()
{
    if (m_shutdown)
        return;
    m_shutdown = true;
    if (m_engine) {
        m_engine->close();
    }
    if (m_window) {
        m_window->hide();
    }
}

void ShellController::applyBounds()
{
    if (!m_window || !m_engine)
        return;
    const qreal dpr = m_window->devicePixelRatio();
    m_engine->setBounds(tb::logicalToPhysical(m_contentLogical, dpr), dpr);
}

void ShellController::applyWindowRegion()
{
    if (!m_window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd)
        return;
    const bool maximized = (m_window->windowStates() & Qt::WindowMaximized) != 0;
    if (maximized) {
        SetWindowRgn(hwnd, nullptr, TRUE);
        return;
    }
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr))
        return;
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    const int radius = qRound(28.0 * m_window->devicePixelRatio());
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius * 2, radius * 2);
    if (!rgn)
        return;
    // The WebView2 child HWND does not know about QML's rounded surface; the
    // window region clips every child (content included) to the 28px corner.
    if (!SetWindowRgn(hwnd, rgn, TRUE))
        DeleteObject(rgn);
}

void ShellController::updateContentGeometry(qreal x, qreal y, qreal w, qreal h)
{
    m_contentLogical = QRectF(x, y, w, h);
    applyBounds();
}

void ShellController::navigateRequested(const QString &text)
{
    QString input = text.trimmed();
    if (input.isEmpty())
        return;
    const bool hasScheme = input.contains(QLatin1String("://"))
        || input.startsWith(QLatin1String("about:"), Qt::CaseInsensitive);
    if (!hasScheme)
        input = QStringLiteral("https://") + input;
    m_engine->navigate(input);
}

void ShellController::goBack()
{
    m_engine->back();
}

void ShellController::goForward()
{
    m_engine->forward();
}

void ShellController::reload()
{
    m_engine->reload(false);
}

void ShellController::stopLoading()
{
    m_engine->stop();
}

void ShellController::onEngineReady()
{
    applyBounds();
    QString target = m_options.initialUrl;
    if (!m_options.routeProbeFile.isEmpty())
        target = QStringLiteral("http://%1/index.html").arg(m_options.routeHost);
    if (target.isEmpty())
        target = QStringLiteral("about:blank");
    m_engine->navigate(target);
}

void ShellController::onUrlChanged(const QString &url)
{
    if (m_url == url)
        return;
    m_url = url;
    emit urlChanged();
}

void ShellController::onTitleChanged(const QString &title)
{
    if (m_title == title)
        return;
    m_title = title;
    emit titleChanged();
}

void ShellController::onNavigationCompleted(bool success, int webErrorStatus,
                                            const QString &error)
{
    Q_UNUSED(error);
    m_lastNavSuccess = success;
    m_lastNavError = webErrorStatus;
    if (m_probeScheduled)
        return;
    const bool hasProbe = !m_options.compatProbeFile.isEmpty()
        || !m_options.probeFile.isEmpty() || !m_options.evalFile.isEmpty()
        || !m_options.routeProbeFile.isEmpty() || m_options.downloadTest;
    if (!hasProbe)
        return;
    m_probeScheduled = true;

    if (!m_options.routeProbeFile.isEmpty()) {
        QTimer::singleShot(qMax(m_options.evalDelayMs, 3000), this,
                           [this]() { runRouteProbe(); });
        return;
    }
    if (m_options.downloadTest) {
        QTimer::singleShot(qMax(m_options.evalDelayMs, 2500), this,
                           [this]() { runDownloadTest(); });
        return;
    }

    const QString kind = !m_options.compatProbeFile.isEmpty()
        ? QStringLiteral("compat")
        : (!m_options.probeFile.isEmpty() ? QStringLiteral("viewport") : QStringLiteral("eval"));
    const int delay = kind == QLatin1String("eval") ? m_options.evalDelayMs : 300;
    QTimer::singleShot(delay, this, [this, kind, success, webErrorStatus]() {
        Q_UNUSED(success);
        Q_UNUSED(webErrorStatus);
        if (kind == QLatin1String("compat"))
            runCompatProbe();
        else if (kind == QLatin1String("viewport"))
            runViewportProbe();
        else
            runEvalProbe();
    });
}

QJsonObject ShellController::geometryReport() const
{
    QJsonObject window;
    if (m_window) {
        window.insert(QStringLiteral("geometryLogical"),
                      QJsonArray{m_window->x(), m_window->y(), m_window->width(),
                                 m_window->height()});
        const qreal dpr = m_window->devicePixelRatio();
        window.insert(QStringLiteral("devicePixelRatio"), dpr);
        window.insert(QStringLiteral("physicalSize"),
                      QJsonArray{qRound(m_window->width() * dpr),
                                 qRound(m_window->height() * dpr)});
        window.insert(QStringLiteral("visible"), m_window->isVisible());
    }
    const qreal dpr = m_window ? m_window->devicePixelRatio() : 1.0;
    const QRect physical = tb::logicalToPhysical(m_contentLogical, dpr);
    QJsonObject content;
    content.insert(QStringLiteral("logical"), rectFArray(m_contentLogical));
    content.insert(QStringLiteral("physical"), rectArray(physical));
    content.insert(QStringLiteral("controllerBounds"),
                   m_engine ? rectArray(m_engine->controllerBounds()) : QJsonArray());

    QJsonObject report;
    report.insert(QStringLiteral("runtime"), m_engine ? m_engine->runtimeVersion() : QString());
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("url"), m_url);
    QJsonObject nav;
    nav.insert(QStringLiteral("success"), m_lastNavSuccess);
    nav.insert(QStringLiteral("webErrorStatus"), m_lastNavError);
    report.insert(QStringLiteral("navigation"), nav);
    report.insert(QStringLiteral("window"), window);
    report.insert(QStringLiteral("content"), content);
    return report;
}

bool ShellController::writeJson(const QString &path, const QJsonObject &object)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        qWarning() << "TenderBrowser: cannot create dir for" << path;
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning() << "TenderBrowser: cannot write" << path;
        return false;
    }
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    return true;
}

void ShellController::runCompatProbe()
{
    m_engine->executeScript(tb::compatProbeScript(),
                            [this](const QString &raw, bool ok) {
        QJsonObject report = geometryReport();
        report.insert(QStringLiteral("probe"), QStringLiteral("compat"));
        report.insert(QStringLiteral("ok"), ok);
        report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(raw));
        if (!ok)
            report.insert(QStringLiteral("raw"), raw);
        writeJson(m_options.compatProbeFile, report);
        finishAndQuit();
    });
}

void ShellController::runViewportProbe()
{
    m_engine->executeScript(tb::viewportProbeScript(),
                            [this](const QString &raw, bool ok) {
        QJsonObject report = geometryReport();
        report.insert(QStringLiteral("probe"), QStringLiteral("viewport"));
        report.insert(QStringLiteral("ok"), ok);
        report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(raw));
        if (!ok)
            report.insert(QStringLiteral("raw"), raw);
        writeJson(m_options.probeFile, report);
        finishAndQuit();
    });
}

void ShellController::runEvalProbe()
{
    QFile scriptFile(m_options.evalFile);
    if (!scriptFile.open(QIODevice::ReadOnly)) {
        qWarning() << "TenderBrowser: cannot read eval script" << m_options.evalFile;
        finishAndQuit();
        return;
    }
    const QString script = QString::fromUtf8(scriptFile.readAll());
    m_engine->executeScript(script, [this, script](const QString &raw, bool ok) {
        auto writeReport = [this](const QString &rawFirst, bool okFirst,
                                  const QString &rawSecond, bool okSecond) {
            QJsonObject report;
            report.insert(QStringLiteral("timestamp"),
                          QDateTime::currentDateTime().toString(Qt::ISODate));
            report.insert(QStringLiteral("url"), m_url);
            QJsonObject nav;
            nav.insert(QStringLiteral("success"), m_lastNavSuccess);
            nav.insert(QStringLiteral("webErrorStatus"), m_lastNavError);
            report.insert(QStringLiteral("navigation"), nav);
            report.insert(QStringLiteral("ok"), okFirst);
            report.insert(QStringLiteral("raw"), rawFirst);
            report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(rawFirst));
            if (!rawSecond.isNull()) {
                report.insert(QStringLiteral("okSecond"), okSecond);
                report.insert(QStringLiteral("rawSecond"), rawSecond);
                report.insert(QStringLiteral("resultSecond"),
                              tb::decodeExecuteScriptResult(rawSecond));
            }
            if (!m_options.evalOutFile.isEmpty())
                writeJson(m_options.evalOutFile, report);
        };
        auto runSecond = [this, script, raw, ok, writeReport]() {
            const int wait = m_options.evalRepeatDelayMs > 0 ? m_options.evalRepeatDelayMs : 1500;
            QTimer::singleShot(wait, this, [this, script, raw, ok, writeReport]() {
                if (m_finished)
                    return;
                m_engine->executeScript(script, [this, raw, ok, writeReport](
                                                      const QString &raw2, bool ok2) {
                    writeReport(raw, ok, raw2, ok2);
                    finishAndQuit();
                });
            });
        };
        if (m_options.evalRepeatDelayMs <= 0 && m_options.clickSelector.isEmpty()) {
            writeReport(raw, ok, QString(), false);
            finishAndQuit();
            return;
        }
        if (m_options.clickSelector.isEmpty()) {
            runSecond();
            return;
        }
        const QString selectorJson = QString::fromUtf8(
            QJsonDocument(QJsonArray{m_options.clickSelector}).toJson(QJsonDocument::Compact));
        const QString rectScript = QStringLiteral(
            "(function(){var e=document.querySelector(%1); if(!e) return JSON.stringify({found:false});"
            "var r=e.getBoundingClientRect();"
            "return JSON.stringify({found:true,x:r.x+r.width/2,y:r.y+r.height/2});})()")
            .arg(selectorJson);
        m_engine->executeScript(rectScript, [this, raw, ok, runSecond](
                                                 const QString &rawRect, bool okRect) {
            const QJsonObject rect = okRect
                ? tb::decodeExecuteScriptResult(rawRect).toObject()
                : QJsonObject();
            if (!rect.value(QStringLiteral("found")).toBool()) {
                runSecond();
                return;
            }
            m_engine->clickAt(rect.value(QStringLiteral("x")).toDouble(),
                              rect.value(QStringLiteral("y")).toDouble(),
                              [runSecond](bool) { runSecond(); });
        });
    });
}

void ShellController::runGrab()
{
    if (m_finished || !m_window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    SetForegroundWindow(hwnd);
    QCoreApplication::processEvents();
    Sleep(180);
    QCoreApplication::processEvents();

    const QRect frame = extendedFrame(hwnd);
    QImage img = captureScreenRect(frame);
    if (img.isNull() || imageLooksBlank(img))
        img = capturePrintWindow(hwnd, frame);

    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    if (img.isNull()) {
        qWarning() << "TenderBrowser: window capture failed";
    } else if (!QDir().mkpath(QFileInfo(m_options.grabFile).absolutePath())
               || !img.save(m_options.grabFile)) {
        qWarning() << "TenderBrowser: cannot save grab" << m_options.grabFile;
    } else {
        qInfo().noquote() << "TenderBrowser: grabbed" << m_options.grabFile
                          << img.width() << "x" << img.height();
    }
    finishAndQuit();
}

void ShellController::runRouteProbe()
{
    const QString script = QStringLiteral(
        "(function(){ return JSON.stringify(window.__routeProbe || {pending:true,"
        "title: document.title, href: location.href}); })()");
    m_engine->executeScript(script, [this](const QString &raw, bool ok) {
        QJsonObject report = geometryReport();
        report.insert(QStringLiteral("probe"), QStringLiteral("route"));
        report.insert(QStringLiteral("ok"), ok);
        report.insert(QStringLiteral("routeHost"), m_options.routeHost);
        report.insert(QStringLiteral("routeDir"), m_options.routeDir);
        report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(raw));
        report.insert(QStringLiteral("routeLog"), m_engine->routeLog());
        writeJson(m_options.routeProbeFile, report);
        finishAndQuit();
    });
}

void ShellController::runDownloadTest()
{
    auto startPolling = [this]() {
        m_downloadStartMs = QDateTime::currentMSecsSinceEpoch();
        pollDownloadTest(0);
    };
    if (!m_options.evalFile.isEmpty()) {
        QFile scriptFile(m_options.evalFile);
        if (scriptFile.open(QIODevice::ReadOnly)) {
            const QString script = QString::fromUtf8(scriptFile.readAll());
            m_engine->executeScript(script, [startPolling](const QString &, bool) {
                startPolling();
            });
            return;
        }
    }
    startPolling();
}

void ShellController::pollDownloadTest(int quiet)
{
    if (m_finished)
        return;
    const bool active = m_engine->hasActiveDownloads();
    quiet = active ? 0 : quiet + 1;
    const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - m_downloadStartMs;
    if ((quiet >= 3 && elapsed >= 800) || elapsed >= 30000) {
        writeDownloadReport(active);
        finishAndQuit();
        return;
    }
    QTimer::singleShot(300, this, [this, quiet]() { pollDownloadTest(quiet); });
}

void ShellController::writeDownloadReport(bool stillActive)
{
    const QJsonArray events = m_engine->downloadEvents();
    QJsonObject report;
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("url"), m_url);
    report.insert(QStringLiteral("outDir"), m_options.downloadOutDir);
    report.insert(QStringLiteral("events"), events);
    report.insert(QStringLiteral("stillActive"), stillActive);

    QJsonArray files;
    QSet<QString> seen;
    for (const QJsonValue &value : events) {
        const QJsonObject ev = value.toObject();
        if (ev.value(QStringLiteral("kind")).toString() != QLatin1String("done"))
            continue;
        const QString path = ev.value(QStringLiteral("path")).toString();
        if (path.isEmpty() || seen.contains(path))
            continue;
        seen.insert(path);
        QJsonObject f;
        f.insert(QStringLiteral("name"), QFileInfo(path).fileName());
        f.insert(QStringLiteral("path"), path);
        f.insert(QStringLiteral("size"),
                 QFileInfo::exists(path) ? QFileInfo(path).size() : 0);
        f.insert(QStringLiteral("sha256"), ev.value(QStringLiteral("sha256")).toString());
        f.insert(QStringLiteral("via"), ev.value(QStringLiteral("via")).toString());
        files.append(f);
    }
    report.insert(QStringLiteral("files"), files);

    QJsonArray parts;
    QDir dir(m_options.downloadOutDir);
    for (const QString &name : dir.entryList(QStringList{QStringLiteral("*.part")}, QDir::Files))
        parts.append(name);
    report.insert(QStringLiteral("leftoverParts"), parts);
    writeJson(m_options.downloadJsonFile, report);
}

void ShellController::finishAndQuit()
{
    if (m_finished)
        return;
    m_finished = true;
    shutdown();
    QTimer::singleShot(350, qApp, []() { QCoreApplication::quit(); });
}
