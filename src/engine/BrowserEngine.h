#pragma once

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QRect>
#include <QString>
#include <QVariantList>

#include <functional>

// Engine-agnostic contract between the shell/tab layer and the page engine.
// QML never sees WebView2 types; everything crosses this interface.
class BrowserEngine : public QObject
{
    Q_OBJECT
public:
    explicit BrowserEngine(QObject *parent = nullptr)
        : QObject(parent)
    {
    }
    ~BrowserEngine() override = default;

    virtual void setBounds(const QRect &physicalBounds, qreal dprValue) = 0;
    // Page background shown by the engine while it has no painted content
    // yet (matches the shell surface to avoid a white flash on first reveal).
    virtual void setBackgroundColor(const QColor &color) { Q_UNUSED(color); }
    virtual void setVisible(bool visible) = 0;
    virtual bool isReady() const = 0;
    virtual bool isSuspended() const = 0;
    virtual bool isPlayingAudio() const = 0;
    virtual void setSuspendDelayMs(int ms) = 0;
    virtual void navigate(const QString &url) = 0;
    virtual void back() = 0;
    virtual void forward() = 0;
    virtual void reload(bool bypassCache) = 0;
    virtual void stop() = 0;
    virtual void setZoom(qreal factor) = 0;
    virtual qreal zoom() const = 0;
    virtual void openDevTools() = 0;
    virtual void print() = 0;
    virtual void findText(const QString &text, bool forward, bool matchCase) = 0;
    virtual void stopFind() = 0;
    // View-source: main document source via CDP ResourceContent; falls back
    // to outerHTML when CDP is unavailable.
    virtual void fetchSource(std::function<void(const QString &source, bool ok)> callback) = 0;
    // Selection/clipboard editing commands for the context menu.
    virtual void editingCommand(const QString &command) = 0;
    // rawResult is the JSON text WebView2 returns for the script's value.
    virtual void executeScript(const QString &script,
                               std::function<void(const QString &rawResult, bool ok)> callback) = 0;
    // Left click at viewport CSS coordinates through CDP (counts as a real
    // user gesture for fullscreen/autoplay, unlike a synthetic DOM click).
    virtual void clickAt(double x, double y, std::function<void(bool ok)> callback) = 0;
    // Give the page content keyboard focus (programmatic, without a click).
    virtual void focus() = 0;
    // Resolve a pending permission request; allow=false denies.
    virtual void resolvePermission(int requestId, bool allow) = 0;
    // Import cookies into the engine's cookie jar. Each entry is a map with
    // name/value/domain/path/secure/httpOnly/sameSite(+1)/expires(unix s, -1 session).
    virtual void addCookies(const QVariantList &cookies) { Q_UNUSED(cookies); }
    // Web <input type=file>: hand a pending picker result back to the page.
    // files entries are {name, mime, b64}.
    virtual void deliverFiles(const QString &inputId, const QJsonArray &files)
    {
        Q_UNUSED(inputId);
        Q_UNUSED(files);
    }
    virtual void cancelFileInput(const QString &inputId) { Q_UNUSED(inputId); }
    virtual void close() = 0;

signals:
    void ready();
    void urlChanged(const QString &url);
    void titleChanged(const QString &title);
    void loadingChanged(bool loading);
    void navigationStarted(const QString &url);
    void historyChanged(bool canGoBack, bool canGoForward);
    void navigationCompleted(bool success, int webErrorStatus, const QString &error);
    void failed(const QString &message);
    void zoomChanged(qreal factor);
    void fullScreenChanged(bool fullScreen);
    void newWindowRequested(const QString &url, bool userInitiated, bool prefersWindow);
    // x, y are viewport CSS coordinates; the rest describes the hit target.
    void contextMenuRequested(const QJsonObject &info);
    void permissionRequested(int requestId, const QString &uri, int kind, bool userInitiated);
    void externalProtocolRequested(const QString &url, const QString &scheme);
    void processFailed(int kind);
    void findResultChanged(int matchCount, int activeIndex);
    void suspendedChanged(bool suspended);
    void audioPlayingChanged(bool playing);
    // M3: in-page navigation to breezer:// (e.g. blocked page "edit
    // rules" link) and route hit logging for the routing settings page.
    void internalNavigationRequested(const QString &url);
    void routeHit(const QJsonObject &hit);
    // M4: an intercepted http(s) download that should run through the
    // segmented engine (job: key/url/target/cookie/referer/userAgent).
    void segmentedDownloadRequested(const QJsonObject &job);
    // M5: site favicon as a PNG data URI (empty when the site has none).
    void faviconChanged(const QString &dataUri);
    // The native WebView2 content received focus or a pointer press (e.g. the
    // user clicked the page, blank area included). QML chrome must drop its
    // own focus/popups.
    void contentFocused();

    // The page pointer entered/left the left edge strip of the web content
    // (reported by the injected DOM probe) so the shell can reveal the
    // bookmarks bar even while the WebView2 child HWND covers the content.
    void contentLeftEdgeHoverChanged(bool nearLeft);
    // A page click on an <input type=file> (intercepted by the DOM probe).
    void fileInputRequested(const QString &inputId, bool multiple, const QString &accept);
};
