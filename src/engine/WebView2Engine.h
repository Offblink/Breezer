#pragma once

#include "engine/BrowserEngine.h"

#include <QJsonArray>
#include <memory>

class WebView2Engine : public BrowserEngine
{
    Q_OBJECT
public:
    explicit WebView2Engine(QObject *parent = nullptr);
    ~WebView2Engine() override;

    // parentHwnd is the top-level window HWND; userDataDir is the WebView2
    // profile folder (EBWebView). browserArguments feed AdditionalBrowserArguments.
    void initialize(void *parentHwnd, const QString &userDataDir,
                    const QStringList &browserArguments);

    void setBounds(const QRect &physicalBounds, qreal dpr) override;
    void setVisible(bool visible) override;
    bool isReady() const override;
    void navigate(const QString &url) override;
    void back() override;
    void forward() override;
    void reload(bool bypassCache) override;
    void stop() override;
    void executeScript(const QString &script,
                       std::function<void(const QString &rawResult, bool ok)> callback) override;
    void clickAt(double x, double y, std::function<void(bool ok)> callback) override;
    void close() override;

    QString runtimeVersion() const;
    QString lastError() const;
    QRect controllerBounds() const;

    // M0-b probes:
    // Serves requests for `host` from `rootDir` via WebResourceRequested
    // (host + subresources + Range), leaving every other host untouched.
    void configureRouteProbe(const QString &host, const QString &rootDir);
    // Intercepts DownloadStarting: replayable http(s) GETs go to our own
    // downloader (with WebView2 cookies); blob/data stay with the native engine.
    void enableDownloadProbe(const QString &outDir);
    QJsonArray routeLog() const;
    QJsonArray downloadEvents() const;
    bool hasActiveDownloads() const;

private:
    struct Impl;
    std::shared_ptr<Impl> m_impl;
};
