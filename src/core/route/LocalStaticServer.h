#pragma once

#include <QList>
#include <QObject>
#include <QString>

class QTcpServer;
class QTcpSocket;

// Loopback-only static file server for user-opened local HTML / directories
// (Ctrl+O, --open, file:// input). Binds 127.0.0.1:0 with a random token path
// prefix, read-only GET/HEAD, single Range, index.html fallback, no directory
// listing. Root directories are registered per opened file/dir.
class LocalStaticServer : public QObject
{
    Q_OBJECT
public:
    explicit LocalStaticServer(QObject *parent = nullptr);
    ~LocalStaticServer() override;

    bool start(QString *error = nullptr);
    void stop();
    bool isRunning() const;
    int port() const { return m_port; }
    QString token() const { return m_token; }

    // Registers the containing directory (file) or the directory itself and
    // returns the loopback URL. If localFilePath is non-null it receives the
    // absolute local path (file or index.html) for display mapping.
    QString urlForLocalPath(const QString &path, QString *localFilePath = nullptr);
    // Maps a URL served by this server back to its absolute local path;
    // empty when the URL is not ours or escapes the registered root.
    QString localFilePathForUrl(const QString &url) const;

private:
    struct Root {
        QString id;
        QString dir;
    };
    void handleConnection(QTcpSocket *socket);
    const Root *findRoot(const QString &id) const;

    QTcpServer *m_server = nullptr;
    QString m_token;
    int m_port = 0;
    QList<Root> m_roots;
    int m_nextRootId = 1;
};
