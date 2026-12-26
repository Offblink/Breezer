#pragma once

#include <QList>
#include <QString>

namespace tb {

struct ImportedCredential {
    QString host;
    QString username;
    QString password;
    QString originUrl;
};

struct ImportedCookie {
    QString name;
    QString value;
    QString domain;
    QString path = QStringLiteral("/");
    bool secure = false;
    bool httpOnly = false;
    qint64 expires = -1; // unix seconds; -1 = session
    int sameSite = 0;    // -1 unspecified, 0 none, 1 lax, 2 strict
};

// Edge/Chromium profile import. v10/v11 AES-GCM entries decrypt with the DPAPI
// key from Local State; v20 App-Bound entries are skipped and counted.
QList<ImportedCredential> readEdgePasswords(const QString &edgeUserDataDir, int *skippedV20 = nullptr,
                                            int *failed = nullptr, QString *error = nullptr);
QList<ImportedCookie> readEdgeCookies(const QString &edgeUserDataDir, int *skippedV20 = nullptr,
                                      QString *error = nullptr);

// File import fallbacks that always work (browser-exported files).
QList<ImportedCookie> parseNetscapeCookies(const QByteArray &content);
QList<ImportedCredential> parsePasswordCsv(const QByteArray &content);

} // namespace tb
