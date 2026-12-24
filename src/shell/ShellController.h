#pragma once

#include <QObject>
#include <QRectF>
#include <QString>
#include <QStringList>

class QQmlApplicationEngine;
class QQuickWindow;
class WebView2Engine;
class QJsonObject;

struct LaunchOptions {
    QString configDir;
    QString userDataDir;
    QStringList browserArguments;
    QString initialUrl;
    QString compatProbeFile;
    QString probeFile;
    QString evalFile;
    QString evalOutFile;
    int evalDelayMs = 1500;
    int evalRepeatDelayMs = 0;
    QString clickSelector;
    QString grabFile;
    int grabDelayMs = 1200;
    int quitAfterMs = 0;
    QString routeProbeFile;
    QString routeHost = QStringLiteral("route.test");
    QString routeDir;
    bool downloadTest = false;
    QString downloadOutDir;
    QString downloadJsonFile;
};

class ShellController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString url READ url NOTIFY urlChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)

public:
    explicit ShellController(const LaunchOptions &options, QObject *parent = nullptr);
    ~ShellController() override;

    bool start();
    void shutdown();

    QString url() const { return m_url; }
    QString title() const { return m_title; }
    bool isLoading() const { return m_loading; }
    bool canGoBack() const { return m_canGoBack; }
    bool canGoForward() const { return m_canGoForward; }

    Q_INVOKABLE void navigateRequested(const QString &text);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void stopLoading();
    Q_INVOKABLE void updateContentGeometry(qreal x, qreal y, qreal w, qreal h);

signals:
    void urlChanged();
    void titleChanged();
    void loadingChanged();
    void historyChanged();

private:
    void applyBounds();
    void applyWindowRegion();
    void onEngineReady();
    void onNavigationCompleted(bool success, int webErrorStatus, const QString &error);
    void onUrlChanged(const QString &url);
    void onTitleChanged(const QString &title);
    void scheduleProbe();
    void runCompatProbe();
    void runViewportProbe();
    void runEvalProbe();
    void runGrab();
    void runRouteProbe();
    void runDownloadTest();
    void pollDownloadTest(int quiet);
    void writeDownloadReport(bool stillActive);
    void finishAndQuit();
    QJsonObject geometryReport() const;
    static bool writeJson(const QString &path, const QJsonObject &object);

    LaunchOptions m_options;
    QQmlApplicationEngine *m_qml = nullptr;
    QQuickWindow *m_window = nullptr;
    WebView2Engine *m_engine = nullptr;

    QRectF m_contentLogical;
    QString m_url;
    QString m_title;
    bool m_loading = false;
    bool m_canGoBack = false;
    bool m_canGoForward = false;
    bool m_probeScheduled = false;
    bool m_finished = false;
    bool m_shutdown = false;
    qint64 m_downloadStartMs = 0;
    bool m_lastNavSuccess = false;
    int m_lastNavError = 0;
};
