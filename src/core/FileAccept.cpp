#include "core/FileAccept.h"

#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace tb {

namespace {

const char *kImageExts = "*.png;*.jpg;*.jpeg;*.gif;*.webp;*.bmp;*.svg;*.avif";
const char *kAudioExts = "*.mp3;*.wav;*.flac;*.aac;*.ogg;*.m4a";
const char *kVideoExts = "*.mp4;*.webm;*.mkv;*.mov;*.avi";
const char *kTextExts = "*.txt;*.csv;*.md;*.json;*.html";

QStringList mimeTokens(const QString &mime)
{
    static const QHash<QString, QString> map = {
        {QStringLiteral("image/*"), QString::fromLatin1(kImageExts)},
        {QStringLiteral("image/png"), QStringLiteral("*.png")},
        {QStringLiteral("image/jpeg"), QStringLiteral("*.jpg;*.jpeg")},
        {QStringLiteral("image/jpg"), QStringLiteral("*.jpg;*.jpeg")},
        {QStringLiteral("image/gif"), QStringLiteral("*.gif")},
        {QStringLiteral("image/webp"), QStringLiteral("*.webp")},
        {QStringLiteral("image/bmp"), QStringLiteral("*.bmp")},
        {QStringLiteral("image/svg+xml"), QStringLiteral("*.svg")},
        {QStringLiteral("image/avif"), QStringLiteral("*.avif")},
        {QStringLiteral("audio/*"), QString::fromLatin1(kAudioExts)},
        {QStringLiteral("audio/mpeg"), QStringLiteral("*.mp3")},
        {QStringLiteral("audio/wav"), QStringLiteral("*.wav")},
        {QStringLiteral("audio/x-wav"), QStringLiteral("*.wav")},
        {QStringLiteral("audio/flac"), QStringLiteral("*.flac")},
        {QStringLiteral("audio/aac"), QStringLiteral("*.aac")},
        {QStringLiteral("audio/ogg"), QStringLiteral("*.ogg")},
        {QStringLiteral("audio/mp4"), QStringLiteral("*.m4a")},
        {QStringLiteral("video/*"), QString::fromLatin1(kVideoExts)},
        {QStringLiteral("video/mp4"), QStringLiteral("*.mp4")},
        {QStringLiteral("video/webm"), QStringLiteral("*.webm")},
        {QStringLiteral("video/x-matroska"), QStringLiteral("*.mkv")},
        {QStringLiteral("video/quicktime"), QStringLiteral("*.mov")},
        {QStringLiteral("video/x-msvideo"), QStringLiteral("*.avi")},
        {QStringLiteral("text/*"), QString::fromLatin1(kTextExts)},
        {QStringLiteral("text/plain"), QStringLiteral("*.txt")},
        {QStringLiteral("text/csv"), QStringLiteral("*.csv")},
        {QStringLiteral("text/markdown"), QStringLiteral("*.md")},
        {QStringLiteral("text/html"), QStringLiteral("*.html;*.htm")},
        {QStringLiteral("text/javascript"), QStringLiteral("*.js")},
        {QStringLiteral("text/css"), QStringLiteral("*.css")},
        {QStringLiteral("application/pdf"), QStringLiteral("*.pdf")},
        {QStringLiteral("application/json"), QStringLiteral("*.json")},
        {QStringLiteral("application/zip"), QStringLiteral("*.zip")},
        {QStringLiteral("application/wasm"), QStringLiteral("*.wasm")},
        {QStringLiteral("application/octet-stream"), QStringLiteral("*.*")},
    };
    return map.value(mime).split(QLatin1Char(';'), Qt::SkipEmptyParts);
}

} // namespace

QString acceptToFilter(const QString &accept)
{
    const QString trimmed = accept.trimmed();
    if (trimmed.isEmpty())
        return QStringLiteral("*.*");

    QStringList tokens;
    QSet<QString> seen;
    const QStringList parts = trimmed.split(QRegularExpression(QStringLiteral("[,;]")),
                                            Qt::SkipEmptyParts);
    for (const QString &raw : parts) {
        QString token = raw.trimmed().toLower();
        token.remove(QLatin1Char('"'));
        token.remove(QLatin1Char('\''));
        if (token.isEmpty())
            continue;
        if (token == QLatin1String("*/*") || token == QLatin1String("*")) {
            return QStringLiteral("*.*");
        }
        if (token.contains(QLatin1Char('/'))) {
            if (token == QLatin1String("*/*") || token.endsWith(QLatin1String("/*"))) {
                const QStringList mapped = mimeTokens(token);
                for (const QString &ext : mapped) {
                    if (!seen.contains(ext)) {
                        seen.insert(ext);
                        tokens.append(ext);
                    }
                }
            } else {
                const QStringList mapped = mimeTokens(token);
                for (const QString &ext : mapped) {
                    if (ext == QLatin1String("*.*"))
                        return QStringLiteral("*.*");
                    if (!seen.contains(ext)) {
                        seen.insert(ext);
                        tokens.append(ext);
                    }
                }
            }
            continue;
        }
        // File extension spelling: "*.png", ".png", or bare "png".
        while (token.startsWith(QLatin1Char('.')))
            token.remove(0, 1);
        if (token.startsWith(QLatin1String("*.")))
            token = token.mid(2);
        token.remove(QLatin1Char('*'));
        if (token.isEmpty() || token.contains(QLatin1Char(' '))
            || token.size() > 16) {
            continue;
        }
        const QString ext = QStringLiteral("*.") + token;
        if (!seen.contains(ext)) {
            seen.insert(ext);
            tokens.append(ext);
        }
    }
    if (tokens.isEmpty())
        return QStringLiteral("*.*");
    return tokens.join(QLatin1Char(';'));
}

QString mimeForFileName(const QString &fileName)
{
    const QString ext = QFileInfo(fileName).suffix().toLower();
    if (ext.isEmpty())
        return QStringLiteral("application/octet-stream");
    static const QHash<QString, QString> map = {
        {QStringLiteral("png"), QStringLiteral("image/png")},
        {QStringLiteral("jpg"), QStringLiteral("image/jpeg")},
        {QStringLiteral("jpeg"), QStringLiteral("image/jpeg")},
        {QStringLiteral("gif"), QStringLiteral("image/gif")},
        {QStringLiteral("webp"), QStringLiteral("image/webp")},
        {QStringLiteral("bmp"), QStringLiteral("image/bmp")},
        {QStringLiteral("svg"), QStringLiteral("image/svg+xml")},
        {QStringLiteral("avif"), QStringLiteral("image/avif")},
        {QStringLiteral("ico"), QStringLiteral("image/x-icon")},
        {QStringLiteral("pdf"), QStringLiteral("application/pdf")},
        {QStringLiteral("txt"), QStringLiteral("text/plain")},
        {QStringLiteral("csv"), QStringLiteral("text/csv")},
        {QStringLiteral("md"), QStringLiteral("text/markdown")},
        {QStringLiteral("json"), QStringLiteral("application/json")},
        {QStringLiteral("html"), QStringLiteral("text/html")},
        {QStringLiteral("htm"), QStringLiteral("text/html")},
        {QStringLiteral("css"), QStringLiteral("text/css")},
        {QStringLiteral("js"), QStringLiteral("text/javascript")},
        {QStringLiteral("mjs"), QStringLiteral("text/javascript")},
        {QStringLiteral("xml"), QStringLiteral("application/xml")},
        {QStringLiteral("mp4"), QStringLiteral("video/mp4")},
        {QStringLiteral("webm"), QStringLiteral("video/webm")},
        {QStringLiteral("mkv"), QStringLiteral("video/x-matroska")},
        {QStringLiteral("mov"), QStringLiteral("video/quicktime")},
        {QStringLiteral("avi"), QStringLiteral("video/x-msvideo")},
        {QStringLiteral("mp3"), QStringLiteral("audio/mpeg")},
        {QStringLiteral("wav"), QStringLiteral("audio/wav")},
        {QStringLiteral("flac"), QStringLiteral("audio/flac")},
        {QStringLiteral("aac"), QStringLiteral("audio/aac")},
        {QStringLiteral("ogg"), QStringLiteral("audio/ogg")},
        {QStringLiteral("m4a"), QStringLiteral("audio/mp4")},
        {QStringLiteral("zip"), QStringLiteral("application/zip")},
        {QStringLiteral("rar"), QStringLiteral("application/vnd.rar")},
        {QStringLiteral("7z"), QStringLiteral("application/x-7z-compressed")},
        {QStringLiteral("wasm"), QStringLiteral("application/wasm")},
        {QStringLiteral("doc"), QStringLiteral("application/msword")},
        {QStringLiteral("docx"), QStringLiteral("application/vnd.openxmlformats-officedocument.wordprocessingml.document")},
        {QStringLiteral("xls"), QStringLiteral("application/vnd.ms-excel")},
        {QStringLiteral("xlsx"), QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet")},
        {QStringLiteral("ppt"), QStringLiteral("application/vnd.ms-powerpoint")},
        {QStringLiteral("pptx"), QStringLiteral("application/vnd.openxmlformats-officedocument.presentationml.presentation")},
    };
    return map.value(ext, QStringLiteral("application/octet-stream"));
}

} // namespace tb
