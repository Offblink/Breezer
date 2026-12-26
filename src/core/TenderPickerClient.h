#pragma once

#include <QByteArray>
#include <QObject>
#include <QRect>
#include <QString>
#include <QStringList>

class QLocalSocket;
class QTimer;

/// Async client for Tender's file picker RPC (newline-delimited JSON over
/// QLocalSocket). One request at a time; results arrive via finished().
class TenderPickerClient : public QObject
{
    Q_OBJECT
public:
    struct Request {
        QString mode; // open | save | folder
        QString title;
        QString filter;
        QString startDir;
        QString suggestedName;
        QString defaultExt;
        QString requester = QStringLiteral("breezer");
        bool multi = false;
        quintptr ownerHwnd = 0;
        QRect ownerRect;
    };

    explicit TenderPickerClient(QObject *parent = nullptr);

    void setServerName(const QString &name);
    QString serverName() const { return m_serverName; }
    bool busy() const { return m_socket != nullptr; }

    void pick(const Request &request);
    void cancel();

    static QString defaultServerName();
    static QByteArray buildRequestJson(const Request &request, const QString &id);
    static bool parseResponse(const QByteArray &line, QString *id, QString *result,
                              QStringList *paths, QString *error);

signals:
    /// result: ok | cancelled | busy | locked | error | unavailable
    /// paths: one entry for single-select, 1..N for multi-select open requests.
    void finished(const QString &result, const QStringList &paths, const QString &error);

private:
    void finishOnce(const QString &result, const QStringList &paths, const QString &error);
    void cleanupSocket();

    QLocalSocket *m_socket = nullptr;
    QTimer *m_connectTimer = nullptr;
    QByteArray m_buffer;
    QString m_requestId;
    QString m_serverName;
    bool m_done = false;
};
