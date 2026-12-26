#pragma once

#include <QString>

namespace tb {

// Maps an <input type=file accept="..."> attribute to Tender's picker filter
// syntax (e.g. "image/*,.pdf" -> "*.png;*.jpg;...;*.pdf"). Empty, "*/*" or a
// filter with no recognized tokens maps to "*.*" (all files).
QString acceptToFilter(const QString &accept);

// MIME type for a file name by extension (fallback application/octet-stream).
QString mimeForFileName(const QString &fileName);

} // namespace tb
