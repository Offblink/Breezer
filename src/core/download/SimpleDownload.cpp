#include "core/download/SimpleDownload.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace {

QString sanitizeFileName(const QString &raw)
{
    QString name = raw.trimmed();
    name.replace(QLatin1Char('\\'), QLatin1Char('_'));
    name.replace(QLatin1Char('/'), QLatin1Char('_'));
    name.replace(QLatin1Char(':'), QLatin1Char('_'));
    name.replace(QLatin1Char('*'), QLatin1Char('_'));
    name.replace(QLatin1Char('?'), QLatin1Char('_'));
    name.replace(QLatin1Char('"'), QLatin1Char('_'));
    name.replace(QLatin1Char('<'), QLatin1Char('_'));
    name.replace(QLatin1Char('>'), QLatin1Char('_'));
    name.replace(QLatin1Char('|'), QLatin1Char('_'));
    while (name.startsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char('.')))
        name.remove(0, 1);
    if (name.isEmpty())
        name = QStringLiteral("download.bin");
    return name;
}

QString sha256OfFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f))
        return QString();
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace

SimpleDownload::SimpleDownload(QObject *parent)
    : QObject(parent)
    , m_manager(new QNetworkAccessManager(this))
{
    m_manager->setProxy(QNetworkProxy::NoProxy);
}

SimpleDownload::~SimpleDownload()
{
    if (m_reply)
        m_reply->abort();
    delete m_file;
    m_file = nullptr;
}

void SimpleDownload::setProxy(const QNetworkProxy &proxy)
{
    m_proxy = proxy;
    m_manager->setProxy(proxy);
}

void SimpleDownload::setUserAgent(const QString &userAgent)
{
    m_userAgent = userAgent;
}

void SimpleDownload::addEvent(const QString &kind, const QJsonObject &extra)
{
    QJsonObject ev = extra;
    ev.insert(QStringLiteral("kind"), kind);
    ev.insert(QStringLiteral("t"), QDateTime::currentMSecsSinceEpoch());
    m_events.append(ev);
}

void SimpleDownload::start(const QUrl &url, const QString &targetPath, const QString &cookieHeader,
                           const QString &referer, const QString &expectedSha256)
{
    m_url = url;
    m_targetPath = QDir::cleanPath(targetPath);
    m_partPath = m_targetPath + QStringLiteral(".part");
    m_cookie = cookieHeader;
    m_referer = referer;
    m_expectedSha = expectedSha256.trimmed().toLower();
    m_events = QJsonArray();
    m_sha256.clear();
    m_shaMatches = true;
    m_running = true;
    m_probeLogged = false;
    QDir().mkpath(QFileInfo(m_targetPath).absolutePath());

    m_existing = QFileInfo::exists(m_partPath) ? QFileInfo(m_partPath).size() : 0;
    m_bytesWritten = 0;
    m_total = 0;
    delete m_file;
    m_file = new QFile(m_partPath);
    if (!m_file->open(QIODevice::ReadWrite)) {
        const QString err = QStringLiteral("cannot open part file: %1").arg(m_partPath);
        addEvent(QStringLiteral("failed"), {{QStringLiteral("error"), err}});
        m_running = false;
        emit finished(false, m_partPath, err, 1);
        return;
    }
    if (m_existing > 0)
        m_file->seek(m_file->size());

    QNetworkRequest request(m_url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                         QNetworkRequest::AlwaysNetwork);
    request.setRawHeader("User-Agent", (m_userAgent.isEmpty()
                                            ? QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
                                                             "AppleWebKit/537.36 (KHTML, like Gecko) "
                                                             "Chrome/159.0.0.0 Safari/537.36 Edg/159.0.0.0")
                                            : m_userAgent)
                                           .toUtf8());
    if (!m_cookie.isEmpty())
        request.setRawHeader("Cookie", m_cookie.toUtf8());
    if (!m_referer.isEmpty())
        request.setRawHeader("Referer", m_referer.toUtf8());
    if (m_existing > 0)
        request.setRawHeader("Range", QStringLiteral("bytes=%1-").arg(m_existing).toUtf8());

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this]() {
        if (m_probeLogged || !m_reply)
            return;
        const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray contentLength = m_reply->rawHeader("Content-Length");
        const QByteArray contentRange = m_reply->rawHeader("Content-Range");
        const QByteArray acceptRanges = m_reply->rawHeader("Accept-Ranges");
        m_probeLogged = true;
        QJsonObject ev;
        ev.insert(QStringLiteral("status"), status);
        ev.insert(QStringLiteral("contentLength"), contentLength.toLongLong());
        ev.insert(QStringLiteral("contentRange"), QString::fromLatin1(contentRange));
        ev.insert(QStringLiteral("acceptRanges"), QString::fromLatin1(acceptRanges));
        ev.insert(QStringLiteral("resumedFrom"), m_existing);
        addEvent(QStringLiteral("probe"), ev);

        // Server ignored Range: restart the part file from zero.
        if (status == 200 && m_existing > 0) {
            m_file->resize(0);
            m_file->seek(0);
            m_existing = 0;
        }
        if (status == 206) {
            const QString cr = QString::fromLatin1(contentRange);
            const int slash = cr.lastIndexOf(QLatin1Char('/'));
            if (slash >= 0) {
                bool ok = false;
                const qint64 total = cr.mid(slash + 1).toLongLong(&ok);
                if (ok)
                    m_total = total;
            }
        } else if (status == 200) {
            m_total = contentLength.toLongLong();
        }
    });
    connect(m_reply, &QNetworkReply::readyRead, this, &SimpleDownload::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &SimpleDownload::onFinished);
}

void SimpleDownload::onReadyRead()
{
    if (!m_reply || !m_file)
        return;
    const QByteArray data = m_reply->readAll();
    if (data.isEmpty())
        return;
    if (m_file->write(data) != data.size()) {
        m_reply->abort();
        return;
    }
    m_bytesWritten += data.size();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastProgressMs >= 250) {
        m_lastProgressMs = now;
        QJsonObject ev;
        ev.insert(QStringLiteral("received"), m_file->size());
        ev.insert(QStringLiteral("total"), m_total);
        addEvent(QStringLiteral("progress"), ev);
        emit progress(m_file->size(), m_total);
    }
}

void SimpleDownload::onFinished()
{
    if (!m_reply || !m_running)
        return;
    const QNetworkReply::NetworkError netError = m_reply->error();
    const QString netErrorString = m_reply->errorString();
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // Drain whatever arrived with the finished signal.
    onReadyRead();
    m_reply->deleteLater();
    m_reply = nullptr;

    if (m_file) {
        m_file->flush();
        m_file->close();
    }

    if (netError != QNetworkReply::NoError && status == 0) {
        const QString err = QStringLiteral("network error: %1").arg(netErrorString);
        addEvent(QStringLiteral("failed"), {{QStringLiteral("error"), err}});
        m_running = false;
        emit finished(false, m_partPath, err, 1);
        return;
    }
    if (status < 200 || status >= 300) {
        const QString err = QStringLiteral("HTTP %1").arg(status);
        addEvent(QStringLiteral("failed"),
                 {{QStringLiteral("error"), err}, {QStringLiteral("status"), status}});
        m_running = false;
        emit finished(false, m_partPath, err, 1);
        return;
    }
    if (m_total > 0 && QFileInfo(m_partPath).size() != m_total) {
        const QString err = QStringLiteral("incomplete: %1 of %2 bytes")
                                .arg(QFileInfo(m_partPath).size()).arg(m_total);
        addEvent(QStringLiteral("failed"), {{QStringLiteral("error"), err}});
        m_running = false;
        emit finished(false, m_partPath, err, 1);
        return;
    }
    runFinalize();
}

void SimpleDownload::runFinalize()
{
    m_sha256 = sha256OfFile(m_partPath);
    m_shaMatches = m_expectedSha.isEmpty() || m_sha256.compare(m_expectedSha, Qt::CaseInsensitive) == 0;
    m_finalPath = m_targetPath;
    if (QFileInfo::exists(m_finalPath))
        QFile::remove(m_finalPath);
    if (!QFile::rename(m_partPath, m_finalPath)) {
        const QString err = QStringLiteral("rename failed: %1").arg(m_partPath);
        addEvent(QStringLiteral("failed"), {{QStringLiteral("error"), err}});
        m_running = false;
        emit finished(false, m_partPath, err, 1);
        return;
    }
    QJsonObject ev;
    ev.insert(QStringLiteral("path"), m_finalPath);
    ev.insert(QStringLiteral("size"), QFileInfo(m_finalPath).size());
    ev.insert(QStringLiteral("sha256"), m_sha256);
    if (!m_expectedSha.isEmpty()) {
        ev.insert(QStringLiteral("expectedSha256"), m_expectedSha);
        ev.insert(QStringLiteral("shaMatch"), m_shaMatches);
    }
    addEvent(QStringLiteral("done"), ev);
    m_running = false;
    const int exitCode = m_shaMatches ? 0 : 2;
    emit finished(m_shaMatches, m_finalPath,
                  m_shaMatches ? QString() : QStringLiteral("sha256 mismatch"), exitCode);
}
