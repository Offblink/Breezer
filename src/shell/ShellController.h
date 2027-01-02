#pragma once

#include "core/route/ProxyConfig.h"

#include <QJsonObject>
#include <QHash>
#include <QPointer>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <functional>
#include <memory>

class QFileSystemWatcher;
class QTimer;
class QQmlApplicationEngine;
class QQuickWindow;
class QWindow;
class QSettings;
class WebView2Env;
class WebView2Engine;
class BrowserStore;
class LocalStaticServer;
class TenderPickerClient;

namespace tb {
class DownloadManager;
class FaviconFetcher;
class SuggestProvider;
struct DownloadRequest;
}

struct LaunchOptions {
    QString configDir;
    QString userDataDir;
    QStringList browserArguments;
    QString initialUrl;
    QStringList extraTabs;
    QString compatProbeFile;
    QString probeFile;
    QString tabsProbeFile;
    int tabsProbeDelayMs = 0;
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
    QString openPath; // --open <file-or-dir>: serve through LocalStaticServer
    QString newWindowUrl; // --new-window <url>
    bool showSettings = false; // --settings
    bool defaultProfile = true; // false when --config-dir / env override is used
    bool downloadTest = false;
    QString downloadOutDir;
    QString downloadJsonFile;
    int suspendDelayMs = 300000;
    // Session restore injection (child windows / restore).
    QStringList restoreUrls;
    int restoreActiveIndex = 0;
    bool hasRestoreGeometry = false;
    QRect restoreGeometry;
    bool restoreMaximized = false;
    QString tenderPickerIpc; // override for Tender's picker IPC server name
    QString suggestEndpointBase; // test-only override for suggest endpoint host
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
    // True while the active tab is a web page whose WebView2 controller is
    // not ready yet; QML shows an opaque loading fallback instead of leaving
    // the content rect empty/transparent during cold start.
    Q_PROPERTY(bool contentPending READ contentPending NOTIFY activePageChanged)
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
    Q_PROPERTY(bool restoreSession READ restoreSession NOTIFY settingsChanged)
    Q_PROPERTY(QString downloadDir READ downloadDir NOTIFY settingsChanged)
    Q_PROPERTY(QString configDir READ configDir CONSTANT)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString webView2Version READ webView2Version NOTIFY webView2VersionChanged)
    // Downloads.
    Q_PROPERTY(QVariantList downloads READ downloads NOTIFY downloadsChanged)
    Q_PROPERTY(int downloadStreams READ downloadStreams NOTIFY settingsChanged)
    Q_PROPERTY(int downloadConcurrency READ downloadConcurrency NOTIFY settingsChanged)
    Q_PROPERTY(bool downloadSegmented READ downloadSegmented NOTIFY settingsChanged)
    Q_PROPERTY(bool transferPanelVisible READ transferPanelVisible NOTIFY transferPanelChanged)
    Q_PROPERTY(int activeDownloadCount READ activeDownloadCount NOTIFY downloadsChanged)
    // M5: data & diagnostics.
    Q_PROPERTY(QString accentName READ accentName NOTIFY settingsChanged)
    Q_PROPERTY(QString searchEngine READ searchEngine NOTIFY settingsChanged)
    Q_PROPERTY(bool searchSuggestions READ searchSuggestions NOTIFY settingsChanged)
    // Pointer is hovering the left edge of the web content (reported by the
    // page probe) — drives the hover-revealed left bookmarks bar.
    Q_PROPERTY(bool contentEdgeHover READ contentEdgeHover NOTIFY contentEdgeHoverChanged)
    Q_PROPERTY(QVariantList accentPalette READ accentPalette CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyStoreChanged)
    Q_PROPERTY(QVariantList topSites READ topSites NOTIFY historyStoreChanged)
    Q_PROPERTY(QVariantList allBookmarks READ allBookmarks NOTIFY bookmarksChanged)
    Q_PROPERTY(QVariantList permissions READ permissions NOTIFY permissionsChanged)
    Q_PROPERTY(QVariantMap diagnostics READ diagnostics NOTIFY diagnosticsChanged)
    Q_PROPERTY(bool toastVisible READ toastVisible NOTIFY toastChanged)
    Q_PROPERTY(QString toastTitle READ toastTitle NOTIFY toastChanged)
    Q_PROPERTY(QString toastSubtitle READ toastSubtitle NOTIFY toastChanged)
    Q_PROPERTY(QString toastActionText READ toastActionText NOTIFY toastChanged)
    Q_PROPERTY(bool toastFailed READ toastFailed NOTIFY toastChanged)
    Q_PROPERTY(int toastQueued READ toastQueued NOTIFY toastChanged)
    // M6: default browser / close confirm / history limit.
    Q_PROPERTY(bool defaultBrowser READ isDefaultBrowser NOTIFY defaultBrowserChanged)
    Q_PROPERTY(bool takeoverHtml READ takeoverHtml NOTIFY settingsChanged)
    Q_PROPERTY(bool pdfDefault READ pdfDefault NOTIFY defaultBrowserChanged)
    Q_PROPERTY(bool confirmCloseWithDownloads READ confirmCloseWithDownloads NOTIFY settingsChanged)
    Q_PROPERTY(int historyMaxItems READ historyMaxItems NOTIFY settingsChanged)
    Q_PROPERTY(bool closeConfirmVisible READ closeConfirmVisible NOTIFY closeConfirmChanged)
    // Password manager / cookie import / window animations.
    Q_PROPERTY(QVariantList passwords READ passwords NOTIFY passwordsChanged)
    Q_PROPERTY(bool passwordAutofill READ passwordAutofill NOTIFY settingsChanged)
    Q_PROPERTY(bool windowAnimationsEnabled READ windowAnimationsEnabled CONSTANT)
    Q_PROPERTY(QVariantList snapAssistItems READ snapAssistItems NOTIFY snapAssistChanged)
    Q_PROPERTY(int snapAssistIndex READ snapAssistIndex NOTIFY snapAssistChanged)
    // Link drag-over-tab-strip highlight + Tender-style save dialog.
    Q_PROPERTY(bool linkDropHover READ linkDropHover NOTIFY linkDropHoverChanged)
    Q_PROPERTY(bool saveDialogVisible READ saveDialogVisible NOTIFY saveDialogChanged)
    Q_PROPERTY(QString saveDialogDir READ saveDialogDir NOTIFY saveDialogChanged)
    Q_PROPERTY(QString saveDialogName READ saveDialogName NOTIFY saveDialogChanged)
    Q_PROPERTY(QString saveDialogExt READ saveDialogExt NOTIFY saveDialogChanged)
    Q_PROPERTY(QString saveDialogUrl READ saveDialogUrl NOTIFY saveDialogChanged)
    Q_PROPERTY(QString saveDialogMode READ saveDialogMode NOTIFY saveDialogChanged)
    Q_PROPERTY(QString saveDialogFilter READ saveDialogFilter NOTIFY saveDialogChanged)
    Q_PROPERTY(QString saveDialogTitle READ saveDialogTitle NOTIFY saveDialogChanged)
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
    Q_PROPERTY(QVariantMap contextMenuInfo READ contextMenuInfo NOTIFY contextMenuChanged)
    // Find bar.
    Q_PROPERTY(bool findVisible READ findVisible NOTIFY findChanged)
    Q_PROPERTY(QString findQuery READ findQuery NOTIFY findChanged)
    Q_PROPERTY(int findMatchCount READ findMatchCount NOTIFY findChanged)
    Q_PROPERTY(int findActiveIndex READ findActiveIndex NOTIFY findChanged)
    Q_PROPERTY(bool findMatchCase READ findMatchCase NOTIFY findChanged)
    // Error page.
    Q_PROPERTY(QString errorTitle READ errorTitle NOTIFY errorChanged)
    Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY errorChanged)
    Q_PROPERTY(int errorCode READ errorCode NOTIFY errorChanged)
    Q_PROPERTY(QString errorUrl READ errorUrl NOTIFY errorChanged)
    Q_PROPERTY(bool errorIsProxy READ errorIsProxy NOTIFY errorChanged)
    Q_PROPERTY(bool errorCrashed READ errorCrashed NOTIFY errorChanged)
    // View source.
    Q_PROPERTY(QString viewSourceText READ viewSourceText NOTIFY viewSourceChanged)
    Q_PROPERTY(QString viewSourceUrl READ viewSourceUrl NOTIFY viewSourceChanged)
    // Permission dialog.
    Q_PROPERTY(bool permissionVisible READ permissionVisible NOTIFY permissionChanged)
    Q_PROPERTY(QString permissionOrigin READ permissionOrigin NOTIFY permissionChanged)
    Q_PROPERTY(QString permissionKindName READ permissionKindName NOTIFY permissionChanged)
    Q_PROPERTY(QString permissionDescription READ permissionDescription NOTIFY permissionChanged)
    // External protocol dialog.
    Q_PROPERTY(bool externalDialogVisible READ externalDialogVisible NOTIFY externalDialogChanged)
    Q_PROPERTY(QString externalUrl READ externalUrl NOTIFY externalDialogChanged)
    Q_PROPERTY(QString externalScheme READ externalScheme NOTIFY externalDialogChanged)
    Q_PROPERTY(QString externalSchemeName READ externalSchemeName NOTIFY externalDialogChanged)
    // Transient status (popup blocked etc.).
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    // Routing & proxy (M3).
    Q_PROPERTY(bool routingEnabled READ routingEnabled NOTIFY routingChanged)
    Q_PROPERTY(QVariantList routingRules READ routingRules NOTIFY routingChanged)
    Q_PROPERTY(QVariantList routeHits READ routeHits NOTIFY routeHitsChanged)
    Q_PROPERTY(QVariantMap routeTestResult READ routeTestResult NOTIFY routeTestChanged)
    Q_PROPERTY(QString proxyMode READ proxyMode NOTIFY proxyChanged)
    Q_PROPERTY(QString proxyHost READ proxyHost NOTIFY proxyChanged)
    Q_PROPERTY(int proxyPort READ proxyPort NOTIFY proxyChanged)
    Q_PROPERTY(QString proxyBypass READ proxyBypass NOTIFY proxyChanged)
    Q_PROPERTY(bool proxyRestartPending READ proxyRestartPending NOTIFY proxyChanged)
    Q_PROPERTY(QString routingFilePath READ routingFilePath CONSTANT)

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
    bool contentPending() const;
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
    bool restoreSession() const;
    QString downloadDir() const;
    QString configDir() const { return m_options.configDir; }
    QString appVersion() const;
    QString webView2Version() const;
    QVariantList downloads() const;
    bool transferPanelVisible() const { return m_transferPanelVisible; }
    int activeDownloadCount() const;
    int downloadStreams() const { return m_downloadStreams; }
    int downloadConcurrency() const { return m_downloadConcurrency; }
    bool downloadSegmented() const { return m_downloadSegmented; }
    QString accentName() const { return m_accent; }
    QString searchEngine() const { return m_searchEngine; }
    bool searchSuggestions() const { return m_searchSuggestions; }
    bool contentEdgeHover() const { return m_contentEdgeHover; }
    QVariantList accentPalette() const;
    QString qtVersion() const { return QString::fromLatin1(qVersion()); }
    QVariantList history() const;
    QVariantList topSites() const;
    QVariantList allBookmarks() const;
    QVariantList permissions() const;
    QVariantMap diagnostics() const;
    bool toastVisible() const { return m_toastVisible; }
    QString toastTitle() const { return m_toastTitle; }
    QString toastSubtitle() const { return m_toastSubtitle; }
    QString toastActionText() const { return m_toastActionText; }
    bool toastFailed() const { return m_toastFailed; }
    int toastQueued() const { return m_toastQueue.size(); }
    bool isDefaultBrowser() const { return m_defaultBrowser; }
    bool takeoverHtml() const { return m_takeoverHtml; }
    bool pdfDefault() const { return m_pdfDefault; }
    bool confirmCloseWithDownloads() const { return m_confirmCloseWithDownloads; }
    int historyMaxItems() const { return m_historyMaxItems; }
    bool closeConfirmVisible() const { return m_closeConfirmVisible; }
    bool closeConfirmed() const { return m_closeConfirmed; }
    QVariantList passwords() const;
    bool passwordAutofill() const { return m_passwordAutofill; }
    bool windowAnimationsEnabled() const { return !m_probeMode && m_options.quitAfterMs <= 0; }
    QVariantList snapAssistItems() const { return m_snapAssistItems; }
    int snapAssistIndex() const { return m_snapAssistIndex; }
    bool linkDropHover() const { return m_linkDropHover; }
    bool saveDialogVisible() const { return m_saveDialogVisible; }
    QString saveDialogDir() const { return m_saveDialogDir; }
    QString saveDialogName() const { return m_saveDialogName; }
    QString saveDialogExt() const { return m_saveDialogExt; }
    QString saveDialogUrl() const { return m_saveDialogUrl; }
    QString saveDialogMode() const { return m_saveDialogMode; }
    QString saveDialogFilter() const { return m_saveDialogFilter; }
    QString saveDialogTitle() const { return m_saveDialogTitle; }
    // OLE link drag-drop callbacks (LinkDropTarget in ShellController.cpp).
    void setLinkDropHover(bool on);
    bool acceptLinkDropAt(int screenX, int screenY) const;
    void dropLinks(const QStringList &urls, int screenX, int screenY);
    QWindow *mainWindow() const;
    bool bookmarkDialogVisible() const { return m_bookmarkDialogVisible; }
    QString bookmarkDialogTitle() const { return m_bookmarkDialogTitle; }
    QString bookmarkDialogUrl() const { return m_bookmarkDialogUrl; }
    int bookmarkDialogFolderId() const { return m_bookmarkDialogFolderId; }
    int bookmarkDialogEditId() const { return m_bookmarkDialogEditId; }
    bool contextMenuVisible() const { return m_contextMenuVisible; }
    int contextMenuX() const { return m_contextMenuX; }
    int contextMenuY() const { return m_contextMenuY; }
    QVariantMap contextMenuInfo() const { return m_contextMenuInfo; }
    bool findVisible() const { return m_findVisible; }
    QString findQuery() const { return m_findQuery; }
    int findMatchCount() const { return m_findMatchCount; }
    int findActiveIndex() const { return m_findActiveIndex; }
    bool findMatchCase() const { return m_findMatchCase; }
    QString errorTitle() const;
    QString errorDetail() const;
    int errorCode() const;
    QString errorUrl() const;
    bool errorIsProxy() const;
    bool errorCrashed() const;
    QString viewSourceText() const;
    QString viewSourceUrl() const;
    bool permissionVisible() const { return m_permissionVisible; }
    QString permissionOrigin() const { return m_permissionOrigin; }
    QString permissionKindName() const { return m_permissionKindName; }
    QString permissionDescription() const { return m_permissionDescription; }
    bool externalDialogVisible() const { return m_externalDialogVisible; }
    QString externalUrl() const { return m_externalUrl; }
    QString externalScheme() const { return m_externalScheme; }
    QString externalSchemeName() const { return m_externalSchemeName; }
    QString statusText() const { return m_statusText; }
    bool routingEnabled() const { return m_routingEnabled; }
    QVariantList routingRules() const;
    QVariantList routeHits() const;
    QVariantMap routeTestResult() const { return m_routeTestResult; }
    QString proxyMode() const { return m_proxy.mode; }
    QString proxyHost() const { return m_proxy.host; }
    int proxyPort() const { return m_proxy.port; }
    QString proxyBypass() const { return m_proxy.bypass; }
    bool proxyRestartPending() const { return m_proxyRestartPending; }
    QString routingFilePath() const;

    // ---- tabs ----
    Q_INVOKABLE void newTab(const QString &url = QString());
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void selectTab(int index);
    Q_INVOKABLE void reopenClosedTab();
    Q_INVOKABLE void moveTab(int from, int to);
    Q_INVOKABLE void detachTab(int index, qreal globalX, qreal globalY);
    Q_INVOKABLE void newWindow(const QString &url = QString());
    // ---- navigation ----
    Q_INVOKABLE void navigateRequested(const QString &text);
    Q_INVOKABLE void openUrl(const QString &url);
    Q_INVOKABLE void warmUpActiveEngine();
    Q_INVOKABLE void openInternal(const QString &page);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void reloadIgnoringCache();
    Q_INVOKABLE void stopLoading();
    Q_INVOKABLE void printPage();
    Q_INVOKABLE void viewSource();
    Q_INVOKABLE void copySourceText();
    // ---- zoom ----
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void zoomReset();
    // ---- fullscreen ----
    Q_INVOKABLE void toggleFullScreen();
    Q_INVOKABLE void exitFullScreen();
    // ---- find ----
    Q_INVOKABLE void openFind();
    Q_INVOKABLE void closeFind();
    Q_INVOKABLE void setFindQuery(const QString &text);
    Q_INVOKABLE void setFindMatchCase(bool on);
    Q_INVOKABLE void findNext();
    Q_INVOKABLE void findPrev();
    // ---- error page ----
    Q_INVOKABLE void retryError();
    Q_INVOKABLE void errorGoBack();
    Q_INVOKABLE void openInEdge(const QString &url = QString());
    // ---- permission / external protocol ----
    Q_INVOKABLE void respondPermission(int decision);
    Q_INVOKABLE void respondExternal(bool allow, bool remember);
    // ---- bookmarks ----
    Q_INVOKABLE void openBookmarkDialog();
    Q_INVOKABLE void openBookmarkEditor(int id);
    Q_INVOKABLE void newBookmark();
    Q_INVOKABLE void closeBookmarkDialog();
    Q_INVOKABLE void saveBookmark(const QString &title, const QString &url, int folderId);
    Q_INVOKABLE void deleteBookmark(int id);
    Q_INVOKABLE int createFolder(const QString &name, int parentId);
    Q_INVOKABLE bool renameFolder(int id, const QString &name);
    Q_INVOKABLE bool moveFolder(int id, int parentId);
    Q_INVOKABLE bool deleteFolder(int id);
    Q_INVOKABLE QVariantList folderMoveTargets(int id) const;
    Q_INVOKABLE QVariantList bookmarksInFolder(int folderId);
    // Password manager / cookie import (12.3).
    Q_INVOKABLE void addPassword(const QString &host, const QString &username,
                                 const QString &password, const QString &note);
    Q_INVOKABLE void removePassword(int id);
    Q_INVOKABLE QString generatePassword();
    Q_INVOKABLE void setPasswordAutofill(bool on);
    Q_INVOKABLE void importEdgePasswords();
    Q_INVOKABLE void importPasswordsFile();
    Q_INVOKABLE void importEdgeCookies();
    Q_INVOKABLE void importCookiesFile();
    // Tender-style save dialog (image link "另存到…"): filename + suffix.
    Q_INVOKABLE void openImageSaveDialog();
    Q_INVOKABLE void closeSaveDialog();
    Q_INVOKABLE void saveDialogSetDir(const QString &dir);
    Q_INVOKABLE void saveDialogUp();
    Q_INVOKABLE QVariantList saveDialogEntries(const QString &dir) const;
    Q_INVOKABLE QVariantList saveDialogPlaces() const;
    Q_INVOKABLE void saveDialogConfirm(const QString &dir, const QString &name,
                                       const QString &ext);
    // Generic Tender-style picker (mode: save | open | folder).
    // ---- downloads ----
    Q_INVOKABLE void openDownloadFolder(const QString &path);
    Q_INVOKABLE void openDownloadFile(const QString &path);
    Q_INVOKABLE bool beginDownloadDrag(const QString &key);
    Q_INVOKABLE void removeDownloadRecord(const QString &key);
    Q_INVOKABLE void clearFinishedDownloads();
    Q_INVOKABLE void pauseDownload(const QString &key);
    Q_INVOKABLE void resumeDownload(const QString &key);
    Q_INVOKABLE void cancelDownload(const QString &key);
    Q_INVOKABLE void retryDownload(const QString &key);
    Q_INVOKABLE void moveDownload(const QString &key, int delta);
    Q_INVOKABLE void pinDownload(const QString &key);
    Q_INVOKABLE void toggleTransferPanel();
    Q_INVOKABLE void showTransferPanel();
    Q_INVOKABLE void hideTransferPanel();
    // ---- settings ----
    Q_INVOKABLE void setThemeMode(const QString &mode);
    Q_INVOKABLE void setAccent(const QString &name);
    Q_INVOKABLE void setSearchEngine(const QString &name);
    Q_INVOKABLE void setSearchSuggestions(bool on);
    Q_INVOKABLE void setReducedMotion(bool on);
    Q_INVOKABLE void setShowBookmarksBar(bool on);
    Q_INVOKABLE void setDevToolsEnabled(bool on);
    Q_INVOKABLE void setRestoreSession(bool on);
    Q_INVOKABLE void setDownloadStreams(int n);
    Q_INVOKABLE void setDownloadConcurrency(int n);
    Q_INVOKABLE void setDownloadSegmented(bool on);
    Q_INVOKABLE void openConfigDir();
    Q_INVOKABLE void openDownloadDir();
    // ---- history / omnibox / diagnostics / data (M5) ----
    Q_INVOKABLE void removeHistory(const QString &url);
    Q_INVOKABLE void removeTopSite(const QString &host);
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE QVariantList omniboxSuggestions(const QString &text);
    Q_INVOKABLE QVariantList searchHistoryRows();
    Q_INVOKABLE void removeSearchHistoryTerm(const QString &term);
    Q_INVOKABLE void requestOmniboxSuggestions(const QString &text);
    Q_INVOKABLE void openSuggestion(const QString &kind, const QString &url, int tabIndex,
                                    bool newTab, const QString &title = QString());
    Q_INVOKABLE void runDiagnostics();
    Q_INVOKABLE void copyDiagnosticsReport();
    Q_INVOKABLE void clearBrowsingData(bool history, bool cache, bool cookies, bool downloads);
    Q_INVOKABLE void setPermissionDecision(const QString &origin, int kind, int decision);
    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE void toastAction();
    Q_INVOKABLE void toastOpenDownloads();
    Q_INVOKABLE void setToastHover(bool hovered);
    // ---- M6: default browser / single instance / close confirm ----
    Q_INVOKABLE void openDefaultAppsSettings();
    Q_INVOKABLE void openPdfDefaultSettings();
    Q_INVOKABLE void refreshDefaultBrowser();
    Q_INVOKABLE void setTakeoverHtml(bool on);
    Q_INVOKABLE void setConfirmCloseWithDownloads(bool on);
    Q_INVOKABLE void setHistoryMaxItems(int n);
    Q_INVOKABLE void respondCloseConfirm(bool close);
    Q_INVOKABLE void handleCloseRequested();
    Q_INVOKABLE void completeClose();
    void handleSecondInstance(const QString &message);
    void activateWindow();
    // ---- snap assist (Tender-family candidate panel) ----
    Q_INVOKABLE void showSnapAssist(QObject *sourceWindow, const QString &direction);
    Q_INVOKABLE void snapAssistMove(int delta);
    Q_INVOKABLE void snapAssistSelect(int index);
    Q_INVOKABLE void snapAssistCommit();
    Q_INVOKABLE void snapAssistCancel();
    // ---- context menu ----
    Q_INVOKABLE void closeContextMenu();
    Q_INVOKABLE void inspectFromContextMenu();
    Q_INVOKABLE void contextOpenLinkNewTab();
    Q_INVOKABLE void contextOpenLinkNewWindow();
    Q_INVOKABLE void contextCopyLink();
    Q_INVOKABLE void contextCopyLinkText();
    Q_INVOKABLE void contextOpenImageNewTab();
    Q_INVOKABLE void contextCopyImageUrl();
    Q_INVOKABLE void contextEdit(const QString &command);
    Q_INVOKABLE void contextPrint();
    Q_INVOKABLE void contextViewSource();
    Q_INVOKABLE void contextOpenInEdge();
    Q_INVOKABLE void contextSearchSelection();
    Q_INVOKABLE void contextOpenSelectedUrl();
    Q_INVOKABLE void contextFillPassword();
    Q_INVOKABLE void contextBack();
    Q_INVOKABLE void contextForward();
    Q_INVOKABLE void contextReload();
    // ---- shortcuts ----
    Q_INVOKABLE bool handleShortcutKey(int key, int modifiers);
    // ---- routing & proxy (M3) ----
    Q_INVOKABLE void setRoutingEnabled(bool on);
    Q_INVOKABLE void setRuleEnabled(const QString &id, bool on);
    Q_INVOKABLE QVariantMap saveRule(const QVariantMap &rule);
    Q_INVOKABLE void removeRule(const QString &id);
    Q_INVOKABLE void moveRule(const QString &id, int delta);
    Q_INVOKABLE void testRoute(const QString &url);
    Q_INVOKABLE void clearRouteHits();
    Q_INVOKABLE QVariantMap saveProxySettings(const QString &mode, const QString &host, int port,
                                              const QString &bypass);
    Q_INVOKABLE void switchToDirectProxy();
    Q_INVOKABLE void openLocalFile();
    Q_INVOKABLE void pickPathAsync(bool directory, const QString &initial);
    Q_INVOKABLE void pickerConfirm(const QString &path);
    Q_INVOKABLE void pickerCancel();
    void onTenderPickerFinished(const QString &result, const QStringList &paths,
                                const QString &error);
    void acceptPickerPath(const QString &path);
    void showFallbackSaveDialog();
    void onFileInputRequested(int tabId, WebView2Engine *engine, const QString &inputId,
                              bool multiple, const QString &accept);
    void processNextWebFileRequest();
    void cancelPendingWebFile();
    void deliverWebFiles(const QStringList &paths);
    Q_INVOKABLE QString localFilePath(const QString &url) const;
    // ---- geometry ----
    Q_INVOKABLE void updateContentGeometry(qreal x, qreal y, qreal w, qreal h);
    Q_INVOKABLE void refreshWindowFrame();
    Q_INVOKABLE QRect screenAvailableGeometry(int x, int y) const;
    Q_INVOKABLE void dismissChrome() { emit chromeDismissRequested(); }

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
    void transferPanelChanged();
    void bookmarkDialogChanged();
    void contextMenuChanged();
    void focusOmniboxRequested();
    void omniboxSuggestionsUpdated(const QString &query, const QVariantList &rows);
    void contentEdgeHoverChanged();
    void chromeDismissRequested();
    void findChanged();
    void focusFindRequested();
    void errorChanged();
    void viewSourceChanged();
    void permissionChanged();
    void externalDialogChanged();
    void statusChanged();
    void routingChanged();
    void routeHitsChanged();
    void routeTestChanged();
    void proxyChanged();
    void historyStoreChanged();
    void permissionsChanged();
    void diagnosticsChanged();
    void toastChanged();
    void clearDataRequested();
    void defaultBrowserChanged();
    void closeConfirmChanged();
    void passwordsChanged();
    void windowCloseRequested();
    void snapAssistChanged();
    void linkDropHoverChanged();
    void saveDialogChanged();
    void pathPicked(const QString &path, bool directory);

private:
    struct Tab {
        int id = 0;
        QString url;
        QString title;
        QString favicon;
        QString internal; // "" | newtab | settings | downloads | routing | history | bookmarks | diagnostics | error | view-source
        // Virtual history for embedded QML pages (breezer://...). Entries with
        // an empty `internal` are snapshots of the WebView2 page underneath;
        // WebView2 keeps its own back/forward stack for web pages, so this
        // stack only tracks transitions that involve internal pages.
        struct HistoryEntry {
            QString internal;
            QString url;
            QString title;
        };
        QVector<HistoryEntry> history;
        int historyIndex = -1;
        bool loading = false;
        // False until the tab's WebView2 controller is ready; while false the
        // engine stays hidden and QML shows a fallback.
        bool engineReady = false;
        bool canGoBack = false;
        bool canGoForward = false;
        qreal zoom = 1.0;
        QString zoomHost;
        WebView2Engine *engine = nullptr;
        int navGeneration = 0;
        QStringList navEvents;
        bool suspended = false;
        bool playingAudio = false;
        QString errorTitle;
        QString errorDetail;
        QString errorUrl;
        int errorCode = 0;
        bool errorProxy = false;
        bool errorCrashed = false;
        QString sourceText;
        QString sourceUrl;
    };
    struct ClosedTab {
        QString url;
        QString title;
    };
    struct PendingPermission {
        QPointer<WebView2Engine> engine;
        int requestId = 0;
        QString origin;
        int kind = 0;
    };
    struct PendingExternal {
        QString url;
        QString scheme;
    };
    struct PendingWebFileRequest {
        QPointer<WebView2Engine> engine;
        QString inputId;
        bool multiple = false;
        QString accept;
    };

    Tab *activeTab();
    const Tab *activeTab() const;
    Tab *tabById(int id);
    WebView2Engine *activeEngine() const;
    WebView2Engine *ensureEngine(Tab &tab);
    void activateTab(Tab &tab);
    int appendTab(Tab tab, bool activate);
    void applyBounds();
    void applyEngineBackgroundColor();
    void applyWindowRegion();
    void updateContentEdgeHover(bool nearLeft);
    void updateVisibility();
    void syncCurrentHistoryEntry(Tab &tab);
    void pushInternalHistory(Tab &tab, const QString &page);
    void applyInternalPageState(Tab &tab, const QString &page);
    void restoreHistoryEntry(Tab &tab);
    void syncWebHistoryEntry(Tab &tab);
    void updateWebHistoryEntry(Tab &tab, const QString &url, const QString &title);
    void requestHighResFavicon(int tabId, const QString &host, const QString &pageUrl);
    void upgradeTopSiteFavicons();
    void syncActive(bool all);
    void applyZoomPercent(int percent);
    void applySavedZoom(Tab &tab);
    void onDownloadEvent(const QJsonObject &event);
    void updateTaskbarProgress();
    void scheduleTransferAutoHide();
    void setTransferPanelVisible(bool visible);
    int updateDownloadEntry(const QString &key, const std::function<void(QVariantMap &)> &mutate);
    void startSegmentedJob(const QJsonObject &job);
    void persistDownloadEntry(const QVariantMap &entry, bool force = false);
    void loadStoredDownloads();
    void applyDownloadSettingsToEngines();
    void removeDownloadParts(const QString &targetPath);
    QVariantMap downloadEntry(const QString &key) const;
    void loadSettings();
    void saveSetting(const QString &key, const QVariant &value);
    void scheduleProbeAfterNavigation();
    void setFullScreenInternal(bool on);
    void refocusActiveContent();
    void refocusActiveContentOnActivate();
    bool chromeOwnsFocus() const;
    bool processShortcut(int key, int modifiers);
    bool handleVirtualKey(int vk, int modifiers);
    void onWindowClosing();
    void requestCloseWithAnimation();
    void finishClose();
    void maybeAutoFillPassword(Tab &tab);
    QString encryptSecret(const QString &plain) const;
    QString decryptSecret(const QString &enc) const;
    static QString jsQuoted(const QString &text);
    void openPicker(const QString &mode, const QString &title, const QString &filter,
                    const QString &initialDir, const QString &initialName,
                    const QString &initialExt, const QString &purpose,
                    const QString &url = QString(), bool multi = false);
    void importPasswordsPath(const QString &path);
    void importCookiesPath(const QString &path);
    void setErrorForTab(Tab &tab, int status);
    void setCrashForTab(Tab &tab);
    void processNextPermission();
    void processNextExternal();
    void showStatus(const QString &message);
    void showDownloadToast(const QString &title, const QString &subtitle, bool failed,
                           const QString &path);
    void showNextToast();
    bool hasActiveDownloads() const;
    void pauseDownloadsForExit();
    void recordHistoryVisit(Tab &tab);
    void scheduleSessionSave();
    bool loadSessionInto(LaunchOptions *forFirst, QVector<QJsonObject> *otherWindows);
    static void writeSessionFile(bool clean, ShellController *includeClosing);
    void applyRestoredTabs(const QStringList &urls, int activeIndex);
    void openNewWindowInternal(const QString &url, const QRect &geometry, bool maximized,
                               const QStringList &sessionUrls = QStringList(),
                               int sessionActive = 0);
    void placeWindow(int x, int y, int w, int h);
    void saveWindowGeometry();
    bool ensureSnapAssistWindow();
    bool ensureWebView2Env();
    void hideSnapAssist(bool restoreSource);
    void updateSnapAssistThumbnails();
    void unregisterSnapAssistThumbnails();
    bool hasProxyConfigured() const;
    // M3 routing / proxy / local static server helpers.
    QVariantList routingRulesList() const;
    void syncRoutesToEngines();
    void persistRoutes();
    void setupRouteWatcher(bool reattach);
    void reloadRoutesFromDisk();
    void onRouteHit(const QJsonObject &hit);
    QString ensureLocalServerUrl(const QString &path);
    QString resolveLocalUrl(const QString &url, QString *localPath = nullptr);
    void openLocalPath(const QString &path);

    void onEngineReady();
    void onNavigationCompleted(bool success, int webErrorStatus, const QString &error);
    void scheduleProbe();
    void runCompatProbe();
    void runViewportProbe();
    void runTabsProbe();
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
    bool m_closing = false;
    bool m_sessionSavePending = false;
    bool m_isChild = false;
    QRect m_initialGeometry;
    bool m_initialMaximized = false;
    QRect m_normalGeometry;

    // Settings
    QString m_themeMode = QStringLiteral("system");
    bool m_reducedMotion = false;
    bool m_showBookmarksBar = true;
    bool m_devToolsEnabled = true;
    bool m_restoreSession = true;
    QString m_downloadDir;
    QString m_searchEngine = QStringLiteral("bing");
    bool m_searchSuggestions = true;
    bool m_contentEdgeHover = false;
    tb::SuggestProvider *m_suggestProvider = nullptr;
    QString m_accent = QStringLiteral("cobalt");
    int m_historyMaxItems = 5000;
    QString m_webView2Version;

    // M5: data & diagnostics.
    QHash<QString, QString> m_favicons; // host -> PNG data URI
    tb::FaviconFetcher *m_faviconFetcher = nullptr;
    QSet<QString> m_faviconUpgradeTried; // per-session throttle (host)
    QVariantMap m_diagResult;
    bool m_diagRunning = false;
    QString m_diagTimestamp;
    WebView2Engine *m_diagEngine = nullptr;
    bool m_toastVisible = false;
    QString m_toastTitle;
    QString m_toastSubtitle;
    QString m_toastActionText;
    QString m_toastActionPath;
    bool m_toastFailed = false;
    int m_toastSerial = 0;
    struct ToastItem {
        QString title;
        QString subtitle;
        bool failed = false;
        QString path;
    };
    QVector<ToastItem> m_toastQueue;
    QTimer *m_toastTimer = nullptr;
    bool m_toastHovered = false;
    int m_toastRemainingMs = 4000;
    // M6
    bool m_defaultBrowser = false;
    bool m_takeoverHtml = false;
    bool m_pdfDefault = false;
    bool m_confirmCloseWithDownloads = false;
    bool m_closeConfirmVisible = false;
    bool m_closeConfirmed = false;
    bool m_closeAnimating = false;
    bool m_probeMode = false;
    bool m_passwordAutofill = true;
    QVariantList m_pendingCookies;
    bool m_linkDropHover = false;
    void *m_dropTarget = nullptr;
    bool m_zoomApplyInProgress = false;
    bool m_saveDialogVisible = false;
    QString m_saveDialogDir;
    QString m_saveDialogName;
    QString m_saveDialogExt;
    QString m_saveDialogUrl;
    QString m_saveDialogMode = QStringLiteral("save");
    QString m_saveDialogFilter;
    QString m_saveDialogTitle = QStringLiteral("另存到");
    QString m_pickerPurpose;
    TenderPickerClient *m_tenderPicker = nullptr;
    bool m_pickerPending = false;
    bool m_pickerMulti = false;
    QVector<PendingWebFileRequest> m_webFileQueue;
    PendingWebFileRequest m_pendingWebFile;

    // Routing / proxy (M3)
    bool m_routingEnabled = true;
    tb::ProxySettings m_proxy;
    tb::ProxySettings m_activeProxy;
    bool m_proxyRestartPending = false;
    QVariantMap m_routeTestResult;
    LocalStaticServer *m_localServer = nullptr;
    QFileSystemWatcher *m_routeWatcher = nullptr;
    QTimer *m_routeReloadTimer = nullptr;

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
    QVariantMap m_contextMenuInfo;

    // Find
    bool m_findVisible = false;
    QString m_findQuery;
    int m_findMatchCount = 0;
    int m_findActiveIndex = 0;
    bool m_findMatchCase = false;

    // Permission dialog
    QVector<PendingPermission> m_permQueue;
    bool m_permissionVisible = false;
    PendingPermission m_currentPermission;
    QString m_permissionOrigin;
    QString m_permissionKindName;
    QString m_permissionDescription;

    // External protocol dialog
    QVector<PendingExternal> m_externalQueue;
    bool m_externalDialogVisible = false;
    QString m_externalUrl;
    QString m_externalScheme;
    QString m_externalSchemeName;

    // View source
    QString m_viewSourceText;
    QString m_viewSourceUrl;

    // Status toast
    QString m_statusText;

    // Downloads (UI list; key = target path)
    QVector<QVariantMap> m_downloads;
    bool m_transferPanelVisible = false;
    QTimer *m_transferHideTimer = nullptr;
    bool m_fileDragActive = false;
    int m_downloadStreams = 4;
    int m_downloadConcurrency = 3;
    bool m_downloadSegmented = true;
    qint64 m_lastDownloadPersistMs = 0;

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

    // Snap assist candidate panel (base WindowShell contract).
    QQuickWindow *m_snapAssistWindow = nullptr;
    QVariantList m_snapAssistItems;
    int m_snapAssistIndex = 0;
    quintptr m_snapAssistSourceHwnd = 0;
    QRect m_snapAssistOppositeRect;
    QTimer *m_snapAssistTimer = nullptr;
    QTimer *m_snapAssistFocusTimer = nullptr;
    bool m_snapAssistHadFocus = false;
    int m_snapAssistFocusRetries = 0;
    QVector<quintptr> m_snapAssistThumbnails;
};
