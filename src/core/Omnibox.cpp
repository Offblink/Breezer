#include "core/Omnibox.h"

#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QRegularExpression>
#include <QUrl>

namespace tb {

QString searchUrl(const QString &query, const QString &searchEngine)
{
    const QString q = query.trimmed();
    if (searchEngine.compare(QLatin1String("baidu"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("https://www.baidu.com/s?wd=%1").arg(QUrl::toPercentEncoding(q));
    if (searchEngine.compare(QLatin1String("google"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("https://www.google.com/search?q=%1").arg(QUrl::toPercentEncoding(q));
    if (searchEngine.compare(QLatin1String("duckduckgo"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("https://duckduckgo.com/?q=%1").arg(QUrl::toPercentEncoding(q));
    return QStringLiteral("https://www.bing.com/search?q=%1").arg(QUrl::toPercentEncoding(q));
}

QString internalUrlForPage(const QString &page)
{
    if (page == QLatin1String("newtab") || page == QLatin1String("settings")
        || page == QLatin1String("downloads") || page == QLatin1String("routing"))
        return QStringLiteral("tenderbrowser://") + page;
    return QString();
}

QString internalPageFromUrl(const QString &url)
{
    const QUrl u(url);
    if (u.scheme().compare(QLatin1String("tenderbrowser"), Qt::CaseInsensitive) != 0)
        return QString();
    const QString path = u.host().toLower();
    if (path == QLatin1String("newtab") || path == QLatin1String("settings")
        || path == QLatin1String("downloads") || path == QLatin1String("routing"))
        return path;
    return path;
}

QString normalizeOmniboxInput(const QString &text, const QString &searchEngine)
{
    const QString input = text.trimmed();
    if (input.isEmpty())
        return QString();

    if (input.startsWith(QLatin1Char('?')))
        return searchUrl(input.mid(1), searchEngine);

    const QString lower = input.toLower();
    if (lower.startsWith(QLatin1String("http://")) || lower.startsWith(QLatin1String("https://"))
        || lower.startsWith(QLatin1String("file://")) || lower.startsWith(QLatin1String("tenderbrowser://"))
        || lower.startsWith(QLatin1String("about:")))
        return input;

    // Existing local file or directory.
    QString local = input;
    if (local.startsWith(QLatin1String("~/")))
        local = QDir::homePath() + local.mid(1);
    if (QFileInfo::exists(local)) {
        const QFileInfo fi(local);
        if (fi.isDir() || fi.suffix().compare(QLatin1String("html"), Qt::CaseInsensitive) == 0
            || fi.suffix().compare(QLatin1String("htm"), Qt::CaseInsensitive) == 0)
            return QUrl::fromLocalFile(fi.absoluteFilePath()).toString();
    }

    // A single token that looks like a host (has a dot, localhost, IP, or a
    // port) is treated as a URL; anything with spaces or CJK is a search.
    const bool hasSpace = input.contains(QLatin1Char(' ')) || input.contains(QLatin1Char('\t'));
    const bool hasCjk = input.contains(QRegularExpression(QStringLiteral("[\\x{4e00}-\\x{9fff}]")));
    const QString hostPart = input.section(QLatin1Char('/'), 0, 0);
    const QString hostNoPort = hostPart.section(QLatin1Char(':'), 0, 0);
    QHostAddress addr;
    const bool isIp = addr.setAddress(hostNoPort);
    const bool isLocalhost = hostNoPort.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0;
    const bool hasDot = hostNoPort.contains(QLatin1Char('.')) && !hostNoPort.startsWith(QLatin1Char('.'))
        && !hostNoPort.endsWith(QLatin1Char('.'));
    const bool hasPort = hostPart.contains(QLatin1Char(':')) && !isIp;
    if (!hasSpace && !hasCjk && (isIp || isLocalhost || hasDot)) {
        const bool plainHttp = isLocalhost || isIp;
        return (plainHttp ? QStringLiteral("http://") : QStringLiteral("https://")) + input;
    }

    // A bare integer port like "3000" or a word is a search.
    return searchUrl(input, searchEngine);
}

} // namespace tb
