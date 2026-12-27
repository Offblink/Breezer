#pragma once

#include "engine/BrowserEngine.h"

#include <QJsonArray>
#include <QJsonObject>
#include <functional>
#include <memory>

class WebView2Env;

namespace tb {
class RouteRules;
struct ProxySettings;
// M5: browsing-data kinds for WebView2Env::clearBrowsingData (independent of
// WebView2 headers so the shell does not have to include them).
enum ClearBrowsingFlag {
    ClearBrowsingHistory = 0x1,
    ClearBrowsingCache = 0x2,
    ClearBrowsingCookies = 0x4
};
}

// One engine = one WebView2 controller/webview (one tab). All engines share a
// single WebView2Env (same user data folder, same process).
class WebView2Engine : public BrowserEngine
{
    Q_OBJECT
public:
    explicit WebView2Engine(WebView2Env *env, QObject *parent = nullptr);
    ~WebView2Engine() override;

    // parentHwnd is the top-level window HWND; the controller is parented to it
    // and positioned in physical pixels via setBounds().
    void initialize(void *parentHwnd);

    void setBounds(const QRect &physicalBounds, qreal dpr) override;
    void setBackgroundColor(const QColor &color) override;
    void setVisible(bool visible) override;
    bool isReady() const override;
    bool isSuspended() const override;
    bool isPlayingAudio() const override;
    void setSuspendDelayMs(int ms) override;
    void navigate(const QString &url) override;
    void back() override;
    void forward() override;
    void reload(bool bypassCache) override;
    void stop() override;
    void setZoom(qreal factor) override;
    qreal zoom() const override;
    void openDevTools() override;
    void print() override;
    void findText(const QString &text, bool forward, bool matchCase) override;
    void stopFind() override;
    void fetchSource(std::function<void(const QString &source, bool ok)> callback) override;
    void editingCommand(const QString &command) override;
    void executeScript(const QString &script,
                       std::function<void(const QString &rawResult, bool ok)> callback) override;
    void clickAt(double x, double y, std::function<void(bool ok)> callback) override;
    void focus() override;
    void resolvePermission(int requestId, bool allow) override;
    void addCookies(const QVariantList &cookies) override;
    void deliverFiles(const QString &inputId, const QJsonArray &files) override;
    void cancelFileInput(const QString &inputId) override;
    // Cookie header ("a=b; c=d") for a URL from the live WebView2 cookie jar;
    // callback always runs (empty string when unavailable).
    void fetchCookieHeader(const QString &url, std::function<void(const QString &)> callback);
    void close() override;

    // Destination directory for intercepted downloads. Empty = do not
    // intercept (WebView2 native download behaviour).
    void setDownloadDir(const QString &dir);
    // M4: whether http(s) downloads go through the segmented engine and how
    // many streams tasks may use. Disabling falls back to the native downloader.
    void setDownloadConfig(bool segmentedEnabled, int streams);
    // Called for accelerator keys while the page has focus; return true to
    // mark the key as handled by the shell.
    void setAcceleratorHandler(std::function<bool(int virtualKey, int modifiers)> handler);

    QString runtimeVersion() const;
    QString lastError() const;
    QRect controllerBounds() const;
    QString userAgent() const;

    // M3: route rules snapshot (hot-reloaded by the shell) and upstream proxy
    // for the download engine. Safe to call before or after initialize().
    void setRouteConfig(const tb::RouteRules &rules);
    void setProxySettings(const tb::ProxySettings &proxy);

    // M0-b probes:
    void configureRouteProbe(const QString &host, const QString &rootDir);
    void enableDownloadProbe(const QString &outDir);
    QJsonArray routeLog() const;
    QJsonArray downloadEvents() const;
    bool hasActiveDownloads() const;

signals:
    // Download lifecycle for the UI: download-starting / download-progress /
    // done / failed (same objects also accumulate in downloadEvents()).
    void downloadEvent(const QJsonObject &event);

private:
    struct Impl;
    std::shared_ptr<Impl> m_impl;
};

// Shared WebView2 environment (user data folder + browser arguments). Create
// once per process, then construct WebView2Engine instances against it.
class WebView2Env : public QObject
{
    Q_OBJECT
public:
    explicit WebView2Env(QObject *parent = nullptr);
    ~WebView2Env() override;

    void initialize(const QString &userDataDir, const QStringList &browserArguments);
    bool isReady() const;
    bool isFailed() const;
    QString runtimeVersion() const;
    QString lastError() const;
    // M5: clear WebView2 profile data (tb::ClearBrowsingFlag bits) via
    // ICoreWebView2Profile2::ClearBrowsingData. Callback runs on the UI thread.
    void clearBrowsingData(quint32 flags, std::function<void(bool ok, const QString &error)> callback);

signals:
    void ready();
    void failed(const QString &message);

private:
    friend class WebView2Engine;
    std::shared_ptr<class WebView2EnvState> m_state;
};
