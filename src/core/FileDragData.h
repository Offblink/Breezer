#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

namespace tb {

struct FileDragEntry {
    QString path;      // absolute native path (backslash separators)
    QString name;      // display name shown to the drop target
    quint64 size = 0;
    QDateTime modified;
};

// DROPFILES header + NUL-terminated UTF-16LE path list + final NUL, ready to
// be placed in an HGLOBAL for CF_HDROP (TYMED_HGLOBAL).
QByteArray buildDropFilesPayload(const QStringList &paths);

// UINT cItems + one FILEDESCRIPTORW per entry, ready to be placed in an
// HGLOBAL for FileGroupDescriptorW (TYMED_HGLOBAL).
QByteArray buildFileGroupDescriptorPayload(const QVector<FileDragEntry> &entries);

} // namespace tb
