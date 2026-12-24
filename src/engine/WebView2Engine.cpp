#include "engine/WebView2Engine.h"

#include "core/download/SimpleDownload.h"
#include "core/route/RouteProbeHelpers.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QUrl>

#include <windows.h>
#include <objbase.h>
#include <shlwapi.h>
#include <wrl.h>
#include <WebView2.h>
// Qt's compat headers define a function-like __has_attribute macro, which tricks
// WebView2EnvironmentOptions.h into emitting __attribute__ for MSVC. Undefine it
// for this include only (the TI is self-contained for options).
#ifdef __has_attribute
#undef __has_attribute
#endif
#include <WebView2EnvironmentOptions.h>

#include <functional>
#include <memory>
#include <string>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

QString takeCoString(LPWSTR text)
{
    if (!text)
        return QString();
    const QString value = QString::fromWCharArray(text);
    CoTaskMemFree(text);
    return value;
}

QString hresultToString(HRESULT hr)
{
    return QStringLiteral("HRESULT 0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0'));
}

QString sha256OfFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f))
        return QString();
    return QString::fromLatin1(hash.result().toHex());
}

QString sanitizeFileName(QString name)
{
    name = name.trimmed();
    for (const QChar c : QStringLiteral("\\/:*?\"<>|"))
        name.replace(c, QLatin1Char('_'));
    while (name.startsWith(QLatin1Char('.')))
        name.remove(0, 1);
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        name.chop(1);
    return name.isEmpty() ? QStringLiteral("download.bin") : name;
}

QString fileNameFromDisposition(const QString &disposition)
{
    // filename*=UTF-8''... takes precedence over filename="..."
    const QString d = disposition;
    const int star = d.indexOf(QLatin1String("filename*="), 0, Qt::CaseInsensitive);
    if (star >= 0) {
        QString v = d.mid(star + 10).section(QLatin1Char(';'), 0, 0).trimmed();
        const int quote = v.indexOf(QLatin1String("''"));
        if (quote >= 0)
            v = v.mid(quote + 2);
        v.remove(QLatin1Char('"'));
        return QUrl::fromPercentEncoding(v.toUtf8());
    }
    const int plain = d.indexOf(QLatin1String("filename="), 0, Qt::CaseInsensitive);
    if (plain >= 0) {
        QString v = d.mid(plain + 9).section(QLatin1Char(';'), 0, 0).trimmed();
        v.remove(QLatin1Char('"'));
        return v;
    }
    return QString();
}

} // namespace

// ---------------------------------------------------------------------------
// Shared environment state
// ---------------------------------------------------------------------------

class WebView2EnvState : public std::enable_shared_from_this<WebView2EnvState>
{
public:
    QPointer<WebView2Env> q;
    ComPtr<ICoreWebView2Environment> env;
    ComPtr<ICoreWebView2EnvironmentOptions> options; // must outlive async env creation
    QString runtimeVersion;
    QString lastError;
    bool started = false;
    bool ready = false;
    bool failed = false;
    bool closed = false;

    void fail(const QString &message)
    {
        lastError = message;
        failed = true;
        if (q)
            emit q->failed(message);
    }

    void initialize(const QString &userDataDir, const QStringList &browserArguments)
    {
        if (started)
            return;
        started = true;
        if (!QDir().mkpath(userDataDir)) {
            fail(QStringLiteral("Cannot create user data dir: %1").arg(userDataDir));
            return;
        }

        LPWSTR version = nullptr;
        if (SUCCEEDED(GetAvailableCoreWebView2BrowserVersionString(nullptr, &version)) && version)
            runtimeVersion = takeCoString(version);
        if (runtimeVersion.isEmpty()) {
            fail(QStringLiteral("WebView2 Runtime not installed"));
            return;
        }

        const QString args = browserArguments.join(QLatin1Char(' '));
        if (!args.isEmpty()) {
            auto opts = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
            if (opts) {
                opts->put_AdditionalBrowserArguments(args.toStdWString().c_str());
                options = static_cast<ICoreWebView2EnvironmentOptions *>(opts.Get());
            }
        }

        auto self = shared_from_this();
        const std::wstring nativeDir = QDir::toNativeSeparators(userDataDir).toStdWString();
        const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, nativeDir.c_str(), options.Get(),
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [self](HRESULT result, ICoreWebView2Environment *env) -> HRESULT {
                    if (self->closed)
                        return S_OK;
                    if (FAILED(result) || !env) {
                        self->fail(QStringLiteral("CreateCoreWebView2Environment failed: %1")
                                       .arg(hresultToString(result)));
                        return S_OK;
                    }
                    self->env = env;
                    self->ready = true;
                    if (self->q)
                        emit self->q->ready();
                    return S_OK;
                }).Get());
        if (FAILED(hr))
            fail(QStringLiteral("CreateCoreWebView2EnvironmentWithOptions failed: %1")
                     .arg(hresultToString(hr)));
    }
};

WebView2Env::WebView2Env(QObject *parent)
    : QObject(parent)
    , m_state(std::make_shared<WebView2EnvState>())
{
    m_state->q = this;
}

WebView2Env::~WebView2Env()
{
    m_state->closed = true;
    m_state->q = nullptr;
    m_state->options.Reset();
    m_state->env.Reset();
}

void WebView2Env::initialize(const QString &userDataDir, const QStringList &browserArguments)
{
    m_state->initialize(userDataDir, browserArguments);
}

bool WebView2Env::isReady() const
{
    return m_state->ready;
}

bool WebView2Env::isFailed() const
{
    return m_state->failed;
}

QString WebView2Env::runtimeVersion() const
{
    return m_state->runtimeVersion;
}

QString WebView2Env::lastError() const
{
    return m_state->lastError;
}

// ---------------------------------------------------------------------------
// Per-tab engine
// ---------------------------------------------------------------------------

struct WebView2Engine::Impl : std::enable_shared_from_this<WebView2Engine::Impl> {
    QPointer<WebView2Engine> q;
    QPointer<WebView2Env> envHost;
    std::shared_ptr<WebView2EnvState> envState;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    HWND parent = nullptr;
    QRect bounds;
    qreal dpr = 1.0;
    bool visible = true;
    bool ready = false;
    bool closed = false;
    bool initialized = false;
    QString lastError;
    QString pendingUrl;
    QString userAgent;
    qreal zoomFactor = 1.0;
    std::function<bool(int, int)> accelHandler;

    bool routeProbeEnabled = false;
    QString routeHost;
    QString routeRootDir;
    QJsonArray routeLog;
    bool downloadEnabled = false;
    QString downloadDir;
    QJsonArray downloadEvents;
    QList<QPointer<SimpleDownload>> customDownloads;
    int nativePending = 0;

    ~Impl()
    {
        if (controller) {
            controller->Close();
            controller.Reset();
        }
        webview.Reset();
    }

    void fail(const QString &message)
    {
        lastError = message;
        if (q)
            emit q->failed(message);
    }

    void emitDownload(const QJsonObject &ev)
    {
        downloadEvents.append(ev);
        if (q)
            emit q->downloadEvent(ev);
    }

    void applyBounds()
    {
        if (!controller || closed)
            return;
        RECT r{bounds.left(), bounds.top(), bounds.left() + bounds.width(),
               bounds.top() + bounds.height()};
        controller->put_Bounds(r);
        ComPtr<ICoreWebView2Controller3> c3;
        if (SUCCEEDED(controller.As(&c3)))
            c3->put_RasterizationScale(dpr);
    }

    void createController()
    {
        if (closed || !envState || !envState->env || !parent)
            return;
        auto self = shared_from_this();
        const HRESULT hr = envState->env->CreateCoreWebView2Controller(
            parent,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [self](HRESULT result, ICoreWebView2Controller *ctrl) -> HRESULT {
                    self->onControllerCreated(result, ctrl);
                    return S_OK;
                }).Get());
        if (FAILED(hr))
            fail(QStringLiteral("CreateCoreWebView2Controller failed: %1").arg(hresultToString(hr)));
    }

    void wireEvents();
    void onControllerCreated(HRESULT hr, ICoreWebView2Controller *ctrl);
    void handleRouteRequest(ICoreWebView2WebResourceRequestedEventArgs *args);
    void onDownloadStarting(ICoreWebView2DownloadStartingEventArgs *args);
    void startCustomDownload(const QUrl &url, const QString &target, const QString &cookieHeader);
    QString uniqueTarget(const QString &fileName) const;
};

WebView2Engine::WebView2Engine(WebView2Env *env, QObject *parent)
    : BrowserEngine(parent)
    , m_impl(std::make_shared<Impl>())
{
    m_impl->q = this;
    m_impl->envHost = env;
    if (env)
        m_impl->envState = env->m_state;
}

WebView2Engine::~WebView2Engine() = default;

void WebView2Engine::initialize(void *parentHwnd)
{
    auto impl = m_impl;
    if (impl->initialized)
        return;
    impl->initialized = true;
    impl->parent = static_cast<HWND>(parentHwnd);
    if (!impl->envState || !impl->envHost) {
        impl->fail(QStringLiteral("WebView2 environment not provided"));
        return;
    }
    if (!impl->envState->failed && impl->envHost->runtimeVersion().isEmpty())
        impl->fail(QStringLiteral("WebView2 Runtime not installed"));
    if (impl->envState->failed) {
        impl->fail(impl->envState->lastError);
        return;
    }
    if (impl->envState->ready) {
        impl->createController();
        return;
    }
    QObject::connect(impl->envHost, &WebView2Env::ready, this,
                     [impl]() { impl->createController(); }, Qt::SingleShotConnection);
    QObject::connect(impl->envHost, &WebView2Env::failed, this,
                     [impl](const QString &message) { impl->fail(message); },
                     Qt::SingleShotConnection);
}

void WebView2Engine::Impl::onControllerCreated(HRESULT hr, ICoreWebView2Controller *ctrl)
{
    if (closed) {
        if (ctrl)
            ctrl->Close();
        return;
    }
    if (FAILED(hr) || !ctrl) {
        fail(QStringLiteral("WebView2 controller creation failed: %1").arg(hresultToString(hr)));
        return;
    }
    controller = ctrl;
    controller->get_CoreWebView2(&webview);
    if (!webview) {
        fail(QStringLiteral("WebView2 controller has no webview"));
        return;
    }

    // We compute bounds in physical pixels from the QML content rect and tell
    // WebView2 the exact DPI scale; monitor changes are reported by the shell.
    ComPtr<ICoreWebView2Controller3> c3;
    if (SUCCEEDED(controller.As(&c3))) {
        c3->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
        c3->put_ShouldDetectMonitorScaleChanges(FALSE);
        c3->put_RasterizationScale(dpr);
    }

    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(webview->get_Settings(&settings)) && settings) {
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(TRUE); // event fires only when enabled; handler sets Handled
        settings->put_IsWebMessageEnabled(TRUE);
        ComPtr<ICoreWebView2Settings2> settings2;
        if (SUCCEEDED(settings.As(&settings2)) && settings2) {
            LPWSTR ua = nullptr;
            if (SUCCEEDED(settings2->get_UserAgent(&ua)) && ua)
                userAgent = takeCoString(ua);
        }
    }

    controller->put_ZoomFactor(zoomFactor);
    wireEvents();
    applyBounds();
    controller->put_IsVisible(visible ? TRUE : FALSE);

    ready = true;
    if (q)
        emit q->ready();

    const QString url = pendingUrl;
    pendingUrl.clear();
    if (!url.isEmpty() && q)
        q->navigate(url);
}

void WebView2Engine::Impl::wireEvents()
{
    auto self = shared_from_this();

    webview->add_SourceChanged(
        Callback<ICoreWebView2SourceChangedEventHandler>(
            [self](ICoreWebView2 *sender, ICoreWebView2SourceChangedEventArgs *) -> HRESULT {
                if (self->closed || !self->q)
                    return S_OK;
                LPWSTR uri = nullptr;
                if (sender && SUCCEEDED(sender->get_Source(&uri)) && uri)
                    emit self->q->urlChanged(takeCoString(uri));
                return S_OK;
            }).Get(),
        nullptr);

    webview->add_DocumentTitleChanged(
        Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [self](ICoreWebView2 *sender, IUnknown *) -> HRESULT {
                if (self->closed || !self->q)
                    return S_OK;
                LPWSTR text = nullptr;
                if (sender && SUCCEEDED(sender->get_DocumentTitle(&text)) && text)
                    emit self->q->titleChanged(takeCoString(text));
                return S_OK;
            }).Get(),
        nullptr);

    webview->add_HistoryChanged(
        Callback<ICoreWebView2HistoryChangedEventHandler>(
            [self](ICoreWebView2 *sender, IUnknown *) -> HRESULT {
                if (self->closed || !self->q)
                    return S_OK;
                BOOL back = FALSE;
                BOOL forward = FALSE;
                if (sender) {
                    sender->get_CanGoBack(&back);
                    sender->get_CanGoForward(&forward);
                }
                emit self->q->historyChanged(back != FALSE, forward != FALSE);
                return S_OK;
            }).Get(),
        nullptr);

    webview->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [self](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *) -> HRESULT {
                if (self->closed || !self->q)
                    return S_OK;
                emit self->q->loadingChanged(true);
                return S_OK;
            }).Get(),
        nullptr);

    webview->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [self](ICoreWebView2 *sender, ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT {
                if (self->closed || !self->q)
                    return S_OK;
                BOOL ok = FALSE;
                COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                if (args) {
                    args->get_IsSuccess(&ok);
                    args->get_WebErrorStatus(&status);
                }
                // DocumentTitleChanged only fires when the title changes across
                // navigations; re-emitting here keeps the tab title fresh when
                // a page with the same title is reloaded/re-navigated.
                if (ok && sender) {
                    LPWSTR title = nullptr;
                    if (SUCCEEDED(sender->get_DocumentTitle(&title)) && title) {
                        const QString t = takeCoString(title);
                        if (!t.isEmpty())
                            emit self->q->titleChanged(t);
                    }
                }
                emit self->q->loadingChanged(false);
                emit self->q->navigationCompleted(ok != FALSE, int(status), QString());
                return S_OK;
            }).Get(),
        nullptr);

    webview->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [self](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
                if (self->closed || !self->q || !args)
                    return S_OK;
                LPWSTR uri = nullptr;
                args->get_Uri(&uri);
                const QString url = uri ? takeCoString(uri) : QString();
                BOOL userInitiated = FALSE;
                args->get_IsUserInitiated(&userInitiated);
                args->put_Handled(TRUE);
                if (!url.isEmpty())
                    emit self->q->newWindowRequested(url, userInitiated != FALSE);
                return S_OK;
            }).Get(),
        nullptr);

    webview->add_ContainsFullScreenElementChanged(
        Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
            [self](ICoreWebView2 *sender, IUnknown *) -> HRESULT {
                if (self->closed || !self->q || !sender)
                    return S_OK;
                BOOL full = FALSE;
                sender->get_ContainsFullScreenElement(&full);
                emit self->q->fullScreenChanged(full != FALSE);
                return S_OK;
            }).Get(),
        nullptr);

    ComPtr<ICoreWebView2_11> w11;
    if (SUCCEEDED(webview.As(&w11)) && w11) {
        w11->add_ContextMenuRequested(
            Callback<ICoreWebView2ContextMenuRequestedEventHandler>(
                [self](ICoreWebView2 *, ICoreWebView2ContextMenuRequestedEventArgs *args) -> HRESULT {
                    if (self->closed || !self->q || !args)
                        return S_OK;
                    POINT pt{0, 0};
                    args->get_Location(&pt);
                    bool editable = false;
                    bool hasSelection = false;
                    QString linkUri;
                    ComPtr<ICoreWebView2ContextMenuTarget> target;
                    if (SUCCEEDED(args->get_ContextMenuTarget(&target)) && target) {
                        BOOL edit = FALSE;
                        BOOL hasSel = FALSE;
                        BOOL hasLink = FALSE;
                        target->get_IsEditable(&edit);
                        target->get_HasSelection(&hasSel);
                        target->get_HasLinkUri(&hasLink);
                        editable = edit != FALSE;
                        hasSelection = hasSel != FALSE;
                        if (hasLink) {
                            LPWSTR link = nullptr;
                            if (SUCCEEDED(target->get_LinkUri(&link)) && link)
                                linkUri = takeCoString(link);
                        }
                    }
                    args->put_Handled(TRUE);
                    emit self->q->contextMenuRequested(pt.x, pt.y, editable, hasSelection, linkUri);
                    return S_OK;
                }).Get(),
            nullptr);
    }

    controller->add_AcceleratorKeyPressed(
        Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
            [self](ICoreWebView2Controller *, ICoreWebView2AcceleratorKeyPressedEventArgs *args)
                -> HRESULT {
                if (self->closed || !args)
                    return S_OK;
                COREWEBVIEW2_KEY_EVENT_KIND kind = COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN;
                args->get_KeyEventKind(&kind);
                if (kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN
                    && kind != COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN)
                    return S_OK;
                UINT vk = 0;
                args->get_VirtualKey(&vk);
                int mods = 0;
                if (GetKeyState(VK_CONTROL) & 0x8000)
                    mods |= 0x04000000; // Qt::ControlModifier
                if (GetKeyState(VK_SHIFT) & 0x8000)
                    mods |= 0x02000000; // Qt::ShiftModifier
                if (GetKeyState(VK_MENU) & 0x8000)
                    mods |= 0x08000000; // Qt::AltModifier
                if (self->accelHandler && self->accelHandler(int(vk), mods)) {
                    args->put_Handled(TRUE);
                    return S_OK;
                }
                return S_OK;
            }).Get(),
        nullptr);

    controller->add_ZoomFactorChanged(
        Callback<ICoreWebView2ZoomFactorChangedEventHandler>(
            [self](ICoreWebView2Controller *sender, IUnknown *) -> HRESULT {
                if (self->closed || !self->q || !sender)
                    return S_OK;
                double f = 1.0;
                if (SUCCEEDED(sender->get_ZoomFactor(&f))) {
                    self->zoomFactor = f;
                    emit self->q->zoomChanged(qreal(f));
                }
                return S_OK;
            }).Get(),
        nullptr);

    // Route probe (M0-b): only enabled when configureRouteProbe() was called.
    if (routeProbeEnabled) {
        webview->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        webview->add_WebResourceRequested(
            Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                [self](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
                    if (!self->closed)
                        self->handleRouteRequest(args);
                    return S_OK;
                }).Get(),
            nullptr);
    }

    // Download interception: active whenever a download directory is set
    // (M0 probe sets it explicitly; the shell sets it for every tab).
    if (downloadEnabled) {
        ComPtr<ICoreWebView2_4> w4;
        if (SUCCEEDED(webview.As(&w4)) && w4) {
            w4->add_DownloadStarting(
                Callback<ICoreWebView2DownloadStartingEventHandler>(
                    [self](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) -> HRESULT {
                        if (!self->closed)
                            self->onDownloadStarting(args);
                        return S_OK;
                    }).Get(),
                nullptr);
        }
    }
}

void WebView2Engine::Impl::handleRouteRequest(ICoreWebView2WebResourceRequestedEventArgs *args)
{
    if (!args || !envState || !envState->env)
        return;
    ComPtr<ICoreWebView2WebResourceRequest> request;
    if (FAILED(args->get_Request(&request)) || !request)
        return;
    LPWSTR uriPtr = nullptr;
    request->get_Uri(&uriPtr);
    const QString uri = uriPtr ? takeCoString(uriPtr) : QString();
    const QUrl url(uri);
    if (url.host().compare(routeHost, Qt::CaseInsensitive) != 0)
        return; // pass through: zero impact on other hosts

    LPWSTR methodPtr = nullptr;
    request->get_Method(&methodPtr);
    const QString method = methodPtr ? takeCoString(methodPtr).toUpper() : QStringLiteral("GET");
    QString rangeHeader;
    {
        ComPtr<ICoreWebView2HttpRequestHeaders> headers;
        if (SUCCEEDED(request->get_Headers(&headers)) && headers) {
            LPWSTR rangePtr = nullptr;
            if (SUCCEEDED(headers->GetHeader(L"Range", &rangePtr)) && rangePtr)
                rangeHeader = takeCoString(rangePtr);
        }
    }

    const QString decodedPath = QUrl::fromPercentEncoding(url.path(QUrl::FullyEncoded).toUtf8());
    int status = 200;
    QString reason = QStringLiteral("OK");
    QString contentType = QStringLiteral("text/html; charset=utf-8");
    QByteArray body;
    qint64 contentLength = 0;
    QString extraHeaders;

    auto respondError = [&](int code, const QString &why, const QString &message) {
        status = code;
        reason = why;
        body = message.toUtf8();
        contentType = QStringLiteral("text/plain; charset=utf-8");
        contentLength = body.size();
    };

    if (!tb::isSafeRelativePath(decodedPath)) {
        respondError(403, QStringLiteral("Forbidden"),
                     QStringLiteral("403 forbidden: path escapes route root"));
    } else {
        const QString root = QDir::cleanPath(QDir(routeRootDir).canonicalPath());
        const QString rootWithSlash = root + QLatin1Char('/');
        QString candidate = QDir::cleanPath(routeRootDir + QLatin1Char('/') + decodedPath);
        if (candidate == QDir::cleanPath(routeRootDir))
            candidate = rootWithSlash + QStringLiteral("index.html");
        const bool inside = candidate.startsWith(rootWithSlash, Qt::CaseInsensitive);
        if (!inside) {
            respondError(403, QStringLiteral("Forbidden"),
                         QStringLiteral("403 forbidden: path escapes route root"));
        } else {
            QFileInfo fi(candidate);
            if (fi.isDir()) {
                candidate = candidate + QStringLiteral("/index.html");
                fi = QFileInfo(candidate);
            }
            if (!fi.exists() && !fi.fileName().contains(QLatin1Char('.'))) {
                const QString fallback = candidate + QStringLiteral("/index.html");
                if (QFileInfo::exists(fallback)) {
                    candidate = fallback;
                    fi = QFileInfo(candidate);
                }
            }
            if (!fi.exists() || !fi.isFile()) {
                respondError(404, QStringLiteral("Not Found"), QStringLiteral("404 not found"));
            } else {
                const QString canonical = fi.canonicalFilePath();
                if (!canonical.startsWith(rootWithSlash, Qt::CaseInsensitive)) {
                    respondError(403, QStringLiteral("Forbidden"),
                                 QStringLiteral("403 forbidden: symlink escapes route root"));
                } else {
                    QFile file(candidate);
                    if (!file.open(QIODevice::ReadOnly)) {
                        respondError(403, QStringLiteral("Forbidden"),
                                     QStringLiteral("403 cannot read file"));
                    } else {
                        const QByteArray full = file.readAll();
                        const qint64 size = full.size();
                        contentType = tb::mimeForPath(candidate);
                        const bool isHead = method == QLatin1String("HEAD");
                        const tb::SingleRange range = tb::parseSingleRange(rangeHeader, size);
                        if (range.mode == tb::SingleRange::Unsatisfiable) {
                            status = 416;
                            reason = QStringLiteral("Range Not Satisfiable");
                            body.clear();
                            contentLength = 0;
                            extraHeaders = QStringLiteral("Content-Range: bytes */%1\r\n").arg(size);
                        } else if (range.mode == tb::SingleRange::Partial) {
                            status = 206;
                            reason = QStringLiteral("Partial Content");
                            const qint64 len = range.end - range.start + 1;
                            contentLength = len;
                            body = isHead ? QByteArray() : full.mid(range.start, len);
                            extraHeaders = QStringLiteral("Content-Range: bytes %1-%2/%3\r\n")
                                                .arg(range.start).arg(range.end).arg(size);
                        } else {
                            status = 200;
                            reason = QStringLiteral("OK");
                            contentLength = size;
                            body = isHead ? QByteArray() : full;
                        }
                    }
                }
            }
        }
    }

    QString headers = QStringLiteral("Content-Type: %1\r\nContent-Length: %2\r\n%3"
                                     "Accept-Ranges: bytes\r\nCache-Control: no-store\r\n"
                                     "Access-Control-Allow-Origin: *\r\n")
                          .arg(contentType)
                          .arg(contentLength)
                          .arg(extraHeaders);
    IStream *stream = nullptr;
    if (!body.isEmpty()) {
        stream = SHCreateMemStream(reinterpret_cast<const BYTE *>(body.constData()),
                                   static_cast<UINT>(body.size()));
    }
    ComPtr<ICoreWebView2WebResourceResponse> response;
    const std::wstring reasonW = reason.toStdWString();
    const std::wstring headersW = headers.toStdWString();
    if (SUCCEEDED(envState->env->CreateWebResourceResponse(stream, status, reasonW.c_str(),
                                                           headersW.c_str(), &response))
        && response) {
        args->put_Response(response.Get());
    }
    if (stream)
        stream->Release();

    COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    args->get_ResourceContext(&context);
    QJsonObject entry;
    entry.insert(QStringLiteral("url"), uri);
    entry.insert(QStringLiteral("method"), method);
    entry.insert(QStringLiteral("path"), decodedPath);
    entry.insert(QStringLiteral("status"), status);
    entry.insert(QStringLiteral("range"), rangeHeader);
    entry.insert(QStringLiteral("contentLength"), contentLength);
    entry.insert(QStringLiteral("resourceContext"), int(context));
    routeLog.append(entry);
    while (routeLog.size() > 200)
        routeLog.removeFirst();
}

QString WebView2Engine::Impl::uniqueTarget(const QString &fileName) const
{
    const QFileInfo fi(fileName);
    const QString stem = fi.completeBaseName().isEmpty() ? fileName : fi.completeBaseName();
    const QString suffix = fi.suffix();
    auto make = [&](int n) {
        if (n == 0)
            return fileName;
        return suffix.isEmpty() ? QStringLiteral("%1 (%2)").arg(stem).arg(n)
                                : QStringLiteral("%1 (%2).%3").arg(stem).arg(n).arg(suffix);
    };
    int n = 0;
    QString candidate = QDir(downloadDir).filePath(make(n));
    while (QFileInfo::exists(candidate) || QFileInfo::exists(candidate + QStringLiteral(".part"))
           || QFileInfo::exists(candidate + QStringLiteral(".part.lock")))
        candidate = QDir(downloadDir).filePath(make(++n));
    return candidate;
}

void WebView2Engine::Impl::startCustomDownload(const QUrl &url, const QString &target,
                                               const QString &cookieHeader)
{
    auto self = shared_from_this();
    auto *dl = new SimpleDownload(q);
    dl->setUserAgent(userAgent);
    dl->setProxy(QNetworkProxy(QNetworkProxy::NoProxy)); // M4 wires proxy config
    QString referer;
    if (webview) {
        LPWSTR src = nullptr;
        if (SUCCEEDED(webview->get_Source(&src)) && src)
            referer = takeCoString(src);
    }
    QJsonObject startEv;
    startEv.insert(QStringLiteral("kind"), QStringLiteral("custom-start"));
    startEv.insert(QStringLiteral("key"), target);
    startEv.insert(QStringLiteral("url"), url.toString());
    startEv.insert(QStringLiteral("target"), target);
    startEv.insert(QStringLiteral("cookiesPresent"), !cookieHeader.isEmpty());
    emitDownload(startEv);
    customDownloads.append(dl);
    QObject::connect(dl, &SimpleDownload::progress, q,
                     [self, target](qint64 received, qint64 total) {
                         QJsonObject ev;
                         ev.insert(QStringLiteral("kind"), QStringLiteral("download-progress"));
                         ev.insert(QStringLiteral("key"), target);
                         ev.insert(QStringLiteral("via"), QStringLiteral("segmented-probe"));
                         ev.insert(QStringLiteral("received"), double(received));
                         ev.insert(QStringLiteral("total"), double(total));
                         self->emitDownload(ev);
                     });
    QObject::connect(dl, &SimpleDownload::finished, q,
                     [self, dl, url, target](bool ok, const QString &path, const QString &error,
                                             int exitCode) {
                         QJsonObject ev;
                         ev.insert(QStringLiteral("kind"),
                                   ok ? QStringLiteral("done") : QStringLiteral("failed"));
                         ev.insert(QStringLiteral("key"), target);
                         ev.insert(QStringLiteral("via"), QStringLiteral("segmented-probe"));
                         ev.insert(QStringLiteral("url"), url.toString());
                         ev.insert(QStringLiteral("path"), path);
                         ev.insert(QStringLiteral("size"),
                                   QFileInfo::exists(path) ? QFileInfo(path).size() : 0);
                         ev.insert(QStringLiteral("sha256"), sha256OfFile(path));
                         ev.insert(QStringLiteral("shaMatch"), dl->shaMatches());
                         ev.insert(QStringLiteral("exitCode"), exitCode);
                         if (!error.isEmpty())
                             ev.insert(QStringLiteral("error"), error);
                         self->downloadEvents.append(ev);
                         if (self->q)
                             emit self->q->downloadEvent(ev);
                         dl->deleteLater();
                     });
    dl->start(url, target, cookieHeader, referer, QString());
}

void WebView2Engine::Impl::onDownloadStarting(ICoreWebView2DownloadStartingEventArgs *args)
{
    if (!args)
        return;
    ComPtr<ICoreWebView2DownloadOperation> op;
    args->get_DownloadOperation(&op);
    QString uri;
    QString contentDisposition;
    QString mime;
    QString defaultResultPath;
    LPWSTR p = nullptr;
    if (op && SUCCEEDED(op->get_Uri(&p)) && p)
        uri = takeCoString(p);
    if (op && SUCCEEDED(op->get_ContentDisposition(&p)) && p)
        contentDisposition = takeCoString(p);
    if (op && SUCCEEDED(op->get_MimeType(&p)) && p)
        mime = takeCoString(p);
    if (SUCCEEDED(args->get_ResultFilePath(&p)) && p)
        defaultResultPath = takeCoString(p);
    const QUrl u(uri);
    QString suggested = fileNameFromDisposition(contentDisposition);
    if (suggested.isEmpty() && !defaultResultPath.isEmpty())
        suggested = QFileInfo(defaultResultPath).fileName();
    if (suggested.isEmpty())
        suggested = QUrl::fromPercentEncoding(u.fileName().toUtf8());
    suggested = sanitizeFileName(suggested);
    const QString target = uniqueTarget(suggested);
    const bool replayable = (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https"));

    QJsonObject ev;
    ev.insert(QStringLiteral("kind"), QStringLiteral("download-starting"));
    ev.insert(QStringLiteral("key"), target);
    ev.insert(QStringLiteral("uri"), uri);
    ev.insert(QStringLiteral("url"), uri);
    ev.insert(QStringLiteral("suggested"), suggested);
    ev.insert(QStringLiteral("name"), suggested);
    ev.insert(QStringLiteral("mime"), mime);
    ev.insert(QStringLiteral("target"), target);
    ev.insert(QStringLiteral("engine"), replayable ? QStringLiteral("segmented") : QStringLiteral("native"));

    if (replayable) {
        args->put_Handled(TRUE);
        args->put_Cancel(TRUE);
        emitDownload(ev);
        auto self = shared_from_this();
        ComPtr<ICoreWebView2Deferral> deferral;
        args->GetDeferral(&deferral);
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2CookieManager> cm;
        if (SUCCEEDED(webview.As(&w2)) && w2)
            w2->get_CookieManager(&cm);
        if (cm) {
            const std::wstring wUri = uri.toStdWString();
            cm->GetCookies(
                wUri.c_str(),
                Callback<ICoreWebView2GetCookiesCompletedHandler>(
                    [self, u, target, deferral](HRESULT hr,
                                                ICoreWebView2CookieList *list) -> HRESULT {
                        QString cookieHeader;
                        if (SUCCEEDED(hr) && list) {
                            UINT count = 0;
                            list->get_Count(&count);
                            QStringList parts;
                            for (UINT i = 0; i < count; ++i) {
                                ComPtr<ICoreWebView2Cookie> c;
                                if (FAILED(list->GetValueAtIndex(i, &c)) || !c)
                                    continue;
                                LPWSTR n = nullptr;
                                LPWSTR v = nullptr;
                                c->get_Name(&n);
                                c->get_Value(&v);
                                const QString name = n ? takeCoString(n) : QString();
                                const QString value = v ? takeCoString(v) : QString();
                                if (!name.isEmpty())
                                    parts << (name + QLatin1Char('=') + value);
                            }
                            cookieHeader = parts.join(QStringLiteral("; "));
                        }
                        if (deferral)
                            deferral->Complete();
                        self->startCustomDownload(u, target, cookieHeader);
                        return S_OK;
                    }).Get());
        } else {
            if (deferral)
                deferral->Complete();
            startCustomDownload(u, target, QString());
        }
    } else {
        // blob: / data: etc: WebView2's native downloader, written to a .part
        // path then renamed on completion so the real name is never half-written.
        args->put_Handled(TRUE);
        args->put_Cancel(FALSE);
        const QString partPath = target + QStringLiteral(".part");
        const std::wstring partW = QDir::toNativeSeparators(partPath).toStdWString();
        args->put_ResultFilePath(partW.c_str());
        emitDownload(ev);
        ++nativePending;
        auto self = shared_from_this();
        if (op) {
            op->add_BytesReceivedChanged(
                Callback<ICoreWebView2BytesReceivedChangedEventHandler>(
                    [self, target](ICoreWebView2DownloadOperation *sender, IUnknown *) -> HRESULT {
                        if (self->closed || !sender)
                            return S_OK;
                        INT64 recv = 0;
                        INT64 total = 0;
                        sender->get_BytesReceived(&recv);
                        sender->get_TotalBytesToReceive(&total);
                        QJsonObject pev;
                        pev.insert(QStringLiteral("kind"), QStringLiteral("download-progress"));
                        pev.insert(QStringLiteral("key"), target);
                        pev.insert(QStringLiteral("via"), QStringLiteral("native"));
                        pev.insert(QStringLiteral("received"), double(recv));
                        pev.insert(QStringLiteral("total"), double(total));
                        self->emitDownload(pev);
                        return S_OK;
                    }).Get(),
                nullptr);
            op->add_StateChanged(
                Callback<ICoreWebView2StateChangedEventHandler>(
                    [self, partPath, target, uri](ICoreWebView2DownloadOperation *sender,
                                                  IUnknown *) -> HRESULT {
                        COREWEBVIEW2_DOWNLOAD_STATE state = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
                        if (sender)
                            sender->get_State(&state);
                        if (state == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS)
                            return S_OK;
                        const bool completed = state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;
                        QString finalPath = target;
                        if (completed) {
                            if (QFileInfo::exists(target))
                                QFile::remove(target);
                            if (!QFile::rename(partPath, target))
                                finalPath = partPath;
                        }
                        QJsonObject ev;
                        ev.insert(QStringLiteral("kind"),
                                  completed ? QStringLiteral("done") : QStringLiteral("failed"));
                        ev.insert(QStringLiteral("key"), target);
                        ev.insert(QStringLiteral("via"), QStringLiteral("native"));
                        ev.insert(QStringLiteral("url"), uri);
                        ev.insert(QStringLiteral("path"), finalPath);
                        ev.insert(QStringLiteral("state"), int(state));
                        if (completed) {
                            QFileInfo fi(finalPath);
                            ev.insert(QStringLiteral("size"), fi.size());
                            ev.insert(QStringLiteral("sha256"), sha256OfFile(finalPath));
                        } else {
                            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason =
                                COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
                            if (sender && SUCCEEDED(sender->get_InterruptReason(&reason)))
                                ev.insert(QStringLiteral("interruptReason"), int(reason));
                        }
                        self->downloadEvents.append(ev);
                        if (self->q)
                            emit self->q->downloadEvent(ev);
                        if (self->nativePending > 0)
                            --self->nativePending;
                        return S_OK;
                    }).Get(),
                nullptr);
        } else {
            --nativePending;
        }
    }
}

void WebView2Engine::setBounds(const QRect &physicalBounds, qreal dprValue)
{
    auto impl = m_impl;
    impl->bounds = physicalBounds;
    impl->dpr = dprValue > 0.0 ? dprValue : 1.0;
    impl->applyBounds();
}

void WebView2Engine::setVisible(bool visible)
{
    auto impl = m_impl;
    impl->visible = visible;
    if (impl->controller && !impl->closed)
        impl->controller->put_IsVisible(visible ? TRUE : FALSE);
}

bool WebView2Engine::isReady() const
{
    return m_impl->ready;
}

void WebView2Engine::navigate(const QString &url)
{
    auto impl = m_impl;
    if (url.isEmpty())
        return;
    if (!impl->ready) {
        impl->pendingUrl = url;
        return;
    }
    if (!impl->webview)
        return;
    const std::wstring w = url.toStdWString();
    impl->webview->Navigate(w.c_str());
}

void WebView2Engine::back()
{
    if (m_impl->ready && m_impl->webview)
        m_impl->webview->GoBack();
}

void WebView2Engine::forward()
{
    if (m_impl->ready && m_impl->webview)
        m_impl->webview->GoForward();
}

void WebView2Engine::reload(bool bypassCache)
{
    auto impl = m_impl;
    if (!impl->ready || !impl->webview)
        return;
    if (bypassCache) {
        impl->webview->CallDevToolsProtocolMethod(
            L"Page.reload", L"{\"ignoreCache\":true}",
            Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                [](HRESULT, LPCWSTR) -> HRESULT { return S_OK; }).Get());
    } else {
        impl->webview->Reload();
    }
}

void WebView2Engine::stop()
{
    if (m_impl->ready && m_impl->webview)
        m_impl->webview->Stop();
}

void WebView2Engine::setZoom(qreal factor)
{
    auto impl = m_impl;
    const qreal clamped = qBound(0.25, factor, 5.0);
    impl->zoomFactor = clamped;
    if (impl->controller && !impl->closed && impl->ready)
        impl->controller->put_ZoomFactor(clamped);
    emit zoomChanged(clamped);
}

qreal WebView2Engine::zoom() const
{
    if (m_impl->controller && !m_impl->closed && m_impl->ready) {
        double f = 1.0;
        if (SUCCEEDED(m_impl->controller->get_ZoomFactor(&f)))
            return qreal(f);
    }
    return m_impl->zoomFactor;
}

void WebView2Engine::openDevTools()
{
    if (m_impl->ready && m_impl->webview)
        m_impl->webview->OpenDevToolsWindow();
}

void WebView2Engine::executeScript(const QString &script,
                                   std::function<void(const QString &, bool)> callback)
{
    auto impl = m_impl;
    if (!impl->ready || !impl->webview) {
        if (callback)
            callback(QString(), false);
        return;
    }
    auto cb = std::make_shared<std::function<void(const QString &, bool)>>(std::move(callback));
    const std::wstring w = script.toStdWString();
    impl->webview->ExecuteScript(
        w.c_str(),
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [cb](HRESULT hr, LPCWSTR resultJson) -> HRESULT {
                if (cb && *cb) {
                    if (FAILED(hr))
                        (*cb)(QString(), false);
                    else
                        (*cb)(resultJson ? QString::fromWCharArray(resultJson) : QString(), true);
                }
                return S_OK;
            }).Get());
}

void WebView2Engine::clickAt(double x, double y, std::function<void(bool)> callback)
{
    auto impl = m_impl;
    if (!impl->ready || !impl->webview) {
        if (callback)
            callback(false);
        return;
    }
    auto done = std::make_shared<std::function<void(bool)>>(std::move(callback));
    const QString moved = QStringLiteral(
        "{\"type\":\"mouseMoved\",\"x\":%1,\"y\":%2,\"button\":\"none\"}")
        .arg(x, 0, 'f', 2).arg(y, 0, 'f', 2);
    const QString pressed = QStringLiteral(
        "{\"type\":\"mousePressed\",\"x\":%1,\"y\":%2,\"button\":\"left\",\"clickCount\":1}")
        .arg(x, 0, 'f', 2).arg(y, 0, 'f', 2);
    const QString released = QStringLiteral(
        "{\"type\":\"mouseReleased\",\"x\":%1,\"y\":%2,\"button\":\"left\",\"clickCount\":1}")
        .arg(x, 0, 'f', 2).arg(y, 0, 'f', 2);
    const std::wstring method = L"Input.dispatchMouseEvent";
    const std::wstring movedW = moved.toStdWString();
    impl->webview->CallDevToolsProtocolMethod(
        method.c_str(), movedW.c_str(),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [impl, pressed, released, done](HRESULT hr, LPCWSTR) -> HRESULT {
                if (FAILED(hr) || impl->closed || !impl->webview) {
                    if (done && *done)
                        (*done)(false);
                    return S_OK;
                }
                const std::wstring pressedW = pressed.toStdWString();
                impl->webview->CallDevToolsProtocolMethod(
                    L"Input.dispatchMouseEvent", pressedW.c_str(),
                    Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                        [impl, released, done](HRESULT hr1, LPCWSTR) -> HRESULT {
                            if (FAILED(hr1) || impl->closed || !impl->webview) {
                                if (done && *done)
                                    (*done)(false);
                                return S_OK;
                            }
                            const std::wstring relW = released.toStdWString();
                            impl->webview->CallDevToolsProtocolMethod(
                                L"Input.dispatchMouseEvent", relW.c_str(),
                                Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                                    [done](HRESULT hr2, LPCWSTR) -> HRESULT {
                                        if (done && *done)
                                            (*done)(SUCCEEDED(hr2));
                                        return S_OK;
                                    }).Get());
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());
}

void WebView2Engine::close()
{
    auto impl = m_impl;
    if (impl->closed)
        return;
    impl->closed = true;
    impl->ready = false;
    if (impl->controller) {
        impl->controller->Close();
        impl->controller.Reset();
    }
    impl->webview.Reset();
}

void WebView2Engine::setDownloadDir(const QString &dir)
{
    auto impl = m_impl;
    impl->downloadDir = QDir::cleanPath(dir);
    impl->downloadEnabled = !impl->downloadDir.isEmpty();
    if (impl->downloadEnabled)
        QDir().mkpath(impl->downloadDir);
}

void WebView2Engine::setAcceleratorHandler(std::function<bool(int, int)> handler)
{
    m_impl->accelHandler = std::move(handler);
}

QString WebView2Engine::runtimeVersion() const
{
    return m_impl->envState ? m_impl->envState->runtimeVersion : QString();
}

QString WebView2Engine::lastError() const
{
    return m_impl->lastError;
}

QRect WebView2Engine::controllerBounds() const
{
    RECT r{};
    if (m_impl->controller && SUCCEEDED(m_impl->controller->get_Bounds(&r)))
        return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
    return QRect();
}

QString WebView2Engine::userAgent() const
{
    return m_impl->userAgent;
}

void WebView2Engine::configureRouteProbe(const QString &host, const QString &rootDir)
{
    m_impl->routeProbeEnabled = !host.isEmpty() && !rootDir.isEmpty();
    m_impl->routeHost = host;
    m_impl->routeRootDir = QDir::cleanPath(rootDir);
}

void WebView2Engine::enableDownloadProbe(const QString &outDir)
{
    setDownloadDir(outDir);
}

QJsonArray WebView2Engine::routeLog() const
{
    return m_impl->routeLog;
}

QJsonArray WebView2Engine::downloadEvents() const
{
    return m_impl->downloadEvents;
}

bool WebView2Engine::hasActiveDownloads() const
{
    const auto &impl = *m_impl;
    if (impl.nativePending > 0)
        return true;
    for (const auto &dl : impl.customDownloads) {
        if (dl && dl->isRunning())
            return true;
    }
    return false;
}
