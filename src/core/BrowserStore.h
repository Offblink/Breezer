#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <optional>

struct BookmarkFolder {
    int id = 0;
    QString name;
    int position = 0;
};

struct Bookmark {
    int id = 0;
    QString title;
    QString url;
    int folderId = 0; // 0 = root (shown directly on the bookmarks bar)
    int position = 0;
    qint64 createdAt = 0;
};

// SQLite store (%APPDATA%/TenderBrowser/browser.db, WAL): bookmarks tree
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
    QList<Bookmark> bookmarks() const;
    QList<Bookmark> bookmarksInFolder(int folderId) const;
    std::optional<Bookmark> bookmarkForUrl(const QString &url) const;
    int addFolder(const QString &name);
    int upsertBookmark(const QString &title, const QString &url, int folderId);
    bool updateBookmark(int id, const QString &title, const QString &url, int folderId);
    bool removeBookmark(int id);

    qreal zoomForHost(const QString &host) const;
    void setZoomForHost(const QString &host, qreal factor);

    // Site permissions: decision 0 = none, 1 = allow, 2 = deny.
    int permissionDecision(const QString &origin, int kind) const;
    void setPermissionDecision(const QString &origin, int kind, int decision);

private:
    bool exec(const QString &sql);
    QString m_connectionName;
    bool m_open = false;
};
