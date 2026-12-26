#include "core/Omnibox.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUrl>

namespace tb {

namespace {

struct KeywordEntry {
    const char *keywords; // ';' separated aliases
    const char *label;
    const char *urlTemplate; // %1 = percent-encoded query
};

const KeywordEntry *keywordTable()
{
    static const KeywordEntry table[] = {
        {"bili;bilibili;bz", "B站", "https://search.bilibili.com/all?keyword=%1"},
        {"gh;github", "GitHub", "https://github.com/search?q=%1"},
        {"zh;zhihu", "知乎", "https://www.zhihu.com/search?q=%1"},
        {"bd;baidu", "百度", "https://www.baidu.com/s?wd=%1"},
        {"bing", "必应", "https://www.bing.com/search?q=%1"},
        {"g;google", "Google", "https://www.google.com/search?q=%1"},
        {"yt;youtube", "YouTube", "https://www.youtube.com/results?search_query=%1"},
        {"tb;taobao", "淘宝", "https://s.taobao.com/search?q=%1"},
        {"jd", "京东", "https://search.jd.com/Search?keyword=%1"},
        {"w;wiki", "维基百科", "https://zh.wikipedia.org/w/index.php?search=%1"},
        {"mdn", "MDN", "https://developer.mozilla.org/zh-CN/search?q=%1"},
        {"npm", "npm", "https://www.npmjs.com/search?q=%1"},
        {"ddg", "DuckDuckGo", "https://duckduckgo.com/?q=%1"},
    };
    return table;
}

constexpr int keywordCount()
{
    return 13;
}

const KeywordEntry *findKeyword(const QString &token)
{
    const QString t = token.toLower();
    const KeywordEntry *table = keywordTable();
    for (int i = 0; i < keywordCount(); ++i) {
        const QStringList aliases = QString::fromLatin1(table[i].keywords).split(QLatin1Char(';'));
        if (aliases.contains(t))
            return &table[i];
    }
    return nullptr;
}

bool looksLikeExplicitUrlOrHost(const QString &input)
{
    const QString lower = input.toLower();
    if (lower.startsWith(QLatin1String("http://")) || lower.startsWith(QLatin1String("https://"))
        || lower.startsWith(QLatin1String("file://")) || lower.startsWith(QLatin1String("breezer://"))
        || lower.startsWith(QLatin1String("tenderbrowser://"))
        || lower.startsWith(QLatin1String("about:")))
        return true;

    QString local = input;
    if (local.startsWith(QLatin1String("~/")))
        local = QDir::homePath() + local.mid(1);
    if (QFileInfo::exists(local)) {
        const QFileInfo fi(local);
        if (fi.isDir() || fi.suffix().compare(QLatin1String("html"), Qt::CaseInsensitive) == 0
            || fi.suffix().compare(QLatin1String("htm"), Qt::CaseInsensitive) == 0)
            return true;
    }

    const bool hasSpace = input.contains(QLatin1Char(' ')) || input.contains(QLatin1Char('\t'));
    const bool hasCjk = input.contains(QRegularExpression(QStringLiteral("[\\x{4e00}-\\x{9fff}]")));
    const QString hostPart = input.section(QLatin1Char('/'), 0, 0);
    const QString hostNoPort = hostPart.section(QLatin1Char(':'), 0, 0);
    QHostAddress addr;
    const bool isIp = addr.setAddress(hostNoPort);
    const bool isLocalhost = hostNoPort.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0;
    const bool hasDot = hostNoPort.contains(QLatin1Char('.')) && !hostNoPort.startsWith(QLatin1Char('.'))
        && !hostNoPort.endsWith(QLatin1Char('.'));
    return !hasSpace && !hasCjk && (isIp || isLocalhost || hasDot);
}

} // namespace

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
    if (isInternalQmlPage(page))
        return QStringLiteral("breezer://") + page;
    return QString();
}

QString internalPageFromUrl(const QString &url)
{
    const QUrl u(url);
    const QString scheme = u.scheme().toLower();
    if (scheme != QLatin1String("breezer") && scheme != QLatin1String("tenderbrowser"))
        return QString();
    return u.host().toLower();
}

bool isInternalQmlPage(const QString &page)
{
    const QString p = page.toLower();
    return p == QLatin1String("newtab") || p == QLatin1String("settings")
        || p == QLatin1String("downloads") || p == QLatin1String("routing")
        || p == QLatin1String("history") || p == QLatin1String("bookmarks")
        || p == QLatin1String("diagnostics") || p == QLatin1String("error")
        || p == QLatin1String("view-source");
}

double historyFrecency(int visitCount, qint64 lastVisitMs, qint64 nowMs)
{
    if (visitCount <= 0)
        return 0.0;
    double decay = 0.15;
    if (lastVisitMs > 0 && nowMs >= lastVisitMs) {
        const double days = double(nowMs - lastVisitMs) / 86400000.0;
        if (days < 1.0)
            decay = 1.0;
        else if (days < 7.0)
            decay = 0.7;
        else if (days < 30.0)
            decay = 0.4;
    }
    return double(visitCount) * decay;
}

bool omniboxTextMatches(const QString &query, const QString &title, const QString &url)
{
    const QString q = query.trimmed().toLower();
    if (q.isEmpty())
        return true;
    return title.toLower().contains(q) || url.toLower().contains(q);
}

QString keywordSearchUrl(const QString &input, QString *label, QString *queryOut)
{
    const QString trimmed = input.trimmed();
    const int space = trimmed.indexOf(QRegularExpression(QStringLiteral("\\s")));
    if (space <= 0)
        return QString();
    const QString keyword = trimmed.left(space);
    const QString query = trimmed.mid(space + 1).trimmed();
    if (query.isEmpty())
        return QString();
    const KeywordEntry *entry = findKeyword(keyword);
    if (!entry)
        return QString();
    if (label)
        *label = QString::fromUtf8(entry->label);
    if (queryOut)
        *queryOut = query;
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(query));
    return QString::fromLatin1(entry->urlTemplate).arg(encoded);
}

bool searchQueryForInput(const QString &text, const QString &searchEngine, QString *queryOut)
{
    Q_UNUSED(searchEngine);
    const QString input = text.trimmed();
    if (input.isEmpty())
        return false;
    if (input.startsWith(QLatin1Char('?'))) {
        const QString q = input.mid(1).trimmed();
        if (q.isEmpty())
            return false;
        if (queryOut)
            *queryOut = q;
        return true;
    }
    QString label;
    if (!keywordSearchUrl(input).isEmpty()) {
        keywordSearchUrl(input, &label, queryOut);
        return true;
    }
    if (looksLikeExplicitUrlOrHost(input))
        return false;
    if (queryOut)
        *queryOut = input;
    return true;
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
        || lower.startsWith(QLatin1String("file://")) || lower.startsWith(QLatin1String("breezer://"))
        || lower.startsWith(QLatin1String("tenderbrowser://"))
        || lower.startsWith(QLatin1String("about:")))
        return input;

    const QString keywordUrl = keywordSearchUrl(input);
    if (!keywordUrl.isEmpty())
        return keywordUrl;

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
    if (looksLikeExplicitUrlOrHost(input)) {
        const QString hostPart = input.section(QLatin1Char('/'), 0, 0);
        const QString hostNoPort = hostPart.section(QLatin1Char(':'), 0, 0);
        QHostAddress addr;
        const bool isIp = addr.setAddress(hostNoPort);
        const bool isLocalhost = hostNoPort.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0;
        const bool plainHttp = isLocalhost || isIp;
        return (plainHttp ? QStringLiteral("http://") : QStringLiteral("https://")) + input;
    }

    // A bare integer port like "3000" or a word is a search.
    return searchUrl(input, searchEngine);
}

QString parentSiteDomain(const QString &host)
{
    QString h = host.trimmed().toLower();
    if (h.startsWith(QLatin1String("www.")))
        h = h.mid(4);
    if (h.isEmpty())
        return QString();
    QHostAddress addr;
    if (addr.setAddress(h) || h == QLatin1String("localhost"))
        return h;
    const QStringList parts = h.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.size() <= 2)
        return h;
    static const QSet<QString> twoLevel = {
        QStringLiteral("com.cn"), QStringLiteral("net.cn"), QStringLiteral("org.cn"),
        QStringLiteral("gov.cn"), QStringLiteral("edu.cn"), QStringLiteral("ac.cn"),
        QStringLiteral("com.hk"), QStringLiteral("com.tw"), QStringLiteral("com.au"),
        QStringLiteral("co.uk"), QStringLiteral("org.uk"), QStringLiteral("co.jp"),
        QStringLiteral("or.jp"), QStringLiteral("ne.jp"), QStringLiteral("co.kr"),
        QStringLiteral("com.sg"), QStringLiteral("com.br"), QStringLiteral("com.ru"),
        QStringLiteral("co.in"), QStringLiteral("com.mx")
    };
    const QString last2 = parts.mid(parts.size() - 2).join(QLatin1Char('.'));
    if (twoLevel.contains(last2) && parts.size() >= 3)
        return parts.mid(parts.size() - 3).join(QLatin1Char('.'));
    return parts.mid(parts.size() - 2).join(QLatin1Char('.'));
}

bool isSearchEngineDomain(const QString &host)
{
    QString h = host.trimmed().toLower();
    while (h.endsWith(QLatin1Char('.')))
        h.chop(1);
    if (h.isEmpty())
        return false;
    const auto under = [&h](const QString &domain) {
        return h == domain || h.endsWith(QLatin1Char('.') + domain);
    };
    if (under(QStringLiteral("bing.com")) || under(QStringLiteral("baidu.com"))
        || under(QStringLiteral("duckduckgo.com")))
        return true;
    // Google serves region-specific domains (google.com.hk, google.co.jp,
    // google.de, google.com.br, ...); match google.<tld> / google.co.<cc> /
    // google.com.<cc> only, never lookalikes such as google.evil.com.
    static const QRegularExpression googleRe(
        QStringLiteral("(^|\\.)google\\.(com\\.[a-z]{2}|co\\.[a-z]{2}|[a-z]{2,3})$"));
    return googleRe.match(h).hasMatch();
}

QString siteDisplayName(const QString &siteDomain)
{
    const QString d = siteDomain.trimmed().toLower();
    static const QHash<QString, QString> names = {
        {QStringLiteral("bilibili.com"), QStringLiteral("B站")},
        {QStringLiteral("baidu.com"), QStringLiteral("百度")},
        {QStringLiteral("zhihu.com"), QStringLiteral("知乎")},
        {QStringLiteral("weibo.com"), QStringLiteral("微博")},
        {QStringLiteral("github.com"), QStringLiteral("GitHub")},
        {QStringLiteral("google.com"), QStringLiteral("Google")},
        {QStringLiteral("youtube.com"), QStringLiteral("YouTube")},
        {QStringLiteral("qq.com"), QStringLiteral("QQ")},
        {QStringLiteral("taobao.com"), QStringLiteral("淘宝")},
        {QStringLiteral("jd.com"), QStringLiteral("京东")},
        {QStringLiteral("douyin.com"), QStringLiteral("抖音")},
        {QStringLiteral("toutiao.com"), QStringLiteral("今日头条")},
        {QStringLiteral("csdn.net"), QStringLiteral("CSDN")},
        {QStringLiteral("gitee.com"), QStringLiteral("Gitee")},
        {QStringLiteral("microsoft.com"), QStringLiteral("Microsoft")},
        {QStringLiteral("bing.com"), QStringLiteral("必应")},
        {QStringLiteral("163.com"), QStringLiteral("网易")},
        {QStringLiteral("sohu.com"), QStringLiteral("搜狐")},
        {QStringLiteral("sina.com.cn"), QStringLiteral("新浪")},
        {QStringLiteral("iqiyi.com"), QStringLiteral("爱奇艺")},
        {QStringLiteral("youku.com"), QStringLiteral("优酷")},
        {QStringLiteral("douban.com"), QStringLiteral("豆瓣")},
        {QStringLiteral("xiaohongshu.com"), QStringLiteral("小红书")},
        {QStringLiteral("wikipedia.org"), QStringLiteral("维基百科")},
        {QStringLiteral("stackoverflow.com"), QStringLiteral("Stack Overflow")},
        {QStringLiteral("npmjs.com"), QStringLiteral("npm")},
        {QStringLiteral("pypi.org"), QStringLiteral("PyPI")},
        {QStringLiteral("huggingface.co"), QStringLiteral("Hugging Face")},
        {QStringLiteral("openai.com"), QStringLiteral("OpenAI")},
        {QStringLiteral("deepseek.com"), QStringLiteral("DeepSeek")},
        {QStringLiteral("aliyun.com"), QStringLiteral("阿里云")},
        {QStringLiteral("aliyuncs.com"), QStringLiteral("阿里云")},
        {QStringLiteral("tencent.com"), QStringLiteral("腾讯")},
        {QStringLiteral("localhost"), QStringLiteral("本机")},
    };
    const auto it = names.constFind(d);
    if (it != names.constEnd())
        return it.value();
    return d;
}

} // namespace tb
