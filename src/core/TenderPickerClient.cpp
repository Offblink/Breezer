#include "core/TenderPickerClient.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLocalSocket>
#include <QTimer>
#include <QUuid>

namespace {
constexpr int kConnectTimeoutMs = 500;
}

TenderPickerClient::TenderPickerClient(QObject *parent)
    : QObject(parent)
{
    m_serverName = defaultServerName();
}

QString TenderPickerClient::defaultServerName()
{
    const QString env = qEnvironmentVariable("BREEZER_TENDER_PICKER_IPC").trimmed();
    return env.isEmpty() ? QStringLiteral("Tender.Picker.v1") : env;
}

void TenderPickerClient::setServerName(const QString &name)
{
    const QString trimmed = name.trimmed();
    m_serverName = trimmed.isEmpty() ? defaultServerName() : trimmed;
}

QByteArray TenderPickerClient::buildRequestJson(const Request &request, const QString &id)
{
    // Tender rejects over-long string fields outright; clamp to the v1 limits
    // so an unusually long caller-provided title/path degrades to a usable
    // picker instead of an error + fallback.
    auto clamp = [](QString s, int max) {
        if (s.size() > max)
            s.truncate(max);
        return s;
    };
    QJsonObject obj;
    obj.insert(QStringLiteral("v"), 1);
    obj.insert(QStringLiteral("id"), clamp(id, 128));
    obj.insert(QStringLiteral("mode"), request.mode);
    obj.insert(QStringLiteral("title"), clamp(request.title, 200));
    obj.insert(QStringLiteral("filter"), clamp(request.filter, 500));
    obj.insert(QStringLiteral("startDir"), clamp(request.startDir, 1024));
    obj.insert(QStringLiteral("suggestedName"), clamp(request.suggestedName, 260));
    obj.insert(QStringLiteral("defaultExt"), clamp(request.defaultExt, 32));
    obj.insert(QStringLiteral("multi"), request.multi);
    obj.insert(QStringLiteral("requester"), clamp(request.requester, 128));
    if (request.ownerHwnd != 0)
        obj.insert(QStringLiteral("ownerHwnd"), QString::number(request.ownerHwnd));
    if (request.ownerRect.isValid()) {
        QJsonArray rect;
        rect.append(request.ownerRect.x());
        rect.append(request.ownerRect.y());
        rect.append(request.ownerRect.width());
        rect.append(request.ownerRect.height());
        obj.insert(QStringLiteral("ownerRect"), rect);
    }
    return QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
}

bool TenderPickerClient::parseResponse(const QByteArray &line, QString *id,
                                       QString *result, QStringList *paths, QString *error)
{
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject obj = doc.object();
    if (id)
        *id = obj.value(QStringLiteral("id")).toString();
    if (result)
        *result = obj.value(QStringLiteral("result")).toString();
    if (error)
        *error = obj.value(QStringLiteral("error")).toString();
    if (paths) {
        paths->clear();
        const QJsonArray arr = obj.value(QStringLiteral("paths")).toArray();
        for (const QJsonValue &v : arr) {
            if (v.isString())
                paths->append(v.toString());
        }
    }
    return true;
}

void TenderPickerClient::pick(const Request &request)
{
    if (m_socket) {
        emit finished(QStringLiteral("busy"), QString(), QStringLiteral("picker request already active"));
        return;
    }
    m_done = false;
    m_buffer.clear();
    m_requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    auto *socket = new QLocalSocket(this);
    m_socket = socket;
    if (!m_connectTimer) {
        m_connectTimer = new QTimer(this);
        m_connectTimer->setSingleShot(true);
        connect(m_connectTimer, &QTimer::timeout, this, [this]() {
            if (!m_done)
                finishOnce(QStringLiteral("unavailable"), QString(),
                           QStringLiteral("Tender picker IPC connect timeout"));
        });
    }

    connect(socket, &QLocalSocket::connected, this, [this, socket, request]() {
        if (m_socket != socket || m_done)
            return;
        if (m_connectTimer)
            m_connectTimer->stop();
        socket->write(buildRequestJson(request, m_requestId));
        socket->flush();
    });
    connect(socket, &QLocalSocket::readyRead, this, [this, socket]() {
        if (m_socket != socket || m_done)
            return;
        m_buffer += socket->readAll();
        const int nl = m_buffer.indexOf('\n');
        if (nl < 0) {
            if (m_buffer.size() > 65536)
                finishOnce(QStringLiteral("error"), QString(),
                           QStringLiteral("Tender picker response too large"));
            return;
        }
        const QByteArray line = m_buffer.left(nl);
        m_buffer.clear();
        QString id;
        QString result;
        QStringList paths;
        QString error;
        if (!parseResponse(line, &id, &result, &paths, &error)) {
            finishOnce(QStringLiteral("error"), QString(),
                       QStringLiteral("invalid Tender picker response"));
            return;
        }
        if (!id.isEmpty() && id != m_requestId) {
            finishOnce(QStringLiteral("error"), QString(),
                       QStringLiteral("Tender picker response id mismatch"));
            return;
        }
        const QString path = paths.isEmpty() ? QString() : paths.first();
        finishOnce(result.isEmpty() ? QStringLiteral("error") : result, path, error);
    });
    connect(socket, &QLocalSocket::errorOccurred, this,
            [this, socket](QLocalSocket::LocalSocketError) {
                if (m_socket != socket || m_done)
                    return;
                finishOnce(QStringLiteral("unavailable"), QString(), socket->errorString());
            });
    connect(socket, &QLocalSocket::disconnected, this, [this, socket]() {
        if (m_socket != socket || m_done)
            return;
        finishOnce(QStringLiteral("error"), QString(),
                   QStringLiteral("Tender picker connection closed"));
    });

    m_connectTimer->start(kConnectTimeoutMs);
    socket->connectToServer(m_serverName);
}

void TenderPickerClient::cancel()
{
    if (!m_socket || m_done)
        return;
    finishOnce(QStringLiteral("cancelled"), QString(), QString());
}

void TenderPickerClient::finishOnce(const QString &result, const QString &path,
                                    const QString &error)
{
    if (m_done)
        return;
    m_done = true;
    if (m_connectTimer)
        m_connectTimer->stop();
    cleanupSocket();
    emit finished(result, path, error);
}

void TenderPickerClient::cleanupSocket()
{
    if (m_socket) {
        QLocalSocket *socket = m_socket;
        m_socket = nullptr;
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
    m_buffer.clear();
}
