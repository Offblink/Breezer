#include "core/Crypto.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRandomGenerator>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

namespace tb {

namespace {

DATA_BLOB makeBlob(const QByteArray &data)
{
    DATA_BLOB blob{};
    blob.cbData = static_cast<DWORD>(data.size());
    blob.pbData = data.isEmpty()
        ? nullptr
        : reinterpret_cast<BYTE *>(const_cast<char *>(data.constData()));
    return blob;
}

QByteArray takeBlob(DATA_BLOB &blob)
{
    QByteArray out(reinterpret_cast<const char *>(blob.pbData), int(blob.cbData));
    if (blob.pbData)
        LocalFree(blob.pbData);
    blob.pbData = nullptr;
    blob.cbData = 0;
    return out;
}

bool aesGcm(bool encrypt, const QByteArray &input, const QByteArray &key,
            const QByteArray &nonce, const QByteArray &tagIn, QByteArray *out,
            QByteArray *tagOut, QString *error)
{
    out->clear();
    if (tagOut)
        tagOut->clear();
    if (key.size() != 32 || nonce.size() != 12) {
        if (error)
            *error = QStringLiteral("invalid AES-GCM key/nonce size");
        return false;
    }
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (FAILED(BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0))) {
        if (error)
            *error = QStringLiteral("BCryptOpenAlgorithmProvider failed");
        return false;
    }
    bool ok = false;
    do {
        if (FAILED(BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
                                     reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(
                                         BCRYPT_CHAIN_MODE_GCM)),
                                     sizeof(BCRYPT_CHAIN_MODE_GCM), 0))) {
            if (error)
                *error = QStringLiteral("BCryptSetProperty(GCM) failed");
            break;
        }
        BCRYPT_KEY_HANDLE keyHandle = nullptr;
        if (FAILED(BCryptGenerateSymmetricKey(alg, &keyHandle, nullptr, 0,
                                              reinterpret_cast<PUCHAR>(const_cast<char *>(
                                                  key.constData())),
                                              ULONG(key.size()), 0))) {
            if (error)
                *error = QStringLiteral("BCryptGenerateSymmetricKey failed");
            break;
        }
        QByteArray tagBuf(16, '\0');
        if (!encrypt) {
            if (tagIn.size() != 16) {
                BCryptDestroyKey(keyHandle);
                if (error)
                    *error = QStringLiteral("invalid GCM tag size");
                break;
            }
            tagBuf = tagIn;
        }
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = reinterpret_cast<PUCHAR>(const_cast<char *>(nonce.constData()));
        info.cbNonce = ULONG(nonce.size());
        info.pbAuthData = nullptr;
        info.cbAuthData = 0;
        info.pbTag = reinterpret_cast<PUCHAR>(tagBuf.data());
        info.cbTag = 16;
        ULONG outLen = 0;
        if (encrypt) {
            QByteArray cipher(int(input.size()) + 16, '\0');
            const NTSTATUS st = BCryptEncrypt(
                keyHandle,
                reinterpret_cast<PUCHAR>(const_cast<char *>(input.constData())),
                ULONG(input.size()), &info, nullptr, 0,
                reinterpret_cast<PUCHAR>(cipher.data()), ULONG(cipher.size()), &outLen, 0);
            if (FAILED(st)) {
                if (error)
                    *error = QStringLiteral("BCryptEncrypt failed");
            } else {
                cipher.resize(int(outLen));
                *out = cipher;
                if (tagOut)
                    *tagOut = tagBuf;
                ok = true;
            }
        } else {
            QByteArray plain(input.size(), '\0');
            ULONG plainLen = 0;
            const NTSTATUS st = BCryptDecrypt(
                keyHandle,
                reinterpret_cast<PUCHAR>(const_cast<char *>(input.constData())),
                ULONG(input.size()), &info, nullptr, 0,
                reinterpret_cast<PUCHAR>(plain.data()), ULONG(plain.size()), &plainLen, 0);
            if (FAILED(st)) {
                if (error)
                    *error = QStringLiteral("BCryptDecrypt failed (wrong key or tampered data)");
            } else {
                plain.resize(int(plainLen));
                *out = plain;
                ok = true;
            }
        }
        BCryptDestroyKey(keyHandle);
    } while (false);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

} // namespace

QByteArray dpapiProtect(const QByteArray &data, const QByteArray &entropy)
{
    DATA_BLOB in = makeBlob(data);
    DATA_BLOB ent = makeBlob(entropy);
    DATA_BLOB out{};
    const BOOL ok = CryptProtectData(&in, L"Breezer", entropy.isEmpty() ? nullptr : &ent,
                                     nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (!ok)
        return QByteArray();
    return takeBlob(out);
}

std::optional<QByteArray> dpapiUnprotect(const QByteArray &data, const QByteArray &entropy)
{
    if (data.isEmpty())
        return std::nullopt;
    DATA_BLOB in = makeBlob(data);
    DATA_BLOB ent = makeBlob(entropy);
    DATA_BLOB out{};
    const BOOL ok = CryptUnprotectData(&in, nullptr, entropy.isEmpty() ? nullptr : &ent,
                                       nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (!ok)
        return std::nullopt;
    return takeBlob(out);
}

QByteArray chromiumLocalStateKey(const QString &userDataDir, QString *error)
{
    QFile f(userDataDir + QStringLiteral("/Local State"));
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Local State not found in %1").arg(userDataDir);
        return QByteArray();
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject osCrypt = root.value(QStringLiteral("os_crypt")).toObject();
    const QByteArray encoded =
        osCrypt.value(QStringLiteral("encrypted_key")).toString().toLatin1();
    if (encoded.isEmpty()) {
        if (error)
            *error = QStringLiteral("Local State has no os_crypt.encrypted_key");
        return QByteArray();
    }
    QByteArray blob = QByteArray::fromBase64(encoded);
    if (!blob.startsWith("DPAPI")) {
        if (error)
            *error = QStringLiteral("unexpected os_crypt key prefix");
        return QByteArray();
    }
    blob = blob.mid(5);
    const auto plain = dpapiUnprotect(blob);
    if (!plain || plain->size() != 32) {
        if (error)
            *error = QStringLiteral("DPAPI decrypt of os_crypt key failed");
        return QByteArray();
    }
    return *plain;
}

std::optional<QByteArray> decryptChromiumV10(const QByteArray &blob, const QByteArray &key,
                                             QString *error)
{
    if (blob.size() < 3 + 12 + 16) {
        if (error)
            *error = QStringLiteral("encrypted blob too short");
        return std::nullopt;
    }
    const QByteArray prefix = blob.left(3);
    if (prefix == "v20") {
        if (error)
            *error = QStringLiteral("v20 App-Bound Encryption is not supported");
        return std::nullopt;
    }
    if (prefix != "v10" && prefix != "v11") {
        if (error)
            *error = QStringLiteral("unsupported encryption prefix");
        return std::nullopt;
    }
    const QByteArray nonce = blob.mid(3, 12);
    const QByteArray cipherAndTag = blob.mid(15);
    if (cipherAndTag.size() < 16) {
        if (error)
            *error = QStringLiteral("ciphertext too short");
        return std::nullopt;
    }
    const QByteArray cipher = cipherAndTag.left(cipherAndTag.size() - 16);
    const QByteArray tag = cipherAndTag.right(16);
    QByteArray plain;
    if (!aesGcm(false, cipher, key, nonce, tag, &plain, nullptr, error))
        return std::nullopt;
    return plain;
}

QByteArray aesGcmEncryptV10(const QByteArray &plain, const QByteArray &key,
                            const QByteArray &nonce, QString *error)
{
    QByteArray cipher;
    QByteArray tag;
    if (!aesGcm(true, plain, key, nonce, QByteArray(), &cipher, &tag, error))
        return QByteArray();
    QByteArray blob("v10");
    blob += nonce;
    blob += cipher;
    blob += tag;
    return blob;
}

QString generatePassword(int length)
{
    static const QString lowers = QStringLiteral("abcdefghijkmnopqrstuvwxyz");
    static const QString uppers = QStringLiteral("ABCDEFGHJKLMNPQRSTUVWXYZ");
    static const QString digits = QStringLiteral("23456789");
    static const QString symbols = QStringLiteral("!@#$%^&*-_=+?");
    const QString all = lowers + uppers + digits + symbols;
    length = qBound(8, length, 128);
    QRandomGenerator *rng = QRandomGenerator::system();
    QString out;
    out.reserve(length);
    auto pick = [&](const QString &set) { return set.at(rng->bounded(set.size())); };
    out += pick(lowers);
    out += pick(uppers);
    out += pick(digits);
    out += pick(symbols);
    while (out.size() < length)
        out += pick(all);
    // Shuffle so the guaranteed categories are not always first.
    for (int i = out.size() - 1; i > 0; --i) {
        const int j = rng->bounded(i + 1);
        const QChar tmp = out.at(i);
        out[i] = out.at(j);
        out[j] = tmp;
    }
    return out;
}

} // namespace tb
