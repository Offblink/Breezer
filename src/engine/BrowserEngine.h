#pragma once

#include <QObject>
#include <QRect>
#include <QString>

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

    virtual void setBounds(const QRect &physicalBounds, qreal dpr) = 0;
    virtual void setVisible(bool visible) = 0;
    virtual bool isReady() const = 0;
    virtual void navigate(const QString &url) = 0;
    virtual void back() = 0;
    virtual void forward() = 0;
    virtual void reload(bool bypassCache) = 0;
    virtual void stop() = 0;
    virtual void setZoom(qreal factor) = 0;
    virtual qreal zoom() const = 0;
    virtual void openDevTools() = 0;
    // rawResult is the JSON text WebView2 returns for the script's value.
    virtual void executeScript(const QString &script,
                               std::function<void(const QString &rawResult, bool ok)> callback) = 0;
    // Left click at viewport CSS coordinates through CDP (counts as a real
    // user gesture for fullscreen/autoplay, unlike a synthetic DOM click).
    virtual void clickAt(double x, double y, std::function<void(bool ok)> callback) = 0;
    virtual void close() = 0;

signals:
    void ready();
    void urlChanged(const QString &url);
    void titleChanged(const QString &title);
    void loadingChanged(bool loading);
    void historyChanged(bool canGoBack, bool canGoForward);
    void navigationCompleted(bool success, int webErrorStatus, const QString &error);
    void failed(const QString &message);
    void zoomChanged(qreal factor);
    void fullScreenChanged(bool fullScreen);
    void newWindowRequested(const QString &url, bool userInitiated);
    void contextMenuRequested(int x, int y, bool editable, bool hasSelection,
                              const QString &linkUri);
};
