#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

namespace tb {

// DPAPI protect/unprotect bound to the current Windows user. Optional entropy
// separates Breezer's own secrets from other apps' blobs.
QByteArray dpapiProtect(const QByteArray &data, const QByteArray &entropy = QByteArray());
std::optional<QByteArray> dpapiUnprotect(const QByteArray &data,
                                         const QByteArray &entropy = QByteArray());

// Chromium/Edge "Local State" -> os_crypt.encrypted_key -> 32-byte AES-GCM key.
// Returns empty on failure (missing file, no DPAPI key, malformed base64).
QByteArray chromiumLocalStateKey(const QString &userDataDir, QString *error = nullptr);

// Decrypt a Chromium v10/v11 AES-256-GCM blob (3-byte prefix + 12-byte nonce
// + ciphertext + 16-byte tag). v20 (App-Bound Encryption) is not supported and
// returns nullopt with an explanatory error.
std::optional<QByteArray> decryptChromiumV10(const QByteArray &blob, const QByteArray &key,
                                             QString *error = nullptr);

// AES-256-GCM encrypt with an explicit nonce (exposed for tests/round-trips).
QByteArray aesGcmEncryptV10(const QByteArray &plain, const QByteArray &key,
                            const QByteArray &nonce, QString *error = nullptr);

// Password generator: length >= 8, includes lower/upper/digit/symbol.
QString generatePassword(int length = 20);

} // namespace tb
