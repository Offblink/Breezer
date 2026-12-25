#pragma once

#include <QNetworkProxy>
#include <QString>
#include <QStringList>
#include <QUrl>

class QSettings;

namespace tb {

// Upstream proxy settings (config.ini: proxy.mode / proxy.host / proxy.port /
// proxy.bypass). Shared by WebView2 browser arguments (applied at startup) and
// the download engine. HTTP proxy only; socks5 is not offered.
struct ProxySettings {
    QString mode = QStringLiteral("system"); // system | direct | custom
    QString host;
    int port = 0;
    QString bypass = QStringLiteral("localhost,127.0.0.1");

    static ProxySettings load(QSettings &settings);
    void save(QSettings &settings) const;

    bool isValid(QString *error = nullptr) const;
    bool operator==(const ProxySettings &other) const;
    bool operator!=(const ProxySettings &other) const { return !(*this == other); }

    // Chromium/WebView2 command-line switches for this config (system -> none).
    QStringList browserArguments() const;
    // Bypass list normalized to Chromium's ';' separator; localhost and
    // 127.0.0.1 are always included so the local static server stays direct.
    QStringList normalizedBypassList() const;
    QString normalizedBypass() const;
    bool bypassHost(const QString &host) const;
    // Proxy to use for one download URL (system mode follows the OS proxy).
    QNetworkProxy proxyForUrl(const QUrl &url) const;
    QString label() const;
};

} // namespace tb
