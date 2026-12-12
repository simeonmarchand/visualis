#include "deck/zipreader.h"

#include <QScopeGuard>
#include <QtEndian>

#include <zlib.h>

#include <limits>

namespace visualis {

namespace {

namespace zf = zipformat;

// A central directory entry is at least 46 bytes, so this leaves room for hundreds of thousands
// of entries, far more than any deck has.
constexpr qint64 kMaxDirectoryBytes = 16 * 1024 * 1024;

constexpr qint64 kInflateStepBytes = 64 * 1024;

quint16 u16(const char *record, int field) { return qFromLittleEndian<quint16>(record + field); }
quint32 u32(const char *record, int field) { return qFromLittleEndian<quint32>(record + field); }

bool isCancelled(const std::atomic_bool *cancel) { return cancel && cancel->load(); }

} // namespace

ZipReader::ZipReader(const QString &path)
    : m_file(path)
{
    if (m_file.open(QIODevice::ReadOnly))
        readDirectory();
}

QByteArray ZipReader::readAt(qint64 offset, qint64 size)
{
    return m_file.seek(offset) ? m_file.read(size) : QByteArray();
}

void ZipReader::readDirectory()
{
    const qint64 tailSize = qMin<qint64>(m_file.size(), zf::end::kSize + 0xffff);   // the record and the longest comment
    const QByteArray tail = readAt(m_file.size() - tailSize, tailSize);
    if (tail.size() < zf::end::kSize)
        return;   // lastIndexOf would count a negative start from the end
    char signature[4];
    qToLittleEndian(zf::end::kSignature, signature);
    const qsizetype end = tail.lastIndexOf(QByteArrayView(signature, 4), tail.size() - zf::end::kSize);
    if (end < 0)
        return;
    const char *record = tail.constData() + end;
    const qint64 size = u32(record, zf::end::kDirectorySize);
    if (size > kMaxDirectoryBytes)
        return;
    const QByteArray directory = readAt(u32(record, zf::end::kDirectoryOffset), size);
    if (directory.size() != size)
        return;   // it doesn't fit in the file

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

QByteArray ZipReader::read(const QString &name, qint64 maxBytes, const std::atomic_bool *cancel)
{
    // Deflate adds at most a few bytes per 64 KB to data it can't shrink. An entry over the cap
    // when compressed is therefore over the cap when inflated.
    const auto entry = m_entries.constFind(name);
    if (entry == m_entries.cend() || entry->compressed > maxBytes || isCancelled(cancel))
        return {};
    const QByteArray local = readAt(entry->localHeader, zf::local::kSize);
    if (local.size() < zf::local::kSize || u32(local.constData(), 0) != zf::local::kSignature)
        return {};
    const qint64 data = entry->localHeader + zf::local::kSize + u16(local.constData(), zf::local::kNameLength)
                        + u16(local.constData(), zf::local::kExtraLength);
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

QByteArray inflateCapped(QByteArrayView deflated, qint64 maxBytes, const std::atomic_bool *cancel, qint64 *inflated)
{
    if (inflated)
        *inflated = 0;
    z_stream stream{};
    if (deflated.size() > std::numeric_limits<uInt>::max())   // zlib takes its input size as a uInt
        return {};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)   // raw deflate, with no zlib header
        return {};
    const auto end = qScopeGuard([&] { inflateEnd(&stream); });
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(deflated.data()));   // zlib doesn't write to it
    stream.avail_in = uInt(deflated.size());

    // Grows the output buffer in steps, up to one byte past the cap. A stream that would pass the
    // cap stops at that byte, and the rest of it is never inflated.
    QByteArray out;
    for (int status = Z_OK; status != Z_STREAM_END;) {
        if (isCancelled(cancel))
            return {};
        const qsizetype used = out.size();
        out.resize(qMin<qint64>(used + kInflateStepBytes, maxBytes + 1));
        stream.next_out = reinterpret_cast<Bytef *>(out.data() + used);
        stream.avail_out = uInt(out.size() - used);
        status = inflate(&stream, Z_NO_FLUSH);
        out.resize(out.size() - stream.avail_out);
        if (inflated)
            *inflated = out.size();
        if (status != Z_OK && status != Z_STREAM_END)
            return {};   // damaged, or it ends early (Z_BUF_ERROR)
        if (out.size() > maxBytes)
            return {};
    }
    return out;
}

} // namespace visualis
