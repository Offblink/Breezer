#pragma once

#include <QJsonObject>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVector>

#include <functional>
#include <memory>

class QQmlApplicationEngine;
class QQuickWindow;
class QSettings;
class WebView2Env;
class WebView2Engine;
class BrowserStore;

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
    // Legacy single-tab properties (probes + omnibox binding).
    Q_PROPERTY(QString url READ url NOTIFY urlChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    // Tabs.
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(int activeTabIndex READ activeTabIndex NOTIFY activeTabChanged)
    Q_PROPERTY(QString internalPage READ internalPage NOTIFY activePageChanged)
    // Chrome state.
    Q_PROPERTY(bool fullScreen READ isFullScreen NOTIFY fullScreenChanged)
    Q_PROPERTY(int zoomPercent READ zoomPercent NOTIFY zoomChanged)
    Q_PROPERTY(bool isBookmarked READ isBookmarked NOTIFY bookmarksChanged)
    Q_PROPERTY(bool bookmarksBarVisible READ bookmarksBarVisible NOTIFY bookmarksChanged)
    Q_PROPERTY(QVariantList bookmarksBar READ bookmarksBar NOTIFY bookmarksChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY bookmarksChanged)
    // Settings / theme.
    Q_PROPERTY(bool darkTheme READ darkTheme NOTIFY settingsChanged)
    Q_PROPERTY(QString themeMode READ themeMode NOTIFY settingsChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY settingsChanged)
    Q_PROPERTY(bool showBookmarksBar READ showBookmarksBar NOTIFY settingsChanged)
    Q_PROPERTY(bool devToolsEnabled READ devToolsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString downloadDir READ downloadDir NOTIFY settingsChanged)
    Q_PROPERTY(QString configDir READ configDir CONSTANT)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString webView2Version READ webView2Version NOTIFY webView2VersionChanged)
    // Downloads.
    Q_PROPERTY(QVariantList downloads READ downloads NOTIFY downloadsChanged)
    // Bookmark dialog.
    Q_PROPERTY(bool bookmarkDialogVisible READ bookmarkDialogVisible NOTIFY bookmarkDialogChanged)
    Q_PROPERTY(QString bookmarkDialogTitle READ bookmarkDialogTitle NOTIFY bookmarkDialogChanged)
    Q_PROPERTY(QString bookmarkDialogUrl READ bookmarkDialogUrl NOTIFY bookmarkDialogChanged)
    Q_PROPERTY(int bookmarkDialogFolderId READ bookmarkDialogFolderId NOTIFY bookmarkDialogChanged)
    Q_PROPERTY(int bookmarkDialogEditId READ bookmarkDialogEditId NOTIFY bookmarkDialogChanged)
    // Page context menu.
    Q_PROPERTY(bool contextMenuVisible READ contextMenuVisible NOTIFY contextMenuChanged)
    Q_PROPERTY(int contextMenuX READ contextMenuX NOTIFY contextMenuChanged)
    Q_PROPERTY(int contextMenuY READ contextMenuY NOTIFY contextMenuChanged)

public:
    explicit ShellController(const LaunchOptions &options, QObject *parent = nullptr);
    ~ShellController() override;

    bool start();
    void shutdown();

    QString url() const;
    QString title() const;
    bool isLoading() const;
    bool canGoBack() const;
    bool canGoForward() const;
    QVariantList tabs() const;
    int activeTabIndex() const { return m_activeIndex; }
    QString internalPage() const;
    bool isFullScreen() const { return m_fullScreen; }
    int zoomPercent() const;
    bool isBookmarked() const;
    bool bookmarksBarVisible() const;
    QVariantList bookmarksBar() const;
    QVariantList folders() const;
    bool darkTheme() const;
    QString themeMode() const;
    bool reducedMotion() const;
    bool showBookmarksBar() const;
    bool devToolsEnabled() const;
    QString downloadDir() const;
    QString configDir() const { return m_options.configDir; }
    QString appVersion() const;
    QString webView2Version() const;
    QVariantList downloads() const;
    bool bookmarkDialogVisible() const { return m_bookmarkDialogVisible; }
    QString bookmarkDialogTitle() const { return m_bookmarkDialogTitle; }
    QString bookmarkDialogUrl() const { return m_bookmarkDialogUrl; }
    int bookmarkDialogFolderId() const { return m_bookmarkDialogFolderId; }
    int bookmarkDialogEditId() const { return m_bookmarkDialogEditId; }
    bool contextMenuVisible() const { return m_contextMenuVisible; }
    int contextMenuX() const { return m_contextMenuX; }
    int contextMenuY() const { return m_contextMenuY; }

    // ---- tabs ----
    Q_INVOKABLE void newTab(const QString &url = QString());
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void selectTab(int index);
    Q_INVOKABLE void reopenClosedTab();
    // ---- navigation ----
    Q_INVOKABLE void navigateRequested(const QString &text);
    Q_INVOKABLE void openUrl(const QString &url);
    Q_INVOKABLE void openInternal(const QString &page);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void stopLoading();
    // ---- zoom ----
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void zoomReset();
    // ---- fullscreen ----
    Q_INVOKABLE void toggleFullScreen();
    Q_INVOKABLE void exitFullScreen();
    // ---- bookmarks ----
    Q_INVOKABLE void openBookmarkDialog();
    Q_INVOKABLE void closeBookmarkDialog();
    Q_INVOKABLE void saveBookmark(const QString &title, const QString &url, int folderId);
    Q_INVOKABLE void deleteBookmark(int id);
    Q_INVOKABLE int createFolder(const QString &name);
    Q_INVOKABLE QVariantList bookmarksInFolder(int folderId);
    // ---- downloads ----
    Q_INVOKABLE void openDownloadFolder(const QString &path);
    Q_INVOKABLE void clearFinishedDownloads();
    // ---- settings ----
    Q_INVOKABLE void setThemeMode(const QString &mode);
    Q_INVOKABLE void setReducedMotion(bool on);
    Q_INVOKABLE void setShowBookmarksBar(bool on);
    Q_INVOKABLE void setDevToolsEnabled(bool on);
    Q_INVOKABLE void openConfigDir();
    Q_INVOKABLE void openDownloadDir();
    // ---- context menu ----
    Q_INVOKABLE void closeContextMenu();
    Q_INVOKABLE void inspectFromContextMenu();
    // ---- shortcuts ----
    Q_INVOKABLE bool handleShortcutKey(int key, int modifiers);
    // ---- geometry ----
    Q_INVOKABLE void updateContentGeometry(qreal x, qreal y, qreal w, qreal h);

signals:
    void urlChanged();
    void titleChanged();
    void loadingChanged();
    void historyChanged();
    void tabsChanged();
    void activeTabChanged();
    void activePageChanged();
    void fullScreenChanged();
    void zoomChanged();
    void bookmarksChanged();
    void settingsChanged();
    void webView2VersionChanged();
    void downloadsChanged();
    void bookmarkDialogChanged();
    void contextMenuChanged();
    void focusOmniboxRequested();

private:
    struct Tab {
        int id = 0;
        QString url;
        QString title;
        QString internal; // "" | newtab | settings | downloads
        bool loading = false;
        bool canGoBack = false;
        bool canGoForward = false;
        qreal zoom = 1.0;
        QString zoomHost;
        WebView2Engine *engine = nullptr;
    };
    struct ClosedTab {
        QString url;
        QString title;
    };

    Tab *activeTab();
    const Tab *activeTab() const;
    Tab *tabById(int id);
    WebView2Engine *activeEngine() const;
    WebView2Engine *ensureEngine(Tab &tab);
    int appendTab(Tab tab, bool activate);
    void applyBounds();
    void applyWindowRegion();
    void updateVisibility();
    void syncActive(bool all);
    void applyZoomPercent(int percent);
    void applySavedZoom(Tab &tab);
    void onDownloadEvent(const QJsonObject &event);
    int updateDownloadEntry(const QString &key, const std::function<void(QVariantMap &)> &mutate);
    void loadSettings();
    void saveSetting(const QString &key, const QVariant &value);
    void scheduleProbeAfterNavigation();
    void setFullScreenInternal(bool on);
    bool processShortcut(int key, int modifiers);
    bool handleVirtualKey(int vk, int modifiers);

    void onEngineReady();
    void onNavigationCompleted(bool success, int webErrorStatus, const QString &error);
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
    WebView2Env *m_env = nullptr;
    BrowserStore *m_store = nullptr;
    std::unique_ptr<QSettings> m_settings;

    QVector<Tab> m_tabs;
    int m_activeIndex = -1;
    int m_nextTabId = 1;
    QVector<ClosedTab> m_closedTabs;

    QRectF m_contentLogical;
    bool m_fullScreen = false;
    bool m_htmlFullScreen = false;
    bool m_wasMaximized = false;

    // Settings
    QString m_themeMode = QStringLiteral("system");
    bool m_reducedMotion = false;
    bool m_showBookmarksBar = true;
    bool m_devToolsEnabled = true;
    QString m_downloadDir;
    QString m_searchEngine = QStringLiteral("bing");
    QString m_webView2Version;

    // Bookmark dialog
    bool m_bookmarkDialogVisible = false;
    QString m_bookmarkDialogTitle;
    QString m_bookmarkDialogUrl;
    int m_bookmarkDialogFolderId = 0;
    int m_bookmarkDialogEditId = 0;

    // Context menu
    bool m_contextMenuVisible = false;
    int m_contextMenuX = 0;
    int m_contextMenuY = 0;

    // Downloads (UI list; key = target path)
    QVector<QVariantMap> m_downloads;

    // Probe plumbing
    bool m_probeScheduled = false;
    bool m_finished = false;
    bool m_shutdown = false;
    quint64 m_pendingCreated = 0;
    qint64 m_downloadStartMs = 0;
    bool m_lastNavSuccess = false;
    int m_lastNavError = 0;
    bool m_pendingRouteProbe = false;
    QString m_pendingRouteHost;
    QString m_pendingRouteDir;
    bool m_pendingDownloadProbe = false;
    QString m_pendingDownloadOutDir;
};
