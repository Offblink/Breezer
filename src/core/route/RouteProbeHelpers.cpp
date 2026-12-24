#include "core/route/RouteProbeHelpers.h"

#include <QFileInfo>

namespace tb {

QString mimeForPath(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("html") || ext == QLatin1String("htm"))
        return QStringLiteral("text/html; charset=utf-8");
    if (ext == QLatin1String("css"))
        return QStringLiteral("text/css; charset=utf-8");
    if (ext == QLatin1String("js") || ext == QLatin1String("mjs"))
        return QStringLiteral("text/javascript; charset=utf-8");
    if (ext == QLatin1String("json"))
        return QStringLiteral("application/json; charset=utf-8");
    if (ext == QLatin1String("svg"))
        return QStringLiteral("image/svg+xml");
    if (ext == QLatin1String("png"))
        return QStringLiteral("image/png");
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg"))
        return QStringLiteral("image/jpeg");
    if (ext == QLatin1String("gif"))
        return QStringLiteral("image/gif");
    if (ext == QLatin1String("webp"))
        return QStringLiteral("image/webp");
    if (ext == QLatin1String("ico"))
        return QStringLiteral("image/x-icon");
    if (ext == QLatin1String("woff"))
        return QStringLiteral("font/woff");
    if (ext == QLatin1String("woff2"))
        return QStringLiteral("font/woff2");
    if (ext == QLatin1String("ttf"))
        return QStringLiteral("font/ttf");
    if (ext == QLatin1String("wasm"))
        return QStringLiteral("application/wasm");
    if (ext == QLatin1String("mp4"))
        return QStringLiteral("video/mp4");
    if (ext == QLatin1String("webm"))
        return QStringLiteral("video/webm");
    if (ext == QLatin1String("mp3"))
        return QStringLiteral("audio/mpeg");
    if (ext == QLatin1String("wav"))
        return QStringLiteral("audio/wav");
    if (ext == QLatin1String("ogg"))
        return QStringLiteral("audio/ogg");
    if (ext == QLatin1String("pdf"))
        return QStringLiteral("application/pdf");
    if (ext == QLatin1String("txt"))
        return QStringLiteral("text/plain; charset=utf-8");
    return QStringLiteral("application/octet-stream");
}

bool isSafeRelativePath(const QString &decodedPath)
{
    if (decodedPath.contains(QChar('\0')) || decodedPath.contains(QLatin1Char('\\')))
        return false;
    if (decodedPath.contains(QChar(':')))
        return false;
    QString p = decodedPath;
    while (p.startsWith(QLatin1Char('/')))
        p.remove(0, 1);
    const QStringList parts = p.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (const QString &part : parts) {
        if (part == QLatin1String(".."))
            return false;
    }
    return true;
}

SingleRange parseSingleRange(const QString &header, qint64 fileSize)
{
    SingleRange result;
    const QString h = header.trimmed();
    if (h.isEmpty())
        return result;
    if (!h.startsWith(QLatin1String("bytes="), Qt::CaseInsensitive))
        return result;
    QString spec = h.mid(6).trimmed();
    if (spec.contains(QLatin1Char(',')))
        return result; // multi-range: ignore, serve full body
    const int dash = spec.indexOf(QLatin1Char('-'));
    if (dash < 0)
        return result;
    const QString startText = spec.left(dash).trimmed();
    const QString endText = spec.mid(dash + 1).trimmed();
    if (fileSize <= 0) {
        result.mode = SingleRange::Unsatisfiable;
        return result;
    }
    auto validNumber = [](const QString &s) {
        if (s.isEmpty())
            return false;
        for (const QChar c : s) {
            if (!c.isDigit())
                return false;
        }
        return true;
    };
    qint64 start = 0;
    qint64 end = fileSize - 1;
    if (startText.isEmpty()) {
        // suffix: bytes=-N
        if (!validNumber(endText))
            return result;
        const qint64 suffix = endText.toLongLong();
        if (suffix <= 0) {
            result.mode = SingleRange::Unsatisfiable;
            return result;
        }
        start = suffix >= fileSize ? 0 : fileSize - suffix;
        end = fileSize - 1;
    } else {
        if (!validNumber(startText))
            return result;
        start = startText.toLongLong();
        if (!endText.isEmpty()) {
            if (!validNumber(endText))
                return result;
            end = endText.toLongLong();
            if (end < start)
                return result;
        }
        if (start >= fileSize) {
            result.mode = SingleRange::Unsatisfiable;
            return result;
        }
        if (end >= fileSize)
            end = fileSize - 1;
    }
    result.mode = SingleRange::Partial;
    result.start = start;
    result.end = end;
    return result;
}

} // namespace tb
