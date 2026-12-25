#include "core/download/DownloadLanding.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace tb {

QString downloadPartPath(const QString &dest, const QString &tag)
{
    const QFileInfo fi(dest);
    const QString dir = fi.absolutePath();
    if (tag.isEmpty())
        return QDir(dir).filePath(fi.fileName() + QStringLiteral(".part"));
    return QDir(dir).filePath(fi.fileName() + QLatin1Char('.') + tag + QStringLiteral(".part"));
}

QString downloadRecordPath(const QString &dest)
{
    return QDir::cleanPath(dest) + QStringLiteral(".part.json");
}

QString downloadLockPath(const QString &dest)
{
    return QDir::cleanPath(dest) + QStringLiteral(".part.lock");
}

QString downloadFreeName(const QString &dest)
{
    if (!QFileInfo::exists(dest))
        return dest;
    const QFileInfo fi(dest);
    const QString stem = fi.completeBaseName().isEmpty() ? fi.fileName() : fi.completeBaseName();
    const QString suffix = fi.suffix();
    int index = 2;
    while (true) {
        const QString name = suffix.isEmpty()
            ? QStringLiteral("%1 (%2)").arg(stem).arg(index)
            : QStringLiteral("%1 (%2).%3").arg(stem).arg(index).arg(suffix);
        const QString candidate = QDir(fi.absolutePath()).filePath(name);
        if (!QFileInfo::exists(candidate))
            return candidate;
        ++index;
    }
}

// ---------------------------------------------------------------------------
// Spans
// ---------------------------------------------------------------------------

void Spans::add(qint64 start, qint64 end)
{
    if (end <= start)
        return;
    qint64 lo = qMax<qint64>(0, start);
    qint64 hi = end;
    QVector<QPair<qint64, qint64>> kept;
    kept.reserve(m_parts.size() + 1);
    for (const auto &part : m_parts) {
        if (part.second < lo || part.first > hi) { // a gap; touching spans merge
            kept.append(part);
            continue;
        }
        lo = qMin(lo, part.first);
        hi = qMax(hi, part.second);
    }
    kept.append(qMakePair(lo, hi));
    std::sort(kept.begin(), kept.end());
    m_parts = kept;
}

qint64 Spans::bytes() const
{
    qint64 total = 0;
    for (const auto &part : m_parts)
        total += part.second - part.first;
    return total;
}

bool Spans::covers(qint64 start, qint64 end) const
{
    qint64 at = start;
    for (const auto &part : m_parts) {
        if (part.second <= at)
            continue;
        if (part.first > at)
            return false;
        at = part.second;
        if (at >= end)
            return true;
    }
    return at >= end;
}

qint64 Spans::endOfRun(qint64 start) const
{
    qint64 at = start;
    for (const auto &part : m_parts) {
        if (part.second <= at)
            continue;
        if (part.first > at)
            break;
        at = part.second;
    }
    return at;
}

// ---------------------------------------------------------------------------
// PartRecord
// ---------------------------------------------------------------------------

bool PartRecord::matches(const QString &sourceUrl, qint64 expectedSize,
                         const QString &expectedSha) const
{
    if (part.isEmpty() || source != sourceUrl)
        return false;
    if (expectedSize >= 0 && size >= 0 && size != expectedSize)
        return false;
    if (!expectedSha.isEmpty() && !sha256.isEmpty()
        && sha256.compare(expectedSha, Qt::CaseInsensitive) != 0)
        return false;
    return true;
}

bool PartRecord::write(const QString &dest) const
{
    const QString path = downloadRecordPath(dest);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonObject obj;
    obj.insert(QStringLiteral("version"), kRecordVersion);
    obj.insert(QStringLiteral("source"), source);
    obj.insert(QStringLiteral("size"), size >= 0 ? QJsonValue(double(size)) : QJsonValue());
    obj.insert(QStringLiteral("sha256"), sha256);
    obj.insert(QStringLiteral("part"), part);
    QJsonArray arr;
    for (const auto &sp : spans)
        arr.append(QJsonArray{double(sp.first), double(sp.second)});
    obj.insert(QStringLiteral("spans"), arr);
    obj.insert(QStringLiteral("saved"),
               double(QDateTime::currentMSecsSinceEpoch()) / 1000.0);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    f.close();
    return true;
}

PartRecord PartRecord::read(const QString &dest, bool *ok)
{
    if (ok)
        *ok = false;
    QFile f(downloadRecordPath(dest));
    if (!f.exists() || !f.open(QIODevice::ReadOnly))
        return PartRecord();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return PartRecord();
    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("version")).toInt() != kRecordVersion)
        return PartRecord();
    QVector<QPair<qint64, qint64>> spans;
    const QJsonArray arr = obj.value(QStringLiteral("spans")).toArray();
    for (const QJsonValue &v : arr) {
        if (!v.isArray())
            continue;
        const QJsonArray pair = v.toArray();
        if (pair.size() != 2)
            continue;
        bool okA = false, okB = false;
        const qint64 a = qint64(pair.at(0).toDouble());
        const qint64 b = qint64(pair.at(1).toDouble());
        Q_UNUSED(okA);
        Q_UNUSED(okB);
        if (b > a && a >= 0)
            spans.append(qMakePair(a, b));
    }
    if (spans.isEmpty())
        return PartRecord();
    PartRecord record;
    record.source = obj.value(QStringLiteral("source")).toString();
    const QJsonValue sizeVal = obj.value(QStringLiteral("size"));
    record.size = sizeVal.isNull() || sizeVal.isUndefined() ? -1 : qint64(sizeVal.toDouble());
    if (record.size < 0)
        record.size = -1;
    record.sha256 = obj.value(QStringLiteral("sha256")).toString();
    record.part = obj.value(QStringLiteral("part")).toString();
    record.spans = spans;
    if (ok)
        *ok = true;
    return record;
}

void PartRecord::clear(const QString &dest)
{
    QFile::remove(downloadRecordPath(dest));
}

// ---------------------------------------------------------------------------
// PartLock (Windows LockFileEx, non-blocking, kernel releases on process death)
// ---------------------------------------------------------------------------

PartLock::PartLock(const QString &dest)
    : m_path(downloadLockPath(dest))
{
}

PartLock::~PartLock()
{
    release(false);
}

bool PartLock::take()
{
    if (m_handle)
        return true;
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    const QString native = QDir::toNativeSeparators(m_path);
    HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),
                           GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    OVERLAPPED ov{};
    if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) {
        CloseHandle(h);
        return false;
    }
    m_handle = h;
    return true;
}

void PartLock::release(bool removeFile)
{
    if (m_handle) {
        HANDLE h = static_cast<HANDLE>(m_handle);
        m_handle = nullptr;
        OVERLAPPED ov{};
        UnlockFileEx(h, 0, 1, 0, &ov);
        CloseHandle(h);
    }
    if (removeFile)
        QFile::remove(m_path);
}

// ---------------------------------------------------------------------------
// Landing
// ---------------------------------------------------------------------------

Landing::Landing(const QString &dest, qint64 expect, const QString &tag, const QString &source,
                 const QString &sha256, bool resumable)
    : m_plan(QDir::cleanPath(dest))
    , m_dest(QDir::cleanPath(dest))
    , m_part(downloadPartPath(QDir::cleanPath(dest), tag))
    , m_tag(tag)
    , m_source(source)
    , m_sha256(sha256.trimmed().toLower())
    , m_expect(expect)
    , m_resumable(resumable)
    , m_lock(QDir::cleanPath(dest))
{
}

bool Landing::adopt()
{
    if (!m_lock.take())
        return false;
    bool ok = false;
    const PartRecord record = PartRecord::read(m_plan, &ok);
    if (!ok)
        return false;
    const QString dir = QFileInfo(m_plan).absolutePath();
    const QString part = QDir(dir).filePath(record.part);
    const qint64 size = QFileInfo::exists(part) ? QFileInfo(part).size() : 0;
    Spans clipped;
    for (const auto &sp : record.spans) {
        if (sp.first < size)
            clipped.add(sp.first, qMin(sp.second, size));
    }
    const bool usable = m_resumable && record.matches(m_source, m_expect, m_sha256)
        && clipped.bytes() > 0;
    if (!usable) {
        dropStale(part);
        return false;
    }
    m_spans = clipped;
    m_part = part; // keep writing into the file the bytes are already in
    return true;
}

void Landing::dropStale(const QString &part)
{
    QFile::remove(part);
    PartRecord::clear(m_plan);
}

void Landing::start(bool fresh)
{
    QDir().mkpath(QFileInfo(m_part).absolutePath());
    if (fresh)
        QFile::remove(m_part);
    QFile f(m_part);
    if (f.open(QIODevice::ReadWrite | QIODevice::Append))
        f.close();
}

void Landing::persist(bool force)
{
    if (m_done || !m_resumable || m_spans.bytes() == 0)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && now - m_savedMs < kPersistIntervalMs)
        return;
    m_savedMs = now;
    PartRecord rec;
    rec.source = m_source;
    rec.size = m_expect;
    rec.sha256 = m_sha256;
    rec.part = QFileInfo(m_part).fileName();
    rec.spans = m_spans.ranges();
    rec.write(m_plan);
}

QFile *Landing::openWriter(qint64 offset, QString *error)
{
    auto *f = new QFile(m_part);
    if (!f->open(QIODevice::ReadWrite)) {
        if (error)
            *error = f->errorString();
        delete f;
        return nullptr;
    }
    if (!f->seek(offset)) {
        if (error)
            *error = f->errorString();
        delete f;
        return nullptr;
    }
    return f;
}

bool Landing::commit(QString *finalPath, QString *error)
{
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    const QFileInfo partInfo(m_part);
    if (!partInfo.exists())
        return fail(QStringLiteral("part file missing"));
    const qint64 size = partInfo.size();
    if (m_expect >= 0) {
        if (size != m_expect)
            return fail(QStringLiteral("download ended early: %1 of %2 bytes").arg(size).arg(m_expect));
        // Length alone is not proof: a window that never ran leaves a hole.
        if (!m_spans.covers(0, m_expect))
            return fail(QStringLiteral("download has holes: %1 of %2 bytes")
                            .arg(m_spans.bytes()).arg(m_expect));
    }
    const QString target = downloadFreeName(m_dest);
    const QString partNative = QDir::toNativeSeparators(m_part);
    const QString targetNative = QDir::toNativeSeparators(target);
    if (!MoveFileExW(reinterpret_cast<LPCWSTR>(partNative.utf16()),
                     reinterpret_cast<LPCWSTR>(targetNative.utf16()),
                     MOVEFILE_REPLACE_EXISTING)) {
        return fail(QStringLiteral("rename failed: %1").arg(m_part));
    }
    m_dest = target;
    m_done = true;
    forget();
    if (finalPath)
        *finalPath = target;
    return true;
}

void Landing::discard()
{
    QFile::remove(m_part);
    forget();
}

void Landing::forget()
{
    if (m_lock.held()) {
        bool ok = false;
        const PartRecord record = PartRecord::read(m_plan, &ok);
        const QString myName = QFileInfo(m_part).fileName();
        if (ok && record.part != myName) {
            const QString dir = QFileInfo(m_plan).absolutePath();
            QFile::remove(QDir(dir).filePath(record.part));
        }
        PartRecord::clear(m_plan);
    }
    m_lock.release(true);
}

} // namespace tb
