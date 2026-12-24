#pragma once

#include <QString>

namespace tb {

// Extension -> MIME type table for local route responses.
QString mimeForPath(const QString &path);

// Decoded URL path must stay inside the route root: no "..", no backslash, no
// drive prefix / NUL. Leading "/" is allowed (root-relative).
bool isSafeRelativePath(const QString &decodedPath);

struct SingleRange {
    enum Mode { None, Partial, Unsatisfiable } mode = None;
    qint64 start = 0;  // inclusive
    qint64 end = 0;    // inclusive
};

// Parses a single "bytes=..." Range header against fileSize. Multiple ranges
// are ignored (None -> full 200) rather than half-honoured.
SingleRange parseSingleRange(const QString &header, qint64 fileSize);

} // namespace tb
