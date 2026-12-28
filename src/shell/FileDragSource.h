#pragma once

#include <QStringList>

struct IDataObject;

namespace tb {

// Starts a blocking OLE drag-and-drop offering a copy-only shell file payload
// (CF_HDROP, Preferred DropEffect, FileGroupDescriptorW, FileContents) for the
// given local files. Returns true when a drop target accepted the copy.
bool startFileDrag(const QStringList &paths);

// Builds the OLE data object used by startFileDrag. Exposed so tests can
// inspect the exact formats and streams without driving a real mouse drag.
// Caller owns the returned reference and must Release() it.
IDataObject *createFileDragDataObject(const QStringList &paths);

} // namespace tb
