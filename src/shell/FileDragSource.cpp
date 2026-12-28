#include "FileDragSource.h"

#include "core/FileDragData.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <cstring>

#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <shlwapi.h>

namespace tb {
namespace {

CLIPFORMAT preferredDropEffectFormat()
{
    static const CLIPFORMAT format =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"Preferred DropEffect"));
    return format;
}

CLIPFORMAT fileGroupDescriptorFormat()
{
    static const CLIPFORMAT format =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"FileGroupDescriptorW"));
    return format;
}

CLIPFORMAT fileContentsFormat()
{
    static const CLIPFORMAT format =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"FileContents"));
    return format;
}

HRESULT globalMedium(const QByteArray &bytes, STGMEDIUM *medium)
{
    if (!medium)
        return E_INVALIDARG;
    ZeroMemory(medium, sizeof(*medium));
    HGLOBAL global = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT,
                                 static_cast<SIZE_T>(std::max<qsizetype>(1, bytes.size())));
    if (!global)
        return E_OUTOFMEMORY;
    if (!bytes.isEmpty()) {
        void *dst = GlobalLock(global);
        if (!dst) {
            GlobalFree(global);
            return E_OUTOFMEMORY;
        }
        std::memcpy(dst, bytes.constData(), static_cast<size_t>(bytes.size()));
        GlobalUnlock(global);
    }
    medium->tymed = TYMED_HGLOBAL;
    medium->hGlobal = global;
    medium->pUnkForRelease = nullptr;
    return S_OK;
}

class FileFormatEnum : public IEnumFORMATETC
{
public:
    explicit FileFormatEnum(const std::vector<FORMATETC> &formats)
        : m_formats(formats)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumFORMATETC) {
            *ppv = static_cast<IEnumFORMATETC *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_ref); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG ref = static_cast<ULONG>(--m_ref);
        if (ref == 0)
            delete this;
        return ref;
    }

    HRESULT STDMETHODCALLTYPE Next(ULONG celt, FORMATETC *rgelt, ULONG *pceltFetched) override
    {
        if (!rgelt || (celt != 1 && !pceltFetched))
            return E_INVALIDARG;
        ULONG fetched = 0;
        while (fetched < celt && m_index < m_formats.size()) {
            rgelt[fetched] = m_formats[m_index];
            ++m_index;
            ++fetched;
        }
        if (pceltFetched)
            *pceltFetched = fetched;
        return fetched == celt ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Skip(ULONG celt) override
    {
        const size_t next = std::min<size_t>(m_index + celt, m_formats.size());
        const bool complete = m_index + celt <= m_formats.size();
        m_index = next;
        return complete ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Reset() override
    {
        m_index = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Clone(IEnumFORMATETC **ppEnum) override
    {
        if (!ppEnum)
            return E_POINTER;
        auto *copy = new FileFormatEnum(m_formats);
        copy->m_index = m_index;
        *ppEnum = copy;
        return S_OK;
    }

private:
    std::vector<FORMATETC> m_formats;
    size_t m_index = 0;
    LONG m_ref = 1;
};

class FileDragDataObject : public IDataObject
{
public:
    FileDragDataObject(const QStringList &paths, const QVector<FileDragEntry> &entries)
        : m_paths(paths)
        , m_entries(entries)
        , m_dropFiles(buildDropFilesPayload(paths))
        , m_groupDescriptor(buildFileGroupDescriptorPayload(entries))
    {
        addFormat(CF_HDROP, TYMED_HGLOBAL, -1);
        addFormat(preferredDropEffectFormat(), TYMED_HGLOBAL, -1);
        addFormat(fileGroupDescriptorFormat(), TYMED_HGLOBAL, -1);
        addFormat(fileContentsFormat(), TYMED_ISTREAM, -1);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *ppv = static_cast<IDataObject *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_ref); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG ref = static_cast<ULONG>(--m_ref);
        if (ref == 0)
            delete this;
        return ref;
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *format, STGMEDIUM *medium) override
    {
        if (!format || !medium)
            return E_INVALIDARG;
        ZeroMemory(medium, sizeof(*medium));
        if (format->dwAspect != DVASPECT_CONTENT)
            return DV_E_DVASPECT;

        if (format->cfFormat == CF_HDROP) {
            if (!(format->tymed & TYMED_HGLOBAL))
                return DV_E_TYMED;
            return globalMedium(m_dropFiles, medium);
        }
        if (format->cfFormat == preferredDropEffectFormat()) {
            if (!(format->tymed & TYMED_HGLOBAL))
                return DV_E_TYMED;
            const DWORD effect = DROPEFFECT_COPY;
            QByteArray bytes(reinterpret_cast<const char *>(&effect), sizeof(effect));
            return globalMedium(bytes, medium);
        }
        if (format->cfFormat == fileGroupDescriptorFormat()) {
            if (!(format->tymed & TYMED_HGLOBAL))
                return DV_E_TYMED;
            return globalMedium(m_groupDescriptor, medium);
        }
        if (format->cfFormat == fileContentsFormat()) {
            if (!(format->tymed & TYMED_ISTREAM))
                return DV_E_TYMED;
            const int index = fileIndex(format->lindex);
            if (index < 0 || index >= m_paths.size())
                return DV_E_LINDEX;
            IStream *stream = nullptr;
            const QString native = QDir::toNativeSeparators(m_paths.at(index));
            const HRESULT hr = SHCreateStreamOnFileEx(
                reinterpret_cast<LPCWSTR>(native.utf16()),
                STGM_READ | STGM_SHARE_DENY_NONE, FILE_ATTRIBUTE_NORMAL, FALSE,
                nullptr, &stream);
            if (FAILED(hr) || !stream)
                return FAILED(hr) ? hr : STG_E_FILENOTFOUND;
            medium->tymed = TYMED_ISTREAM;
            medium->pstm = stream;
            medium->pUnkForRelease = nullptr;
            return S_OK;
        }
        return DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *format) override
    {
        if (!format)
            return E_INVALIDARG;
        if (format->dwAspect != DVASPECT_CONTENT)
            return DV_E_DVASPECT;
        if (format->cfFormat == CF_HDROP || format->cfFormat == preferredDropEffectFormat()
            || format->cfFormat == fileGroupDescriptorFormat()) {
            return (format->tymed & TYMED_HGLOBAL) ? S_OK : DV_E_TYMED;
        }
        if (format->cfFormat == fileContentsFormat()) {
            if (!(format->tymed & TYMED_ISTREAM))
                return DV_E_TYMED;
            const int index = fileIndex(format->lindex);
            if (index < 0 || index >= m_paths.size())
                return DV_E_LINDEX;
            return S_OK;
        }
        return DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction,
                                            IEnumFORMATETC **ppEnum) override
    {
        if (!ppEnum)
            return E_POINTER;
        *ppEnum = nullptr;
        if (direction != DATADIR_GET)
            return E_NOTIMPL;
        *ppEnum = new FileFormatEnum(m_formats);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

private:
    void addFormat(CLIPFORMAT format, DWORD tymed, LONG index)
    {
        FORMATETC fe{};
        fe.cfFormat = format;
        fe.ptd = nullptr;
        fe.dwAspect = DVASPECT_CONTENT;
        fe.lindex = index;
        fe.tymed = tymed;
        m_formats.push_back(fe);
    }

    int fileIndex(LONG lindex) const
    {
        if (lindex >= 0)
            return static_cast<int>(lindex);
        // Some clients ask the single-file object with lindex -1; treat it as
        // index 0 only when there is no ambiguity.
        if (lindex == -1 && m_paths.size() == 1)
            return 0;
        return -1;
    }

    QStringList m_paths;
    QVector<FileDragEntry> m_entries;
    QByteArray m_dropFiles;
    QByteArray m_groupDescriptor;
    std::vector<FORMATETC> m_formats;
    LONG m_ref = 1;
};

class FileDropSource : public IDropSource
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropSource) {
            *ppv = static_cast<IDropSource *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_ref); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG ref = static_cast<ULONG>(--m_ref);
        if (ref == 0)
            delete this;
        return ref;
    }

    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escapePressed, DWORD keyState) override
    {
        if (escapePressed)
            return DRAGDROP_S_CANCEL;
        if (!(keyState & MK_LBUTTON))
            return DRAGDROP_S_DROP;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override
    {
        return DRAGDROP_S_USEDEFAULTCURSORS;
    }

private:
    LONG m_ref = 1;
};

QVector<FileDragEntry> collectEntries(const QStringList &paths, QStringList *nativePaths)
{
    QVector<FileDragEntry> entries;
    for (const QString &raw : paths) {
        if (raw.trimmed().isEmpty())
            continue;
        const QFileInfo info(raw);
        if (!info.exists() || !info.isFile())
            continue;
        const QString absolute = QDir::toNativeSeparators(info.absoluteFilePath());
        entries.append(FileDragEntry{absolute, info.fileName(),
                                     static_cast<quint64>(info.size()),
                                     info.lastModified()});
        if (nativePaths)
            nativePaths->append(absolute);
    }
    return entries;
}

} // namespace

IDataObject *createFileDragDataObject(const QStringList &paths)
{
    QStringList nativePaths;
    const QVector<FileDragEntry> entries = collectEntries(paths, &nativePaths);
    if (nativePaths.isEmpty())
        return nullptr;
    return new FileDragDataObject(nativePaths, entries);
}

bool startFileDrag(const QStringList &paths)
{
    QStringList nativePaths;
    const QVector<FileDragEntry> entries = collectEntries(paths, &nativePaths);
    if (nativePaths.isEmpty())
        return false;

    const HRESULT oleResult = OleInitialize(nullptr);
    const bool oleOwned = SUCCEEDED(oleResult);
    if (!oleOwned)
        return false;

    auto *dataObject = new FileDragDataObject(nativePaths, entries);
    auto *dropSource = new FileDropSource();
    DWORD effect = DROPEFFECT_NONE;
    DoDragDrop(dataObject, dropSource, DROPEFFECT_COPY, &effect);
    dataObject->Release();
    dropSource->Release();
    OleUninitialize();
    return effect == DROPEFFECT_COPY;
}

} // namespace tb
