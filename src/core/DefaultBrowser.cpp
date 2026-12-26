#include "core/DefaultBrowser.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QStringList>
#include <QUrl>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

namespace tb {

namespace {

bool queryHkcu(const QString &subKey, const QString &name, QString *value)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, KEY_READ, &key)
        != ERROR_SUCCESS)
        return false;
    const std::wstring valueName = name.toStdWString();
    LPCWSTR namePtr = valueName.empty() ? nullptr : valueName.c_str();
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key, namePtr, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS) {
        RegCloseKey(key);
        return false;
    }
    QByteArray buffer(static_cast<int>(size), 0);
    rc = RegQueryValueExW(key, namePtr, nullptr, &type,
                          reinterpret_cast<LPBYTE>(buffer.data()), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS)
        return false;
    const int wchars = static_cast<int>(size / sizeof(wchar_t));
    QString text = QString::fromWCharArray(
        reinterpret_cast<const wchar_t *>(buffer.constData()), wchars);
    while (text.endsWith(QChar('\0')))
        text.chop(1);
    if (value)
        *value = text;
    return true;
}

bool writeHkcu(const QString &subKey, const QString &name, const QString &value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr)
        != ERROR_SUCCESS)
        return false;
    const std::wstring valueName = name.toStdWString();
    LPCWSTR namePtr = valueName.empty() ? nullptr : valueName.c_str();
    const std::wstring data = value.toStdWString();
    const LONG rc = RegSetValueExW(key, namePtr, 0, REG_SZ,
                                   reinterpret_cast<const BYTE *>(data.c_str()),
                                   static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool removeHkcuValue(const QString &subKey, const QString &name)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, KEY_SET_VALUE, &key)
        != ERROR_SUCCESS)
        return true;
    const std::wstring valueName = name.toStdWString();
    LPCWSTR namePtr = valueName.empty() ? nullptr : valueName.c_str();
    const LONG rc = RegDeleteValueW(key, namePtr);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
}

bool removeHkcuTree(const QString &subKey)
{
    const LONG rc = RegDeleteTreeW(HKEY_CURRENT_USER, subKey.toStdWString().c_str());
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND;
}

bool sameCommand(const QString &a, const QString &b)
{
    return !a.isEmpty() && QString::compare(a, b, Qt::CaseInsensitive) == 0;
}

} // namespace

// ---------------- WinAssocRegistry ----------------

bool WinAssocRegistry::keyExists(const QString &subKey) const
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, KEY_READ, &key)
        != ERROR_SUCCESS)
        return false;
    RegCloseKey(key);
    return true;
}

bool WinAssocRegistry::readString(const QString &subKey, const QString &name, QString *value) const
{
    return queryHkcu(subKey, name, value);
}

bool WinAssocRegistry::writeString(const QString &subKey, const QString &name,
                                   const QString &value)
{
    return writeHkcu(subKey, name, value);
}

bool WinAssocRegistry::deleteValue(const QString &subKey, const QString &name)
{
    return removeHkcuValue(subKey, name);
}

bool WinAssocRegistry::deleteTree(const QString &subKey)
{
    return removeHkcuTree(subKey);
}

// ---------------- DefaultBrowser ----------------

DefaultBrowser::DefaultBrowser(AssocRegistry *registry)
{
    if (registry) {
        m_registry = registry;
    } else {
        m_owned = new WinAssocRegistry();
        m_registry = m_owned;
    }
}

DefaultBrowser::~DefaultBrowser()
{
    delete m_owned;
    m_owned = nullptr;
    m_registry = nullptr;
}

void DefaultBrowser::setRegistry(AssocRegistry *registry)
{
    if (!registry)
        return;
    delete m_owned;
    m_owned = nullptr;
    m_registry = registry;
}

QString DefaultBrowser::exePath()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

QString DefaultBrowser::urlProgId()
{
    return QStringLiteral("Breezer.URL");
}

QString DefaultBrowser::htmlProgId()
{
    return QStringLiteral("Breezer.html");
}

QString DefaultBrowser::pdfProgId()
{
    return QStringLiteral("Breezer.pdf");
}

QString DefaultBrowser::urlCommand(const QString &exePath)
{
    if (exePath.trimmed().isEmpty())
        return {};
    return QLatin1Char('"') + QDir::toNativeSeparators(exePath)
        + QStringLiteral("\" --open-url \"%1\"");
}

QString DefaultBrowser::htmlCommand(const QString &exePath)
{
    if (exePath.trimmed().isEmpty())
        return {};
    return QLatin1Char('"') + QDir::toNativeSeparators(exePath)
        + QStringLiteral("\" --open \"%1\"");
}

QString DefaultBrowser::pdfCommand(const QString &exePath)
{
    return htmlCommand(exePath);
}

QString DefaultBrowser::capabilitiesKey()
{
    return QStringLiteral("Software\\Breezer\\Capabilities");
}

QString DefaultBrowser::registeredAppName()
{
    return QStringLiteral("Breezer");
}

QString DefaultBrowser::urlAssocKey(const QString &protocol)
{
    return QStringLiteral("Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\")
        + protocol;
}

bool DefaultBrowser::registerCapabilities(const QString &exePath, bool takeoverHtml, QString *error)
{
    if (exePath.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("无法确定 Breezer.exe 路径");
        return false;
    }
    const QString nativeExe = QDir::toNativeSeparators(exePath);
    const QString quotedExe = QLatin1Char('"') + nativeExe + QLatin1Char('"');
    const QString icon = quotedExe + QStringLiteral(",0");
    bool ok = true;

    // Breezer.URL
    const QString urlKey = QStringLiteral("Software\\Classes\\") + urlProgId();
    ok = m_registry->writeString(urlKey, QString(), QStringLiteral("Breezer 文档")) && ok;
    ok = m_registry->writeString(urlKey, QStringLiteral("URL Protocol"), QString()) && ok;
    ok = m_registry->writeString(urlKey, QStringLiteral("DefaultIcon"), icon) && ok;
    ok = m_registry->writeString(urlKey + QStringLiteral("\\shell\\open\\command"), QString(),
                                 urlCommand(nativeExe)) && ok;

    // Breezer.html (ProgID exists even when .html takeover is off, so
    // opting in later never needs a separate registration pass).
    const QString htmlKey = QStringLiteral("Software\\Classes\\") + htmlProgId();
    ok = m_registry->writeString(htmlKey, QString(), QStringLiteral("Breezer HTML 文档")) && ok;
    ok = m_registry->writeString(htmlKey, QStringLiteral("DefaultIcon"), icon) && ok;
    ok = m_registry->writeString(htmlKey + QStringLiteral("\\shell\\open\\command"), QString(),
                                 htmlCommand(nativeExe)) && ok;

    // Breezer.pdf (declared in Open With even when PDF default takeover is off).
    const QString pdfKey = QStringLiteral("Software\\Classes\\") + pdfProgId();
    ok = m_registry->writeString(pdfKey, QString(), QStringLiteral("Breezer PDF 文档")) && ok;
    ok = m_registry->writeString(pdfKey, QStringLiteral("FriendlyTypeName"),
                                 QStringLiteral("Breezer PDF 文档")) && ok;
    ok = m_registry->writeString(pdfKey, QStringLiteral("DefaultIcon"), icon) && ok;
    ok = m_registry->writeString(pdfKey + QStringLiteral("\\shell\\open\\command"), QString(),
                                 pdfCommand(nativeExe)) && ok;

    // Capabilities
    const QString cap = capabilitiesKey();
    ok = m_registry->writeString(cap, QStringLiteral("ApplicationName"),
                                 QStringLiteral("Breezer")) && ok;
    ok = m_registry->writeString(cap, QStringLiteral("ApplicationDescription"),
                                 QStringLiteral("清风般的 Windows 11 浏览器")) && ok;
    ok = m_registry->writeString(cap, QStringLiteral("ApplicationIcon"), icon) && ok;
    ok = m_registry->writeString(cap + QStringLiteral("\\URLAssociations"),
                                 QStringLiteral("http"), urlProgId()) && ok;
    ok = m_registry->writeString(cap + QStringLiteral("\\URLAssociations"),
                                 QStringLiteral("https"), urlProgId()) && ok;
    ok = m_registry->writeString(cap + QStringLiteral("\\FileAssociations"),
                                 QStringLiteral(".pdf"), pdfProgId()) && ok;
    ok = m_registry->writeString(QStringLiteral("Software\\Classes\\.pdf\\OpenWithProgids"),
                                 pdfProgId(), QString()) && ok;
    ok = m_registry->writeString(QStringLiteral("Software\\RegisteredApplications"),
                                 registeredAppName(),
                                 QStringLiteral("Software\\Breezer\\Capabilities")) && ok;

    // Optional .html/.htm FileAssociations + OpenWithProgids
    const bool htmlOk = setTakeoverHtml(takeoverHtml, nativeExe, error);
    ok = ok && htmlOk;

    if (!ok && error && error->isEmpty())
        *error = QStringLiteral("写入 HKCU 默认浏览器能力键失败");
    return ok;
}

bool DefaultBrowser::setTakeoverHtml(bool on, const QString &exePath, QString *error)
{
    const QString capFiles = capabilitiesKey() + QStringLiteral("\\FileAssociations");
    bool ok = true;
    for (const QString &ext : {QStringLiteral(".html"), QStringLiteral(".htm")}) {
        const QString openWith =
            QStringLiteral("Software\\Classes\\") + ext + QStringLiteral("\\OpenWithProgids");
        if (on) {
            ok = m_registry->writeString(capFiles, ext, htmlProgId()) && ok;
            ok = m_registry->writeString(openWith, htmlProgId(), QString()) && ok;
        } else {
            ok = m_registry->deleteValue(capFiles, ext) && ok;
            ok = m_registry->deleteValue(openWith, htmlProgId()) && ok;
        }
    }
    if (!ok && error)
        *error = QStringLiteral("更新 .html/.htm 关联声明失败");
    return ok;
}

bool DefaultBrowser::unregisterAll(QString *error)
{
    bool ok = true;
    ok = m_registry->deleteTree(QStringLiteral("Software\\Classes\\") + urlProgId()) && ok;
    ok = m_registry->deleteTree(QStringLiteral("Software\\Classes\\") + htmlProgId()) && ok;
    ok = m_registry->deleteTree(QStringLiteral("Software\\Classes\\") + pdfProgId()) && ok;
    ok = m_registry->deleteValue(capabilitiesKey() + QStringLiteral("\\FileAssociations"),
                                 QStringLiteral(".pdf")) && ok;
    ok = m_registry->deleteValue(QStringLiteral("Software\\Classes\\.pdf\\OpenWithProgids"),
                                 pdfProgId()) && ok;
    ok = m_registry->deleteTree(QStringLiteral("Software\\Breezer")) && ok;
    ok = m_registry->deleteValue(QStringLiteral("Software\\RegisteredApplications"),
                                 registeredAppName()) && ok;
    for (const QString &ext : {QStringLiteral(".html"), QStringLiteral(".htm")}) {
        const QString openWith =
            QStringLiteral("Software\\Classes\\") + ext + QStringLiteral("\\OpenWithProgids");
        ok = m_registry->deleteValue(openWith, htmlProgId()) && ok;
    }
    if (!ok && error)
        *error = QStringLiteral("清理 HKCU 关联键失败");
    return ok;
}

DefaultBrowserProbe DefaultBrowser::probe(const QString &exePath, bool takeoverHtml) const
{
    DefaultBrowserProbe p;
    p.exePath = QDir::toNativeSeparators(exePath);
    p.takeoverHtml = takeoverHtml;

    const QString urlKey = QStringLiteral("Software\\Classes\\") + urlProgId();
    p.urlProgIdExists = m_registry->keyExists(urlKey);
    p.urlCommand = [&]() {
        QString v;
        m_registry->readString(urlKey + QStringLiteral("\\shell\\open\\command"), QString(), &v);
        return v;
    }();
    p.urlCommandMatches = sameCommand(p.urlCommand, urlCommand(p.exePath));

    const QString htmlKey = QStringLiteral("Software\\Classes\\") + htmlProgId();
    p.htmlProgIdExists = m_registry->keyExists(htmlKey);
    p.htmlCommand = [&]() {
        QString v;
        m_registry->readString(htmlKey + QStringLiteral("\\shell\\open\\command"), QString(), &v);
        return v;
    }();
    p.htmlCommandMatches = sameCommand(p.htmlCommand, htmlCommand(p.exePath));

    const QString pdfKey = QStringLiteral("Software\\Classes\\") + pdfProgId();
    p.pdfProgIdExists = m_registry->keyExists(pdfKey);
    p.pdfCommand = [&]() {
        QString v;
        m_registry->readString(pdfKey + QStringLiteral("\\shell\\open\\command"), QString(), &v);
        return v;
    }();
    p.pdfCommandMatches = sameCommand(p.pdfCommand, pdfCommand(p.exePath));

    p.capabilitiesExists = m_registry->keyExists(capabilitiesKey());
    {
        QString declared;
        p.htmlAssociationDeclared =
            m_registry->readString(capabilitiesKey() + QStringLiteral("\\FileAssociations"),
                                    QStringLiteral(".html"), &declared)
            && declared == htmlProgId();
    }
    {
        QString declared;
        const bool capDeclared =
            m_registry->readString(capabilitiesKey() + QStringLiteral("\\FileAssociations"),
                                    QStringLiteral(".pdf"), &declared)
            && declared == pdfProgId();
        QString openWith;
        const bool openWithDeclared =
            m_registry->readString(QStringLiteral("Software\\Classes\\.pdf\\OpenWithProgids"),
                                   pdfProgId(), &openWith);
        p.pdfAssociationDeclared = capDeclared && openWithDeclared;
    }
    p.registeredAppExists = m_registry->readString(
        QStringLiteral("Software\\RegisteredApplications"), registeredAppName(),
        &p.registeredAppValue);

    p.defaultHttpProgId = defaultProgIdFor(QStringLiteral("http"));
    p.defaultHttpsProgId = defaultProgIdFor(QStringLiteral("https"));
    p.defaultHttp = p.defaultHttpProgId.compare(urlProgId(), Qt::CaseInsensitive) == 0;
    p.defaultHttps = p.defaultHttpsProgId.compare(urlProgId(), Qt::CaseInsensitive) == 0;

    auto fileChoice = [&](const QString &ext) {
        QString progId;
        m_registry->readString(
            QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\")
                + ext + QStringLiteral("\\UserChoice"),
            QStringLiteral("ProgId"), &progId);
        return progId;
    };
    p.htmlUserChoice = fileChoice(QStringLiteral(".html"));
    p.htmUserChoice = fileChoice(QStringLiteral(".htm"));

    p.pdfUserChoice = fileChoice(QStringLiteral(".pdf"));
    QString latest;
    m_registry->readString(
        QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\")
            + QStringLiteral(".pdf\\UserChoiceLatest\\ProgId"),
        QStringLiteral("ProgId"), &latest);
    p.pdfUserChoiceLatest = latest;
    if (!p.pdfUserChoiceLatest.isEmpty()) {
        p.pdfDefaultProgId = p.pdfUserChoiceLatest;
    } else if (!p.pdfUserChoice.isEmpty()) {
        p.pdfDefaultProgId = p.pdfUserChoice;
    } else {
        QString classDefault;
        m_registry->readString(QStringLiteral("Software\\Classes\\.pdf"), QString(),
                               &classDefault);
        p.pdfDefaultProgId = classDefault;
    }
    p.pdfDefault = p.pdfDefaultProgId.compare(pdfProgId(), Qt::CaseInsensitive) == 0;
    return p;
}

QString DefaultBrowser::defaultProgIdFor(const QString &protocol) const
{
    QString progId;
    m_registry->readString(urlAssocKey(protocol) + QStringLiteral("\\UserChoice"),
                           QStringLiteral("ProgId"), &progId);
    return progId;
}

bool DefaultBrowser::openDefaultAppsSettings()
{
    if (openSettingsUri(QStringLiteral(
            "ms-settings:defaultapps?registeredAppUser=Breezer")))
        return true;
    return openSettingsUri(QStringLiteral("ms-settings:defaultapps"));
}

bool DefaultBrowser::openSettingsUri(const QString &uri)
{
    const HINSTANCE rc = ShellExecuteW(nullptr, L"open", uri.toStdWString().c_str(), nullptr,
                                       nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<qintptr>(rc) > 32;
}

QJsonObject DefaultBrowserProbe::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("exePath"), exePath);
    o.insert(QStringLiteral("urlProgId"), DefaultBrowser::urlProgId());
    o.insert(QStringLiteral("urlProgIdExists"), urlProgIdExists);
    o.insert(QStringLiteral("urlCommand"), urlCommand);
    o.insert(QStringLiteral("urlCommandMatches"), urlCommandMatches);
    o.insert(QStringLiteral("htmlProgIdExists"), htmlProgIdExists);
    o.insert(QStringLiteral("htmlCommand"), htmlCommand);
    o.insert(QStringLiteral("htmlCommandMatches"), htmlCommandMatches);
    o.insert(QStringLiteral("pdfProgId"), DefaultBrowser::pdfProgId());
    o.insert(QStringLiteral("pdfProgIdExists"), pdfProgIdExists);
    o.insert(QStringLiteral("pdfCommand"), pdfCommand);
    o.insert(QStringLiteral("pdfCommandMatches"), pdfCommandMatches);
    o.insert(QStringLiteral("capabilitiesExists"), capabilitiesExists);
    o.insert(QStringLiteral("htmlAssociationDeclared"), htmlAssociationDeclared);
    o.insert(QStringLiteral("pdfAssociationDeclared"), pdfAssociationDeclared);
    o.insert(QStringLiteral("registeredAppExists"), registeredAppExists);
    o.insert(QStringLiteral("registeredAppValue"), registeredAppValue);
    o.insert(QStringLiteral("defaultHttpProgId"), defaultHttpProgId);
    o.insert(QStringLiteral("defaultHttpsProgId"), defaultHttpsProgId);
    o.insert(QStringLiteral("defaultHttp"), defaultHttp);
    o.insert(QStringLiteral("defaultHttps"), defaultHttps);
    o.insert(QStringLiteral("htmlUserChoice"), htmlUserChoice);
    o.insert(QStringLiteral("htmUserChoice"), htmUserChoice);
    o.insert(QStringLiteral("pdfUserChoice"), pdfUserChoice);
    o.insert(QStringLiteral("pdfUserChoiceLatest"), pdfUserChoiceLatest);
    o.insert(QStringLiteral("pdfDefaultProgId"), pdfDefaultProgId);
    o.insert(QStringLiteral("pdfDefault"), pdfDefault);
    o.insert(QStringLiteral("takeoverHtml"), takeoverHtml);
    o.insert(QStringLiteral("isDefault"), isDefault());
    return o;
}

// ---------------- single-instance messages ----------------

bool isAllowedForwardUrl(const QString &url)
{
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 8192)
        return false;
    for (const QChar ch : trimmed) {
        if (ch.unicode() < 0x20)
            return false;
    }
    const QUrl u(trimmed);
    if (!u.isValid())
        return false;
    const QString scheme = u.scheme().toLower();
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https"))
        return !u.host().isEmpty();
    if (scheme == QLatin1String("breezer"))
        return !trimmed.mid(QStringLiteral("breezer://").size()).isEmpty();
    if (scheme == QLatin1String("tenderbrowser"))
        return !trimmed.mid(QStringLiteral("tenderbrowser://").size()).isEmpty();
    return false;
}

QString formatSecondInstanceLine(SecondInstanceMessage::Kind kind, const QString &value)
{
    switch (kind) {
    case SecondInstanceMessage::OpenUrl:
        return QStringLiteral("open-url:") + value;
    case SecondInstanceMessage::OpenPath:
        return QStringLiteral("open:") + value;
    case SecondInstanceMessage::NewTab:
        return QStringLiteral("new-tab:") + value;
    case SecondInstanceMessage::NewWindow:
        return QStringLiteral("new-window:") + value;
    case SecondInstanceMessage::Settings:
        return QStringLiteral("settings");
    case SecondInstanceMessage::Activate:
    default:
        return QStringLiteral("activate");
    }
}

QList<SecondInstanceMessage> parseSecondInstanceMessages(const QString &text)
{
    QList<SecondInstanceMessage> out;
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        SecondInstanceMessage m;
        if (line == QLatin1String("activate")) {
            m.kind = SecondInstanceMessage::Activate;
        } else if (line == QLatin1String("settings")) {
            m.kind = SecondInstanceMessage::Settings;
        } else if (line.startsWith(QLatin1String("open-url:"))) {
            const QString url = line.mid(9);
            if (!isAllowedForwardUrl(url))
                continue;
            m.kind = SecondInstanceMessage::OpenUrl;
            m.value = url;
        } else if (line.startsWith(QLatin1String("new-tab:"))) {
            const QString url = line.mid(8);
            if (!isAllowedForwardUrl(url))
                continue;
            m.kind = SecondInstanceMessage::NewTab;
            m.value = url;
        } else if (line.startsWith(QLatin1String("new-window:"))) {
            QString url = line.mid(11);
            if (!url.isEmpty() && !isAllowedForwardUrl(url))
                continue;
            m.kind = SecondInstanceMessage::NewWindow;
            m.value = url;
        } else if (line.startsWith(QLatin1String("open:"))) {
            const QString path = line.mid(5);
            if (path.isEmpty() || path.size() > 4096)
                continue;
            bool bad = false;
            for (const QChar ch : path) {
                if (ch.unicode() < 0x20) {
                    bad = true;
                    break;
                }
            }
            if (bad)
                continue;
            m.kind = SecondInstanceMessage::OpenPath;
            m.value = path;
        } else {
            continue;
        }
        out.append(m);
    }
    return out;
}

QString instanceServerName(const QString &configDir, bool defaultProfile)
{
    if (defaultProfile)
        return QStringLiteral("Breezer.SingleInstance");
    const QByteArray digest = QCryptographicHash::hash(
        QDir::cleanPath(configDir).toLower().toUtf8(), QCryptographicHash::Sha1);
    return QStringLiteral("Breezer.SingleInstance.")
        + QString::fromLatin1(digest.toHex().left(10));
}

} // namespace tb
