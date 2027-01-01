#include "core/BrowserStore.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QUuid>

BrowserStore::BrowserStore(QObject *parent)
    : QObject(parent)
    , m_connectionName(QStringLiteral("breezer_store_") + QUuid::createUuid().toString(QUuid::Id128))
{
}

BrowserStore::~BrowserStore()
{
    close();
}

bool BrowserStore::open(const QString &dbPath, QString *error)
{
    close();
    if (!QDir().mkpath(QFileInfo(dbPath).absolutePath())) {
        if (error)
            *error = QStringLiteral("cannot create directory for %1").arg(dbPath);
        return false;
    }
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(dbPath);
    if (!db.open()) {
        if (error)
            *error = db.lastError().text();
        QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral("PRAGMA busy_timeout=3000"));

    const QStringList schema = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS bookmark_folders("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "name TEXT NOT NULL,"
                       "position INTEGER NOT NULL DEFAULT 0,"
                       "parent_id INTEGER NOT NULL DEFAULT 0,"
                       "created_at INTEGER NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS bookmarks("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "title TEXT NOT NULL DEFAULT '',"
                       "url TEXT NOT NULL UNIQUE,"
                       "folder_id INTEGER NOT NULL DEFAULT 0,"
                       "position INTEGER NOT NULL DEFAULT 0,"
                       "created_at INTEGER NOT NULL)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_bookmarks_folder ON bookmarks(folder_id, position)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS zoom("
                       "host TEXT PRIMARY KEY,"
                       "factor REAL NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS permissions("
                       "origin TEXT NOT NULL,"
                       "kind INTEGER NOT NULL,"
                       "decision INTEGER NOT NULL,"
                       "PRIMARY KEY(origin, kind))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS downloads("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "url TEXT NOT NULL,"
                       "target_path TEXT NOT NULL,"
                       "total INTEGER NOT NULL DEFAULT 0,"
                       "received INTEGER NOT NULL DEFAULT 0,"
                       "state TEXT NOT NULL,"
                       "engine TEXT NOT NULL,"
                       "error TEXT NOT NULL DEFAULT '',"
                       "created_at INTEGER NOT NULL,"
                       "finished_at INTEGER NOT NULL DEFAULT 0)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_downloads_target ON downloads(target_path)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS history("
                       "url TEXT PRIMARY KEY,"
                       "title TEXT NOT NULL DEFAULT '',"
                       "visit_count INTEGER NOT NULL DEFAULT 1,"
                       "first_visit INTEGER NOT NULL,"
                       "last_visit INTEGER NOT NULL)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_history_last ON history(last_visit DESC)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS search_history("
                       "term TEXT PRIMARY KEY,"
                       "last_used INTEGER NOT NULL,"
                       "use_count INTEGER NOT NULL DEFAULT 1)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS favicons("
                       "host TEXT PRIMARY KEY,"
                       "data TEXT NOT NULL,"
                       "updated_at INTEGER NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS passwords("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "host TEXT NOT NULL,"
                       "username TEXT NOT NULL DEFAULT '',"
                       "password_enc TEXT NOT NULL,"
                       "note TEXT NOT NULL DEFAULT '',"
                       "created_at INTEGER NOT NULL,"
                       "updated_at INTEGER NOT NULL,"
                       "UNIQUE(host, username))")
    };
    for (const QString &sql : schema) {
        if (!q.exec(sql)) {
            if (error)
                *error = q.lastError().text();
            close();
            return false;
        }
    }
    // M5 migration: pre-M5 permissions tables lack updated_at.
    {
        bool hasUpdatedAt = false;
        QSqlQuery info(db);
        if (info.exec(QStringLiteral("PRAGMA table_info(permissions)"))) {
            while (info.next()) {
                if (info.value(1).toString() == QLatin1String("updated_at"))
                    hasUpdatedAt = true;
            }
        }
        if (!hasUpdatedAt)
            q.exec(QStringLiteral("ALTER TABLE permissions ADD COLUMN updated_at INTEGER NOT NULL DEFAULT 0"));
    }
    // Nested folders migration: pre-tree bookmark_folders lack parent_id.
    {
        bool hasParentId = false;
        QSqlQuery info(db);
        if (info.exec(QStringLiteral("PRAGMA table_info(bookmark_folders)"))) {
            while (info.next()) {
                if (info.value(1).toString() == QLatin1String("parent_id"))
                    hasParentId = true;
            }
        }
        if (!hasParentId)
            q.exec(QStringLiteral("ALTER TABLE bookmark_folders ADD COLUMN parent_id INTEGER NOT NULL DEFAULT 0"));
    }
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_bookmark_folders_parent "
                          "ON bookmark_folders(parent_id, position)"));
    m_open = true;
    return true;
}

void BrowserStore::close()
{
    if (QSqlDatabase::contains(m_connectionName)) {
        {
            QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
            if (db.isOpen())
                db.close();
        }
        QSqlDatabase::removeDatabase(m_connectionName);
    }
    m_open = false;
}

bool BrowserStore::isOpen() const
{
    return m_open;
}

bool BrowserStore::exec(const QString &sql)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    return db.isOpen() && QSqlQuery(db).exec(sql);
}

QList<BookmarkFolder> BrowserStore::folders() const
{
    QList<BookmarkFolder> result;
    if (!m_open)
        return result;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT id, name, position, parent_id FROM bookmark_folders "
                               "ORDER BY parent_id, position, id")))
        return result;
    while (q.next()) {
        BookmarkFolder f;
        f.id = q.value(0).toInt();
        f.name = q.value(1).toString();
        f.position = q.value(2).toInt();
        f.parentId = q.value(3).toInt();
        result.append(f);
    }
    return result;
}

QList<BookmarkFolder> BrowserStore::childFolders(int parentId) const
{
    QList<BookmarkFolder> result;
    if (!m_open)
        return result;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT id, name, position, parent_id FROM bookmark_folders "
                             "WHERE parent_id = ? ORDER BY position, id"));
    q.addBindValue(parentId);
    if (!q.exec())
        return result;
    while (q.next()) {
        BookmarkFolder f;
        f.id = q.value(0).toInt();
        f.name = q.value(1).toString();
        f.position = q.value(2).toInt();
        f.parentId = q.value(3).toInt();
        result.append(f);
    }
    return result;
}

QList<Bookmark> BrowserStore::bookmarks() const
{
    QList<Bookmark> result;
    if (!m_open)
        return result;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT id, title, url, folder_id, position, created_at "
                               "FROM bookmarks ORDER BY folder_id, position, id")))
        return result;
    while (q.next()) {
        Bookmark b;
        b.id = q.value(0).toInt();
        b.title = q.value(1).toString();
        b.url = q.value(2).toString();
        b.folderId = q.value(3).toInt();
        b.position = q.value(4).toInt();
        b.createdAt = q.value(5).toLongLong();
        result.append(b);
    }
    return result;
}

QList<Bookmark> BrowserStore::bookmarksInFolder(int folderId) const
{
    QList<Bookmark> result;
    if (!m_open)
        return result;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT id, title, url, folder_id, position, created_at "
                             "FROM bookmarks WHERE folder_id = ? ORDER BY position, id"));
    q.addBindValue(folderId);
    if (!q.exec())
        return result;
    while (q.next()) {
        Bookmark b;
        b.id = q.value(0).toInt();
        b.title = q.value(1).toString();
        b.url = q.value(2).toString();
        b.folderId = q.value(3).toInt();
        b.position = q.value(4).toInt();
        b.createdAt = q.value(5).toLongLong();
        result.append(b);
    }
    return result;
}

std::optional<Bookmark> BrowserStore::bookmarkForUrl(const QString &url) const
{
    if (!m_open)
        return std::nullopt;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT id, title, url, folder_id, position, created_at "
                             "FROM bookmarks WHERE url = ?"));
    q.addBindValue(url);
    if (!q.exec() || !q.next())
        return std::nullopt;
    Bookmark b;
    b.id = q.value(0).toInt();
    b.title = q.value(1).toString();
    b.url = q.value(2).toString();
    b.folderId = q.value(3).toInt();
    b.position = q.value(4).toInt();
    b.createdAt = q.value(5).toLongLong();
    return b;
}

int BrowserStore::addFolder(const QString &name, int parentId)
{
    if (!m_open)
        return 0;
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return 0;
    if (parentId < 0)
        parentId = 0;
    if (parentId > 0) {
        // Parent must exist and the new node must stay within the depth limit.
        bool parentExists = false;
        for (const BookmarkFolder &f : folders()) {
            if (f.id == parentId)
                parentExists = true;
        }
        if (!parentExists || folderDepth(parentId) >= 5)
            return 0;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery maxQ(db);
    int nextPos = 0;
    maxQ.prepare(QStringLiteral("SELECT COALESCE(MAX(position), -1) + 1 FROM bookmark_folders "
                                "WHERE parent_id = ?"));
    maxQ.addBindValue(parentId);
    if (maxQ.exec() && maxQ.next())
        nextPos = maxQ.value(0).toInt();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO bookmark_folders(name, position, parent_id, created_at) "
                             "VALUES(?,?,?,?)"));
    q.addBindValue(trimmed);
    q.addBindValue(nextPos);
    q.addBindValue(parentId);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toInt();
}

bool BrowserStore::renameFolder(int id, const QString &name)
{
    if (!m_open || id <= 0)
        return false;
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE bookmark_folders SET name = ? WHERE id = ?"));
    q.addBindValue(trimmed);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() > 0;
}

bool BrowserStore::moveFolder(int id, int newParentId)
{
    if (!m_open || id <= 0 || newParentId < 0 || newParentId == id)
        return false;
    const QList<BookmarkFolder> all = folders();
    bool idExists = false;
    bool parentExists = newParentId == 0;
    for (const BookmarkFolder &f : all) {
        if (f.id == id)
            idExists = true;
        if (f.id == newParentId)
            parentExists = true;
    }
    if (!idExists || !parentExists)
        return false;
    if (newParentId > 0 && folderInSubtree(newParentId, id))
        return false; // would create a cycle
    // Depth check: depth(newParent) + 1 + height(subtree of id) must stay <= 5.
    QHash<int, int> parentOf;
    for (const BookmarkFolder &f : all)
        parentOf.insert(f.id, f.parentId);
    const auto depthOf = [&parentOf](int node) {
        int d = 0;
        int cur = node;
        for (int guard = 0; guard < 32 && cur > 0; ++guard) {
            cur = parentOf.value(cur, 0);
            if (cur > 0)
                ++d;
        }
        return d;
    };
    const auto heightOf = [&all](int root) {
        int maxDepth = 0;
        QList<QPair<int, int>> queue;
        queue.append({root, 0});
        while (!queue.isEmpty()) {
            const auto item = queue.takeFirst();
            if (item.second > maxDepth)
                maxDepth = item.second;
            for (const BookmarkFolder &f : all) {
                if (f.parentId == item.first && item.second < 32)
                    queue.append({f.id, item.second + 1});
            }
        }
        return maxDepth;
    };
    const int subtreeHeight = heightOf(id);
    const int newDepth = newParentId > 0 ? depthOf(newParentId) + 1 : 0;
    if (newDepth + subtreeHeight > 5)
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery maxQ(db);
    int nextPos = 0;
    maxQ.prepare(QStringLiteral("SELECT COALESCE(MAX(position), -1) + 1 FROM bookmark_folders "
                                "WHERE parent_id = ? AND id <> ?"));
    maxQ.addBindValue(newParentId);
    maxQ.addBindValue(id);
    if (maxQ.exec() && maxQ.next())
        nextPos = maxQ.value(0).toInt();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE bookmark_folders SET parent_id = ?, position = ? WHERE id = ?"));
    q.addBindValue(newParentId);
    q.addBindValue(nextPos);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() > 0;
}

bool BrowserStore::folderInSubtree(int folderId, int ancestorId) const
{
    if (folderId <= 0 || ancestorId <= 0)
        return false;
    const QList<BookmarkFolder> all = folders();
    QHash<int, int> parents;
    for (const BookmarkFolder &f : all)
        parents.insert(f.id, f.parentId);
    int cur = folderId;
    for (int guard = 0; guard < 32 && cur > 0; ++guard) {
        if (cur == ancestorId)
            return true;
        const int next = parents.value(cur, 0);
        if (next == cur)
            break;
        cur = next;
    }
    return false;
}

int BrowserStore::folderDepth(int id) const
{
    if (id <= 0)
        return 0;
    const QList<BookmarkFolder> all = folders();
    QHash<int, int> parents;
    for (const BookmarkFolder &f : all)
        parents.insert(f.id, f.parentId);
    int depth = 0;
    int cur = id;
    for (int guard = 0; guard < 32 && cur > 0; ++guard) {
        if (!parents.contains(cur))
            break;
        cur = parents.value(cur);
        if (cur > 0)
            ++depth;
    }
    return depth;
}

QString BrowserStore::folderPath(int id, const QString &separator) const
{
    if (id <= 0)
        return QString();
    const QList<BookmarkFolder> all = folders();
    QHash<int, BookmarkFolder> byId;
    for (const BookmarkFolder &f : all)
        byId.insert(f.id, f);
    QStringList parts;
    int cur = id;
    for (int guard = 0; guard < 32 && cur > 0; ++guard) {
        if (!byId.contains(cur))
            break;
        const BookmarkFolder f = byId.value(cur);
        parts.prepend(f.name);
        cur = f.parentId;
    }
    return parts.join(separator);
}

bool BrowserStore::removeFolder(int id)
{
    if (!m_open || id <= 0)
        return false;
    // Collect the subtree (guarded against corrupt cycles).
    QList<int> ids{id};
    for (int i = 0; i < ids.size() && i < 128; ++i) {
        for (const BookmarkFolder &f : childFolders(ids.at(i))) {
            if (!ids.contains(f.id))
                ids.append(f.id);
        }
    }
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    bool ok = db.transaction();
    for (int folderId : ids) {
        QSqlQuery qb(db);
        qb.prepare(QStringLiteral("DELETE FROM bookmarks WHERE folder_id = ?"));
        qb.addBindValue(folderId);
        ok = qb.exec() && ok;
        QSqlQuery qf(db);
        qf.prepare(QStringLiteral("DELETE FROM bookmark_folders WHERE id = ?"));
        qf.addBindValue(folderId);
        ok = qf.exec() && ok;
    }
    if (!db.commit())
        ok = false;
    return ok;
}

int BrowserStore::upsertBookmark(const QString &title, const QString &url, int folderId)
{
    if (!m_open || url.isEmpty())
        return 0;
    if (const auto existing = bookmarkForUrl(url)) {
        updateBookmark(existing->id, title.isEmpty() ? existing->title : title, url, folderId);
        return existing->id;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery maxQ(db);
    int nextPos = 0;
    maxQ.prepare(QStringLiteral("SELECT COALESCE(MAX(position), -1) + 1 FROM bookmarks WHERE folder_id = ?"));
    maxQ.addBindValue(folderId);
    if (maxQ.exec() && maxQ.next())
        nextPos = maxQ.value(0).toInt();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO bookmarks(title, url, folder_id, position, created_at) "
                             "VALUES(?,?,?,?,?)"));
    q.addBindValue(title.isEmpty() ? url : title);
    q.addBindValue(url);
    q.addBindValue(folderId);
    q.addBindValue(nextPos);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toInt();
}

bool BrowserStore::updateBookmark(int id, const QString &title, const QString &url, int folderId)
{
    if (!m_open || id <= 0 || url.isEmpty())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE bookmarks SET title = ?, url = ?, folder_id = ? WHERE id = ?"));
    q.addBindValue(title.isEmpty() ? url : title);
    q.addBindValue(url);
    q.addBindValue(folderId);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() > 0;
}

bool BrowserStore::removeBookmark(int id)
{
    if (!m_open || id <= 0)
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM bookmarks WHERE id = ?"));
    q.addBindValue(id);
    return q.exec();
}

qreal BrowserStore::zoomForHost(const QString &host) const
{
    if (!m_open || host.isEmpty())
        return 1.0;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT factor FROM zoom WHERE host = ?"));
    q.addBindValue(host.toLower());
    if (q.exec() && q.next()) {
        const qreal f = q.value(0).toDouble();
        if (f >= 0.25 && f <= 5.0)
            return f;
    }
    return 1.0;
}

void BrowserStore::setZoomForHost(const QString &host, qreal factor)
{
    if (!m_open || host.isEmpty())
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (qFuzzyCompare(factor, 1.0)) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM zoom WHERE host = ?"));
        q.addBindValue(host.toLower());
        q.exec();
        return;
    }
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO zoom(host, factor) VALUES(?, ?) "
                             "ON CONFLICT(host) DO UPDATE SET factor = excluded.factor"));
    q.addBindValue(host.toLower());
    q.addBindValue(factor);
    q.exec();
}

int BrowserStore::permissionDecision(const QString &origin, int kind) const
{
    if (!m_open || origin.isEmpty())
        return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT decision FROM permissions WHERE origin = ? AND kind = ?"));
    q.addBindValue(origin.toLower());
    q.addBindValue(kind);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return 0;
}

void BrowserStore::setPermissionDecision(const QString &origin, int kind, int decision)
{
    if (!m_open || origin.isEmpty())
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (decision <= 0) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM permissions WHERE origin = ? AND kind = ?"));
        q.addBindValue(origin.toLower());
        q.addBindValue(kind);
        q.exec();
        return;
    }
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO permissions(origin, kind, decision, updated_at) VALUES(?,?,?,?) "
                             "ON CONFLICT(origin, kind) DO UPDATE SET decision = excluded.decision, "
                             "updated_at = excluded.updated_at"));
    q.addBindValue(origin.toLower());
    q.addBindValue(kind);
    q.addBindValue(decision);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.exec();
}

QList<PermissionEntry> BrowserStore::permissions() const
{
    QList<PermissionEntry> out;
    if (!m_open)
        return out;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT origin, kind, decision, updated_at FROM permissions "
                               "ORDER BY updated_at DESC, origin, kind")))
        return out;
    while (q.next()) {
        PermissionEntry p;
        p.origin = q.value(0).toString();
        p.kind = q.value(1).toInt();
        p.decision = q.value(2).toInt();
        p.updatedAt = q.value(3).toLongLong();
        out.append(p);
    }
    return out;
}

bool BrowserStore::removePermission(const QString &origin, int kind)
{
    if (!m_open || origin.isEmpty())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM permissions WHERE origin = ? AND kind = ?"));
    q.addBindValue(origin.toLower());
    q.addBindValue(kind);
    return q.exec();
}

void BrowserStore::addHistoryVisit(const QString &url, const QString &title)
{
    if (!m_open || url.isEmpty())
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // Must be a non-null empty string: a NULL bound value would violate
    // history.title NOT NULL on the excluded row.
    const QString safeTitle = title.isNull() ? QStringLiteral("") : title.trimmed();
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT INTO history(url, title, visit_count, first_visit, last_visit) VALUES(?,?,1,?,?) "
        "ON CONFLICT(url) DO UPDATE SET "
        "title = CASE WHEN excluded.title <> '' THEN excluded.title ELSE history.title END, "
        "visit_count = history.visit_count + 1, last_visit = excluded.last_visit"));
    q.addBindValue(url);
    q.addBindValue(safeTitle);
    q.addBindValue(now);
    q.addBindValue(now);
    q.exec();
}

QList<HistoryEntry> BrowserStore::history(int limit) const
{
    QList<HistoryEntry> out;
    if (!m_open)
        return out;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT url, title, visit_count, first_visit, last_visit "
                             "FROM history ORDER BY last_visit DESC LIMIT ?"));
    q.addBindValue(qMax(1, limit));
    if (!q.exec())
        return out;
    while (q.next()) {
        HistoryEntry h;
        h.url = q.value(0).toString();
        h.title = q.value(1).toString();
        h.visitCount = q.value(2).toInt();
        h.firstVisit = q.value(3).toLongLong();
        h.lastVisit = q.value(4).toLongLong();
        out.append(h);
    }
    return out;
}

bool BrowserStore::removeHistory(const QString &url)
{
    if (!m_open || url.isEmpty())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM history WHERE url = ?"));
    q.addBindValue(url);
    return q.exec() && q.numRowsAffected() > 0;
}

void BrowserStore::clearHistory()
{
    if (!m_open)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.exec(QStringLiteral("DELETE FROM history"));
}

int BrowserStore::historyCount() const
{
    if (!m_open)
        return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM history")) && q.next())
        return q.value(0).toInt();
    return 0;
}

void BrowserStore::trimHistory(int maxItems)
{
    if (!m_open || maxItems <= 0)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "DELETE FROM history WHERE url NOT IN "
        "(SELECT url FROM history ORDER BY last_visit DESC LIMIT ?)"));
    q.addBindValue(maxItems);
    q.exec();
}

QList<SearchTerm> BrowserStore::searchHistory(int limit) const
{
    QList<SearchTerm> out;
    if (!m_open)
        return out;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT term, use_count, last_used FROM search_history "
                             "ORDER BY last_used DESC LIMIT ?"));
    q.addBindValue(qMax(1, limit));
    if (!q.exec())
        return out;
    while (q.next()) {
        SearchTerm t;
        t.term = q.value(0).toString();
        t.useCount = q.value(1).toInt();
        t.lastUsed = q.value(2).toLongLong();
        out.append(t);
    }
    return out;
}

void BrowserStore::addSearchTerm(const QString &term)
{
    if (!m_open)
        return;
    const QString trimmed = term.trimmed();
    if (trimmed.isEmpty())
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 existingId = -1;
    int existingCount = 0;
    {
        QSqlQuery find(db);
        find.prepare(QStringLiteral("SELECT rowid, use_count FROM search_history "
                                    "WHERE lower(term) = lower(?) LIMIT 1"));
        find.addBindValue(trimmed);
        if (find.exec() && find.next()) {
            existingId = find.value(0).toLongLong();
            existingCount = find.value(1).toInt();
        }
    }
    if (existingId >= 0) {
        QSqlQuery up(db);
        up.prepare(QStringLiteral("UPDATE search_history SET term = ?, last_used = ?, "
                                  "use_count = ? WHERE rowid = ?"));
        up.addBindValue(trimmed);
        up.addBindValue(now);
        up.addBindValue(existingCount + 1);
        up.addBindValue(existingId);
        up.exec();
    } else {
        QSqlQuery ins(db);
        ins.prepare(QStringLiteral("INSERT INTO search_history(term, last_used, use_count) "
                                   "VALUES(?,?,1)"));
        ins.addBindValue(trimmed);
        ins.addBindValue(now);
        ins.exec();
    }
    QSqlQuery trim(db);
    trim.prepare(QStringLiteral(
        "DELETE FROM search_history WHERE term NOT IN "
        "(SELECT term FROM search_history ORDER BY last_used DESC LIMIT 300)"));
    trim.exec();
}

bool BrowserStore::removeSearchTerm(const QString &term)
{
    if (!m_open)
        return false;
    const QString trimmed = term.trimmed();
    if (trimmed.isEmpty())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM search_history WHERE lower(term) = lower(?)"));
    q.addBindValue(trimmed);
    if (!q.exec())
        return false;
    return q.numRowsAffected() > 0;
}

void BrowserStore::clearSearchHistory()
{
    if (!m_open)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.exec(QStringLiteral("DELETE FROM search_history"));
}

qint64 BrowserStore::recordDownload(const QString &url, const QString &targetPath, qint64 total,
                                    qint64 received, const QString &state, const QString &engine,
                                    const QString &error, qint64 finishedAt)
{
    if (!m_open || targetPath.isEmpty())
        return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return 0;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString safeError = error.isNull() ? QStringLiteral("") : error;
    QSqlQuery find(db);
    find.prepare(QStringLiteral("SELECT id FROM downloads WHERE target_path = ? "
                                "ORDER BY id DESC LIMIT 1"));
    find.addBindValue(targetPath);
    if (find.exec() && find.next()) {
        const qint64 id = find.value(0).toLongLong();
        QSqlQuery up(db);
        up.prepare(QStringLiteral("UPDATE downloads SET url = ?, total = ?, received = ?, "
                                  "state = ?, engine = ?, error = ?, finished_at = ? WHERE id = ?"));
        up.addBindValue(url);
        up.addBindValue(total);
        up.addBindValue(received);
        up.addBindValue(state);
        up.addBindValue(engine);
        up.addBindValue(safeError);
        up.addBindValue(finishedAt);
        up.addBindValue(id);
        up.exec();
        return id;
    }
    QSqlQuery ins(db);
    ins.prepare(QStringLiteral("INSERT INTO downloads(url, target_path, total, received, state, "
                               "engine, error, created_at, finished_at) VALUES(?,?,?,?,?,?,?,?,?)"));
    ins.addBindValue(url);
    ins.addBindValue(targetPath);
    ins.addBindValue(total);
    ins.addBindValue(received);
    ins.addBindValue(state);
    ins.addBindValue(engine);
    ins.addBindValue(safeError);
    ins.addBindValue(now);
    ins.addBindValue(finishedAt);
    if (!ins.exec())
        return 0;
    return ins.lastInsertId().toLongLong();
}

QVector<QVariantMap> BrowserStore::downloads() const
{
    QVector<QVariantMap> out;
    if (!m_open)
        return out;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT id, url, target_path, total, received, state, engine, "
                               "error, created_at, finished_at FROM downloads "
                               "ORDER BY id DESC LIMIT 200")))
        return out;
    while (q.next()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), q.value(0).toLongLong());
        m.insert(QStringLiteral("url"), q.value(1).toString());
        const QString target = q.value(2).toString();
        m.insert(QStringLiteral("targetPath"), target);
        m.insert(QStringLiteral("path"), target);
        m.insert(QStringLiteral("total"), q.value(3).toLongLong());
        m.insert(QStringLiteral("received"), q.value(4).toLongLong());
        m.insert(QStringLiteral("state"), q.value(5).toString());
        m.insert(QStringLiteral("engine"), q.value(6).toString());
        m.insert(QStringLiteral("error"), q.value(7).toString());
        m.insert(QStringLiteral("createdAt"), q.value(8).toLongLong());
        m.insert(QStringLiteral("finishedAt"), q.value(9).toLongLong());
        out.append(m);
    }
    return out;
}

void BrowserStore::markUnfinishedDownloadsPaused()
{
    if (!m_open)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.exec(QStringLiteral("UPDATE downloads SET state = 'paused' "
                          "WHERE state IN ('active', 'probing', 'queued')"));
}

void BrowserStore::clearDownloads()
{
    if (!m_open)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.exec(QStringLiteral("DELETE FROM downloads WHERE state IN ('done', 'failed', 'canceled')"));
}

bool BrowserStore::removeDownloadRecord(const QString &targetPath)
{
    if (!m_open || targetPath.isEmpty())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM downloads WHERE target_path = ?"));
    q.addBindValue(targetPath);
    return q.exec();
}

void BrowserStore::setFavicon(const QString &host, const QString &dataUri)
{
    if (!m_open || host.isEmpty())
        return;
    // Keep the store bounded; real favicons are a few KiB. Oversized data URIs
    // are ignored rather than bloating browser.db.
    if (dataUri.size() > 64 * 1024)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO favicons(host, data, updated_at) VALUES(?,?,?) "
                             "ON CONFLICT(host) DO UPDATE SET data=excluded.data, "
                             "updated_at=excluded.updated_at"));
    q.addBindValue(host.toLower());
    q.addBindValue(dataUri);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    q.exec();
}

QHash<QString, QString> BrowserStore::favicons(int limit) const
{
    QHash<QString, QString> out;
    if (!m_open)
        return out;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT host, data FROM favicons ORDER BY updated_at DESC LIMIT ?"));
    q.addBindValue(qMax(1, limit));
    if (!q.exec())
        return out;
    while (q.next())
        out.insert(q.value(0).toString(), q.value(1).toString());
    return out;
}

void BrowserStore::clearFavicons()
{
    if (!m_open)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery(db).exec(QStringLiteral("DELETE FROM favicons"));
}

// ---------------------------------------------------------------------------
// Password manager (DPAPI ciphertext only; callers encrypt/decrypt)
// ---------------------------------------------------------------------------

QList<PasswordEntry> BrowserStore::passwords() const
{
    QList<PasswordEntry> out;
    if (!m_open)
        return out;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT id, host, username, password_enc, note, updated_at "
                               "FROM passwords ORDER BY host, username")))
        return out;
    while (q.next()) {
        PasswordEntry e;
        e.id = q.value(0).toInt();
        e.host = q.value(1).toString();
        e.username = q.value(2).toString();
        e.encryptedPassword = q.value(3).toString();
        e.note = q.value(4).toString();
        e.updatedAt = q.value(5).toLongLong();
        out.append(e);
    }
    return out;
}

QList<PasswordEntry> BrowserStore::passwordsForHost(const QString &host) const
{
    QList<PasswordEntry> out;
    if (!m_open || host.isEmpty())
        return out;
    const QString h = host.toLower();
    for (const PasswordEntry &e : passwords()) {
        if (e.host == h || (e.host.startsWith(QLatin1Char('.')) && h.endsWith(e.host))
            || h.endsWith(QLatin1Char('.') + e.host))
            out.append(e);
    }
    return out;
}

int BrowserStore::upsertPassword(const QString &host, const QString &username,
                                 const QString &encryptedPassword, const QString &note)
{
    if (!m_open || host.isEmpty() || encryptedPassword.isEmpty())
        return 0;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString safeUser = username.isNull() ? QStringLiteral("") : username;
    const QString safeNote = note.isNull() ? QStringLiteral("") : note;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT INTO passwords(host, username, password_enc, note, created_at, updated_at) "
        "VALUES(?,?,?,?,?,?) "
        "ON CONFLICT(host, username) DO UPDATE SET password_enc = excluded.password_enc, "
        "note = excluded.note, updated_at = excluded.updated_at"));
    q.addBindValue(host.toLower());
    q.addBindValue(safeUser);
    q.addBindValue(encryptedPassword);
    q.addBindValue(safeNote);
    q.addBindValue(now);
    q.addBindValue(now);
    if (!q.exec())
        return 0;
    if (q.numRowsAffected() > 0 && q.lastInsertId().isValid())
        return q.lastInsertId().toInt();
    QSqlQuery find(db);
    find.prepare(QStringLiteral("SELECT id FROM passwords WHERE host = ? AND username = ?"));
    find.addBindValue(host.toLower());
    find.addBindValue(safeUser);
    if (find.exec() && find.next())
        return find.value(0).toInt();
    return 0;
}

bool BrowserStore::removePassword(int id)
{
    if (!m_open || id <= 0)
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM passwords WHERE id = ?"));
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() > 0;
}

void BrowserStore::clearPasswords()
{
    if (!m_open)
        return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery(db).exec(QStringLiteral("DELETE FROM passwords"));
}
