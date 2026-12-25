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
    , m_connectionName(QStringLiteral("tenderbrowser_store_") + QUuid::createUuid().toString(QUuid::Id128))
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
        QStringLiteral("CREATE TABLE IF NOT EXISTS favicons("
                       "host TEXT PRIMARY KEY,"
                       "data TEXT NOT NULL,"
                       "updated_at INTEGER NOT NULL)")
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
    if (!q.exec(QStringLiteral("SELECT id, name, position FROM bookmark_folders "
                               "ORDER BY position, id")))
        return result;
    while (q.next()) {
        BookmarkFolder f;
        f.id = q.value(0).toInt();
        f.name = q.value(1).toString();
        f.position = q.value(2).toInt();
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

int BrowserStore::addFolder(const QString &name)
{
    if (!m_open)
        return 0;
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery maxQ(db);
    int nextPos = 0;
    if (maxQ.exec(QStringLiteral("SELECT COALESCE(MAX(position), -1) + 1 FROM bookmark_folders"))
        && maxQ.next())
        nextPos = maxQ.value(0).toInt();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO bookmark_folders(name, position, created_at) VALUES(?,?,?)"));
    q.addBindValue(trimmed);
    q.addBindValue(nextPos);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toInt();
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
