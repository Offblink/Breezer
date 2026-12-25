#include "core/route/ProxyConfig.h"

#include <QHostAddress>
#include <QNetworkProxyFactory>
#include <QNetworkProxyQuery>
#include <QSettings>
#include <QStringList>

namespace tb {

ProxySettings ProxySettings::load(QSettings &settings)
{
    ProxySettings p;
    p.mode = settings.value(QStringLiteral("proxy.mode"), QStringLiteral("system")).toString().toLower();
    if (p.mode != QLatin1String("system") && p.mode != QLatin1String("direct")
        && p.mode != QLatin1String("custom"))
        p.mode = QStringLiteral("system");
    p.host = settings.value(QStringLiteral("proxy.host"), QString()).toString().trimmed();
    p.port = settings.value(QStringLiteral("proxy.port"), 0).toInt();
    p.bypass = settings.value(QStringLiteral("proxy.bypass"),
                              QStringLiteral("localhost,127.0.0.1")).toString();
    if (p.bypass.trimmed().isEmpty())
        p.bypass = QStringLiteral("localhost,127.0.0.1");
    return p;
}

void ProxySettings::save(QSettings &settings) const
{
    settings.setValue(QStringLiteral("proxy.mode"), mode);
    settings.setValue(QStringLiteral("proxy.host"), host.trimmed());
    settings.setValue(QStringLiteral("proxy.port"), port);
    settings.setValue(QStringLiteral("proxy.bypass"), bypass.trimmed());
    settings.sync();
}

bool ProxySettings::isValid(QString *error) const
{
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (mode == QLatin1String("system") || mode == QLatin1String("direct"))
        return true;
    if (mode != QLatin1String("custom"))
        return fail(QStringLiteral("未知的代理模式"));
    const QString h = host.trimmed();
    if (h.isEmpty())
        return fail(QStringLiteral("代理主机不能为空"));
    if (h.contains(QLatin1Char('/')) || h.contains(QLatin1Char(' '))
        || h.contains(QLatin1Char(':')))
        return fail(QStringLiteral("代理主机只填主机名或 IP（不含协议和端口）"));
    if (port <= 0 || port > 65535)
        return fail(QStringLiteral("代理端口必须在 1–65535 之间"));
    return true;
}

bool ProxySettings::operator==(const ProxySettings &other) const
{
    return mode == other.mode && host.trimmed() == other.host.trimmed() && port == other.port
        && normalizedBypass() == other.normalizedBypass();
}

QStringList ProxySettings::normalizedBypassList() const
{
    QStringList entries;
    const QString text = bypass;
    QString current;
    for (const QChar c : text) {
        if (c == QLatin1Char(',') || c == QLatin1Char(';') || c.isSpace()) {
            if (!current.trimmed().isEmpty())
                entries << current.trimmed();
            current.clear();
        } else {
            current.append(c);
        }
    }
    if (!current.trimmed().isEmpty())
        entries << current.trimmed();
    for (const QString &always : {QStringLiteral("localhost"), QStringLiteral("127.0.0.1")}) {
        bool found = false;
        for (const QString &e : entries) {
            if (e.compare(always, Qt::CaseInsensitive) == 0) {
                found = true;
                break;
            }
        }
        if (!found)
            entries << always;
    }
    return entries;
}

QString ProxySettings::normalizedBypass() const
{
    return normalizedBypassList().join(QLatin1Char(';'));
}

bool ProxySettings::bypassHost(const QString &host) const
{
    const QString h = host.trimmed().toLower();
    if (h.isEmpty())
        return true;
    for (QString entry : normalizedBypassList()) {
        entry = entry.toLower();
        if (entry == QLatin1String("<local>"))
            return !h.contains(QLatin1Char('.'));
        if (entry.startsWith(QLatin1String("*.")))
            entry.remove(0, 2);
        else if (entry.startsWith(QLatin1Char('.')))
            entry.remove(0, 1);
        if (entry == h)
            return true;
        if (h.endsWith(QLatin1Char('.') + entry))
            return true;
    }
    return false;
}

QStringList ProxySettings::browserArguments() const
{
    if (mode == QLatin1String("direct"))
        return QStringList{QStringLiteral("--no-proxy-server")};
    if (mode == QLatin1String("custom")) {
        return QStringList{
            QStringLiteral("--proxy-server=http://%1:%2").arg(host.trimmed()).arg(port),
            QStringLiteral("--proxy-bypass-list=%1").arg(normalizedBypass()),
        };
    }
    return QStringList();
}

QNetworkProxy ProxySettings::proxyForUrl(const QUrl &url) const
{
    if (mode == QLatin1String("direct"))
        return QNetworkProxy(QNetworkProxy::NoProxy);
    const QString remoteHost = url.host();
    if (remoteHost.isEmpty() || bypassHost(remoteHost))
        return QNetworkProxy(QNetworkProxy::NoProxy);
    if (mode == QLatin1String("custom"))
        return QNetworkProxy(QNetworkProxy::HttpProxy, host.trimmed(), port);
    const QList<QNetworkProxy> proxies =
        QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(url));
    if (proxies.isEmpty())
        return QNetworkProxy(QNetworkProxy::NoProxy);
    for (const QNetworkProxy &p : proxies) {
        if (p.type() != QNetworkProxy::NoProxy)
            return p;
    }
    return QNetworkProxy(QNetworkProxy::NoProxy);
}

QString ProxySettings::label() const
{
    if (mode == QLatin1String("direct"))
        return QStringLiteral("直连");
    if (mode == QLatin1String("custom"))
        return QStringLiteral("自定义 %1:%2").arg(host.trimmed()).arg(port);
    return QStringLiteral("跟随系统");
}

} // namespace tb
