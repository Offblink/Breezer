#include "core/route/LocalStaticServer.h"

#include "core/route/RouteProbeHelpers.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

namespace {

QByteArray reasonPhrase(int status)
{
    switch (status) {
    case 200: return QByteArrayLiteral("OK");
    case 206: return QByteArrayLiteral("Partial Content");
    case 400: return QByteArrayLiteral("Bad Request");
    case 403: return QByteArrayLiteral("Forbidden");
    case 404: return QByteArrayLiteral("Not Found");
    case 405: return QByteArrayLiteral("Method Not Allowed");
    case 416: return QByteArrayLiteral("Range Not Satisfiable");
    default: return QByteArrayLiteral("OK");
    }
}

QByteArray buildResponse(int status, const QByteArray &contentType, const QByteArray &extraHeaders,
                         const QByteArray &body, qint64 contentLengthOverride = -1)
{
    const qint64 length = contentLengthOverride >= 0 ? contentLengthOverride : body.size();
    QByteArray out;
    out.append("HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status) + "\r\n");
    out.append("Content-Type: " + contentType + "\r\n");
    out.append("Content-Length: " + QByteArray::number(length) + "\r\n");
    out.append("Accept-Ranges: bytes\r\n");
    out.append("Cache-Control: no-store\r\n");
    out.append("X-Content-Type-Options: nosniff\r\n");
    out.append(extraHeaders);
    out.append("Connection: close\r\n\r\n");
    out.append(body);
    return out;
}

} // namespace

LocalStaticServer::LocalStaticServer(QObject *parent)
    : QObject(parent)
{
}

LocalStaticServer::~LocalStaticServer()
{
    stop();
}

bool LocalStaticServer::start(QString *error)
{
    if (m_server && m_server->isListening())
        return true;
    if (!m_server) {
        m_server = new QTcpServer(this);
        connect(m_server, &QTcpServer::newConnection, this, [this]() {
            while (m_server && m_server->hasPendingConnections()) {
                QTcpSocket *socket = m_server->nextPendingConnection();
                if (!socket)
                    continue;
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
                    if (socket->property("tbHandled").toBool())
                        return;
                    // Wait until the full request head arrived.
                    const QByteArray data = socket->peek(socket->bytesAvailable());
                    if (!data.contains("\r\n\r\n") && data.size() < 16384)
                        return;
                    socket->setProperty("tbHandled", true);
                    handleConnection(socket);
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        if (error)
            *error = m_server->errorString();
        return false;
    }
    m_port = m_server->serverPort();
    if (m_token.isEmpty()) {
        m_token = QStringLiteral("%1%2")
                      .arg(QRandomGenerator::global()->generate64(), 16, 16, QLatin1Char('0'))
                      .arg(QRandomGenerator::global()->generate64(), 16, 16, QLatin1Char('0'));
    }
    return true;
}

void LocalStaticServer::stop()
{
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    m_port = 0;
}

bool LocalStaticServer::isRunning() const
{
    return m_server && m_server->isListening();
}

const LocalStaticServer::Root *LocalStaticServer::findRoot(const QString &id) const
{
    for (const Root &root : m_roots) {
        if (root.id == id)
            return &root;
    }
    return nullptr;
}

QString LocalStaticServer::urlForLocalPath(const QString &path, QString *localFilePath)
{
    QString err;
    if (!start(&err))
        return QString();
    const QFileInfo fi(QDir::cleanPath(path));
    if (!fi.exists())
        return QString();
    const QString absTarget = fi.absoluteFilePath();
    const QString dir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    const QString canonicalDir = QFileInfo(dir).canonicalFilePath();
    if (canonicalDir.isEmpty())
        return QString();

    const Root *existing = nullptr;
    for (const Root &root : m_roots) {
        if (root.dir.compare(canonicalDir, Qt::CaseInsensitive) == 0) {
            existing = &root;
            break;
        }
    }
    QString id;
    if (existing) {
        id = existing->id;
    } else {
        Root root;
        root.id = QString::number(m_nextRootId++);
        root.dir = canonicalDir;
        m_roots.append(root);
        id = root.id;
    }

    QString rel;
    if (!fi.isDir()) {
        rel = fi.fileName();
    }
    QString url = QStringLiteral("http://127.0.0.1:%1/t/%2/%3/").arg(m_port).arg(m_token, id);
    if (!rel.isEmpty())
        url += QString::fromLatin1(QUrl::toPercentEncoding(rel));
    if (localFilePath) {
        QString localAbs = absTarget;
        if (fi.isDir()) {
            const QString index = QDir(dir).filePath(QStringLiteral("index.html"));
            if (QFileInfo::exists(index))
                localAbs = index;
        }
        *localFilePath = QDir::fromNativeSeparators(localAbs);
    }
    return url;
}

QString LocalStaticServer::localFilePathForUrl(const QString &url) const
{
    if (m_port <= 0 || m_token.isEmpty())
        return QString();
    const QUrl u(url);
    if (u.scheme() != QLatin1String("http"))
        return QString();
    if (u.host() != QLatin1String("127.0.0.1") || u.port() != m_port)
        return QString();
    const QString path = u.path(QUrl::FullyEncoded);
    const QString prefix = QStringLiteral("/t/%1/").arg(m_token);
    if (!path.startsWith(prefix))
        return QString();
    const QString rest = path.mid(prefix.length());
    const int slash = rest.indexOf(QLatin1Char('/'));
    if (slash <= 0)
        return QString();
    const QString id = rest.left(slash);
    const Root *root = findRoot(id);
    if (!root)
        return QString();
    QString rel = QUrl::fromPercentEncoding(rest.mid(slash + 1).toUtf8());
    if (!tb::isSafeRelativePath(rel))
        return QString();
    while (rel.startsWith(QLatin1Char('/')))
        rel.remove(0, 1);
    const QString rootWithSlash = root->dir + QLatin1Char('/');
    QString candidate = QDir::cleanPath(root->dir + QLatin1Char('/') + rel);
    QFileInfo fi(candidate);
    if (fi.isDir() || rel.isEmpty())
        candidate = QDir(candidate).filePath(QStringLiteral("index.html")), fi = QFileInfo(candidate);
    if (!fi.exists() || !fi.isFile())
        return QString();
    if (!candidate.startsWith(rootWithSlash, Qt::CaseInsensitive))
        return QString();
    if (!fi.absoluteFilePath().startsWith(rootWithSlash, Qt::CaseInsensitive))
        return QString();
    return fi.absoluteFilePath();
}

void LocalStaticServer::handleConnection(QTcpSocket *socket)
{
    const QByteArray head = socket->read(65536);
    const int lineEnd = head.indexOf("\r\n");
    if (lineEnd < 0) {
        socket->write(buildResponse(400, "text/plain; charset=utf-8", QByteArray(), QByteArray()));
        socket->disconnectFromHost();
        return;
    }
    const QByteArray requestLine = head.left(lineEnd);
    const QList<QByteArray> parts = requestLine.split(' ');
    if (parts.size() < 2) {
        socket->write(buildResponse(400, "text/plain; charset=utf-8", QByteArray(), QByteArray()));
        socket->disconnectFromHost();
        return;
    }
    const QByteArray method = parts.at(0).toUpper();
    const QByteArray target = parts.at(1);
    QByteArray rangeHeader;
    const QList<QByteArray> headerLines = head.mid(lineEnd + 2).split('\n');
    for (QByteArray line : headerLines) {
        if (line.endsWith('\r'))
            line.chop(1);
        const int colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == "range")
            rangeHeader = value;
    }
    if (method != "GET" && method != "HEAD") {
        socket->write(buildResponse(405, "text/plain; charset=utf-8", QByteArray(), QByteArray()));
        socket->disconnectFromHost();
        return;
    }
    const bool headOnly = method == "HEAD";

    const QString rawPath = QString::fromLatin1(target.split('?').first());
    const QString prefix = QStringLiteral("/t/%1/").arg(m_token);
    auto forbidden = [&]() {
        const QByteArray body = headOnly ? QByteArray() : QByteArrayLiteral("403 forbidden\n");
        socket->write(buildResponse(403, "text/plain; charset=utf-8", QByteArray(), body,
                                    headOnly ? 0 : body.size()));
        socket->disconnectFromHost();
    };
    if (rawPath == QStringLiteral("/favicon.ico")) {
        const QByteArray body = headOnly ? QByteArray() : QByteArray();
        socket->write(buildResponse(404, "text/plain; charset=utf-8", QByteArray(), body, 0));
        socket->disconnectFromHost();
        return;
    }
    if (!rawPath.startsWith(prefix)) {
        forbidden();
        return;
    }
    const QString restEncoded = rawPath.mid(prefix.length());
    const int slash = restEncoded.indexOf(QLatin1Char('/'));
    if (slash <= 0) {
        forbidden();
        return;
    }
    const QString id = restEncoded.left(slash);
    const Root *root = findRoot(id);
    if (!root) {
        forbidden();
        return;
    }
    QString rel = QUrl::fromPercentEncoding(restEncoded.mid(slash + 1).toUtf8());
    if (!tb::isSafeRelativePath(rel)) {
        forbidden();
        return;
    }
    while (rel.startsWith(QLatin1Char('/')))
        rel.remove(0, 1);
    const QString rootWithSlash = root->dir + QLatin1Char('/');
    QString candidate = QDir::cleanPath(root->dir + QLatin1Char('/') + rel);
    QFileInfo fi(candidate);
    if (rel.isEmpty() || fi.isDir()) {
        candidate = QDir(candidate).filePath(QStringLiteral("index.html"));
        fi = QFileInfo(candidate);
    }
    const bool inside = candidate.startsWith(rootWithSlash, Qt::CaseInsensitive);
    if (!inside) {
        forbidden();
        return;
    }
    if (!fi.exists() || !fi.isFile()) {
        const QByteArray body = headOnly ? QByteArray() : QByteArrayLiteral("404 not found\n");
        socket->write(buildResponse(404, "text/plain; charset=utf-8", QByteArray(), body,
                                    headOnly ? 0 : body.size()));
        socket->disconnectFromHost();
        return;
    }
    const QString canonical = fi.canonicalFilePath();
    if (!canonical.startsWith(rootWithSlash, Qt::CaseInsensitive)) {
        forbidden();
        return;
    }
    QFile file(canonical);
    if (!file.open(QIODevice::ReadOnly)) {
        forbidden();
        return;
    }
    const qint64 size = file.size();
    const QByteArray contentType = tb::mimeForPath(canonical).toLatin1();
    const QString rangeText = QString::fromLatin1(rangeHeader);
    const tb::SingleRange range = tb::parseSingleRange(rangeText, size);
    if (range.mode == tb::SingleRange::Unsatisfiable) {
        const QByteArray extra =
            "Content-Range: bytes */" + QByteArray::number(size) + "\r\n";
        socket->write(buildResponse(416, contentType, extra, QByteArray(), 0));
        socket->disconnectFromHost();
        return;
    }
    if (range.mode == tb::SingleRange::Partial) {
        const qint64 len = range.end - range.start + 1;
        QByteArray body;
        if (!headOnly) {
            file.seek(range.start);
            body = file.read(len);
        }
        const QByteArray extra = "Content-Range: bytes " + QByteArray::number(range.start) + '-'
            + QByteArray::number(range.end) + '/' + QByteArray::number(size) + "\r\n";
        socket->write(buildResponse(206, contentType, extra, body, headOnly ? len : -1));
        socket->disconnectFromHost();
        return;
    }
    QByteArray body;
    if (!headOnly) {
        file.seek(0);
        body = file.read(size);
    }
    socket->write(buildResponse(200, contentType, QByteArray(), body, size));
    socket->disconnectFromHost();
}
