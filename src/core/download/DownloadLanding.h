#pragma once

#include <QFile>
#include <QPair>
#include <QString>
#include <QVector>

namespace tb {

// Ported from Flower's landing.py (which itself came from Fungi §49/§50):
// a .part file filled in place by one or more windows, a .part.json note the
// next run can prove and continue from, and a .part.lock claim held by the
// process that is writing the destination. The real name appears only when
// the announced length *and* the coverage are both right.

constexpr int kRecordVersion = 1;
constexpr qint64 kPersistIntervalMs = 2000;

QString downloadPartPath(const QString &dest, const QString &tag = QString());
QString downloadRecordPath(const QString &dest);
QString downloadLockPath(const QString &dest);
QString downloadFreeName(const QString &dest);

class Spans
{
public:
    void add(qint64 start, qint64 end);
    qint64 bytes() const;
    bool covers(qint64 start, qint64 end) const;
    qint64 endOfRun(qint64 start) const;
    QVector<QPair<qint64, qint64>> ranges() const { return m_parts; }
    void clear() { m_parts.clear(); }

private:
    QVector<QPair<qint64, qint64>> m_parts; // sorted, disjoint, [start, end)
};

struct PartRecord {
    QString source;
    qint64 size = -1;
    QString sha256;
    QString part;
    QVector<QPair<qint64, qint64>> spans;

    bool matches(const QString &source, qint64 size, const QString &sha256) const;
    bool write(const QString &dest) const;
    // ok (optional) reports whether a record file existed and parsed; an
    // unusable record (bad JSON, wrong version, empty spans) reads as invalid.
    static PartRecord read(const QString &dest, bool *ok = nullptr);
    static void clear(const QString &dest);
};

class PartLock
{
public:
    explicit PartLock(const QString &dest);
    ~PartLock();

    PartLock(const PartLock &) = delete;
    PartLock &operator=(const PartLock &) = delete;

    bool take();
    void release(bool removeFile = false);
    bool held() const { return m_handle != nullptr; }
    QString path() const { return m_path; }

private:
    QString m_path;
    void *m_handle = nullptr; // HANDLE
};

class Landing
{
public:
    Landing(const QString &dest, qint64 expect, const QString &tag, const QString &source,
            const QString &sha256, bool resumable = true);

    bool adopt();
    void start(bool fresh);
    void persist(bool force = false);
    void written(qint64 start, qint64 end) { m_spans.add(start, end); }
    Spans &spans() { return m_spans; }
    const Spans &spans() const { return m_spans; }
    QFile *openWriter(qint64 offset, QString *error = nullptr);
    bool commit(QString *finalPath, QString *error);
    void discard();
    void forget();

    QString plan() const { return m_plan; }
    QString dest() const { return m_dest; }
    QString part() const { return m_part; }
    qint64 expect() const { return m_expect; }
    void setExpect(qint64 expect) { m_expect = expect; }
    bool resumable() const { return m_resumable; }
    PartLock &lock() { return m_lock; }
    const PartLock &lock() const { return m_lock; }

private:
    void dropStale(const QString &part);

    QString m_plan; // what the record and the lock are keyed on, renames aside
    QString m_dest;
    QString m_part;
    QString m_tag;
    QString m_source;
    QString m_sha256;
    qint64 m_expect = -1;
    bool m_resumable = true;
    Spans m_spans;
    PartLock m_lock;
    qint64 m_savedMs = 0;
    bool m_done = false;
};

} // namespace tb
