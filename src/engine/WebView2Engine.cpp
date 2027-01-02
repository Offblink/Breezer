#include "engine/WebView2Engine.h"

#include "core/download/DownloadEngine.h"
#include "core/download/DownloadProbe.h"
#include "core/NavigationRules.h"
#include "core/ProbeParse.h"
#include "core/route/ProxyConfig.h"
#include "core/route/RouteHandler.h"
#include "core/route/RouteProbeHelpers.h"
#include "core/route/RouteRules.h"

#include <QBuffer>
#include <QClipboard>
#include <QColor>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMetaObject>
#include <QPointer>
#include <QRegularExpression>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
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

// Captures the DOM element under a right-click so images that WebView2's
// ContextMenuTarget does not report (CSS background-image covers such as the
// Bilibili video covers, <picture>, <video poster>, or an image nested inside
// a link) can still be offered to the image actions.
const wchar_t *kContextMenuDomProbe = LR"JS(
(function () {
  if (window.__breezerCtxInstalled) return;
  window.__breezerCtxInstalled = true;
  function absUrl(u) {
    if (!u) return '';
    try { return new URL(u, location.href).href; } catch (e) { return u; }
  }
  function fromBg(el) {
    var bg = '';
    try { bg = getComputedStyle(el).backgroundImage || ''; } catch (e) {}
    if (!bg || bg === 'none') return '';
    var m = /url\(["']?(.*?)["']?\)/.exec(bg);
    return m && m[1] ? absUrl(m[1]) : '';
  }
  function findImage(el, x, y) {
    var n = el;
    for (var depth = 0; n && depth < 14 && n.nodeType === 1; ++depth, n = n.parentElement) {
      if (n.tagName === 'IMG') {
        var src = n.currentSrc || n.src || n.getAttribute('data-src') || '';
        if (src) return absUrl(src);
      }
      if (n.tagName === 'PICTURE') {
        var inner = n.querySelector('img');
        if (inner && (inner.currentSrc || inner.src)) return absUrl(inner.currentSrc || inner.src);
      }
      if (n.tagName === 'VIDEO') {
        var poster = n.getAttribute('poster') || '';
        if (poster) return absUrl(poster);
      }
      var bg = fromBg(n);
      if (bg) return bg;
    }
    if (typeof x === 'number' && typeof y === 'number') {
      var stack = [];
      try { stack = document.elementsFromPoint(x, y) || []; } catch (e) {}
      for (var i = 0; i < stack.length; ++i) {
        var e2 = stack[i];
        if (e2.tagName === 'IMG' && (e2.currentSrc || e2.src))
          return absUrl(e2.currentSrc || e2.src);
        var bg2 = fromBg(e2);
        if (bg2) return bg2;
      }
    }
    return '';
  }
  function record(e) {
    try {
      var t = e.target;
      var at = null;
      try { at = document.elementFromPoint(e.clientX, e.clientY); } catch (err) {}
      var img = findImage(t, e.clientX, e.clientY);
      if (!img && at && at !== t) img = findImage(at, e.clientX, e.clientY);
      var link = '';
      try {
        var a = t && t.closest ? t.closest('a') : null;
        if (a && a.href) link = a.href;
      } catch (err) {}
      window.__breezerCtxMenu = { x: e.clientX, y: e.clientY, imageUrl: img || '', linkUrl: link || '', t: Date.now() };
    } catch (err) {}
  }
  function trackPointer(e) {
    try { window.__breezerPointer = { x: e.clientX, y: e.clientY, t: Date.now() }; } catch (err) {}
  }
  window.__breezerFindImageAt = function (x, y) {
    try {
      var at = document.elementFromPoint(x, y);
      var img = findImage(at, x, y);
      if (!img && at && at.parentElement) img = findImage(at.parentElement, x, y);
      return img || '';
    } catch (err) { return ''; }
  };
  function postEdge(near) {
    try {
      if (window.__breezerEdgeNear === near) return;
      window.__breezerEdgeNear = near;
      if (window.chrome && window.chrome.webview && window.chrome.webview.postMessage)
        window.chrome.webview.postMessage(JSON.stringify({ type: 'edgeHover', near: !!near }));
    } catch (err) {}
  }
  function trackEdge(e) {
    if (e && typeof e.clientX === 'number') postEdge(e.clientX <= 10);
  }
  window.addEventListener('mousemove', trackPointer, true);
  window.addEventListener('pointermove', trackPointer, true);
  window.addEventListener('mousemove', trackEdge, true);
  window.addEventListener('pointermove', trackEdge, true);
  window.addEventListener('mouseout', function (e) { if (!e.relatedTarget) postEdge(false); }, true);
  window.addEventListener('blur', function () { postEdge(false); });
  window.addEventListener('mousedown', function (e) { trackPointer(e); if (e.button === 2) record(e); }, true);
  // Any pointer press inside the page (including the blank page area) tells
  // the host to dismiss QML chrome popups/omnibox suggestions. The WebView2
  // GotFocus event alone is not reliable here: when the omnibox took QML
  // focus without native focus changing, clicking the page again never fires
  // GotFocus.
  window.addEventListener('pointerdown', function () {
    try {
      if (window.chrome && window.chrome.webview && window.chrome.webview.postMessage)
        window.chrome.webview.postMessage(JSON.stringify({ type: 'pagePointerDown' }));
    } catch (err) {}
  }, true);
  window.addEventListener('contextmenu', record, true);

  // <input type=file>: intercept the click (including input.click() from a
  // user-gesture handler and <label for>/nested label clicks) and ask the
  // host to show Tender's picker. The selected files are delivered back via
  // __breezerDeliverFiles() as File objects on a DataTransfer.
  window.__breezerFileInputs = {};
  function fileInputFromTarget(t) {
    if (!t || t.nodeType !== 1) return null;
    if (t.tagName === 'INPUT' && (t.type || '').toLowerCase() === 'file') return t;
    var label = t.closest ? t.closest('label') : null;
    if (label) {
      var ctl = label.control || (label.getAttribute('for')
        ? document.getElementById(label.getAttribute('for'))
        : label.querySelector('input[type=file]'));
      if (ctl && ctl.tagName === 'INPUT' && (ctl.type || '').toLowerCase() === 'file')
        return ctl;
    }
    return null;
  }
  window.addEventListener('click', function (e) {
    try {
      if (!e) return;
      var input = fileInputFromTarget(e.target);
      if (!input) return;
      if (input.hasAttribute('webkitdirectory')) return;
      var ua = navigator.userActivation;
      if (ua && !ua.isActive) return;
      e.preventDefault();
      e.stopImmediatePropagation();
      var id = 'bf' + Date.now().toString(36) + Math.random().toString(36).slice(2, 10);
      window.__breezerFileInputs[id] = input;
      var accept = input.getAttribute('accept') || '';
      if (window.chrome && window.chrome.webview && window.chrome.webview.postMessage)
        window.chrome.webview.postMessage(JSON.stringify({
          type: 'filePickerRequest', id: id, multiple: !!input.multiple, accept: accept
        }));
    } catch (err) {}
  }, true);
  window.__breezerDeliverFiles = function (id, files) {
    var input = window.__breezerFileInputs[id];
    if (!input) return 'no-input';
    try {
      var list = [];
      for (var i = 0; i < (files ? files.length : 0); ++i) {
        var f = files[i] || {};
        var bin = atob(f.b64 || '');
        var bytes = new Uint8Array(bin.length);
        for (var j = 0; j < bin.length; ++j) bytes[j] = bin.charCodeAt(j);
        list.push(new File([bytes], f.name || ('file' + i), { type: f.mime || '' }));
      }
      var dt = new DataTransfer();
      for (var k = 0; k < list.length; ++k) dt.items.add(list[k]);
      input.files = dt.files;
      delete window.__breezerFileInputs[id];
      input.dispatchEvent(new Event('input', { bubbles: true, composed: true }));
      input.dispatchEvent(new Event('change', { bubbles: true, composed: true }));
      return 'ok';
    } catch (err) {
      delete window.__breezerFileInputs[id];
      return 'error:' + (err && err.message ? err.message : err);
    }
  };
  window.__breezerCancelFileInput = function (id) { delete window.__breezerFileInputs[id]; };
})();
)JS";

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

// M5: read a COM IStream (WebView2 GetFavicon result) into a bounded byte array.
QByteArray readStreamAll(IStream *stream, int maxBytes = 4 * 1024 * 1024)
{
    QByteArray out;
    if (!stream)
        return out;
    STATSTG stat{};
    if (SUCCEEDED(stream->Stat(&stat, STATFLAG_NONAME)) && stat.cbSize.QuadPart > 0
        && stat.cbSize.QuadPart <= quint64(maxBytes))
        out.reserve(int(stat.cbSize.QuadPart));
    char buf[8192];
    while (out.size() < maxBytes) {
        ULONG read = 0;
        const HRESULT hr = stream->Read(buf, sizeof(buf), &read);
        if (FAILED(hr) || read == 0)
            break;
        out.append(buf, int(read));
        if (read < sizeof(buf))
            break;
    }
    return out;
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
    ComPtr<ICoreWebView2Profile2> profile2; // M5: captured from the first controller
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

void WebView2Env::clearBrowsingData(quint32 flags,
                                    std::function<void(bool, const QString &)> callback)
{
    auto state = m_state;
    if (!state->profile2) {
        if (callback)
            callback(false, QStringLiteral("WebView2 profile not ready"));
        return;
    }
    COREWEBVIEW2_BROWSING_DATA_KINDS kinds =
        static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(0);
    if (flags & tb::ClearBrowsingHistory)
        kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_BROWSING_HISTORY;
    if (flags & tb::ClearBrowsingCache)
        kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE
            | COREWEBVIEW2_BROWSING_DATA_KINDS_CACHE_STORAGE;
    if (flags & tb::ClearBrowsingCookies)
        kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_COOKIES
            | COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_DOM_STORAGE;
    if (kinds == 0) {
        if (callback)
            callback(true, QString());
        return;
    }
    auto cb = std::make_shared<std::function<void(bool, const QString &)>>(std::move(callback));
    const HRESULT hr = state->profile2->ClearBrowsingData(
        kinds,
        Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
            [cb](HRESULT errorCode) -> HRESULT {
                if (cb && *cb)
                    (*cb)(SUCCEEDED(errorCode),
                          SUCCEEDED(errorCode) ? QString() : hresultToString(errorCode));
                return S_OK;
            }).Get());
    if (FAILED(hr) && cb && *cb)
        (*cb)(false, hresultToString(hr));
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
    QRgb backgroundColor = qRgb(254, 247, 255);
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
    tb::RouteRules routeRules;
    tb::ProxySettings proxySettings;
    bool routeWired = false;
    int redirectHops = 0;
    bool downloadEnabled = false;
    QString downloadDir;
    QJsonArray downloadEvents;
    bool segmentedEnabled = true;
    int downloadStreams = 4;
    QList<QPointer<tb::DownloadProber>> probers;
    int nativePending = 0;

    // WebView2 reports a navigation that a newer navigation superseded, or
    // that turned into a download, as CONNECTION_ABORTED (9) or UNKNOWN (0)
    // instead of OPERATION_CANCELED (14). The follow-up NavigationStarting or
    // DownloadStarting arrives right after, so hold abort-like failures for a
    // short grace window and let those events cancel them.
    UINT64 latestNavId = 0;
    QString latestNavUrl;
    int navEpoch = 0;
    bool navInFlight = false;
    bool pendingAbortFailure = false;
    int pendingAbortStatus = 0;
    QString recentDownloadUri;
    qint64 recentDownloadAtMs = 0;
    void holdAbortFailure(int status);
    void cancelHeldAbort(bool emitCanceled);

    // M2: suspend (hidden background tabs), find, permissions, audio state.
    bool suspended = false;
    int suspendDelayMs = 300000;
    int suspendGeneration = 0;
    bool playingAudio = false;
    QString findTerm;
    bool findCase = false;
    ComPtr<ICoreWebView2Find> find;
    ComPtr<ICoreWebView2FindOptions> findOptions;
    bool findEventsWired = false;
    struct PendingPermission {
        ComPtr<ICoreWebView2Deferral> deferral;
        ComPtr<ICoreWebView2PermissionRequestedEventArgs> args;
    };
    QHash<int, PendingPermission> pendingPermissions;
    int nextPermissionId = 1;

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

    void resumeNow()
    {
        if (!suspended || !webview || closed)
            return;
        ComPtr<ICoreWebView2_3> w3;
        if (SUCCEEDED(webview.As(&w3)) && w3)
            w3->Resume();
        suspended = false;
        if (q)
            emit q->suspendedChanged(false);
    }

    void trySuspend(int generation)
    {
        if (closed || visible || !ready || !webview)
            return;
        if (generation != suspendGeneration)
            return;
        if (playingAudio || nativePending > 0)
            return;
        for (const auto &p : probers) {
            if (p && p->isRunning())
                return;
        }
        ComPtr<ICoreWebView2_3> w3;
        if (FAILED(webview.As(&w3)) || !w3)
            return;
        auto self = shared_from_this();
        w3->TrySuspend(Callback<ICoreWebView2TrySuspendCompletedHandler>(
                           [self](HRESULT hr, BOOL isSuccessful) -> HRESULT {
                               if (SUCCEEDED(hr) && isSuccessful && !self->closed) {
                                   self->suspended = true;
                                   if (self->q)
                                       emit self->q->suspendedChanged(true);
                               }
                               return S_OK;
                           }).Get());
    }

    void scheduleSuspend()
    {
        if (closed || visible || !ready || !webview)
            return;
        const int generation = ++suspendGeneration;
        const int delay = qMax(50, suspendDelayMs);
        auto self = shared_from_this();
        if (q)
            QTimer::singleShot(delay, q, [self, generation]() { self->trySuspend(generation); });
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

    void applyBackgroundColor()
    {
        if (!controller || closed)
            return;
        ComPtr<ICoreWebView2Controller2> c2;
        if (SUCCEEDED(controller.As(&c2)) && c2) {
            COREWEBVIEW2_COLOR c;
            c.A = qAlpha(backgroundColor);
            c.R = qRed(backgroundColor);
            c.G = qGreen(backgroundColor);
            c.B = qBlue(backgroundColor);
            c2->put_DefaultBackgroundColor(c);
        }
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
    bool applyCookies(const QVariantList &cookies);
    QVariantList pendingCookies;
    void ensureRouteWired();
    void handleRouteRequest(ICoreWebView2WebResourceRequestedEventArgs *args);
    void completeRouteRequest(ICoreWebView2WebResourceRequestedEventArgs *args,
                              const tb::RouteResponse &resp, const tb::RouteHttpRequest &req,
                              bool probe, ComPtr<ICoreWebView2Deferral> deferral);
    void emitHit(const QString &url, const QString &ruleId, const QString &action,
                 const QString &scope);
    void onDownloadStarting(ICoreWebView2DownloadStartingEventArgs *args);
    void finishDownloadStarting(ComPtr<ICoreWebView2DownloadStartingEventArgs> args,
                                ComPtr<ICoreWebView2DownloadOperation> op,
                                ComPtr<ICoreWebView2Deferral> deferral, const QUrl &url,
                                const QString &uri, const QString &suggested, const QString &mime,
                                const QString &cookieHeader, const QString &referer,
                                const tb::DownloadProbeResult &probe);
    void startNativeDownload(ICoreWebView2DownloadStartingEventArgs *args,
                             ICoreWebView2DownloadOperation *opPtr, const QString &target,
                             const QString &uri);
    QString uniqueTarget(const QString &fileName) const;
};

void WebView2Engine::Impl::holdAbortFailure(int status)
{
    pendingAbortFailure = true;
    pendingAbortStatus = status;
    const int epoch = ++navEpoch;
    auto self = shared_from_this();
    QPointer<WebView2Engine> qRef = q;
    QTimer::singleShot(250, qRef ? static_cast<QObject *>(qRef.data()) : nullptr,
                       [self, qRef, epoch]() {
                           if (!qRef || self->closed || !self->pendingAbortFailure
                               || self->navEpoch != epoch)
                               return;
                           self->pendingAbortFailure = false;
                           self->navInFlight = false;
                           const int heldStatus = self->pendingAbortStatus;
                           emit qRef->loadingChanged(false);
                           emit qRef->navigationCompleted(false, heldStatus, QString());
                       });
}

void WebView2Engine::Impl::cancelHeldAbort(bool emitCanceled)
{
    if (!pendingAbortFailure)
        return;
    pendingAbortFailure = false;
    ++navEpoch;
    if (!emitCanceled)
        return;
    navInFlight = false;
    if (q) {
        emit q->loadingChanged(false);
        emit q->navigationCompleted(false, 14, QString());
    }
}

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
    applyBackgroundColor();
    // M5: keep the profile around so ClearBrowsingData works even after this
    // tab is closed.
    {
        ComPtr<ICoreWebView2_13> w13;
        if (SUCCEEDED(webview.As(&w13)) && w13) {
            ComPtr<ICoreWebView2Profile> prof;
            if (SUCCEEDED(w13->get_Profile(&prof)) && prof) {
                ComPtr<ICoreWebView2Profile2> p2;
                if (SUCCEEDED(prof.As(&p2)) && p2 && envState)
                    envState->profile2 = p2;
            }
        }
    }
    webview->AddScriptToExecuteOnDocumentCreated(
        kContextMenuDomProbe,
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [](HRESULT, LPCWSTR) -> HRESULT { return S_OK; }).Get());

    wireEvents();
    applyBounds();
    controller->put_IsVisible(visible ? TRUE : FALSE);

    ready = true;
    if (q)
        emit q->ready();

    auto self = shared_from_this();
    auto finishInit = [self]() {
        if (self->closed)
            return;
        if (!self->visible)
            self->scheduleSuspend();
        const QString url = self->pendingUrl;
        self->pendingUrl.clear();
        if (!url.isEmpty() && self->q)
            self->q->navigate(url);
    };
    if (!pendingCookies.isEmpty()) {
        const QVariantList queued = pendingCookies;
        pendingCookies.clear();
        const bool added = applyCookies(queued);
        // AddOrUpdateCookie is fire-and-forget; wait for one cookie-manager
        // round trip so imported cookies exist before the pending URL loads.
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2CookieManager> cm;
        if (added && webview && SUCCEEDED(webview.As(&w2)) && w2)
            w2->get_CookieManager(&cm);
        if (cm) {
            cm->GetCookies(
                L"http://localhost/",
                Callback<ICoreWebView2GetCookiesCompletedHandler>(
                    [finishInit](HRESULT, ICoreWebView2CookieList *) -> HRESULT {
                        finishInit();
                        return S_OK;
                    }).Get());
            return;
        }
    }
    finishInit();
}

void WebView2Engine::Impl::wireEvents()
{
    auto self = shared_from_this();

    webview->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [self](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
                if (self->closed || !self->q || !args)
                    return S_OK;
                LPWSTR text = nullptr;
                if (SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) {
                    const QString msg = takeCoString(text);
                    const QJsonDocument doc = QJsonDocument::fromJson(msg.toUtf8());
                    if (doc.isObject()) {
                        const QJsonObject obj = doc.object();
                        const QString type = obj.value(QStringLiteral("type")).toString();
                        if (type == QLatin1String("edgeHover")) {
                            emit self->q->contentLeftEdgeHoverChanged(
                                obj.value(QStringLiteral("near")).toBool());
                        } else if (type == QLatin1String("pagePointerDown")) {
                            emit self->q->contentFocused();
                        } else if (type == QLatin1String("filePickerRequest")) {
                            const QString id = obj.value(QStringLiteral("id")).toString();
                            const QString accept = obj.value(QStringLiteral("accept")).toString();
                            static const QRegularExpression idRe(
                                QStringLiteral("^bf[a-z0-9]{4,32}$"));
                            if (idRe.match(id).hasMatch() && accept.size() <= 500) {
                                emit self->q->fileInputRequested(
                                    id, obj.value(QStringLiteral("multiple")).toBool(), accept);
                            }
                        }
                    }
                }
                return S_OK;
            }).Get(),
        nullptr);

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
            [self](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
                if (self->closed || !self->q)
                    return S_OK;
                if (args) {
                    LPWSTR uri = nullptr;
                    if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
                        const QString url = takeCoString(uri);
                        UINT64 navId = 0;
                        args->get_NavigationId(&navId);
                        self->latestNavId = navId;
                        self->latestNavUrl = url;
                        self->navInFlight = true;
                        // A new navigation supersedes any held abort failure
                        // from the previous one.
                        self->cancelHeldAbort(false);
                        emit self->q->navigationStarted(url);
                        const QString scheme = QUrl(url).scheme().toLower();
                        if (scheme == QLatin1String("breezer")
                            || scheme == QLatin1String("tenderbrowser")) {
                            args->put_Cancel(TRUE);
                            emit self->q->internalNavigationRequested(url);
                            return S_OK;
                        }
                        if (tb::isExternalScheme(scheme)) {
                            args->put_Cancel(TRUE);
                            emit self->q->externalProtocolRequested(url, scheme);
                            return S_OK;
                        }
                        if ((scheme == QLatin1String("http") || scheme == QLatin1String("https"))
                            && self->routeRules.hasActiveRules()) {
                            const tb::RouteRule *rule = self->routeRules.match(url, true);
                            if (rule && rule->action == tb::RouteAction::Redirect) {
                                const QString target = tb::RouteRules::expandPlaceholders(
                                    rule->target, url, rule->id, false);
                                if (!target.isEmpty() && target != url && self->redirectHops < 5) {
                                    self->redirectHops++;
                                    args->put_Cancel(TRUE);
                                    self->emitHit(url, rule->id,
                                                  tb::RouteRules::actionName(rule->action),
                                                  tb::RouteRules::scopeName(rule->scope));
                                    auto selfEngine = self->q;
                                    QTimer::singleShot(0, selfEngine, [selfEngine, target]() {
                                        if (selfEngine)
                                            selfEngine->navigate(target);
                                    });
                                    return S_OK;
                                }
                            }
                        }
                    }
                }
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
                UINT64 navId = 0;
                if (args) {
                    args->get_IsSuccess(&ok);
                    args->get_WebErrorStatus(&status);
                    args->get_NavigationId(&navId);
                }
                // Completion for a navigation that a newer one already replaced.
                if (!ok && navId != 0 && self->latestNavId != 0 && navId != self->latestNavId)
                    return S_OK;
                const int statusInt = int(status);
                if (!ok && tb::isAbortLikeWebError(statusInt)) {
                    // If a download already started for this navigation's URL,
                    // the "failure" is just the navigation becoming a download.
                    const qint64 now = QDateTime::currentMSecsSinceEpoch();
                    if (!self->recentDownloadUri.isEmpty()
                        && now - self->recentDownloadAtMs <= 1500
                        && (self->recentDownloadUri == self->latestNavUrl
                            || QUrl(self->recentDownloadUri) == QUrl(self->latestNavUrl))) {
                        self->recentDownloadUri.clear();
                        self->navInFlight = false;
                        if (self->q) {
                            emit self->q->loadingChanged(false);
                            emit self->q->navigationCompleted(false, 14, QString());
                        }
                        return S_OK;
                    }
                    // WebView2 raises this completion before the follow-up
                    // NavigationStarting (superseded) or DownloadStarting
                    // (download). Hold it briefly so those events cancel it.
                    self->holdAbortFailure(statusInt);
                    return S_OK;
                }
                self->cancelHeldAbort(false);
                self->navInFlight = false;
                if (ok)
                    self->redirectHops = 0;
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
                emit self->q->navigationCompleted(ok != FALSE, statusInt, QString());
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
                bool prefersWindow = false;
                ComPtr<ICoreWebView2WindowFeatures> features;
                if (SUCCEEDED(args->get_WindowFeatures(&features)) && features) {
                    BOOL hasPos = FALSE;
                    BOOL hasSize = FALSE;
                    features->get_HasPosition(&hasPos);
                    features->get_HasSize(&hasSize);
                    prefersWindow = hasPos != FALSE || hasSize != FALSE;
                }
                args->put_Handled(TRUE);
                // Blank/script popups (e.g. Document Picture-in-Picture
                // requests that WebView2 surfaces as about:blank) must not
                // turn into empty tabs.
                if (!tb::isIgnorablePopupUrl(url))
                    emit self->q->newWindowRequested(url, userInitiated != FALSE, prefersWindow);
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
                    QJsonObject info;
                    info.insert(QStringLiteral("x"), int(pt.x));
                    info.insert(QStringLiteral("y"), int(pt.y));
                    ComPtr<ICoreWebView2ContextMenuTarget> target;
                    if (SUCCEEDED(args->get_ContextMenuTarget(&target)) && target) {
                        BOOL edit = FALSE;
                        BOOL hasSel = FALSE;
                        BOOL hasLink = FALSE;
                        BOOL hasLinkText = FALSE;
                        BOOL hasSource = FALSE;
                        target->get_IsEditable(&edit);
                        target->get_HasSelection(&hasSel);
                        target->get_HasLinkUri(&hasLink);
                        target->get_HasLinkText(&hasLinkText);
                        target->get_HasSourceUri(&hasSource);
                        info.insert(QStringLiteral("editable"), edit != FALSE);
                        info.insert(QStringLiteral("hasSelection"), hasSel != FALSE);
                        if (hasLink) {
                            LPWSTR link = nullptr;
                            if (SUCCEEDED(target->get_LinkUri(&link)) && link)
                                info.insert(QStringLiteral("linkUri"), takeCoString(link));
                        }
                        if (hasLinkText) {
                            LPWSTR txt = nullptr;
                            if (SUCCEEDED(target->get_LinkText(&txt)) && txt)
                                info.insert(QStringLiteral("linkText"), takeCoString(txt));
                        }
                        if (hasSel) {
                            LPWSTR txt = nullptr;
                            if (SUCCEEDED(target->get_SelectionText(&txt)) && txt)
                                info.insert(QStringLiteral("selectedText"), takeCoString(txt));
                        }
                        if (hasSource) {
                            LPWSTR src = nullptr;
                            if (SUCCEEDED(target->get_SourceUri(&src)) && src)
                                info.insert(QStringLiteral("imageUri"), takeCoString(src));
                        }
                        LPWSTR page = nullptr;
                        if (SUCCEEDED(target->get_PageUri(&page)) && page)
                            info.insert(QStringLiteral("pageUri"), takeCoString(page));
                        COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND kind =
                            COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_PAGE;
                        if (SUCCEEDED(target->get_Kind(&kind)))
                            info.insert(QStringLiteral("kind"), int(kind));
                    }
                    BOOL canBack = FALSE;
                    BOOL canForward = FALSE;
                    if (self->webview) {
                        self->webview->get_CanGoBack(&canBack);
                        self->webview->get_CanGoForward(&canForward);
                    }
                    info.insert(QStringLiteral("canGoBack"), canBack != FALSE);
                    info.insert(QStringLiteral("canGoForward"), canForward != FALSE);
                    args->put_Handled(TRUE);
                    if (!info.value(QStringLiteral("imageUri")).toString().isEmpty() || !self->webview) {
                        emit self->q->contextMenuRequested(info);
                        return S_OK;
                    }
                    // ContextMenuTarget misses images rendered via CSS
                    // background-image / <picture> / nested in <a>; ask the
                    // DOM probe injected on document creation for a candidate.
                    self->webview->ExecuteScript(
                        LR"JS((function(){
  try {
    var c = window.__breezerCtxMenu || null;
    var img = '';
    if (c && c.imageUrl && Date.now() - (c.t || 0) < 2000) img = c.imageUrl;
    if (!img) {
      var p = (window.__breezerPointer && Date.now() - (window.__breezerPointer.t || 0) < 3000)
        ? window.__breezerPointer : c;
      if (p && typeof p.x === 'number' && window.__breezerFindImageAt)
        img = window.__breezerFindImageAt(p.x, p.y) || '';
    }
    return JSON.stringify({ imageUrl: img || '' });
  } catch (e) { return ''; }
})())JS",
                        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                            [self, info](HRESULT, LPCWSTR raw) mutable -> HRESULT {
                                if (self->closed || !self->q)
                                    return S_OK;
                                QString candidate;
                                if (raw) {
                                    // decodeExecuteScriptResult unwraps JSON.stringify(...)
                                    // results straight into an object; fall back to parsing a
                                    // plain string payload for older/other shapes.
                                    const QJsonValue value = tb::decodeExecuteScriptResult(QString::fromWCharArray(raw));
                                    if (value.isObject()) {
                                        candidate = value.toObject().value(QStringLiteral("imageUrl")).toString();
                                    } else if (value.isString()) {
                                        const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8());
                                        if (doc.isObject())
                                            candidate = doc.object().value(QStringLiteral("imageUrl")).toString();
                                    }
                                }
                                if (!candidate.isEmpty())
                                    info.insert(QStringLiteral("imageUri"), candidate);
                                emit self->q->contextMenuRequested(info);
                                return S_OK;
                            }).Get());
                    return S_OK;
                }).Get(),
            nullptr);
    }

    webview->add_PermissionRequested(
        Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [self](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args) -> HRESULT {
                if (self->closed || !self->q || !args)
                    return S_OK;
                COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
                args->get_PermissionKind(&kind);
                if (!tb::shouldPromptPermission(int(kind)))
                    return S_OK; // leave WebView2 default behaviour
                LPWSTR uri = nullptr;
                args->get_Uri(&uri);
                const QString uriText = uri ? takeCoString(uri) : QString();
                BOOL userInitiated = FALSE;
                args->get_IsUserInitiated(&userInitiated);
                ComPtr<ICoreWebView2Deferral> deferral;
                if (FAILED(args->GetDeferral(&deferral)) || !deferral)
                    return S_OK;
                const int id = self->nextPermissionId++;
                PendingPermission pending;
                pending.deferral = deferral;
                pending.args = args;
                self->pendingPermissions.insert(id, pending);
                emit self->q->permissionRequested(id, uriText, int(kind), userInitiated != FALSE);
                return S_OK;
            }).Get(),
        nullptr);

    webview->add_ProcessFailed(
        Callback<ICoreWebView2ProcessFailedEventHandler>(
            [self](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *args) -> HRESULT {
                if (self->closed || !self->q)
                    return S_OK;
                int kind = 0;
                if (args) {
                    COREWEBVIEW2_PROCESS_FAILED_KIND k = COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED;
                    if (SUCCEEDED(args->get_ProcessFailedKind(&k)))
                        kind = int(k);
                }
                emit self->q->processFailed(kind);
                return S_OK;
            }).Get(),
        nullptr);

    ComPtr<ICoreWebView2_8> w8;
    if (SUCCEEDED(webview.As(&w8)) && w8) {
        w8->add_IsDocumentPlayingAudioChanged(
            Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(
                [self](ICoreWebView2 *, IUnknown *) -> HRESULT {
                    if (self->closed || !self->q || !self->webview)
                        return S_OK;
                    ComPtr<ICoreWebView2_8> w;
                    if (SUCCEEDED(self->webview.As(&w)) && w) {
                        BOOL playing = FALSE;
                        if (SUCCEEDED(w->get_IsDocumentPlayingAudio(&playing))) {
                            self->playingAudio = playing != FALSE;
                            emit self->q->audioPlayingChanged(self->playingAudio);
                        }
                    }
                    return S_OK;
                }).Get(),
            nullptr);
    }

    controller->add_GotFocus(
        Callback<ICoreWebView2FocusChangedEventHandler>(
            [self](ICoreWebView2Controller *, IUnknown *) -> HRESULT {
                if (!self->closed && self->q)
                    emit self->q->contentFocused();
                return S_OK;
            }).Get(),
        nullptr);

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

    ComPtr<ICoreWebView2_15> w15;
    if (SUCCEEDED(webview.As(&w15)) && w15) {
        w15->add_FaviconChanged(
            Callback<ICoreWebView2FaviconChangedEventHandler>(
                [self](ICoreWebView2 *sender, IUnknown *) -> HRESULT {
                    if (self->closed || !self->q || !sender)
                        return S_OK;
                    ComPtr<ICoreWebView2_15> w;
                    if (FAILED(sender->QueryInterface(IID_PPV_ARGS(&w))) || !w)
                        return S_OK;
                    auto weakQ = QPointer<WebView2Engine>(self->q);
                    w->GetFavicon(
                        COREWEBVIEW2_FAVICON_IMAGE_FORMAT_PNG,
                        Callback<ICoreWebView2GetFaviconCompletedHandler>(
                            [self, weakQ](HRESULT hr, IStream *stream) -> HRESULT {
                                if (FAILED(hr) || !stream || self->closed || !weakQ)
                                    return S_OK;
                                const QByteArray bytes = readStreamAll(stream);
                                if (!bytes.isEmpty()) {
                                    emit weakQ->faviconChanged(
                                        QStringLiteral("data:image/png;base64,")
                                        + QString::fromLatin1(bytes.toBase64()));
                                }
                                return S_OK;
                            }).Get());
                    return S_OK;
                }).Get(),
            nullptr);
    }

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

    // Route interception is wired lazily: only when routing rules are active
    // (or a M0 route probe was requested), so ordinary pages pay nothing.
    if (routeProbeEnabled || routeRules.hasActiveRules())
        ensureRouteWired();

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

void WebView2Engine::Impl::ensureRouteWired()
{
    if (routeWired || closed || !webview)
        return;
    routeWired = true;
    auto self = shared_from_this();
    webview->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    webview->add_WebResourceRequested(
        Callback<ICoreWebView2WebResourceRequestedEventHandler>(
            [self](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
                if (!self->closed && args)
                    self->handleRouteRequest(args);
                return S_OK;
            }).Get(),
        nullptr);
}

void WebView2Engine::Impl::emitHit(const QString &url, const QString &ruleId,
                                   const QString &action, const QString &scope)
{
    if (!q)
        return;
    QJsonObject hit;
    hit.insert(QStringLiteral("time"), double(QDateTime::currentMSecsSinceEpoch()));
    hit.insert(QStringLiteral("host"), QUrl(url).host());
    hit.insert(QStringLiteral("url"), tb::RouteRules::stripQuery(url));
    hit.insert(QStringLiteral("ruleId"), ruleId);
    hit.insert(QStringLiteral("action"), action);
    hit.insert(QStringLiteral("scope"), scope);
    emit q->routeHit(hit);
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
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return;

    bool probe = false;
    tb::RouteRules rules;
    if (routeProbeEnabled && url.host().compare(routeHost, Qt::CaseInsensitive) == 0) {
        tb::RouteRule r;
        r.id = QStringLiteral("route-probe");
        r.enabled = true;
        r.match = tb::RouteMatchType::Host;
        r.pattern = routeHost;
        r.scope = tb::RouteScope::All;
        r.action = tb::RouteAction::LocalSite;
        r.target = routeRootDir;
        r.fallback = QStringLiteral("index.html");
        rules.setRules({r});
        rules.setEnabled(true);
        probe = true;
    } else if (routeRules.hasActiveRules()) {
        rules = routeRules;
    } else {
        return; // no active rules: zero impact on ordinary pages
    }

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
    COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    args->get_ResourceContext(&context);

    tb::RouteHttpRequest req;
    req.url = uri;
    req.method = method;
    req.rangeHeader = rangeHeader;
    req.document = context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT;

    ComPtr<ICoreWebView2WebResourceRequestedEventArgs> argsRef(args);
    ComPtr<ICoreWebView2Deferral> deferral;
    if (FAILED(args->GetDeferral(&deferral)) || !deferral) {
        const tb::RouteResponse resp = tb::RouteHandler::handle(rules, req);
        completeRouteRequest(args, resp, req, probe, deferral);
        return;
    }
    // File I/O / regex matching happen on the thread pool; the deferral is
    // completed back on the GUI thread after CreateWebResourceResponse.
    QPointer<WebView2Engine> qRef = q;
    auto self = shared_from_this();
    QThreadPool::globalInstance()->start([self, qRef, rules, req, argsRef, deferral, probe]() {
        const tb::RouteResponse resp = tb::RouteHandler::handle(rules, req);
        if (!qRef) {
            if (deferral)
                deferral->Complete();
            return;
        }
        QMetaObject::invokeMethod(
            qRef,
            [self, resp, argsRef, deferral, req, probe]() {
                self->completeRouteRequest(argsRef.Get(), resp, req, probe, deferral);
            },
            Qt::QueuedConnection);
    });
}

void WebView2Engine::Impl::completeRouteRequest(
    ICoreWebView2WebResourceRequestedEventArgs *args, const tb::RouteResponse &resp,
    const tb::RouteHttpRequest &req, bool probe, ComPtr<ICoreWebView2Deferral> deferral)
{
    if (closed || !args || !envState || !envState->env) {
        if (deferral)
            deferral->Complete();
        return;
    }
    if (resp.redirect || !resp.handled) {
        // Redirect rules are answered by NavigationStarting (cancel + navigate).
        if (resp.handled && resp.redirect)
            emitHit(req.url, resp.ruleId, resp.action, resp.scope);
        if (deferral)
            deferral->Complete();
        return;
    }

    IStream *stream = nullptr;
    if (!resp.filePath.isEmpty()) {
        const std::wstring pathW = QDir::toNativeSeparators(resp.filePath).toStdWString();
        if (FAILED(SHCreateStreamOnFileEx(pathW.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE,
                                          FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &stream)))
            stream = nullptr;
    }
    if (!stream && !resp.body.isEmpty()) {
        stream = SHCreateMemStream(reinterpret_cast<const BYTE *>(resp.body.constData()),
                                   static_cast<UINT>(resp.body.size()));
    }
    const qint64 bodyLength =
        resp.contentLength >= 0 ? resp.contentLength : qint64(resp.body.size());
    const QString contentType = resp.contentType.isEmpty()
        ? QStringLiteral("application/octet-stream")
        : resp.contentType;
    const QString headers =
        QStringLiteral("Content-Type: %1\r\nContent-Length: %2\r\n%3"
                       "Accept-Ranges: bytes\r\nCache-Control: no-store\r\n"
                       "Access-Control-Allow-Origin: *\r\n")
            .arg(contentType)
            .arg(bodyLength)
            .arg(resp.extraHeaders);
    ComPtr<ICoreWebView2WebResourceResponse> response;
    const std::wstring reasonW = resp.reason.toStdWString();
    const std::wstring headersW = headers.toStdWString();
    if (SUCCEEDED(envState->env->CreateWebResourceResponse(stream, resp.status, reasonW.c_str(),
                                                           headersW.c_str(), &response))
        && response) {
        args->put_Response(response.Get());
    }
    if (stream)
        stream->Release();

    COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    args->get_ResourceContext(&context);
    const QString decodedPath =
        QUrl::fromPercentEncoding(QUrl(req.url).path(QUrl::FullyEncoded).toUtf8());
    QJsonObject entry;
    entry.insert(QStringLiteral("url"), req.url);
    entry.insert(QStringLiteral("method"), req.method);
    entry.insert(QStringLiteral("path"), decodedPath);
    entry.insert(QStringLiteral("status"), resp.status);
    entry.insert(QStringLiteral("range"), req.rangeHeader);
    entry.insert(QStringLiteral("contentLength"), double(bodyLength));
    entry.insert(QStringLiteral("resourceContext"), int(context));
    routeLog.append(entry);
    while (routeLog.size() > 200)
        routeLog.removeFirst();

    if (!probe)
        emitHit(req.url, resp.ruleId, resp.action, resp.scope);
    if (deferral)
        deferral->Complete();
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

void WebView2Engine::Impl::onDownloadStarting(ICoreWebView2DownloadStartingEventArgs *args)
{
    if (!args)
        return;
    ComPtr<ICoreWebView2DownloadOperation> op;
    args->get_DownloadOperation(&op);
    if (op) {
        LPWSTR uriPtr = nullptr;
        if (SUCCEEDED(op->get_Uri(&uriPtr)) && uriPtr) {
            recentDownloadUri = takeCoString(uriPtr);
            recentDownloadAtMs = QDateTime::currentMSecsSinceEpoch();
            // A main-frame navigation that became a download reports an
            // abort-like NavigationCompleted; cancel the held failure before
            // it can surface as an error page.
            cancelHeldAbort(true);
        }
    }
    if (!downloadEnabled)
        return;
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
    const bool replayable = (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https"));

    auto nativeImmediate = [this, args, op, &uri, &suggested, &mime]() {
        const QString target = uniqueTarget(suggested);
        QJsonObject ev;
        ev.insert(QStringLiteral("kind"), QStringLiteral("download-starting"));
        ev.insert(QStringLiteral("key"), target);
        ev.insert(QStringLiteral("uri"), uri);
        ev.insert(QStringLiteral("url"), uri);
        ev.insert(QStringLiteral("suggested"), suggested);
        ev.insert(QStringLiteral("name"), suggested);
        ev.insert(QStringLiteral("mime"), mime);
        ev.insert(QStringLiteral("target"), target);
        ev.insert(QStringLiteral("engine"), QStringLiteral("native"));
        emitDownload(ev);
        startNativeDownload(args, op.Get(), target, uri);
    };

    if (!replayable || !segmentedEnabled) {
        // blob: / data: etc, or segmented downloads disabled: WebView2's
        // native downloader, written to a .part path then renamed on completion.
        nativeImmediate();
        return;
    }

    // http(s): decide segmented vs native only after probing the server, so
    // the download is neither cancelled needlessly nor replayed into a login
    // page / 403 / probe failure.
    ComPtr<ICoreWebView2Deferral> deferral;
    if (FAILED(args->GetDeferral(&deferral)) || !deferral) {
        nativeImmediate();
        return;
    }
    ComPtr<ICoreWebView2DownloadStartingEventArgs> argsRef(args);
    QString referer;
    if (webview) {
        LPWSTR src = nullptr;
        if (SUCCEEDED(webview->get_Source(&src)) && src)
            referer = takeCoString(src);
    }
    auto self = shared_from_this();
    auto beginProbe = [self, argsRef, op, deferral, u, uri, suggested, mime, referer](
                          const QString &cookieHeader) {
        if (self->closed) {
            if (deferral)
                deferral->Complete();
            return;
        }
        auto *prober = new tb::DownloadProber(self->q);
        self->probers.append(prober);
        QObject::connect(
            prober, &tb::DownloadProber::finished, self->q,
            [self, prober, argsRef, op, deferral, u, uri, suggested, mime, cookieHeader,
             referer](const tb::DownloadProbeResult &result) {
                self->probers.removeAll(prober);
                prober->deleteLater();
                self->finishDownloadStarting(argsRef, op, deferral, u, uri, suggested, mime,
                                             cookieHeader, referer, result);
            });
        prober->start(u, self->proxySettings.proxyForUrl(u), self->userAgent.toUtf8(),
                      cookieHeader.toUtf8(), referer.toUtf8());
    };
    ComPtr<ICoreWebView2_2> w2;
    ComPtr<ICoreWebView2CookieManager> cm;
    if (SUCCEEDED(webview.As(&w2)) && w2)
        w2->get_CookieManager(&cm);
    if (cm) {
        const std::wstring wUri = uri.toStdWString();
        cm->GetCookies(
            wUri.c_str(),
            Callback<ICoreWebView2GetCookiesCompletedHandler>(
                [beginProbe](HRESULT hr, ICoreWebView2CookieList *list) -> HRESULT {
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
                    beginProbe(cookieHeader);
                    return S_OK;
                }).Get());
    } else {
        beginProbe(QString());
    }
}

void WebView2Engine::Impl::finishDownloadStarting(
    ComPtr<ICoreWebView2DownloadStartingEventArgs> args, ComPtr<ICoreWebView2DownloadOperation> op,
    ComPtr<ICoreWebView2Deferral> deferral, const QUrl &url, const QString &uri,
    const QString &suggestedIn, const QString &mime, const QString &cookieHeader,
    const QString &referer, const tb::DownloadProbeResult &probe)
{
    if (!args || closed) {
        if (deferral)
            deferral->Complete();
        return;
    }
    QString suggested = suggestedIn;
    if (!probe.filename.isEmpty() && probe.filename != QLatin1String("download.bin"))
        suggested = sanitizeFileName(probe.filename);
    if (suggested.isEmpty())
        suggested = QStringLiteral("download.bin");
    const QString target = uniqueTarget(suggested);
    const bool loginHtml = tb::mimeLooksLikeHtml(probe.contentType)
        && !tb::urlLooksLikeHtml(url, suggested);
    const bool useSegmented = probe.ok && probe.status >= 200 && probe.status < 300 && !loginHtml;

    QJsonObject ev;
    ev.insert(QStringLiteral("kind"), QStringLiteral("download-starting"));
    ev.insert(QStringLiteral("key"), target);
    ev.insert(QStringLiteral("uri"), uri);
    ev.insert(QStringLiteral("url"), uri);
    ev.insert(QStringLiteral("suggested"), suggested);
    ev.insert(QStringLiteral("name"), suggested);
    ev.insert(QStringLiteral("mime"), mime);
    ev.insert(QStringLiteral("target"), target);
    ev.insert(QStringLiteral("engine"),
              useSegmented ? QStringLiteral("segmented") : QStringLiteral("native"));
    ev.insert(QStringLiteral("probeStatus"), probe.status);
    ev.insert(QStringLiteral("ranges"), probe.ranges);
    ev.insert(QStringLiteral("size"), double(probe.size));

    if (useSegmented) {
        args->put_Handled(TRUE);
        args->put_Cancel(TRUE);
        emitDownload(ev);
        if (deferral)
            deferral->Complete();
        QJsonObject job;
        job.insert(QStringLiteral("key"), target);
        job.insert(QStringLiteral("url"), uri);
        job.insert(QStringLiteral("target"), target);
        job.insert(QStringLiteral("suggested"), suggested);
        job.insert(QStringLiteral("cookie"), cookieHeader);
        job.insert(QStringLiteral("referer"), referer);
        job.insert(QStringLiteral("userAgent"), userAgent);
        if (q)
            emit q->segmentedDownloadRequested(job);
        return;
    }
    emitDownload(ev);
    startNativeDownload(args.Get(), op.Get(), target, uri);
    if (deferral)
        deferral->Complete();
}

void WebView2Engine::Impl::startNativeDownload(ICoreWebView2DownloadStartingEventArgs *args,
                                               ICoreWebView2DownloadOperation *opPtr,
                                               const QString &target, const QString &uri)
{
    if (!args)
        return;
    args->put_Handled(TRUE);
    args->put_Cancel(FALSE);
    const QString partPath = target + QStringLiteral(".part");
    const std::wstring partW = QDir::toNativeSeparators(partPath).toStdWString();
    args->put_ResultFilePath(partW.c_str());
    ++nativePending;
    auto self = shared_from_this();
    ComPtr<ICoreWebView2DownloadOperation> op(opPtr);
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
                    self->emitDownload(ev);
                    if (self->nativePending > 0)
                        --self->nativePending;
                    return S_OK;
                }).Get(),
            nullptr);
    } else {
        --nativePending;
    }
}

void WebView2Engine::setBounds(const QRect &physicalBounds, qreal dprValue)
{
    auto impl = m_impl;
    impl->bounds = physicalBounds;
    impl->dpr = dprValue > 0.0 ? dprValue : 1.0;
    impl->applyBounds();
}

void WebView2Engine::setBackgroundColor(const QColor &color)
{
    auto impl = m_impl;
    impl->backgroundColor = color.rgba();
    impl->applyBackgroundColor();
}

void WebView2Engine::setVisible(bool visible)
{
    auto impl = m_impl;
    impl->visible = visible;
    if (impl->controller && !impl->closed)
        impl->controller->put_IsVisible(visible ? TRUE : FALSE);
    if (!impl->ready || impl->closed)
        return;
    if (visible) {
        ++impl->suspendGeneration;
        impl->resumeNow();
    } else {
        impl->scheduleSuspend();
    }
}

bool WebView2Engine::isReady() const
{
    return m_impl->ready;
}

bool WebView2Engine::isSuspended() const
{
    return m_impl->suspended;
}

bool WebView2Engine::isPlayingAudio() const
{
    return m_impl->playingAudio;
}

void WebView2Engine::setSuspendDelayMs(int ms)
{
    m_impl->suspendDelayMs = ms;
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

void WebView2Engine::print()
{
    auto impl = m_impl;
    if (!impl->ready || !impl->webview)
        return;
    ComPtr<ICoreWebView2_16> w16;
    if (SUCCEEDED(impl->webview.As(&w16)) && w16)
        w16->ShowPrintUI(COREWEBVIEW2_PRINT_DIALOG_KIND_SYSTEM);
}

void WebView2Engine::findText(const QString &text, bool forward, bool matchCase)
{
    auto impl = m_impl;
    if (!impl->ready || !impl->webview || impl->closed)
        return;
    ComPtr<ICoreWebView2_28> w28;
    if (FAILED(impl->webview.As(&w28)) || !w28) {
        emit findResultChanged(0, 0);
        return;
    }
    ComPtr<ICoreWebView2Find> find;
    if (FAILED(w28->get_Find(&find)) || !find) {
        emit findResultChanged(0, 0);
        return;
    }
    impl->find = find;
    if (!impl->findEventsWired) {
        impl->findEventsWired = true;
        auto self = impl;
        auto publish = [self]() {
            if (!self->q || !self->find)
                return;
            INT32 count = 0;
            INT32 active = 0;
            self->find->get_MatchCount(&count);
            self->find->get_ActiveMatchIndex(&active);
            emit self->q->findResultChanged(int(count), int(active));
        };
        find->add_MatchCountChanged(
            Callback<ICoreWebView2FindMatchCountChangedEventHandler>(
                [publish](ICoreWebView2Find *, IUnknown *) -> HRESULT {
                    publish();
                    return S_OK;
                }).Get(),
            nullptr);
        find->add_ActiveMatchIndexChanged(
            Callback<ICoreWebView2FindActiveMatchIndexChangedEventHandler>(
                [publish](ICoreWebView2Find *, IUnknown *) -> HRESULT {
                    publish();
                    return S_OK;
                }).Get(),
            nullptr);
    }

    if (text.isEmpty()) {
        if (!impl->findTerm.isEmpty()) {
            find->Stop();
            impl->findTerm.clear();
        }
        emit findResultChanged(0, 0);
        return;
    }

    if (text == impl->findTerm && matchCase == impl->findCase) {
        if (forward)
            find->FindNext();
        else
            find->FindPrevious();
        return;
    }

    impl->findTerm = text;
    impl->findCase = matchCase;
    ComPtr<ICoreWebView2Environment15> env15;
    if (!impl->envState || !impl->envState->env
        || FAILED(impl->envState->env.As(&env15)) || !env15) {
        emit findResultChanged(0, 0);
        return;
    }
    ComPtr<ICoreWebView2FindOptions> options;
    if (FAILED(env15->CreateFindOptions(&options)) || !options) {
        emit findResultChanged(0, 0);
        return;
    }
    const std::wstring termW = text.toStdWString();
    options->put_FindTerm(termW.c_str());
    options->put_IsCaseSensitive(matchCase ? TRUE : FALSE);
    options->put_ShouldHighlightAllMatches(TRUE);
    options->put_SuppressDefaultFindDialog(TRUE);
    impl->findOptions = options;
    auto self = impl;
    find->Start(options.Get(),
                Callback<ICoreWebView2FindStartCompletedHandler>(
                    [self](HRESULT hr) -> HRESULT {
                        if (!self->q || !self->find)
                            return S_OK;
                        INT32 count = 0;
                        INT32 active = 0;
                        self->find->get_MatchCount(&count);
                        self->find->get_ActiveMatchIndex(&active);
                        emit self->q->findResultChanged(SUCCEEDED(hr) ? int(count) : 0, int(active));
                        return S_OK;
                    }).Get());
}

void WebView2Engine::stopFind()
{
    auto impl = m_impl;
    if (impl->find && !impl->findTerm.isEmpty())
        impl->find->Stop();
    impl->findTerm.clear();
    emit findResultChanged(0, 0);
}

void WebView2Engine::fetchSource(std::function<void(const QString &, bool)> callback)
{
    auto impl = m_impl;
    if (!impl->ready || !impl->webview || impl->closed) {
        if (callback)
            callback(QString(), false);
        return;
    }
    auto cb = std::make_shared<std::function<void(const QString &, bool)>>(std::move(callback));
    QString sourceUrl;
    if (LPWSTR src = nullptr; SUCCEEDED(impl->webview->get_Source(&src)) && src)
        sourceUrl = takeCoString(src);

    auto fallback = [impl, cb]() {
        if (!impl->q || impl->closed) {
            if (cb && *cb)
                (*cb)(QString(), false);
            return;
        }
        impl->q->executeScript(
            QStringLiteral("document.documentElement ? document.documentElement.outerHTML : ''"),
            [cb](const QString &raw, bool ok) {
                if (!cb || !*cb)
                    return;
                if (!ok) {
                    (*cb)(QString(), false);
                    return;
                }
                const QJsonValue value = tb::decodeExecuteScriptResult(raw);
                (*cb)(value.isString() ? value.toString() : raw, true);
            });
    };

    impl->webview->CallDevToolsProtocolMethod(
        L"Page.getFrameTree", L"{}",
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [impl, cb, sourceUrl, fallback](HRESULT hr, LPCWSTR resultJson) -> HRESULT {
                if (FAILED(hr) || !resultJson || impl->closed || !impl->webview) {
                    fallback();
                    return S_OK;
                }
                const QJsonObject root = QJsonDocument::fromJson(
                    QString::fromWCharArray(resultJson).toUtf8()).object();
                const QString frameId = root.value(QStringLiteral("result")).toObject()
                                            .value(QStringLiteral("frameTree")).toObject()
                                            .value(QStringLiteral("frame")).toObject()
                                            .value(QStringLiteral("id")).toString();
                if (frameId.isEmpty()) {
                    fallback();
                    return S_OK;
                }
                QJsonObject params;
                params.insert(QStringLiteral("frameId"), frameId);
                params.insert(QStringLiteral("url"), sourceUrl);
                const QString paramsJson = QString::fromUtf8(
                    QJsonDocument(params).toJson(QJsonDocument::Compact));
                const std::wstring paramsW = paramsJson.toStdWString();
                impl->webview->CallDevToolsProtocolMethod(
                    L"Page.getResourceContent", paramsW.c_str(),
                    Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                        [cb, fallback](HRESULT hr2, LPCWSTR contentJson) -> HRESULT {
                            if (FAILED(hr2) || !contentJson) {
                                fallback();
                                return S_OK;
                            }
                            const QJsonObject res = QJsonDocument::fromJson(
                                QString::fromWCharArray(contentJson).toUtf8()).object();
                            const QJsonObject result = res.value(QStringLiteral("result")).toObject();
                            QString content = result.value(QStringLiteral("content")).toString();
                            if (result.value(QStringLiteral("base64Encoded")).toBool()) {
                                content = QString::fromUtf8(
                                    QByteArray::fromBase64(content.toLatin1()));
                            }
                            if (content.isEmpty() && result.isEmpty()) {
                                fallback();
                                return S_OK;
                            }
                            if (cb && *cb)
                                (*cb)(content, true);
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());
}

void WebView2Engine::editingCommand(const QString &command)
{
    auto impl = m_impl;
    if (!impl->ready || !impl->webview || impl->closed)
        return;
    if (command == QLatin1String("paste")) {
        const QString text = QGuiApplication::clipboard()
                                 ? QGuiApplication::clipboard()->text()
                                 : QString();
        QJsonObject params;
        params.insert(QStringLiteral("text"), text);
        const std::wstring paramsW = QString::fromUtf8(
            QJsonDocument(params).toJson(QJsonDocument::Compact)).toStdWString();
        impl->webview->CallDevToolsProtocolMethod(
            L"Input.insertText", paramsW.c_str(),
            Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                [](HRESULT, LPCWSTR) -> HRESULT { return S_OK; }).Get());
        return;
    }
    QString js;
    if (command == QLatin1String("cut"))
        js = QStringLiteral("document.execCommand('cut')");
    else if (command == QLatin1String("copy"))
        js = QStringLiteral("document.execCommand('copy')");
    else if (command == QLatin1String("selectAll"))
        js = QStringLiteral("document.execCommand('selectAll')");
    else if (command == QLatin1String("undo"))
        js = QStringLiteral("document.execCommand('undo')");
    else if (command == QLatin1String("redo"))
        js = QStringLiteral("document.execCommand('redo')");
    else
        return;
    impl->webview->ExecuteScript(
        js.toStdWString().c_str(),
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [](HRESULT, LPCWSTR) -> HRESULT { return S_OK; }).Get());
}

void WebView2Engine::resolvePermission(int requestId, bool allow)
{
    auto impl = m_impl;
    const auto it = impl->pendingPermissions.find(requestId);
    if (it == impl->pendingPermissions.end())
        return;
    const Impl::PendingPermission pending = it.value();
    impl->pendingPermissions.erase(it);
    if (pending.args) {
        pending.args->put_State(allow ? COREWEBVIEW2_PERMISSION_STATE_ALLOW
                                      : COREWEBVIEW2_PERMISSION_STATE_DENY);
    }
    if (pending.deferral)
        pending.deferral->Complete();
}

bool WebView2Engine::Impl::applyCookies(const QVariantList &cookies)
{
    if (closed || !webview || !q)
        return false;
    ComPtr<ICoreWebView2_2> w2;
    ComPtr<ICoreWebView2CookieManager> cm;
    if (SUCCEEDED(webview.As(&w2)) && w2)
        w2->get_CookieManager(&cm);
    if (!cm)
        return false;
    int added = 0;
    for (const QVariant &v : cookies) {
        const QVariantMap m = v.toMap();
        const QString name = m.value(QStringLiteral("name")).toString();
        const QString value = m.value(QStringLiteral("value")).toString();
        const QString domain = m.value(QStringLiteral("domain")).toString();
        QString path = m.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            path = QStringLiteral("/");
        if (name.isEmpty() || domain.isEmpty())
            continue;
        const std::wstring wn = name.toStdWString();
        const std::wstring wv = value.toStdWString();
        const std::wstring wd = domain.toStdWString();
        const std::wstring wp = path.toStdWString();
        ComPtr<ICoreWebView2Cookie> cookie;
        if (FAILED(cm->CreateCookie(wn.c_str(), wv.c_str(), wd.c_str(), wp.c_str(), &cookie))
            || !cookie)
            continue;
        const bool secure = m.value(QStringLiteral("secure")).toBool();
        cookie->put_IsSecure(secure ? TRUE : FALSE);
        cookie->put_IsHttpOnly(m.value(QStringLiteral("httpOnly")).toBool() ? TRUE : FALSE);
        // Chromium rejects SameSite=None without Secure; unspecified defaults
        // to Lax (modern browser default).
        const int sameSite = m.value(QStringLiteral("sameSite"), -1).toInt();
        if (sameSite == 2)
            cookie->put_SameSite(COREWEBVIEW2_COOKIE_SAME_SITE_KIND_STRICT);
        else if (sameSite == 0 && secure)
            cookie->put_SameSite(COREWEBVIEW2_COOKIE_SAME_SITE_KIND_NONE);
        else
            cookie->put_SameSite(COREWEBVIEW2_COOKIE_SAME_SITE_KIND_LAX);
        const double expires = m.value(QStringLiteral("expires"), -1.0).toDouble();
        cookie->put_Expires(expires > 0 ? expires : -1.0);
        if (SUCCEEDED(cm->AddOrUpdateCookie(cookie.Get())))
            ++added;
    }
    return added > 0;
}

void WebView2Engine::addCookies(const QVariantList &cookies)
{
    auto impl = m_impl;
    if (!impl || impl->closed || cookies.isEmpty())
        return;
    if (!impl->ready || !impl->webview) {
        impl->pendingCookies.append(cookies);
        return;
    }
    impl->applyCookies(cookies);
}

void WebView2Engine::fetchCookieHeader(const QString &url,
                                       std::function<void(const QString &)> callback)
{
    auto impl = m_impl;
    auto done = std::make_shared<std::function<void(const QString &)>>(std::move(callback));
    if (!impl || impl->closed || !impl->webview) {
        if (done && *done)
            (*done)(QString());
        return;
    }
    ComPtr<ICoreWebView2_2> w2;
    ComPtr<ICoreWebView2CookieManager> cm;
    if (SUCCEEDED(impl->webview.As(&w2)) && w2)
        w2->get_CookieManager(&cm);
    if (!cm) {
        if (done && *done)
            (*done)(QString());
        return;
    }
    const std::wstring wUrl = url.toStdWString();
    cm->GetCookies(
        wUrl.c_str(),
        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [done](HRESULT hr, ICoreWebView2CookieList *list) -> HRESULT {
                QString header;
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
                    header = parts.join(QStringLiteral("; "));
                }
                if (done && *done)
                    (*done)(header);
                return S_OK;
            }).Get());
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

void WebView2Engine::deliverFiles(const QString &inputId, const QJsonArray &files)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("id"), inputId);
    payload.insert(QStringLiteral("files"), files);
    const QString json = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    const QString script = QStringLiteral(
        "(function(){try{var p=%1;"
        "if(typeof window.__breezerDeliverFiles!=='function')return 'no-handler';"
        "return window.__breezerDeliverFiles(p.id,p.files);}"
        "catch(e){return 'err:'+(e&&e.message?e.message:e);}})()").arg(json);
    executeScript(script, [](const QString &raw, bool ok) {
        if (!ok) {
            qWarning().noquote() << "Breezer: deliverFiles script failed";
            return;
        }
        const QJsonValue v = tb::decodeExecuteScriptResult(raw);
        if (v.isString() && v.toString() != QLatin1String("ok"))
            qWarning().noquote() << "Breezer: deliverFiles page result:" << v.toString();
    });
}

void WebView2Engine::cancelFileInput(const QString &inputId)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("id"), inputId);
    const QString json = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    const QString script = QStringLiteral(
        "(function(){try{var p=%1;"
        "if(typeof window.__breezerCancelFileInput==='function')window.__breezerCancelFileInput(p.id);}"
        "catch(e){}return 'ok';})()").arg(json);
    executeScript(script, nullptr);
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

void WebView2Engine::focus()
{
    auto impl = m_impl;
    if (!impl->controller || impl->closed)
        return;
    impl->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

void WebView2Engine::close()
{
    auto impl = m_impl;
    if (impl->closed)
        return;
    impl->closed = true;
    impl->ready = false;
    for (auto it = impl->pendingPermissions.begin(); it != impl->pendingPermissions.end(); ++it) {
        if (it->args)
            it->args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
        if (it->deferral)
            it->deferral->Complete();
    }
    impl->pendingPermissions.clear();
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

void WebView2Engine::setDownloadConfig(bool segmentedEnabled, int streams)
{
    m_impl->segmentedEnabled = segmentedEnabled;
    m_impl->downloadStreams = qBound(1, streams, 16);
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

void WebView2Engine::setRouteConfig(const tb::RouteRules &rules)
{
    m_impl->routeRules = rules;
    if (m_impl->routeRules.hasActiveRules() && m_impl->ready && !m_impl->closed)
        m_impl->ensureRouteWired();
}

void WebView2Engine::setProxySettings(const tb::ProxySettings &proxy)
{
    m_impl->proxySettings = proxy;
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
    for (const auto &p : impl.probers) {
        if (p && p->isRunning())
            return true;
    }
    return false;
}
