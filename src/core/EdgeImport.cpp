#include "core/EdgeImport.h"

#include "core/Crypto.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QUrl>
#include <QVariant>

namespace tb {

namespace {

QString hostFromUrl(const QString &url)
{
    const QUrl u(url.trimmed());
    QString host = u.host().toLower();
    if (host.isEmpty()) {
        // Edge CSV sometimes stores "https://user:pass@host/" or bare host.
        QString s = url.trimmed();
        if (s.contains(QStringLiteral("://")))
            s = s.mid(s.indexOf(QStringLiteral("://")) + 3);
        const int slash = s.indexOf(QLatin1Char('/'));
        if (slash >= 0)
            s = s.left(slash);
        host = s.toLower();
    }
    if (host.startsWith(QLatin1String("www.")))
        host = host.mid(4);
    return host;
}

QStringList edgeProfileDirs(const QString &edgeUserDataDir)
{
    QStringList out;
    const QDir base(edgeUserDataDir);
    if (!base.exists())
        return out;
    const QStringList entries = base.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &name : entries) {
        if (name == QLatin1String("Default") || name.startsWith(QLatin1String("Profile ")))
            out.append(base.filePath(name));
    }
    return out;
}

// Opens a private copy of a Chromium SQLite DB (Edge keeps the original open
// with exclusive sharing). Returns the connection name (empty on failure).
QString openDbCopy(const QString &sourcePath, const QDir &tempDir, QString *error)
{
    if (!QFileInfo::exists(sourcePath)) {
        if (error)
            *error = QStringLiteral("数据库不存在：%1").arg(sourcePath);
        return QString();
    }
    const QString copyPath = tempDir.filePath(
        QStringLiteral("edge-") + QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".db"));
    if (!QFile::copy(sourcePath, copyPath)) {
        if (error)
            *error = QStringLiteral("无法复制 Edge 数据库（Edge 可能正在运行并占用文件）：%1")
                         .arg(QFileInfo(sourcePath).fileName());
        return QString();
    }
    const QString conn = QStringLiteral("breezer_edge_") + QUuid::createUuid().toString(QUuid::Id128);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
    db.setDatabaseName(copyPath);
    if (!db.open()) {
        if (error)
            *error = db.lastError().text();
        QSqlDatabase::removeDatabase(conn);
        QFile::remove(copyPath);
        return QString();
    }
    return conn;
}

void closeDbCopy(const QString &conn, const QDir &tempDir)
{
    if (conn.isEmpty())
        return;
    QString path;
    {
        QSqlDatabase db = QSqlDatabase::database(conn, false);
        path = db.databaseName();
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(conn);
    if (!path.isEmpty())
        QFile::remove(path);
    Q_UNUSED(tempDir);
}

QByteArray cellBytes(const QVariant &v)
{
    if (v.isNull() || !v.isValid())
        return QByteArray();
    if (v.typeId() == QMetaType::QByteArray)
        return v.toByteArray();
    return v.toString().toLatin1();
}

QStringList parseCsvRows(const QByteArray &content, QList<QStringList> *rows)
{
    const QString text = QString::fromUtf8(content);
    QStringList fields;
    QString field;
    bool inQuotes = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (inQuotes) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('"')) {
                    field += QLatin1Char('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                field += c;
            }
        } else if (c == QLatin1Char('"')) {
            inQuotes = true;
        } else if (c == QLatin1Char(',')) {
            fields.append(field);
            field.clear();
        } else if (c == QLatin1Char('\n') || c == QLatin1Char('\r')) {
            if (c == QLatin1Char('\r') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n'))
                ++i;
            fields.append(field);
            field.clear();
            if (!(fields.size() == 1 && fields.first().isEmpty()))
                rows->append(fields);
            fields.clear();
        } else {
            field += c;
        }
    }
    if (!field.isEmpty() || !fields.isEmpty()) {
        fields.append(field);
        rows->append(fields);
    }
    QStringList headers;
    if (!rows->isEmpty()) {
        headers = rows->first();
        for (QString &h : headers)
            h = h.trimmed().toLower();
    }
    return headers;
}

} // namespace

QList<ImportedCredential> readEdgePasswords(const QString &edgeUserDataDir, int *skippedV20,
                                            int *failed, QString *error)
{
    QList<ImportedCredential> out;
    if (skippedV20)
        *skippedV20 = 0;
    if (failed)
        *failed = 0;
    QString keyError;
    const QByteArray key = chromiumLocalStateKey(edgeUserDataDir, &keyError);
    if (key.isEmpty()) {
        if (error)
            *error = keyError;
        return out;
    }
    const QDir tempDir(QDir::tempPath());
    const QStringList profiles = edgeProfileDirs(edgeUserDataDir);
    if (profiles.isEmpty()) {
        if (error)
            *error = QStringLiteral("未找到 Edge 用户配置目录");
        return out;
    }
    for (const QString &profile : profiles) {
        QString dbErr;
        const QString conn = openDbCopy(QDir(profile).filePath(QStringLiteral("Login Data")),
                                        tempDir, &dbErr);
        if (conn.isEmpty()) {
            if (error && error->isEmpty())
                *error = dbErr;
            continue;
        }
        {
            QSqlDatabase db = QSqlDatabase::database(conn, false);
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT origin_url, username_value, password_value "
                                      "FROM logins WHERE blacklisted_by_user = 0"))) {
                while (q.next()) {
                    const QString origin = q.value(0).toString();
                    const QString username = q.value(1).toString();
                    const QByteArray blob = cellBytes(q.value(2));
                    if (blob.isEmpty())
                        continue;
                    if (blob.startsWith("v20")) {
                        if (skippedV20)
                            ++(*skippedV20);
                        continue;
                    }
                    QString decErr;
                    const auto plain = decryptChromiumV10(blob, key, &decErr);
                    if (!plain) {
                        if (failed)
                            ++(*failed);
                        continue;
                    }
                    const QString host = hostFromUrl(origin);
                    if (host.isEmpty())
                        continue;
                    ImportedCredential c;
                    c.host = host;
                    c.username = username;
                    c.password = QString::fromUtf8(*plain);
                    c.originUrl = origin;
                    out.append(c);
                }
            } else if (error) {
                *error = q.lastError().text();
            }
        }
        closeDbCopy(conn, tempDir);
    }
    return out;
}

QList<ImportedCookie> readEdgeCookies(const QString &edgeUserDataDir, int *skippedV20,
                                      QString *error)
{
    QList<ImportedCookie> out;
    if (skippedV20)
        *skippedV20 = 0;
    QString keyError;
    const QByteArray key = chromiumLocalStateKey(edgeUserDataDir, &keyError);
    if (key.isEmpty()) {
        if (error)
            *error = keyError;
        return out;
    }
    const QDir tempDir(QDir::tempPath());
    const QStringList profiles = edgeProfileDirs(edgeUserDataDir);
    for (const QString &profile : profiles) {
        const QString cookiesPath = QDir(profile).filePath(QStringLiteral("Network/Cookies"));
        QString dbErr;
        const QString conn = openDbCopy(cookiesPath, tempDir, &dbErr);
        if (conn.isEmpty()) {
            if (error && error->isEmpty())
                *error = dbErr;
            continue;
        }
        {
            QSqlDatabase db = QSqlDatabase::database(conn, false);
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT host_key, name, path, expires_utc, is_secure, "
                                      "is_httponly, samesite, value, encrypted_value "
                                      "FROM cookies"))) {
                while (q.next()) {
                    ImportedCookie c;
                    c.domain = q.value(0).toString();
                    c.name = q.value(1).toString();
                    c.path = q.value(2).toString();
                    if (c.path.isEmpty())
                        c.path = QStringLiteral("/");
                    const qint64 expUtc = q.value(3).toLongLong();
                    c.expires = expUtc > 0 ? (expUtc / 1000000LL - 11644473600LL) : -1;
                    c.secure = q.value(4).toInt() != 0;
                    c.httpOnly = q.value(5).toInt() != 0;
                    c.sameSite = q.value(6).toInt();
                    const QString plain = q.value(7).toString();
                    const QByteArray blob = cellBytes(q.value(8));
                    if (blob.isEmpty()) {
                        c.value = plain;
                    } else if (blob.startsWith("v20")) {
                        if (skippedV20)
                            ++(*skippedV20);
                        continue;
                    } else {
                        QString decErr;
                        const auto dec = decryptChromiumV10(blob, key, &decErr);
                        if (!dec)
                            continue;
                        c.value = QString::fromUtf8(*dec);
                    }
                    if (c.name.isEmpty())
                        continue;
                    out.append(c);
                }
            } else if (error) {
                *error = q.lastError().text();
            }
        }
        closeDbCopy(conn, tempDir);
    }
    return out;
}

QList<ImportedCookie> parseNetscapeCookies(const QByteArray &content)
{
    QList<ImportedCookie> out;
    const QString text = QString::fromUtf8(content);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        bool httpOnly = false;
        if (line.startsWith(QLatin1String("#HttpOnly_"))) {
            httpOnly = true;
            line = line.mid(10);
        } else if (line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const QStringList parts = line.split(QLatin1Char('\t'));
        if (parts.size() < 7)
            continue;
        ImportedCookie c;
        c.domain = parts.at(0);
        c.path = parts.at(2);
        if (c.path.isEmpty())
            c.path = QStringLiteral("/");
        c.secure = parts.at(3).compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0;
        const qint64 exp = parts.at(4).toLongLong();
        c.expires = exp > 0 ? exp : -1;
        c.name = parts.at(5);
        c.value = parts.mid(6).join(QLatin1Char('\t'));
        c.httpOnly = httpOnly;
        c.sameSite = 0;
        if (!c.name.isEmpty() && !c.domain.isEmpty())
            out.append(c);
    }
    return out;
}

QList<ImportedCredential> parsePasswordCsv(const QByteArray &content)
{
    QList<ImportedCredential> out;
    QList<QStringList> rows;
    const QStringList headers = parseCsvRows(content, &rows);
    if (rows.isEmpty())
        return out;
    int nameIdx = 0, urlIdx = 1, userIdx = 2, passIdx = 3;
    bool hasHeader = false;
    if (headers.size() >= 4 && headers.contains(QStringLiteral("url"))
        && headers.contains(QStringLiteral("password"))) {
        hasHeader = true;
        nameIdx = headers.indexOf(QStringLiteral("name"));
        urlIdx = headers.indexOf(QStringLiteral("url"));
        userIdx = headers.indexOf(QStringLiteral("username"));
        passIdx = headers.indexOf(QStringLiteral("password"));
        if (passIdx < 0 || urlIdx < 0)
            return out;
    }
    for (int i = hasHeader ? 1 : 0; i < rows.size(); ++i) {
        const QStringList &r = rows.at(i);
        const int need = qMax(qMax(urlIdx, userIdx), passIdx);
        if (r.size() <= need)
            continue;
        Q_UNUSED(nameIdx);
        ImportedCredential c;
        c.originUrl = r.at(urlIdx).trimmed();
        c.username = userIdx >= 0 ? r.at(userIdx) : QString();
        c.password = r.at(passIdx);
        c.host = hostFromUrl(c.originUrl);
        if (c.host.isEmpty() || c.password.isEmpty())
            continue;
        out.append(c);
    }
    return out;
}

} // namespace tb
