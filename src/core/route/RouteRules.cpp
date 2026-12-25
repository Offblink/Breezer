#include "core/route/RouteRules.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>
#include <QUrl>

namespace tb {

QString RouteRules::matchTypeName(RouteMatchType t)
{
    switch (t) {
    case RouteMatchType::Host: return QStringLiteral("host");
    case RouteMatchType::HostSuffix: return QStringLiteral("hostSuffix");
    case RouteMatchType::Keyword: return QStringLiteral("keyword");
    case RouteMatchType::Glob: return QStringLiteral("glob");
    case RouteMatchType::Regex: return QStringLiteral("regex");
    }
    return QStringLiteral("host");
}

QString RouteRules::scopeName(RouteScope s)
{
    switch (s) {
    case RouteScope::Document: return QStringLiteral("document");
    case RouteScope::Subresource: return QStringLiteral("subresource");
    case RouteScope::All: return QStringLiteral("all");
    }
    return QStringLiteral("document");
}

QString RouteRules::actionName(RouteAction a)
{
    switch (a) {
    case RouteAction::Block: return QStringLiteral("block");
    case RouteAction::LocalPage: return QStringLiteral("localPage");
    case RouteAction::LocalSite: return QStringLiteral("localSite");
    case RouteAction::Redirect: return QStringLiteral("redirect");
    }
    return QStringLiteral("block");
}

QString RouteRules::matchTypeLabel(RouteMatchType t)
{
    switch (t) {
    case RouteMatchType::Host: return QStringLiteral("主机");
    case RouteMatchType::HostSuffix: return QStringLiteral("主机后缀");
    case RouteMatchType::Keyword: return QStringLiteral("关键字");
    case RouteMatchType::Glob: return QStringLiteral("Glob");
    case RouteMatchType::Regex: return QStringLiteral("正则");
    }
    return QStringLiteral("主机");
}

QString RouteRules::actionLabel(RouteAction a)
{
    switch (a) {
    case RouteAction::Block: return QStringLiteral("屏蔽");
    case RouteAction::LocalPage: return QStringLiteral("本地页面");
    case RouteAction::LocalSite: return QStringLiteral("本地站点");
    case RouteAction::Redirect: return QStringLiteral("重定向");
    }
    return QStringLiteral("屏蔽");
}

bool RouteRules::parseMatchType(const QString &s, RouteMatchType *out)
{
    if (!out)
        return false;
    if (s == QLatin1String("host")) { *out = RouteMatchType::Host; return true; }
    if (s == QLatin1String("hostSuffix")) { *out = RouteMatchType::HostSuffix; return true; }
    if (s == QLatin1String("keyword")) { *out = RouteMatchType::Keyword; return true; }
    if (s == QLatin1String("glob")) { *out = RouteMatchType::Glob; return true; }
    if (s == QLatin1String("regex")) { *out = RouteMatchType::Regex; return true; }
    return false;
}

bool RouteRules::parseScope(const QString &s, RouteScope *out)
{
    if (!out)
        return false;
    if (s == QLatin1String("document")) { *out = RouteScope::Document; return true; }
    if (s == QLatin1String("subresource")) { *out = RouteScope::Subresource; return true; }
    if (s == QLatin1String("all")) { *out = RouteScope::All; return true; }
    return false;
}

bool RouteRules::parseAction(const QString &s, RouteAction *out)
{
    if (!out)
        return false;
    if (s == QLatin1String("block")) { *out = RouteAction::Block; return true; }
    if (s == QLatin1String("localPage")) { *out = RouteAction::LocalPage; return true; }
    if (s == QLatin1String("localSite")) { *out = RouteAction::LocalSite; return true; }
    if (s == QLatin1String("redirect")) { *out = RouteAction::Redirect; return true; }
    return false;
}

QString RouteRules::newRuleId()
{
    static int counter = 0;
    return QStringLiteral("r-%1-%2")
        .arg(QDateTime::currentMSecsSinceEpoch(), 0, 16)
        .arg(++counter);
}

QJsonObject RouteRule::toJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("enabled"), enabled);
    obj.insert(QStringLiteral("match"), RouteRules::matchTypeName(match));
    obj.insert(QStringLiteral("pattern"), pattern);
    obj.insert(QStringLiteral("scope"), RouteRules::scopeName(scope));
    obj.insert(QStringLiteral("action"), RouteRules::actionName(action));
    if (action != RouteAction::Block)
        obj.insert(QStringLiteral("target"), target);
    if (action == RouteAction::LocalSite)
        obj.insert(QStringLiteral("fallback"),
                   fallback.isEmpty() ? QStringLiteral("index.html") : fallback);
    return obj;
}

bool RouteRule::fromJson(const QJsonObject &obj, RouteRule *out, QString *error)
{
    if (!out) {
        if (error)
            *error = QStringLiteral("null output");
        return false;
    }
    RouteRule r;
    r.id = obj.value(QStringLiteral("id")).toString().trimmed();
    if (r.id.isEmpty())
        r.id = RouteRules::newRuleId();
    r.enabled = obj.value(QStringLiteral("enabled")).toBool(true);
    if (!RouteRules::parseMatchType(obj.value(QStringLiteral("match")).toString(), &r.match)) {
        if (error)
            *error = QStringLiteral("rule %1: invalid match type").arg(r.id);
        return false;
    }
    r.pattern = obj.value(QStringLiteral("pattern")).toString();
    if (!RouteRules::parseScope(obj.value(QStringLiteral("scope")).toString(), &r.scope)) {
        if (error)
            *error = QStringLiteral("rule %1: invalid scope").arg(r.id);
        return false;
    }
    if (!RouteRules::parseAction(obj.value(QStringLiteral("action")).toString(), &r.action)) {
        if (error)
            *error = QStringLiteral("rule %1: invalid action").arg(r.id);
        return false;
    }
    r.target = obj.value(QStringLiteral("target")).toString();
    r.fallback = obj.value(QStringLiteral("fallback")).toString(QStringLiteral("index.html"));
    if (r.fallback.isEmpty())
        r.fallback = QStringLiteral("index.html");
    *out = r;
    return true;
}

bool RouteRules::load(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.exists()) {
        m_rules.clear();
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("cannot read %1: %2").arg(path, file.errorString());
        return false;
    }
    return loadFromJson(file.readAll(), error);
}

bool RouteRules::save(const QString &path, QString *error) const
{
    const QFileInfo fi(path);
    if (!QDir().mkpath(fi.absolutePath())) {
        if (error)
            *error = QStringLiteral("cannot create directory for %1").arg(path);
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    file.write(toJson());
    file.close();
    return true;
}

bool RouteRules::loadFromJson(const QByteArray &json, QString *error)
{
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("routing.json: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("version"))
        && root.value(QStringLiteral("version")).toInt() != 1) {
        if (error)
            *error = QStringLiteral("routing.json: unsupported version %1")
                         .arg(root.value(QStringLiteral("version")).toInt());
        return false;
    }
    const QJsonValue rulesValue = root.value(QStringLiteral("rules"));
    if (!rulesValue.isArray()) {
        if (error)
            *error = QStringLiteral("routing.json: \"rules\" must be an array");
        return false;
    }
    QList<RouteRule> parsed;
    const QJsonArray arr = rulesValue.toArray();
    for (const QJsonValue &v : arr) {
        if (!v.isObject())
            continue;
        RouteRule r;
        QString ruleError;
        if (!RouteRule::fromJson(v.toObject(), &r, &ruleError)) {
            if (error)
                *error = ruleError;
            continue;
        }
        parsed.append(r);
    }
    m_rules = parsed;
    return true;
}

QByteArray RouteRules::toJson() const
{
    QJsonArray arr;
    for (const RouteRule &r : m_rules)
        arr.append(r.toJson());
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("rules"), arr);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool RouteRules::hasActiveRules() const
{
    if (!m_enabled)
        return false;
    for (const RouteRule &r : m_rules) {
        if (r.enabled)
            return true;
    }
    return false;
}

bool RouteRules::ruleScopeMatches(RouteScope scope, bool document)
{
    switch (scope) {
    case RouteScope::All: return true;
    case RouteScope::Document: return document;
    case RouteScope::Subresource: return !document;
    }
    return false;
}

bool RouteRules::ruleMatches(const RouteRule &rule, const QString &url)
{
    const QUrl u(url);
    const QString pattern = rule.pattern.trimmed();
    if (pattern.isEmpty())
        return false;
    switch (rule.match) {
    case RouteMatchType::Host:
        return !u.host().isEmpty() && u.host().compare(pattern, Qt::CaseInsensitive) == 0;
    case RouteMatchType::HostSuffix: {
        QString suffix = pattern.toLower();
        while (suffix.startsWith(QLatin1Char('.')))
            suffix.remove(0, 1);
        const QString host = u.host().toLower();
        if (host.isEmpty() || suffix.isEmpty())
            return false;
        return host == suffix || host.endsWith(QLatin1Char('.') + suffix);
    }
    case RouteMatchType::Keyword:
        return url.contains(pattern, Qt::CaseInsensitive);
    case RouteMatchType::Glob: {
        const QRegularExpression re(globToRegexPattern(pattern),
                                    QRegularExpression::CaseInsensitiveOption);
        if (!re.isValid())
            return false;
        return re.match(url).hasMatch();
    }
    case RouteMatchType::Regex: {
        const QRegularExpression re(pattern);
        if (!re.isValid())
            return false;
        return re.match(url).hasMatch();
    }
    }
    return false;
}

QString RouteRules::globToRegexPattern(const QString &glob)
{
    QString out;
    out.reserve(glob.size() * 2 + 2);
    out.append(QLatin1Char('^'));
    QString literal;
    auto flushLiteral = [&]() {
        if (!literal.isEmpty()) {
            out.append(QRegularExpression::escape(literal));
            literal.clear();
        }
    };
    for (const QChar c : glob) {
        if (c == QLatin1Char('*')) {
            flushLiteral();
            out.append(QStringLiteral(".*"));
        } else if (c == QLatin1Char('?')) {
            flushLiteral();
            out.append(QLatin1Char('.'));
        } else {
            literal.append(c);
        }
    }
    flushLiteral();
    out.append(QLatin1Char('$'));
    return out;
}

const RouteRule *RouteRules::match(const QString &url, bool document) const
{
    if (!m_enabled)
        return nullptr;
    for (const RouteRule &rule : m_rules) {
        if (!rule.enabled)
            continue;
        if (!ruleScopeMatches(rule.scope, document))
            continue;
        if (rule.action == RouteAction::Redirect && !document)
            continue;
        if (ruleMatches(rule, url))
            return &rule;
    }
    return nullptr;
}

RouteTestResult RouteRules::test(const QString &url, bool document) const
{
    RouteTestResult result;
    result.url = url;
    result.enabled = m_enabled;
    if (!m_enabled)
        return result;
    const RouteRule *rule = match(url, document);
    if (!rule)
        return result;
    result.matched = true;
    result.ruleId = rule->id;
    result.match = rule->match;
    result.pattern = rule->pattern;
    result.scope = rule->scope;
    result.action = rule->action;
    result.target = rule->action == RouteAction::Redirect
        ? expandPlaceholders(rule->target, url, rule->id, false)
        : rule->target;
    result.fallback = rule->fallback;
    return result;
}

bool RouteRules::validateRule(const RouteRule &rule, QString *error, bool checkPaths)
{
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (rule.pattern.trimmed().isEmpty())
        return fail(QStringLiteral("匹配模式不能为空"));
    if (rule.pattern.size() > 1024)
        return fail(QStringLiteral("匹配模式过长"));
    switch (rule.match) {
    case RouteMatchType::Host:
    case RouteMatchType::HostSuffix:
        if (rule.pattern.contains(QLatin1Char('/')) || rule.pattern.contains(QLatin1Char(' ')))
            return fail(QStringLiteral("主机模式不能包含路径或空格"));
        if (rule.pattern.trimmed().contains(QLatin1Char('*')))
            return fail(QStringLiteral("主机模式不支持通配符；请选择主机后缀或 Glob"));
        break;
    case RouteMatchType::Keyword:
        break;
    case RouteMatchType::Glob: {
        const QRegularExpression re(globToRegexPattern(rule.pattern));
        if (!re.isValid())
            return fail(QStringLiteral("Glob 模式无效：%1").arg(re.errorString()));
        break;
    }
    case RouteMatchType::Regex: {
        const QRegularExpression re(rule.pattern);
        if (!re.isValid())
            return fail(QStringLiteral("正则表达式无效：%1").arg(re.errorString()));
        // Heuristic guard against catastrophic backtracking: PCRE2 has no
        // per-match timeout in Qt, so reject nested quantifiers up front.
        static const QRegularExpression nested(
            QStringLiteral("\\([^)]*[+*][^)]*\\)\\s*[+*{]"));
        if (nested.match(rule.pattern).hasMatch())
            return fail(QStringLiteral("正则包含嵌套量词，可能造成回溯超时"));
        break;
    }
    }
    switch (rule.action) {
    case RouteAction::Block:
        break;
    case RouteAction::LocalSite:
        if (rule.target.trimmed().isEmpty())
            return fail(QStringLiteral("本地站点需要目标目录"));
        if (checkPaths) {
            const QFileInfo fi(rule.target);
            if (!fi.exists() || !fi.isDir())
                return fail(QStringLiteral("本地站点目录不存在：%1").arg(rule.target));
        }
        break;
    case RouteAction::LocalPage:
        if (rule.target.trimmed().isEmpty())
            return fail(QStringLiteral("本地页面需要目标 HTML 文件"));
        if (checkPaths) {
            const QFileInfo fi(rule.target);
            if (!fi.exists() || !fi.isFile())
                return fail(QStringLiteral("本地页面文件不存在：%1").arg(rule.target));
        }
        break;
    case RouteAction::Redirect: {
        if (rule.target.trimmed().isEmpty())
            return fail(QStringLiteral("重定向需要目标 URL"));
        QString probe = rule.target;
        probe.remove(QStringLiteral("{{HOST}}"));
        probe.remove(QStringLiteral("{{URL}}"));
        probe.remove(QStringLiteral("{{RULE}}"));
        const QUrl u(probe);
        if (!u.scheme().isEmpty() && u.scheme() != QLatin1String("http")
            && u.scheme() != QLatin1String("https")) {
            return fail(QStringLiteral("重定向目标必须是 http/https URL"));
        }
        break;
    }
    }
    return true;
}

QString RouteRules::expandPlaceholders(const QString &tmpl, const QString &url,
                                       const QString &ruleId, bool htmlEscape)
{
    const QUrl u(url);
    QString host = u.host();
    QString urlText = url;
    QString rule = ruleId;
    if (htmlEscape) {
        auto escape = [](QString &s) {
            s.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
            s.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
            s.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
            s.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
            s.replace(QLatin1Char('\''), QStringLiteral("&#39;"));
        };
        escape(host);
        escape(urlText);
        escape(rule);
    }
    QString out = tmpl;
    out.replace(QStringLiteral("{{HOST}}"), host);
    out.replace(QStringLiteral("{{URL}}"), urlText);
    out.replace(QStringLiteral("{{RULE}}"), rule);
    return out;
}

QString RouteRules::stripQuery(const QString &url)
{
    int cut = url.indexOf(QLatin1Char('?'));
    const int hash = url.indexOf(QLatin1Char('#'));
    if (hash >= 0 && (cut < 0 || hash < cut))
        cut = hash;
    return cut >= 0 ? url.left(cut) : url;
}

} // namespace tb
