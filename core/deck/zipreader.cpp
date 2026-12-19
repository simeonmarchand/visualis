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

struct Inflation {
    enum class Stop {
        Ended,        // the stream ended
        Limit,        // the output reached the limit
        InputEnded,   // the input ran out first
        Failed,       // damaged, or cancelled
    };
    QByteArray bytes;   // what was inflated, even when it stopped early
    Stop stop = Stop::Failed;
};

// Inflates a raw deflate stream, one without a zlib header, until it ends or the output holds
// `limit` bytes.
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

} // namespace

ZipReader::ZipReader(const QString &path)
    : m_file(path)
{
    if (m_file.open(QIODevice::ReadOnly))
        readDirectory();
}

QByteArray ZipReader::readAt(qint64 offset, qint64 size)
{
    return visualis::readAt(m_file, offset, size);
}

void ZipReader::readDirectory()
{
    const std::optional<Directory> found = readDirectoryOf(m_file);
    if (!found)
        return;
    const QByteArray &directory = found->records;
    for (qsizetype at = 0; directory.size() - at >= zf::central::kSize;) {
        const char *header = directory.constData() + at;
        if (u32(header, 0) != zf::central::kSignature)
            break;
        const quint16 nameLength = u16(header, zf::central::kNameLength);
        const qsizetype next = at + zf::central::kSize + nameLength + u16(header, zf::central::kExtraLength)
                               + u16(header, zf::central::kCommentLength);
        if (next > directory.size())
            break;
        const Entry entry{u16(header, zf::central::kMethod), u32(header, zf::central::kCompressedSize),
                          u32(header, zf::central::kLocalHeaderOffset)};
        const bool encrypted = u16(header, zf::central::kFlags) & zf::kEncrypted;
        const bool zip64 = entry.compressed == 0xffffffff || entry.localHeader == 0xffffffff;
        const bool known = entry.method == zf::kStored || entry.method == zf::kDeflated;
        if (!encrypted && !zip64 && known)
            m_entries.insert(QString::fromUtf8(header + zf::central::kSize, nameLength), entry);
        at = next;
    }
}

qint64 ZipReader::dataOffset(const Entry &entry)
{
    const QByteArray local = readAt(entry.localHeader, zf::local::kSize);
    if (local.size() < zf::local::kSize || u32(local.constData(), 0) != zf::local::kSignature)
        return -1;
    return entry.localHeader + zf::local::kSize + u16(local.constData(), zf::local::kNameLength)
           + u16(local.constData(), zf::local::kExtraLength);
}

QByteArray ZipReader::read(const QString &name, qint64 maxBytes, const std::atomic_bool *cancel)
{
    // Deflate adds at most a few bytes per 64 KB to data it can't shrink. An entry over the cap
    // when compressed is therefore over the cap when inflated.
    const auto entry = m_entries.constFind(name);
    if (entry == m_entries.cend() || entry->compressed > maxBytes || isCancelled(cancel))
        return {};
    const qint64 data = dataOffset(*entry);
    if (data < 0)
        return {};
    const QByteArray raw = readAt(data, entry->compressed);
    m_bytesRead += raw.size();
    if (raw.size() != entry->compressed)
        return {};   // the file ends first
    if (entry->method == zf::kStored)
        return raw;
    qint64 inflated = 0;
    QByteArray bytes = inflateCapped(raw, maxBytes, cancel, &inflated);
    m_bytesRead += inflated;
    return bytes;
}

QByteArray ZipReader::readStart(const QString &name, qint64 maxBytes, const std::atomic_bool *cancel)
{
    const auto entry = m_entries.constFind(name);
    if (entry == m_entries.cend() || isCancelled(cancel))
        return {};
    const qint64 data = dataOffset(*entry);
    if (data < 0)
        return {};
    // Deflate adds at most a few bytes per 64 KB to data it can't shrink, so this much of the
    // stream inflates to at least `maxBytes`.
    const qint64 wanted = qMin(entry->compressed, entry->method == zf::kStored ? maxBytes : maxBytes + maxBytes / 64 + 1024);
    const QByteArray raw = readAt(data, wanted);
    m_bytesRead += raw.size();
    if (raw.size() != wanted)
        return {};   // the file ends first
    if (entry->method == zf::kStored)
        return raw;
    const Inflation inflation = inflateUpTo(raw, maxBytes, cancel);
    m_bytesRead += inflation.bytes.size();
    // Running out of input is fine when the input was cut here, not when the entry ends early.
    const bool cut = wanted < entry->compressed;
    if (inflation.stop == Inflation::Stop::Ended || inflation.stop == Inflation::Stop::Limit
        || (inflation.stop == Inflation::Stop::InputEnded && cut))
        return inflation.bytes;
    return {};
}

QByteArray inflateCapped(QByteArrayView deflated, qint64 maxBytes, const std::atomic_bool *cancel, qint64 *inflated)
{
    // Up to one byte past the cap: a stream that would pass the cap stops at that byte, and the
    // rest of it is never inflated.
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
    // up front, and the directory entry gets the new header's offset.
    QByteArray newDirectory;
    bool replaced = false;
    const QByteArray &records = directory->records;
    for (qsizetype at = 0; at < records.size();) {
        if (records.size() - at < zf::central::kSize || u32(records.constData() + at, 0) != zf::central::kSignature)
            return damaged();
        const char *header = records.constData() + at;
        const quint16 nameLength = u16(header, zf::central::kNameLength);
        const qsizetype size = zf::central::kSize + nameLength + u16(header, zf::central::kExtraLength)
                               + u16(header, zf::central::kCommentLength);
        if (at + size > records.size())
            return damaged();
        QByteArray record = records.mid(at, size);
        at += size;
        const QByteArray entryName = record.mid(zf::central::kSize, nameLength);
        const quint32 compressed = u32(record, zf::central::kCompressedSize);
        const quint32 localHeader = u32(record, zf::central::kLocalHeaderOffset);
        if (compressed == 0xffffffff || u32(record, zf::central::kUncompressedSize) == 0xffffffff || localHeader == 0xffffffff)
            return damaged();   // Zip64
        const QByteArray local = readAt(in, localHeader, zf::local::kSize);
        if (local.size() < zf::local::kSize || u32(local, 0) != zf::local::kSignature)
            return damaged();
        const qint64 data = qint64(localHeader) + zf::local::kSize + u16(local, zf::local::kNameLength)
                            + u16(local, zf::local::kExtraLength);
        const qint64 newLocalHeader = out.pos();
        if (newLocalHeader >= 0xffffffff)
            return damaged();

        const bool replacing = entryName == name.toUtf8();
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
