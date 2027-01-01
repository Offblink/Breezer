#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QVector>
#include <optional>

struct BookmarkFolder {
    int id = 0;
    QString name;
    int position = 0;
    int parentId = 0; // 0 = root (shown on the bookmarks bar)
};

struct PasswordEntry {
    int id = 0;
    QString host;
    QString username;
    QString encryptedPassword; // DPAPI-protected base64
    QString note;
    qint64 updatedAt = 0;
};

struct Bookmark {
    int id = 0;
    QString title;
    QString url;
    int folderId = 0; // 0 = root (shown directly on the bookmarks bar)
    int position = 0;
    qint64 createdAt = 0;
};

struct HistoryEntry {
    QString url;
    QString title;
    int visitCount = 0;
    qint64 firstVisit = 0;
    qint64 lastVisit = 0;
};

struct SearchTerm {
    QString term;
    int useCount = 0;
    qint64 lastUsed = 0;
};

struct PermissionEntry {
    QString origin;
    int kind = 0;
    int decision = 0; // 1 = allow, 2 = deny
    qint64 updatedAt = 0;
};

// SQLite store (%APPDATA%/Breezer/browser.db, WAL): bookmarks tree
// (folders + items) and per-host zoom. Main thread only.
class BrowserStore : public QObject
{
    Q_OBJECT
public:
    explicit BrowserStore(QObject *parent = nullptr);
    ~BrowserStore() override;

    bool open(const QString &dbPath, QString *error = nullptr);
    void close();
    bool isOpen() const;

    QList<BookmarkFolder> folders() const;
    QList<BookmarkFolder> childFolders(int parentId) const;
    QList<Bookmark> bookmarks() const;
    QList<Bookmark> bookmarksInFolder(int folderId) const;
    std::optional<Bookmark> bookmarkForUrl(const QString &url) const;
    int addFolder(const QString &name, int parentId = 0);
    bool renameFolder(int id, const QString &name);
    bool moveFolder(int id, int newParentId);
    bool removeFolder(int id);
    bool folderInSubtree(int folderId, int ancestorId) const; // folderId is ancestorId or below it
    int folderDepth(int id) const;
    QString folderPath(int id, const QString &separator = QStringLiteral(" / ")) const;
    int upsertBookmark(const QString &title, const QString &url, int folderId);
    bool updateBookmark(int id, const QString &title, const QString &url, int folderId);
    bool removeBookmark(int id);

    // Password manager (DPAPI-encrypted values; the store only sees ciphertext).
    QList<PasswordEntry> passwords() const;
    QList<PasswordEntry> passwordsForHost(const QString &host) const;
    int upsertPassword(const QString &host, const QString &username,
                       const QString &encryptedPassword, const QString &note = QString());
    bool removePassword(int id);
    void clearPasswords();

    qreal zoomForHost(const QString &host) const;
    void setZoomForHost(const QString &host, qreal factor);

    // Site permissions: decision 0 = none, 1 = allow, 2 = deny.
    int permissionDecision(const QString &origin, int kind) const;
    void setPermissionDecision(const QString &origin, int kind, int decision);
    QList<PermissionEntry> permissions() const;
    bool removePermission(const QString &origin, int kind);

    // Browsing history (M5): one row per URL, upserted on successful load.
    void addHistoryVisit(const QString &url, const QString &title);
    QList<HistoryEntry> history(int limit = 500) const;
    bool removeHistory(const QString &url);
    void clearHistory();
    int historyCount() const;
    void trimHistory(int maxItems);

    // Search history (L2): distinct omnibox search terms with recency/count.
    QList<SearchTerm> searchHistory(int limit = 50) const;
    void addSearchTerm(const QString &term);
    bool removeSearchTerm(const QString &term);
    void clearSearchHistory();

    // Download history (M4): one row per target path, upserted on state change.
    qint64 recordDownload(const QString &url, const QString &targetPath, qint64 total,
                          qint64 received, const QString &state, const QString &engine,
                          const QString &error = QString(), qint64 finishedAt = 0);
    QVector<QVariantMap> downloads() const;
    void markUnfinishedDownloadsPaused();
    void clearDownloads();
    bool removeDownloadRecord(const QString &targetPath);

    // Site favicons (M5 persistence): host -> PNG data URI.
    void setFavicon(const QString &host, const QString &dataUri);
    QHash<QString, QString> favicons(int limit = 500) const;
    void clearFavicons();

private:
    bool exec(const QString &sql);
    QString m_connectionName;
    bool m_open = false;
};
