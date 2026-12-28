#include "FileDragData.h"

#include <QDir>
#include <QFileInfo>

#include <cstring>

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

namespace tb {

QByteArray buildDropFilesPayload(const QStringList &paths)
{
    const int headerSize = static_cast<int>(sizeof(DROPFILES));
    QByteArray out;
    out.reserve(headerSize + paths.size() * 64);
    out.append(QByteArray(headerSize, '\0'));

    DROPFILES header{};
    header.pFiles = static_cast<DWORD>(headerSize);
    header.pt.x = 0;
    header.pt.y = 0;
    header.fNC = FALSE;
    header.fWide = TRUE;
    std::memcpy(out.data(), &header, sizeof(header));

    for (const QString &raw : paths) {
        const QString path = QDir::toNativeSeparators(raw);
        out.append(reinterpret_cast<const char *>(path.utf16()), path.size() * 2);
        out.append('\0');
        out.append('\0');
    }
    // The list itself is terminated by a second NUL (empty string).
    out.append('\0');
    out.append('\0');
    return out;
}

QByteArray buildFileGroupDescriptorPayload(const QVector<FileDragEntry> &entries)
{
    QByteArray out;
    const UINT count = static_cast<UINT>(entries.size());
    out.append(reinterpret_cast<const char *>(&count), sizeof(count));

    for (const FileDragEntry &entry : entries) {
        FILEDESCRIPTORW fd{};
        fd.dwFlags = FD_FILESIZE | FD_ATTRIBUTES;
        fd.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        fd.nFileSizeHigh = static_cast<DWORD>((entry.size >> 32) & 0xFFFFFFFFull);
        fd.nFileSizeLow = static_cast<DWORD>(entry.size & 0xFFFFFFFFull);

        if (entry.modified.isValid()) {
            // FILETIME: 100ns intervals since 1601-01-01 UTC.
            const qint64 unixMs = entry.modified.toMSecsSinceEpoch();
            const qint64 ft100ns = (unixMs + 11644473600000LL) * 10000LL;
            if (ft100ns > 0) {
                fd.ftLastWriteTime.dwLowDateTime = static_cast<DWORD>(ft100ns & 0xFFFFFFFFll);
                fd.ftLastWriteTime.dwHighDateTime =
                    static_cast<DWORD>((static_cast<quint64>(ft100ns) >> 32) & 0xFFFFFFFFull);
                fd.dwFlags |= FD_WRITESTIME;
            }
        }

        QString name = entry.name;
        if (name.isEmpty())
            name = QFileInfo(entry.path).fileName();
        const int maxChars = int(sizeof(fd.cFileName) / sizeof(fd.cFileName[0])) - 1;
        if (name.size() > maxChars)
            name = name.left(maxChars);
        name.toWCharArray(fd.cFileName);
        fd.cFileName[qMin(name.size(), maxChars)] = L'\0';

        out.append(reinterpret_cast<const char *>(&fd), sizeof(fd));
    }
    return out;
}

} // namespace tb
