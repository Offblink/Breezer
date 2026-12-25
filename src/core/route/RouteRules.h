#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace tb {

enum class RouteMatchType { Host, HostSuffix, Keyword, Glob, Regex };
enum class RouteScope { Document, Subresource, All };
enum class RouteAction { Block, LocalPage, LocalSite, Redirect };

struct RouteRule {
    QString id;
    bool enabled = true;
    RouteMatchType match = RouteMatchType::Host;
    QString pattern;
    RouteScope scope = RouteScope::Document;
    RouteAction action = RouteAction::Block;
    QString target;
    QString fallback = QStringLiteral("index.html");

    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &obj, RouteRule *out, QString *error = nullptr);
};

struct RouteTestResult {
    bool matched = false;
    bool enabled = true;
    QString url;
    QString ruleId;
    RouteMatchType match = RouteMatchType::Host;
    QString pattern;
    RouteScope scope = RouteScope::Document;
    RouteAction action = RouteAction::Block;
    QString target;
    QString fallback;
};

// routing.json model (version 1): ordered rules, first match wins.
// Pure value type; matching does no I/O so it can be unit tested.
class RouteRules
{
public:
    static QString matchTypeName(RouteMatchType t);
    static QString scopeName(RouteScope s);
    static QString actionName(RouteAction a);
    static QString matchTypeLabel(RouteMatchType t);
    static QString actionLabel(RouteAction a);
    static bool parseMatchType(const QString &s, RouteMatchType *out);
    static bool parseScope(const QString &s, RouteScope *out);
    static bool parseAction(const QString &s, RouteAction *out);

    bool load(const QString &path, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;
    bool loadFromJson(const QByteArray &json, QString *error = nullptr);
    QByteArray toJson() const;

    void setEnabled(bool on) { m_enabled = on; }
    bool enabled() const { return m_enabled; }
    const QList<RouteRule> &rules() const { return m_rules; }
    void setRules(const QList<RouteRule> &rules) { m_rules = rules; }
    bool hasActiveRules() const;

    // First matching enabled rule for url. document=true means a main
    // document / iframe navigation; redirect rules only apply to documents.
    const RouteRule *match(const QString &url, bool document) const;
    RouteTestResult test(const QString &url, bool document = true) const;

    static bool validateRule(const RouteRule &rule, QString *error = nullptr,
                             bool checkPaths = true);
    static bool ruleMatches(const RouteRule &rule, const QString &url);
    static bool ruleScopeMatches(RouteScope scope, bool document);
    static QString globToRegexPattern(const QString &glob);
    static QString expandPlaceholders(const QString &tmpl, const QString &url,
                                      const QString &ruleId, bool htmlEscape);
    static QString stripQuery(const QString &url);
    static QString newRuleId();

private:
    bool m_enabled = true;
    QList<RouteRule> m_rules;
};

} // namespace tb
