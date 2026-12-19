#include "deck/zipreader.h"

#include <QFileInfo>
#include <QSaveFile>
#include <QScopeGuard>
#include <QtEndian>

#include <zlib.h>

#include <limits>
#include <optional>
#include <utility>

namespace visualis {

namespace {

namespace zf = zipformat;

// A central directory entry is at least 46 bytes, so this leaves room for hundreds of thousands
// of entries, far more than any deck has.
constexpr qint64 kMaxDirectoryBytes = 16 * 1024 * 1024;

constexpr qint64 kInflateStepBytes = 64 * 1024;
constexpr qint64 kCopyStepBytes = 1024 * 1024;

quint16 u16(const char *record, int field) { return qFromLittleEndian<quint16>(record + field); }
quint32 u32(const char *record, int field) { return qFromLittleEndian<quint32>(record + field); }
quint16 u16(const QByteArray &record, int field) { return u16(record.constData(), field); }
quint32 u32(const QByteArray &record, int field) { return u32(record.constData(), field); }

bool isCancelled(const std::atomic_bool *cancel) { return cancel && cancel->load(); }

QByteArray readAt(QFile &file, qint64 offset, qint64 size)
{
    return file.seek(offset) ? file.read(size) : QByteArray();
}

struct Directory {
    QByteArray records;   // the central directory
    QByteArray end;       // the end-of-central-directory record, without its comment
};

std::optional<Directory> readDirectoryOf(QFile &file)
{
    const qint64 tailSize = qMin<qint64>(file.size(), zf::end::kSize + 0xffff);   // the record and the longest comment
    const QByteArray tail = readAt(file, file.size() - tailSize, tailSize);
    if (tail.size() < zf::end::kSize)
        return std::nullopt;   // lastIndexOf would count a negative start from the end
    char signature[4];
    qToLittleEndian(zf::end::kSignature, signature);
    const qsizetype end = tail.lastIndexOf(QByteArrayView(signature, 4), tail.size() - zf::end::kSize);
    if (end < 0)
        return std::nullopt;
    const char *record = tail.constData() + end;
    const qint64 size = u32(record, zf::end::kDirectorySize);
    if (size > kMaxDirectoryBytes)
        return std::nullopt;
    QByteArray directory = readAt(file, u32(record, zf::end::kDirectoryOffset), size);
    if (directory.size() != size)
        return std::nullopt;   // it doesn't fit in the file
    return Directory{directory, tail.mid(end, zf::end::kSize)};
}

// The records of a central directory, in order, up to the first damaged record.
struct CentralRecords {
    QList<QByteArrayView> records;
    bool complete = false;   // every record was read, to the end of the directory
};

CentralRecords centralRecords(const QByteArray &directory)
{
    CentralRecords result;
    qsizetype at = 0;
    while (directory.size() - at >= zf::central::kSize) {
        const char *header = directory.constData() + at;
        if (u32(header, 0) != zf::central::kSignature)
            return result;
        const qsizetype size = zf::central::kSize + u16(header, zf::central::kNameLength)
                               + u16(header, zf::central::kExtraLength) + u16(header, zf::central::kCommentLength);
        if (at + size > directory.size())
            return result;
        result.records << QByteArrayView(header, size);
        at += size;
    }
    result.complete = at == directory.size();
    return result;
}

// Where an entry's data starts in the file, after the local header at `localHeader`. Returns -1
// when there's no local header there.
qint64 dataOffset(QFile &file, qint64 localHeader)
{
    const QByteArray local = readAt(file, localHeader, zf::local::kSize);
    if (local.size() < zf::local::kSize || u32(local, 0) != zf::local::kSignature)
        return -1;
    return localHeader + zf::local::kSize + u16(local, zf::local::kNameLength) + u16(local, zf::local::kExtraLength);
}

} // namespace

ZipReader::ZipReader(const QString &path)
    : m_file(path)
{
    if (m_file.open(QIODevice::ReadOnly))
        readDirectory();
}

void ZipReader::readDirectory()
{
    const std::optional<Directory> found = readDirectoryOf(m_file);
    if (!found)
        return;
    // A damaged record ends the directory. The entries before it can still be read.
    for (const QByteArrayView record : centralRecords(found->records).records) {
        const char *header = record.data();
        const quint16 nameLength = u16(header, zf::central::kNameLength);
        const Entry entry{u16(header, zf::central::kMethod), u32(header, zf::central::kCompressedSize),
                          u32(header, zf::central::kLocalHeaderOffset)};
        const bool encrypted = u16(header, zf::central::kFlags) & zf::kEncrypted;
        const bool zip64 = entry.compressed == 0xffffffff || entry.localHeader == 0xffffffff;
        const bool known = entry.method == zf::kStored || entry.method == zf::kDeflated;
        if (!encrypted && !zip64 && known)
            m_entries.insert(QString::fromUtf8(header + zf::central::kSize, nameLength), entry);
    }
}

Inflation ZipReader::readEntry(const Entry &entry, qint64 compressedBytes, qint64 inflateLimit,
                               const std::atomic_bool *cancel)
{
    using Stop = Inflation::Stop;
    if (isCancelled(cancel))
        return {};
    const qint64 data = dataOffset(m_file, entry.localHeader);
    if (data < 0)
        return {};
    const QByteArray raw = readAt(m_file, data, compressedBytes);
    m_bytesRead += raw.size();
    if (raw.size() != compressedBytes)
        return {};   // the file ends first
    if (entry.method == zf::kStored)
        return {raw, compressedBytes == entry.compressed ? Stop::Ended : Stop::Limit};
    Inflation inflation = inflateUpTo(raw, inflateLimit, cancel);
    m_bytesRead += inflation.bytes.size();
    return inflation;
}

QByteArray ZipReader::read(const QString &name, qint64 maxBytes, const std::atomic_bool *cancel)
{
    // Deflate adds at most a few bytes per 64 KB to data it can't shrink. An entry over the cap
    // when compressed is therefore over the cap when inflated.
    const auto entry = m_entries.constFind(name);
    if (entry == m_entries.cend() || entry->compressed > maxBytes)
        return {};
    // Inflate up to one byte past the cap. A stream that would pass the cap stops at that byte,
    // and the rest of it is never inflated.
    Inflation inflation = readEntry(*entry, entry->compressed, maxBytes + 1, cancel);
    if (inflation.stop != Inflation::Stop::Ended || inflation.bytes.size() > maxBytes)
        return {};
    return std::move(inflation.bytes);
}

QByteArray ZipReader::readStart(const QString &name, qint64 maxBytes, const std::atomic_bool *cancel)
{
    using Stop = Inflation::Stop;
    const auto entry = m_entries.constFind(name);
    if (entry == m_entries.cend())
        return {};
    // Deflate adds at most a few bytes per 64 KB to data it can't shrink, so this much of the
    // stream inflates to at least `maxBytes`.
    const qint64 wanted = qMin(entry->compressed, entry->method == zf::kStored ? maxBytes : maxBytes + maxBytes / 64 + 1024);
    Inflation inflation = readEntry(*entry, wanted, maxBytes, cancel);
    // Running out of input is fine when the input was cut here, not when the entry ends early.
    const bool cut = wanted < entry->compressed;
    if (inflation.stop == Stop::Ended || inflation.stop == Stop::Limit || (inflation.stop == Stop::InputEnded && cut))
        return std::move(inflation.bytes);
    return {};
}

Inflation inflateUpTo(QByteArrayView deflated, qint64 limit, const std::atomic_bool *cancel)
{
    using Stop = Inflation::Stop;
    Inflation result;
    z_stream stream{};
    if (deflated.size() > std::numeric_limits<uInt>::max())   // zlib takes its input size as a uInt
        return result;
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)   // raw deflate, with no zlib header
        return result;
    const auto end = qScopeGuard([&] { inflateEnd(&stream); });
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(deflated.data()));   // zlib doesn't write to it
    stream.avail_in = uInt(deflated.size());

    // Grows the output buffer in steps, up to the limit.
    QByteArray &out = result.bytes;
    while (out.size() < limit) {
        if (isCancelled(cancel)) {
            result.stop = Stop::Failed;
            return result;
        }
        const qsizetype used = out.size();
        out.resize(qMin<qint64>(used + kInflateStepBytes, limit));
        stream.next_out = reinterpret_cast<Bytef *>(out.data() + used);
        stream.avail_out = uInt(out.size() - used);
        const int status = inflate(&stream, Z_NO_FLUSH);
        out.resize(out.size() - stream.avail_out);
        if (status == Z_STREAM_END) {
            result.stop = Stop::Ended;
            return result;
        }
        if (status != Z_OK) {   // damaged, or out of input (Z_BUF_ERROR)
            result.stop = status == Z_BUF_ERROR && stream.avail_in == 0 ? Stop::InputEnded : Stop::Failed;
            return result;
        }
    }
    result.stop = Stop::Limit;
    return result;
}

QByteArray inflateCapped(QByteArrayView deflated, qint64 maxBytes, const std::atomic_bool *cancel, qint64 *inflated)
{
    // Inflate up to one byte past the cap. A stream that would pass the cap stops at that byte,
    // and the rest of it is never inflated.
    const Inflation inflation = inflateUpTo(deflated, maxBytes + 1, cancel);
    if (inflated)
        *inflated = inflation.bytes.size();
    if (inflation.stop != Inflation::Stop::Ended || inflation.bytes.size() > maxBytes)
        return {};
    return inflation.bytes;
}

QString replaceZipEntry(const QString &path, const QString &name, const QByteArray &bytes)
{
    const auto put16 = [](QByteArray &record, int field, quint16 value) { qToLittleEndian(value, record.data() + field); };
    const auto put32 = [](QByteArray &record, int field, quint32 value) { qToLittleEndian(value, record.data() + field); };
    const auto damaged = [&] { return QStringLiteral("\"%1\" is damaged or uses Zip64.").arg(QFileInfo(path).fileName()); };

    QFile in(path);
    if (!in.open(QIODevice::ReadOnly))
        return in.errorString();
    const std::optional<Directory> directory = readDirectoryOf(in);
    if (!directory)
        return QStringLiteral("\"%1\" isn't a zip.").arg(QFileInfo(path).fileName());
    QSaveFile out(path);   // removes what it wrote unless committed
    if (!out.open(QIODevice::WriteOnly))
        return out.errorString();

    // Each entry gets a new local header made from its directory entry, which states the sizes
    // up front. The directory entry gets the new header's offset.
    const CentralRecords records = centralRecords(directory->records);
    if (!records.complete)
        return damaged();
    QByteArray newDirectory;
    bool replaced = false;
    for (const QByteArrayView view : records.records) {
        QByteArray record = view.toByteArray();
        const quint16 nameLength = u16(record, zf::central::kNameLength);
        const QByteArray entryName = record.mid(zf::central::kSize, nameLength);
        const quint32 compressed = u32(record, zf::central::kCompressedSize);
        const quint32 localHeader = u32(record, zf::central::kLocalHeaderOffset);
        if (compressed == 0xffffffff || u32(record, zf::central::kUncompressedSize) == 0xffffffff || localHeader == 0xffffffff)
            return damaged();   // Zip64
        const qint64 data = dataOffset(in, localHeader);
        if (data < 0)
            return damaged();
        const qint64 newLocalHeader = out.pos();
        const bool replacing = entryName == name.toUtf8();
        // A whole zip is no larger than the input with the new bytes. Entries that share data,
        // which only a crafted zip has, would make it larger, so stop there.
        if (newLocalHeader >= 0xffffffff
            || newLocalHeader + zf::local::kSize + nameLength + (replacing ? bytes.size() : compressed) > in.size() + bytes.size())
            return damaged();

        put16(record, zf::central::kFlags, u16(record, zf::central::kFlags) & ~zf::kSizesAfter);
        if (replacing) {
            put16(record, zf::central::kMethod, zf::kStored);
            put32(record, zf::central::kCrc, crc32(0, reinterpret_cast<const Bytef *>(bytes.constData()), uInt(bytes.size())));
            put32(record, zf::central::kCompressedSize, quint32(bytes.size()));
            put32(record, zf::central::kUncompressedSize, quint32(bytes.size()));
        }
        put32(record, zf::central::kLocalHeaderOffset, quint32(newLocalHeader));
        QByteArray newLocal(zf::local::kSize, '\0');
        put32(newLocal, 0, zf::local::kSignature);
        for (const auto [from, to] : {std::pair(zf::central::kVersionNeeded, zf::local::kVersionNeeded),
                                      std::pair(zf::central::kFlags, zf::local::kFlags),
                                      std::pair(zf::central::kMethod, zf::local::kMethod),
                                      std::pair(zf::central::kTime, zf::local::kTime),
                                      std::pair(zf::central::kDate, zf::local::kDate)})
            put16(newLocal, to, u16(record, from));
        for (const auto [from, to] : {std::pair(zf::central::kCrc, zf::local::kCrc),
                                      std::pair(zf::central::kCompressedSize, zf::local::kCompressedSize),
                                      std::pair(zf::central::kUncompressedSize, zf::local::kUncompressedSize)})
            put32(newLocal, to, u32(record, from));
        put16(newLocal, zf::local::kNameLength, nameLength);
        out.write(newLocal + entryName);

        if (replacing) {
            out.write(bytes);
            replaced = true;
        } else {
            if (!in.seek(data))
                return damaged();
            for (qint64 left = compressed; left > 0;) {
                const QByteArray chunk = in.read(qMin<qint64>(left, kCopyStepBytes));
                if (chunk.isEmpty())
                    return damaged();   // the file ends first
                out.write(chunk);
                left -= chunk.size();
            }
        }
        newDirectory += record;
    }
    if (!replaced)
        return QStringLiteral("\"%1\" has no \"%2\".").arg(QFileInfo(path).fileName(), name);

    if (out.pos() + newDirectory.size() > 0xffffffff)
        return damaged();   // past what a zip without Zip64 can address
    QByteArray end = directory->end;
    put16(end, zf::end::kCommentLength, 0);
    put32(end, zf::end::kDirectoryOffset, quint32(out.pos()));
    put32(end, zf::end::kDirectorySize, quint32(newDirectory.size()));
    out.write(newDirectory + end);
    in.close();   // Windows can't replace a file that's open
    if (!out.commit())
        return out.errorString();
    return {};
}

} // namespace visualis
