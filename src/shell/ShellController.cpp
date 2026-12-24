#include "shell/ShellController.h"

#include "core/BrowserStore.h"
#include "core/CompatProbe.h"
#include "core/Omnibox.h"
#include "core/ProbeParse.h"
#include "engine/WebView2Engine.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTimer>
#include <QUrl>
#include <QWindow>

#include <dwmapi.h>
#include <windows.h>

namespace {

const int kZoomSteps[] = {25, 33, 50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300, 400, 500};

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

QString pageTitle(const QString &page)
{
    if (page == QLatin1String("newtab"))
        return QStringLiteral("新标签页");
    if (page == QLatin1String("settings"))
        return QStringLiteral("设置");
    if (page == QLatin1String("downloads"))
        return QStringLiteral("下载");
    return page;
}

QString tabLetter(const QString &title, const QString &url, const QString &internal)
{
    if (internal == QLatin1String("newtab"))
        return QStringLiteral("T");
    if (internal == QLatin1String("settings"))
        return QStringLiteral("设");
    if (internal == QLatin1String("downloads"))
        return QStringLiteral("下");
    QString host = QUrl(url).host();
    if (host.startsWith(QLatin1String("www.")))
        host = host.mid(4);
    if (!host.isEmpty())
        return host.left(1).toUpper();
    const QString t = title.trimmed();
    return t.isEmpty() ? QStringLiteral("·") : t.left(1).toUpper();
}

QString titleForUrl(const QString &url)
{
    const QUrl u(url);
    if (!u.host().isEmpty())
        return u.host();
    if (u.scheme() == QLatin1String("file"))
        return QFileInfo(u.toLocalFile()).fileName().isEmpty() ? QStringLiteral("本地文件")
                                                               : QFileInfo(u.toLocalFile()).fileName();
    return url;
}

QString defaultDownloadDir()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty())
        dir = QDir(QDir::homePath()).filePath(QStringLiteral("Downloads"));
    return QDir::cleanPath(dir);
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

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

bool ShellController::start()
{
    m_store = new BrowserStore(this);
    QString storeError;
    if (!m_store->open(QDir(m_options.configDir).filePath(QStringLiteral("browser.db")), &storeError))
        qWarning().noquote() << "TenderBrowser: store open failed:" << storeError;
    m_settings = std::make_unique<QSettings>(
        QDir(m_options.configDir).filePath(QStringLiteral("config.ini")), QSettings::IniFormat);
    loadSettings();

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
    connect(m_window, &QQuickWindow::widthChanged, this, [this](int) {
        applyBounds();
        applyWindowRegion();
    });
    connect(m_window, &QQuickWindow::heightChanged, this, [this](int) {
        applyBounds();
        applyWindowRegion();
    });
    connect(m_window, &QQuickWindow::windowStateChanged, this, [this](Qt::WindowState s) {
        applyWindowRegion();
        const bool fs = s == Qt::WindowFullScreen;
        if (fs != m_fullScreen) {
            m_fullScreen = fs;
            emit fullScreenChanged();
        }
    });
    applyWindowRegion();

    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            [this](Qt::ColorScheme) {
                if (m_themeMode == QLatin1String("system"))
                    emit settingsChanged();
            });

    m_env = new WebView2Env(this);
    connect(m_env, &WebView2Env::ready, this, [this]() {
        m_webView2Version = m_env->runtimeVersion();
        emit webView2VersionChanged();
        applyBounds();
    });
    connect(m_env, &WebView2Env::failed, this, [this](const QString &message) {
        qWarning().noquote() << "TenderBrowser engine error:" << message;
    });
    m_env->initialize(m_options.userDataDir, m_options.browserArguments);

    // ---- initial tab ----
    const bool probeMode = !m_options.compatProbeFile.isEmpty() || !m_options.probeFile.isEmpty()
        || !m_options.evalFile.isEmpty() || !m_options.routeProbeFile.isEmpty()
        || m_options.downloadTest;
    QString target = m_options.initialUrl;
    if (!m_options.routeProbeFile.isEmpty()) {
        m_pendingRouteProbe = true;
        m_pendingRouteHost = m_options.routeHost;
        m_pendingRouteDir = m_options.routeDir;
        target = QStringLiteral("http://%1/index.html").arg(m_options.routeHost);
    }
    if (m_options.downloadTest) {
        m_pendingDownloadProbe = true;
        m_pendingDownloadOutDir = m_options.downloadOutDir;
        target = m_options.initialUrl;
    }
    if (probeMode && target.isEmpty())
        target = QStringLiteral("about:blank");

    if (target.isEmpty()) {
        Tab t;
        t.id = m_nextTabId++;
        t.internal = QStringLiteral("newtab");
        t.title = pageTitle(t.internal);
        m_tabs.append(t);
        m_activeIndex = 0;
        updateVisibility();
        syncActive(true);
    } else {
        const QString page = tb::internalPageFromUrl(target);
        if (!page.isEmpty()) {
            Tab t;
            t.id = m_nextTabId++;
            t.internal = page;
            t.url = tb::internalUrlForPage(page);
            t.title = pageTitle(page);
            m_tabs.append(t);
            m_activeIndex = 0;
            updateVisibility();
            syncActive(true);
        } else {
            Tab t;
            t.id = m_nextTabId++;
            t.url = target;
            t.title = titleForUrl(target);
            m_tabs.append(t);
            m_activeIndex = 0;
            Tab &added = m_tabs.last();
            WebView2Engine *engine = ensureEngine(added);
            if (engine)
                engine->navigate(target);
            updateVisibility();
            syncActive(true);
        }
    }
    applyBounds();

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
    for (Tab &t : m_tabs) {
        if (t.engine) {
            t.engine->close();
            t.engine = nullptr;
        }
    }
    if (m_window)
        m_window->hide();
}

// ---------------------------------------------------------------------------
// Tabs / engine
// ---------------------------------------------------------------------------

ShellController::Tab *ShellController::activeTab()
{
    if (m_activeIndex < 0 || m_activeIndex >= m_tabs.size())
        return nullptr;
    return &m_tabs[m_activeIndex];
}

const ShellController::Tab *ShellController::activeTab() const
{
    if (m_activeIndex < 0 || m_activeIndex >= m_tabs.size())
        return nullptr;
    return &m_tabs[m_activeIndex];
}

ShellController::Tab *ShellController::tabById(int id)
{
    for (Tab &t : m_tabs) {
        if (t.id == id)
            return &t;
    }
    return nullptr;
}

WebView2Engine *ShellController::activeEngine() const
{
    const Tab *t = activeTab();
    return t ? t->engine : nullptr;
}

WebView2Engine *ShellController::ensureEngine(Tab &tab)
{
    if (tab.engine)
        return tab.engine;
    if (!m_env || !m_window)
        return nullptr;

    auto *engine = new WebView2Engine(m_env, this);
    const int tabId = tab.id;
    if (m_pendingRouteProbe) {
        engine->configureRouteProbe(m_pendingRouteHost, m_pendingRouteDir);
        m_pendingRouteProbe = false;
    }
    const QString dlDir = m_pendingDownloadProbe ? m_pendingDownloadOutDir : m_downloadDir;
    if (!dlDir.isEmpty())
        engine->setDownloadDir(dlDir);
    if (m_pendingDownloadProbe)
        m_pendingDownloadProbe = false;

    engine->setAcceleratorHandler([this](int vk, int mods) { return handleVirtualKey(vk, mods); });

    connect(engine, &BrowserEngine::urlChanged, this, [this, tabId](const QString &u) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        t->url = u;
        if (t->internal.isEmpty() && !u.isEmpty()) {
            if (t->title.isEmpty() || t->title == t->url)
                t->title = titleForUrl(u);
            applySavedZoom(*t);
        }
        emit tabsChanged();
        if (t == activeTab()) {
            emit urlChanged();
            emit bookmarksChanged();
        }
    });
    connect(engine, &BrowserEngine::titleChanged, this, [this, tabId](const QString &tt) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        t->title = tt.isEmpty() ? titleForUrl(t->url) : tt;
        emit tabsChanged();
        if (t == activeTab())
            emit titleChanged();
    });
    connect(engine, &BrowserEngine::loadingChanged, this, [this, tabId](bool loading) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        t->loading = loading;
        emit tabsChanged();
        if (t == activeTab())
            emit loadingChanged();
    });
    connect(engine, &BrowserEngine::historyChanged, this,
            [this, tabId](bool back, bool forward) {
                Tab *t = tabById(tabId);
                if (!t)
                    return;
                t->canGoBack = back;
                t->canGoForward = forward;
                if (t == activeTab())
                    emit historyChanged();
            });
    connect(engine, &BrowserEngine::navigationCompleted, this,
            [this, tabId](bool ok, int status, const QString &error) {
                Q_UNUSED(error);
                Tab *t = tabById(tabId);
                if (!t || t != activeTab())
                    return;
                m_lastNavSuccess = ok;
                m_lastNavError = status;
                scheduleProbeAfterNavigation();
            });
    connect(engine, &BrowserEngine::zoomChanged, this, [this, tabId](qreal factor) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        t->zoom = factor;
        if (t == activeTab())
            emit zoomChanged();
    });
    connect(engine, &BrowserEngine::contextMenuRequested, this,
            [this, tabId](int x, int y, bool editable, bool hasSelection,
                          const QString &linkUri) {
                Q_UNUSED(editable);
                Q_UNUSED(hasSelection);
                Q_UNUSED(linkUri);
                Tab *t = tabById(tabId);
                if (!t || t != activeTab() || !m_window)
                    return;
                const QPoint origin = m_window->position()
                    + QPoint(qRound(m_contentLogical.x()), qRound(m_contentLogical.y()));
                m_contextMenuX = origin.x() + x;
                m_contextMenuY = origin.y() + y;
                m_contextMenuVisible = true;
                emit contextMenuChanged();
            });
    connect(engine, &BrowserEngine::newWindowRequested, this,
            [this](const QString &newUrl, bool userInitiated) {
                if (userInitiated && !newUrl.isEmpty())
                    newTab(newUrl);
            });
    connect(engine, &BrowserEngine::fullScreenChanged, this, [this, tabId](bool full) {
        Tab *t = tabById(tabId);
        if (!t || t != activeTab())
            return;
        m_htmlFullScreen = full;
        setFullScreenInternal(full);
    });
    connect(engine, &WebView2Engine::downloadEvent, this, &ShellController::onDownloadEvent);
    connect(engine, &BrowserEngine::failed, this, [](const QString &message) {
        qWarning().noquote() << "TenderBrowser engine error:" << message;
    });

    tab.engine = engine;
    engine->initialize(reinterpret_cast<void *>(m_window->winId()));
    return engine;
}

void ShellController::applyBounds()
{
    if (!m_window)
        return;
    const qreal dpr = m_window->devicePixelRatio();
    const QRect physical = tb::logicalToPhysical(m_contentLogical, dpr);
    for (Tab &t : m_tabs) {
        if (t.engine)
            t.engine->setBounds(physical, dpr);
    }
}

void ShellController::applyWindowRegion()
{
    if (!m_window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd)
        return;
    const bool maximized = (m_window->windowStates() & Qt::WindowMaximized) != 0;
    const bool fullscreen = m_window->windowStates() & Qt::WindowFullScreen
        || m_window->visibility() == QWindow::FullScreen;
    if (maximized || fullscreen) {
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

void ShellController::updateVisibility()
{
    for (int i = 0; i < m_tabs.size(); ++i) {
        Tab &t = m_tabs[i];
        if (!t.engine)
            continue;
        const bool show = (i == m_activeIndex) && t.internal.isEmpty();
        t.engine->setVisible(show);
    }
}

void ShellController::updateContentGeometry(qreal x, qreal y, qreal w, qreal h)
{
    m_contentLogical = QRectF(x, y, w, h);
    applyBounds();
}

void ShellController::syncActive(bool all)
{
    emit tabsChanged();
    if (!all)
        return;
    emit activeTabChanged();
    emit urlChanged();
    emit titleChanged();
    emit loadingChanged();
    emit historyChanged();
    emit zoomChanged();
    emit activePageChanged();
    emit bookmarksChanged();
}

void ShellController::newTab(const QString &url)
{
    Tab t;
    t.id = m_nextTabId++;
    const QString page = tb::internalPageFromUrl(url);
    if (!url.isEmpty() && !page.isEmpty()) {
        t.internal = page;
        t.url = url;
        t.title = pageTitle(page);
    } else if (url.isEmpty()) {
        t.internal = QStringLiteral("newtab");
        t.title = pageTitle(t.internal);
    } else {
        t.url = url;
        t.title = titleForUrl(url);
    }
    m_tabs.append(t);
    m_activeIndex = m_tabs.size() - 1;
    if (m_tabs.last().internal.isEmpty()) {
        WebView2Engine *engine = ensureEngine(m_tabs.last());
        if (engine)
            engine->navigate(url);
    }
    updateVisibility();
    applyBounds();
    syncActive(true);
}

void ShellController::closeTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    Tab &t = m_tabs[index];
    if (t.engine) {
        if (t.internal.isEmpty() && !t.url.isEmpty() && t.url != QLatin1String("about:blank")) {
            ClosedTab c;
            c.url = t.url;
            c.title = t.title;
            m_closedTabs.prepend(c);
            while (m_closedTabs.size() > 10)
                m_closedTabs.removeLast();
        }
        t.engine->close();
        t.engine->deleteLater();
        t.engine = nullptr;
    }
    m_tabs.removeAt(index);
    if (m_tabs.isEmpty()) {
        Tab nt;
        nt.id = m_nextTabId++;
        nt.internal = QStringLiteral("newtab");
        nt.title = pageTitle(nt.internal);
        m_tabs.append(nt);
        m_activeIndex = 0;
    } else if (index < m_activeIndex) {
        --m_activeIndex;
    } else if (index == m_activeIndex) {
        m_activeIndex = qMin(index, m_tabs.size() - 1);
    }
    updateVisibility();
    applyBounds();
    syncActive(true);
}

void ShellController::selectTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    if (index == m_activeIndex) {
        syncActive(true);
        return;
    }
    m_activeIndex = index;
    updateVisibility();
    applyBounds();
    syncActive(true);
}

void ShellController::reopenClosedTab()
{
    if (m_closedTabs.isEmpty())
        return;
    const ClosedTab c = m_closedTabs.takeFirst();
    if (c.url.isEmpty()) {
        newTab();
        return;
    }
    newTab(c.url);
}

// ---------------------------------------------------------------------------
// Navigation
// ---------------------------------------------------------------------------

void ShellController::navigateRequested(const QString &text)
{
    const QString input = text.trimmed();
    if (input.isEmpty())
        return;
    const QString normalized = tb::normalizeOmniboxInput(input, m_searchEngine);
    if (normalized.isEmpty())
        return;
    const QString page = tb::internalPageFromUrl(normalized);
    if (!page.isEmpty()) {
        openInternal(page);
        return;
    }
    openUrl(normalized);
}

void ShellController::openUrl(const QString &url)
{
    Tab *t = activeTab();
    if (!t || url.isEmpty())
        return;
    const QString page = tb::internalPageFromUrl(url);
    if (!page.isEmpty()) {
        openInternal(page);
        return;
    }
    t->internal.clear();
    t->url = url;
    t->title = titleForUrl(url);
    t->zoomHost.clear();
    WebView2Engine *engine = ensureEngine(*t);
    updateVisibility();
    applyBounds();
    if (engine)
        engine->navigate(url);
    emit activePageChanged();
    emit tabsChanged();
    emit urlChanged();
    emit titleChanged();
    emit historyChanged();
}

void ShellController::openInternal(const QString &page)
{
    const QString p = page.toLower();
    if (p != QLatin1String("newtab") && p != QLatin1String("settings")
        && p != QLatin1String("downloads"))
        return;
    Tab *t = activeTab();
    if (!t)
        return;
    t->internal = p;
    t->url = p == QLatin1String("newtab") ? QString() : tb::internalUrlForPage(p);
    t->title = pageTitle(p);
    t->loading = false;
    t->canGoBack = false;
    t->canGoForward = false;
    updateVisibility();
    emit activePageChanged();
    emit tabsChanged();
    emit urlChanged();
    emit titleChanged();
    emit loadingChanged();
    emit historyChanged();
    emit bookmarksChanged();
}

void ShellController::goBack()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->back();
}

void ShellController::goForward()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->forward();
}

void ShellController::reload()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->reload(false);
}

void ShellController::stopLoading()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->stop();
}

// ---------------------------------------------------------------------------
// Zoom
// ---------------------------------------------------------------------------

int ShellController::zoomPercent() const
{
    const Tab *t = activeTab();
    return t ? qRound(t->zoom * 100.0) : 100;
}

void ShellController::applyZoomPercent(int percent)
{
    Tab *t = activeTab();
    if (!t || !t->internal.isEmpty())
        return;
    t->zoom = percent / 100.0;
    if (t->engine)
        t->engine->setZoom(t->zoom);
    const QString host = QUrl(t->url).host().toLower();
    if (m_store && !host.isEmpty()) {
        m_store->setZoomForHost(host, t->zoom);
        t->zoomHost = host;
    }
    emit zoomChanged();
}

void ShellController::zoomIn()
{
    const int cur = zoomPercent();
    for (int step : kZoomSteps) {
        if (step > cur) {
            applyZoomPercent(step);
            return;
        }
    }
}

void ShellController::zoomOut()
{
    const int cur = zoomPercent();
    for (int i = int(sizeof(kZoomSteps) / sizeof(kZoomSteps[0])) - 1; i >= 0; --i) {
        if (kZoomSteps[i] < cur) {
            applyZoomPercent(kZoomSteps[i]);
            return;
        }
    }
}

void ShellController::zoomReset()
{
    applyZoomPercent(100);
}

void ShellController::applySavedZoom(Tab &tab)
{
    if (!tab.internal.isEmpty())
        return;
    const QString host = QUrl(tab.url).host().toLower();
    if (host.isEmpty() || tab.zoomHost == host)
        return;
    tab.zoomHost = host;
    const qreal factor = m_store ? m_store->zoomForHost(host) : 1.0;
    if (!qFuzzyCompare(factor, tab.zoom)) {
        tab.zoom = factor;
        if (tab.engine)
            tab.engine->setZoom(factor);
        if (&tab == activeTab())
            emit zoomChanged();
    }
}

// ---------------------------------------------------------------------------
// Fullscreen
// ---------------------------------------------------------------------------

void ShellController::setFullScreenInternal(bool on)
{
    if (!m_window)
        return;
    if (on) {
        if (m_fullScreen)
            return;
        m_wasMaximized = (m_window->windowStates() & Qt::WindowMaximized) != 0;
        m_fullScreen = true;
        m_window->showFullScreen();
        applyWindowRegion();
        emit fullScreenChanged();
    } else {
        if (!m_fullScreen && m_window->windowStates() != Qt::WindowFullScreen)
            return;
        m_fullScreen = false;
        m_htmlFullScreen = false;
        if (m_wasMaximized)
            m_window->showMaximized();
        else
            m_window->showNormal();
        applyWindowRegion();
        emit fullScreenChanged();
    }
    QTimer::singleShot(0, this, [this]() { applyWindowRegion(); });
}

void ShellController::toggleFullScreen()
{
    if (m_fullScreen)
        exitFullScreen();
    else
        setFullScreenInternal(true);
}

void ShellController::exitFullScreen()
{
    setFullScreenInternal(false);
}

// ---------------------------------------------------------------------------
// Bookmarks
// ---------------------------------------------------------------------------

bool ShellController::isBookmarked() const
{
    const Tab *t = activeTab();
    if (!t || !m_store || !t->internal.isEmpty() || t->url.isEmpty())
        return false;
    return m_store->bookmarkForUrl(t->url).has_value();
}

QVariantList ShellController::bookmarksBar() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const BookmarkFolder &f : m_store->folders()) {
        QVariantMap m;
        m.insert(QStringLiteral("type"), QStringLiteral("folder"));
        m.insert(QStringLiteral("id"), f.id);
        m.insert(QStringLiteral("name"), f.name);
        m.insert(QStringLiteral("title"), f.name);
        out.append(m);
    }
    for (const Bookmark &b : m_store->bookmarksInFolder(0)) {
        QVariantMap m;
        m.insert(QStringLiteral("type"), QStringLiteral("bookmark"));
        m.insert(QStringLiteral("id"), b.id);
        m.insert(QStringLiteral("title"), b.title);
        m.insert(QStringLiteral("url"), b.url);
        out.append(m);
    }
    return out;
}

bool ShellController::bookmarksBarVisible() const
{
    return m_showBookmarksBar && !bookmarksBar().isEmpty();
}

QVariantList ShellController::folders() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const BookmarkFolder &f : m_store->folders()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), f.id);
        m.insert(QStringLiteral("name"), f.name);
        out.append(m);
    }
    return out;
}

void ShellController::openBookmarkDialog()
{
    Tab *t = activeTab();
    if (!t || t->internal != QString() || t->url.isEmpty())
        return;
    m_bookmarkDialogUrl = t->url;
    m_bookmarkDialogEditId = 0;
    m_bookmarkDialogFolderId = 0;
    m_bookmarkDialogTitle = t->title.isEmpty() ? titleForUrl(t->url) : t->title;
    if (m_store) {
        if (const auto existing = m_store->bookmarkForUrl(t->url)) {
            m_bookmarkDialogEditId = existing->id;
            m_bookmarkDialogTitle = existing->title;
            m_bookmarkDialogFolderId = existing->folderId;
        }
    }
    m_bookmarkDialogVisible = true;
    emit bookmarkDialogChanged();
}

void ShellController::closeBookmarkDialog()
{
    if (!m_bookmarkDialogVisible)
        return;
    m_bookmarkDialogVisible = false;
    emit bookmarkDialogChanged();
}

void ShellController::saveBookmark(const QString &title, const QString &url, int folderId)
{
    if (!m_store)
        return;
    QString finalUrl = url.trimmed();
    if (finalUrl.isEmpty())
        finalUrl = m_bookmarkDialogUrl;
    if (!finalUrl.isEmpty() && !finalUrl.contains(QStringLiteral("://"))
        && !finalUrl.startsWith(QLatin1String("about:")))
        finalUrl = QStringLiteral("https://") + finalUrl;
    if (finalUrl.isEmpty())
        return;
    const QString finalTitle = title.trimmed().isEmpty() ? finalUrl : title.trimmed();
    if (m_bookmarkDialogEditId > 0)
        m_store->updateBookmark(m_bookmarkDialogEditId, finalTitle, finalUrl, folderId);
    else
        m_store->upsertBookmark(finalTitle, finalUrl, folderId);
    closeBookmarkDialog();
    emit bookmarksChanged();
}

void ShellController::deleteBookmark(int id)
{
    if (m_store)
        m_store->removeBookmark(id);
    if (m_bookmarkDialogEditId == id)
        closeBookmarkDialog();
    emit bookmarksChanged();
}

int ShellController::createFolder(const QString &name)
{
    const int id = m_store ? m_store->addFolder(name) : 0;
    if (id > 0)
        emit bookmarksChanged();
    return id;
}

QVariantList ShellController::bookmarksInFolder(int folderId)
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const Bookmark &b : m_store->bookmarksInFolder(folderId)) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), b.id);
        m.insert(QStringLiteral("title"), b.title);
        m.insert(QStringLiteral("url"), b.url);
        m.insert(QStringLiteral("folderId"), b.folderId);
        out.append(m);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Downloads
// ---------------------------------------------------------------------------

QVariantList ShellController::downloads() const
{
    QVariantList out;
    for (const QVariantMap &m : m_downloads)
        out.append(m);
    return out;
}

int ShellController::updateDownloadEntry(const QString &key,
                                         const std::function<void(QVariantMap &)> &mutate)
{
    for (int i = 0; i < m_downloads.size(); ++i) {
        if (m_downloads[i].value(QStringLiteral("key")).toString() == key) {
            mutate(m_downloads[i]);
            return i;
        }
    }
    return -1;
}

void ShellController::onDownloadEvent(const QJsonObject &ev)
{
    const QString kind = ev.value(QStringLiteral("kind")).toString();
    const QString key = ev.value(QStringLiteral("key")).toString();
    if (kind == QLatin1String("download-progress")) {
        updateDownloadEntry(key, [&](QVariantMap &m) {
            m.insert(QStringLiteral("received"), qint64(ev.value(QStringLiteral("received")).toDouble()));
            const qint64 total = qint64(ev.value(QStringLiteral("total")).toDouble());
            if (total > 0)
                m.insert(QStringLiteral("total"), total);
            if (m.value(QStringLiteral("state")).toString() == QLatin1String("done")
                || m.value(QStringLiteral("state")).toString() == QLatin1String("failed"))
                return;
            m.insert(QStringLiteral("state"), QStringLiteral("active"));
        });
        emit downloadsChanged();
        return;
    }
    if (kind == QLatin1String("download-starting")) {
        QVariantMap m;
        m.insert(QStringLiteral("key"), key);
        m.insert(QStringLiteral("name"), ev.value(QStringLiteral("suggested")).toString());
        m.insert(QStringLiteral("url"), ev.value(QStringLiteral("uri")).toString());
        m.insert(QStringLiteral("path"), ev.value(QStringLiteral("target")).toString());
        m.insert(QStringLiteral("engine"), ev.value(QStringLiteral("engine")).toString());
        m.insert(QStringLiteral("state"), QStringLiteral("active"));
        m.insert(QStringLiteral("received"), qint64(0));
        m.insert(QStringLiteral("total"), qint64(0));
        m.insert(QStringLiteral("error"), QString());
        m.insert(QStringLiteral("startedAt"), QDateTime::currentMSecsSinceEpoch());
        const int idx = updateDownloadEntry(key, [&](QVariantMap &existing) {
            existing = m;
        });
        if (idx < 0)
            m_downloads.append(m);
        emit downloadsChanged();
        return;
    }
    if (kind == QLatin1String("custom-start")) {
        if (updateDownloadEntry(key, [&](QVariantMap &m) {
                m.insert(QStringLiteral("url"), ev.value(QStringLiteral("url")).toString());
                m.insert(QStringLiteral("state"), QStringLiteral("active"));
            }) < 0) {
            QVariantMap m;
            m.insert(QStringLiteral("key"), key);
            m.insert(QStringLiteral("name"), QFileInfo(key).fileName());
            m.insert(QStringLiteral("url"), ev.value(QStringLiteral("url")).toString());
            m.insert(QStringLiteral("path"), key);
            m.insert(QStringLiteral("engine"), QStringLiteral("segmented"));
            m.insert(QStringLiteral("state"), QStringLiteral("active"));
            m.insert(QStringLiteral("received"), qint64(0));
            m.insert(QStringLiteral("total"), qint64(0));
            m.insert(QStringLiteral("error"), QString());
            m.insert(QStringLiteral("startedAt"), QDateTime::currentMSecsSinceEpoch());
            m_downloads.append(m);
        }
        emit downloadsChanged();
        return;
    }
    if (kind == QLatin1String("done") || kind == QLatin1String("failed")) {
        const bool done = kind == QLatin1String("done");
        const QString path = ev.value(QStringLiteral("path")).toString();
        const qint64 size = qint64(ev.value(QStringLiteral("size")).toDouble());
        const QString error = ev.value(QStringLiteral("error")).toString();
        if (updateDownloadEntry(key, [&](QVariantMap &m) {
                m.insert(QStringLiteral("state"),
                         done ? QStringLiteral("done") : QStringLiteral("failed"));
                m.insert(QStringLiteral("path"), path);
                m.insert(QStringLiteral("received"), done ? size : m.value(QStringLiteral("received")));
                if (done)
                    m.insert(QStringLiteral("total"), size);
                m.insert(QStringLiteral("error"), error);
            }) < 0) {
            QVariantMap m;
            m.insert(QStringLiteral("key"), key);
            m.insert(QStringLiteral("name"), QFileInfo(path.isEmpty() ? key : path).fileName());
            m.insert(QStringLiteral("url"), ev.value(QStringLiteral("url")).toString());
            m.insert(QStringLiteral("path"), path.isEmpty() ? key : path);
            m.insert(QStringLiteral("engine"), ev.value(QStringLiteral("via")).toString());
            m.insert(QStringLiteral("state"),
                     done ? QStringLiteral("done") : QStringLiteral("failed"));
            m.insert(QStringLiteral("received"), done ? size : qint64(0));
            m.insert(QStringLiteral("total"), done ? size : qint64(0));
            m.insert(QStringLiteral("error"), error);
            m.insert(QStringLiteral("startedAt"), QDateTime::currentMSecsSinceEpoch());
            m_downloads.append(m);
        }
        emit downloadsChanged();
    }
}

void ShellController::openDownloadFolder(const QString &path)
{
    QString target = path.trimmed();
    if (target.isEmpty())
        target = m_downloadDir;
    const QFileInfo fi(target);
    if (fi.exists() && fi.isFile()) {
        QProcess::startDetached(QStringLiteral("explorer.exe"),
                                {QStringLiteral("/select,"), QDir::toNativeSeparators(fi.absoluteFilePath())});
        return;
    }
    QString dir = target;
    if (fi.exists() && fi.isDir())
        dir = fi.absoluteFilePath();
    else
        dir = QFileInfo(target).absolutePath();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void ShellController::clearFinishedDownloads()
{
    QVector<QVariantMap> kept;
    for (const QVariantMap &m : m_downloads) {
        if (m.value(QStringLiteral("state")).toString() == QLatin1String("active"))
            kept.append(m);
    }
    m_downloads = kept;
    emit downloadsChanged();
}

void ShellController::openConfigDir()
{
    QDir().mkpath(m_options.configDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_options.configDir));
}

void ShellController::openDownloadDir()
{
    QDir().mkpath(m_downloadDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_downloadDir));
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

void ShellController::loadSettings()
{
    if (!m_settings)
        return;
    m_themeMode = m_settings->value(QStringLiteral("theme.mode"), QStringLiteral("system")).toString();
    if (m_themeMode != QLatin1String("system") && m_themeMode != QLatin1String("light")
        && m_themeMode != QLatin1String("dark"))
        m_themeMode = QStringLiteral("system");
    m_reducedMotion = m_settings->value(QStringLiteral("motion.reduced"), false).toBool();
    m_showBookmarksBar = m_settings->value(QStringLiteral("browser.bookmarksBar"), true).toBool();
    m_devToolsEnabled = m_settings->value(QStringLiteral("browser.devTools"), true).toBool();
    m_searchEngine = m_settings->value(QStringLiteral("browser.searchEngine"), QStringLiteral("bing")).toString();
    m_downloadDir = m_settings->value(QStringLiteral("browser.downloadDir"), defaultDownloadDir()).toString();
    if (m_downloadDir.isEmpty())
        m_downloadDir = defaultDownloadDir();
    m_downloadDir = QDir::cleanPath(m_downloadDir);
}

void ShellController::saveSetting(const QString &key, const QVariant &value)
{
    if (!m_settings)
        return;
    m_settings->setValue(key, value);
    m_settings->sync();
}

bool ShellController::darkTheme() const
{
    if (m_themeMode == QLatin1String("dark"))
        return true;
    if (m_themeMode == QLatin1String("light"))
        return false;
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

QString ShellController::themeMode() const
{
    return m_themeMode;
}

bool ShellController::reducedMotion() const
{
    return m_reducedMotion;
}

bool ShellController::showBookmarksBar() const
{
    return m_showBookmarksBar;
}

bool ShellController::devToolsEnabled() const
{
    return m_devToolsEnabled;
}

QString ShellController::downloadDir() const
{
    return m_downloadDir;
}

QString ShellController::appVersion() const
{
    return QCoreApplication::applicationVersion();
}

QString ShellController::webView2Version() const
{
    return m_webView2Version;
}

void ShellController::setThemeMode(const QString &mode)
{
    if (mode != QLatin1String("system") && mode != QLatin1String("light")
        && mode != QLatin1String("dark"))
        return;
    if (m_themeMode == mode)
        return;
    m_themeMode = mode;
    saveSetting(QStringLiteral("theme.mode"), mode);
    emit settingsChanged();
}

void ShellController::setReducedMotion(bool on)
{
    if (m_reducedMotion == on)
        return;
    m_reducedMotion = on;
    saveSetting(QStringLiteral("motion.reduced"), on);
    emit settingsChanged();
}

void ShellController::setShowBookmarksBar(bool on)
{
    if (m_showBookmarksBar == on)
        return;
    m_showBookmarksBar = on;
    saveSetting(QStringLiteral("browser.bookmarksBar"), on);
    emit settingsChanged();
    emit bookmarksChanged();
}

void ShellController::setDevToolsEnabled(bool on)
{
    if (m_devToolsEnabled == on)
        return;
    m_devToolsEnabled = on;
    saveSetting(QStringLiteral("browser.devTools"), on);
    emit settingsChanged();
}

// ---------------------------------------------------------------------------
// Context menu
// ---------------------------------------------------------------------------

void ShellController::closeContextMenu()
{
    if (!m_contextMenuVisible)
        return;
    m_contextMenuVisible = false;
    emit contextMenuChanged();
}

void ShellController::inspectFromContextMenu()
{
    closeContextMenu();
    if (!m_devToolsEnabled)
        return;
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->openDevTools();
}

// ---------------------------------------------------------------------------
// Shortcuts
// ---------------------------------------------------------------------------

bool ShellController::handleShortcutKey(int key, int modifiers)
{
    return processShortcut(key, modifiers);
}

bool ShellController::handleVirtualKey(int vk, int modifiers)
{
    int key = 0;
    if (vk >= 'A' && vk <= 'Z')
        key = Qt::Key_A + (vk - 'A');
    else if (vk >= '0' && vk <= '9')
        key = Qt::Key_0 + (vk - '0');
    else {
        switch (vk) {
        case VK_LEFT: key = Qt::Key_Left; break;
        case VK_RIGHT: key = Qt::Key_Right; break;
        case VK_TAB: key = Qt::Key_Tab; break;
        case VK_ESCAPE: key = Qt::Key_Escape; break;
        case VK_F5: key = Qt::Key_F5; break;
        case VK_F11: key = Qt::Key_F11; break;
        case VK_F12: key = Qt::Key_F12; break;
        case VK_OEM_PLUS: key = Qt::Key_Equal; break;
        case VK_OEM_MINUS: key = Qt::Key_Minus; break;
        case VK_ADD: key = Qt::Key_Plus; break;
        case VK_SUBTRACT: key = Qt::Key_Minus; break;
        default: return false;
        }
    }
    return processShortcut(key, modifiers);
}

bool ShellController::processShortcut(int key, int modifiers)
{
    const bool ctrl = (modifiers & Qt::ControlModifier) != 0;
    const bool shift = (modifiers & Qt::ShiftModifier) != 0;
    const bool alt = (modifiers & Qt::AltModifier) != 0;

    if (ctrl && !alt && key == Qt::Key_T) {
        if (shift)
            reopenClosedTab();
        else
            newTab();
        return true;
    }
    if (ctrl && !alt && key == Qt::Key_W) {
        closeTab(m_activeIndex);
        return true;
    }
    if (ctrl && !alt && (key == Qt::Key_Tab || key == Qt::Key_Backtab)) {
        const int n = m_tabs.size();
        const bool backwards = shift || key == Qt::Key_Backtab;
        if (n > 1)
            selectTab((m_activeIndex + (backwards ? -1 : 1) + n) % n);
        return true;
    }
    if (ctrl && !shift && !alt && key >= Qt::Key_1 && key <= Qt::Key_8) {
        const int idx = key - Qt::Key_1;
        if (idx < m_tabs.size())
            selectTab(idx);
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_9) {
        if (!m_tabs.isEmpty())
            selectTab(m_tabs.size() - 1);
        return true;
    }
    if ((ctrl && !shift && !alt && key == Qt::Key_L) || (alt && key == Qt::Key_D)) {
        emit focusOmniboxRequested();
        return true;
    }
    if (key == Qt::Key_F5 || (ctrl && !shift && !alt && key == Qt::Key_R)) {
        reload();
        return true;
    }
    if (ctrl && shift && key == Qt::Key_R) {
        Tab *t = activeTab();
        if (t && t->internal.isEmpty() && t->engine)
            t->engine->reload(true);
        return true;
    }
    if (alt && key == Qt::Key_Left) {
        goBack();
        return true;
    }
    if (alt && key == Qt::Key_Right) {
        goForward();
        return true;
    }
    if (ctrl && (key == Qt::Key_Plus || key == Qt::Key_Equal)) {
        zoomIn();
        return true;
    }
    if (ctrl && key == Qt::Key_Minus) {
        zoomOut();
        return true;
    }
    if (ctrl && key == Qt::Key_0) {
        zoomReset();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_D) {
        openBookmarkDialog();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_J) {
        openInternal(QStringLiteral("downloads"));
        return true;
    }
    if (!ctrl && !alt && !shift && key == Qt::Key_F11) {
        toggleFullScreen();
        return true;
    }
    if (key == Qt::Key_F12 || (ctrl && shift && key == Qt::Key_I)) {
        if (m_devToolsEnabled) {
            Tab *t = activeTab();
            if (t && t->internal.isEmpty() && t->engine)
                t->engine->openDevTools();
        }
        return true;
    }
    if (key == Qt::Key_Escape && !ctrl && !alt && !shift) {
        if (m_contextMenuVisible) {
            closeContextMenu();
            return true;
        }
        if (m_bookmarkDialogVisible) {
            closeBookmarkDialog();
            return true;
        }
        if (m_fullScreen) {
            exitFullScreen();
            return true;
        }
        if (isLoading()) {
            stopLoading();
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Properties (derived from active tab)
// ---------------------------------------------------------------------------

QString ShellController::url() const
{
    const Tab *t = activeTab();
    return t ? t->url : QString();
}

QString ShellController::title() const
{
    const Tab *t = activeTab();
    return t ? t->title : QString();
}

bool ShellController::isLoading() const
{
    const Tab *t = activeTab();
    return t ? t->loading : false;
}

bool ShellController::canGoBack() const
{
    const Tab *t = activeTab();
    return t && t->internal.isEmpty() ? t->canGoBack : false;
}

bool ShellController::canGoForward() const
{
    const Tab *t = activeTab();
    return t && t->internal.isEmpty() ? t->canGoForward : false;
}

QString ShellController::internalPage() const
{
    const Tab *t = activeTab();
    return t ? t->internal : QString();
}

QVariantList ShellController::tabs() const
{
    QVariantList out;
    for (int i = 0; i < m_tabs.size(); ++i) {
        const Tab &t = m_tabs.at(i);
        const QString title = t.title.isEmpty() ? pageTitle(t.internal) : t.title;
        QVariantMap m;
        m.insert(QStringLiteral("id"), t.id);
        m.insert(QStringLiteral("title"), title);
        m.insert(QStringLiteral("url"), t.url);
        m.insert(QStringLiteral("loading"), t.loading);
        m.insert(QStringLiteral("internal"), t.internal);
        m.insert(QStringLiteral("active"), i == m_activeIndex);
        m.insert(QStringLiteral("letter"), tabLetter(title, t.url, t.internal));
        out.append(m);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Probes (M0 regression surface; single-tab probe flows)
// ---------------------------------------------------------------------------

void ShellController::scheduleProbeAfterNavigation()
{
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
    QTimer::singleShot(delay, this, [this, kind]() {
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
    const Tab *t = activeTab();
    content.insert(QStringLiteral("controllerBounds"),
                   t && t->engine ? rectArray(t->engine->controllerBounds()) : QJsonArray());

    QJsonObject report;
    report.insert(QStringLiteral("runtime"), m_env ? m_env->runtimeVersion() : QString());
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("url"), url());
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
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    engine->executeScript(tb::compatProbeScript(), [this](const QString &raw, bool ok) {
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
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    engine->executeScript(tb::viewportProbeScript(), [this](const QString &raw, bool ok) {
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
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    QFile scriptFile(m_options.evalFile);
    if (!scriptFile.open(QIODevice::ReadOnly)) {
        qWarning() << "TenderBrowser: cannot read eval script" << m_options.evalFile;
        finishAndQuit();
        return;
    }
    const QString script = QString::fromUtf8(scriptFile.readAll());
    engine->executeScript(script, [this, script, engine](const QString &raw, bool ok) {
        auto writeReport = [this](const QString &rawFirst, bool okFirst,
                                  const QString &rawSecond, bool okSecond) {
            QJsonObject report;
            report.insert(QStringLiteral("timestamp"),
                          QDateTime::currentDateTime().toString(Qt::ISODate));
            report.insert(QStringLiteral("url"), url());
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
        auto runSecond = [this, script, raw, ok, writeReport, engine]() {
            const int wait = m_options.evalRepeatDelayMs > 0 ? m_options.evalRepeatDelayMs : 1500;
            QTimer::singleShot(wait, this, [this, script, raw, ok, writeReport, engine]() {
                if (m_finished)
                    return;
                engine->executeScript(script, [this, raw, ok, writeReport](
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
        engine->executeScript(rectScript, [this, raw, ok, runSecond, engine](
                                                 const QString &rawRect, bool okRect) {
            const QJsonObject rect = okRect
                ? tb::decodeExecuteScriptResult(rawRect).toObject()
                : QJsonObject();
            if (!rect.value(QStringLiteral("found")).toBool()) {
                runSecond();
                return;
            }
            engine->clickAt(rect.value(QStringLiteral("x")).toDouble(),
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
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    const QString script = QStringLiteral(
        "(function(){ return JSON.stringify(window.__routeProbe || {pending:true,"
        "title: document.title, href: location.href}); })()");
    engine->executeScript(script, [this, engine](const QString &raw, bool ok) {
        QJsonObject report = geometryReport();
        report.insert(QStringLiteral("probe"), QStringLiteral("route"));
        report.insert(QStringLiteral("ok"), ok);
        report.insert(QStringLiteral("routeHost"), m_options.routeHost);
        report.insert(QStringLiteral("routeDir"), m_options.routeDir);
        report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(raw));
        report.insert(QStringLiteral("routeLog"), engine->routeLog());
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
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    if (!m_options.evalFile.isEmpty()) {
        QFile scriptFile(m_options.evalFile);
        if (scriptFile.open(QIODevice::ReadOnly)) {
            const QString script = QString::fromUtf8(scriptFile.readAll());
            engine->executeScript(script, [startPolling](const QString &, bool) {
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
    WebView2Engine *engine = activeEngine();
    const bool active = engine && engine->hasActiveDownloads();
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
    WebView2Engine *engine = activeEngine();
    const QJsonArray events = engine ? engine->downloadEvents() : QJsonArray();
    QJsonObject report;
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("url"), url());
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
