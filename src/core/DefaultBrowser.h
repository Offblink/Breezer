#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

namespace tb {

/// Registry backend for DefaultBrowser (HKCU subkeys). Tests inject an
/// in-memory implementation; production uses WinAssocRegistry.
class AssocRegistry
{
public:
    virtual ~AssocRegistry() = default;
    virtual bool keyExists(const QString &subKey) const = 0;
    virtual bool readString(const QString &subKey, const QString &name, QString *value) const = 0;
    virtual bool writeString(const QString &subKey, const QString &name, const QString &value) = 0;
    virtual bool deleteValue(const QString &subKey, const QString &name) = 0;
    virtual bool deleteTree(const QString &subKey) = 0;
};

class WinAssocRegistry : public AssocRegistry
{
public:
    bool keyExists(const QString &subKey) const override;
    bool readString(const QString &subKey, const QString &name, QString *value) const override;
    bool writeString(const QString &subKey, const QString &name, const QString &value) override;
    bool deleteValue(const QString &subKey, const QString &name) override;
    bool deleteTree(const QString &subKey) override;
};

struct DefaultBrowserProbe {
    QString exePath;
    bool urlProgIdExists = false;
    bool urlCommandMatches = false;
    QString urlCommand;
    bool htmlProgIdExists = false;
    bool htmlCommandMatches = false;
    QString htmlCommand;
    bool pdfProgIdExists = false;
    bool pdfCommandMatches = false;
    QString pdfCommand;
    bool capabilitiesExists = false;
    bool htmlAssociationDeclared = false;
    bool pdfAssociationDeclared = false;
    bool registeredAppExists = false;
    QString registeredAppValue;
    QString defaultHttpProgId;
    QString defaultHttpsProgId;
    bool defaultHttp = false;
    bool defaultHttps = false;
    QString htmlUserChoice;
    QString htmUserChoice;
    QString pdfUserChoice;
    QString pdfUserChoiceLatest;
    QString pdfDefaultProgId;
    bool pdfDefault = false;
    bool takeoverHtml = false;
    bool isDefault() const { return defaultHttp && defaultHttps; }
    QJsonObject toJson() const;
};

/// Per-user default-browser registration (HKCU only; never HKLM, never
/// overwrites the user's UserChoice). Registration creates the Breezer
/// URL/HTML ProgIDs + Capabilities + RegisteredApplications entry; making
/// Breezer the default is done through the Windows Settings deep link
/// (ms-settings:defaultapps?registeredAppUser=Breezer).
class DefaultBrowser
{
public:
    explicit DefaultBrowser(AssocRegistry *registry = nullptr);
    ~DefaultBrowser();

    void setRegistry(AssocRegistry *registry);

    static QString exePath();
    static QString urlProgId();
    static QString htmlProgId();
    static QString pdfProgId();
    static QString urlCommand(const QString &exePath);
    static QString htmlCommand(const QString &exePath);
    static QString pdfCommand(const QString &exePath);
    static QString capabilitiesKey();
    static QString registeredAppName();
    static QString urlAssocKey(const QString &protocol);

    /// Idempotently writes every capability key (HKCU). Returns false with
    /// *error set if any write failed.
    bool registerCapabilities(const QString &exePath, bool takeoverHtml, QString *error = nullptr);
    /// Adds/removes the optional .html/.htm association declarations.
    bool setTakeoverHtml(bool on, const QString &exePath, QString *error = nullptr);
    /// Removes every self-created key/value (never touches UserChoice).
    bool unregisterAll(QString *error = nullptr);
    DefaultBrowserProbe probe(const QString &exePath, bool takeoverHtml) const;
    /// Current UserChoice ProgId for "http"/"https" (empty when absent).
    QString defaultProgIdFor(const QString &protocol) const;

    /// Opens Windows Settings on the default-apps page for Breezer.
    static bool openDefaultAppsSettings();
    /// ShellExecute an ms-settings: URI (falls back if the parameterized form
    /// is rejected by the OS).
    static bool openSettingsUri(const QString &uri);

private:
    AssocRegistry *m_registry = nullptr;
    AssocRegistry *m_owned = nullptr;
};

// ---- single-instance forwarding messages (plain text lines) ----

struct SecondInstanceMessage {
    enum Kind { Activate, OpenUrl, OpenPath, NewTab, NewWindow, Settings };
    Kind kind = Activate;
    QString value;
};

/// URL allowed in single-instance forwarding / default-browser handoff:
/// http(s), breezer:// internal pages. No other schemes.
bool isAllowedForwardUrl(const QString &url);
QString formatSecondInstanceLine(SecondInstanceMessage::Kind kind, const QString &value);
QList<SecondInstanceMessage> parseSecondInstanceMessages(const QString &text);
/// Instance server name: fixed for the default profile, hashed per config dir
/// so scratch/test profiles can run side by side without joining the real app.
QString instanceServerName(const QString &configDir, bool defaultProfile);

} // namespace tb
