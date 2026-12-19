#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QFile>
#include <QMap>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// Offsets of the fields in each zip record (APPNOTE.TXT 4.3), in bytes from the record's
// signature. All fields are little-endian.
namespace zipformat {
namespace local {   // a local file header, just before an entry's data
constexpr quint32 kSignature = 0x04034b50;
constexpr int kVersionNeeded = 4;
constexpr int kFlags = 6;
constexpr int kMethod = 8;
constexpr int kTime = 10;
constexpr int kDate = 12;
constexpr int kCrc = 14;
constexpr int kCompressedSize = 18;
constexpr int kUncompressedSize = 22;
constexpr int kNameLength = 26;
constexpr int kExtraLength = 28;
constexpr int kSize = 30;   // then the name and the extra field
} // namespace local
namespace central {   // an entry in the central directory
constexpr quint32 kSignature = 0x02014b50;
constexpr int kVersionNeeded = 6;
constexpr int kFlags = 8;
constexpr int kMethod = 10;
constexpr int kTime = 12;
constexpr int kDate = 14;
constexpr int kCrc = 16;
constexpr int kCompressedSize = 20;
constexpr int kUncompressedSize = 24;
constexpr int kNameLength = 28;
constexpr int kExtraLength = 30;
constexpr int kCommentLength = 32;
constexpr int kLocalHeaderOffset = 42;
constexpr int kSize = 46;   // then the name, the extra field and the comment
} // namespace central
namespace end {   // the end-of-central-directory record, last in the file
constexpr quint32 kSignature = 0x06054b50;
constexpr int kEntriesOnDisk = 8;
constexpr int kEntries = 10;
constexpr int kDirectorySize = 12;
constexpr int kDirectoryOffset = 16;
constexpr int kCommentLength = 20;
constexpr int kSize = 22;   // then a comment of up to 0xffff bytes
} // namespace end
constexpr quint16 kStored = 0;
constexpr quint16 kDeflated = 8;
constexpr quint16 kEncrypted = 1;      // a bit in central::kFlags
constexpr quint16 kSizesAfter = 0x8;   // a bit in the flags: a data descriptor follows the data
} // namespace zipformat

// What inflateUpTo inflated, and why it stopped.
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
// `limit` bytes. Stops at Failed once `cancel` turns true.
Inflation inflateUpTo(QByteArrayView deflated, qint64 limit, const std::atomic_bool *cancel = nullptr);

// Reads entries from a zip file without trusting the sizes the zip states (#488). QZipReader
// inflates an entry in full whatever size it states, and it doesn't expose an entry's offset.
class ZipReader
{
public:
    // Reads the central directory. Skips entries it can't read: encrypted ones, ones compressed
    // with a method other than deflate, and Zip64 ones.
    explicit ZipReader(const QString &path);

    // The entries it can read. Empty when the file is missing or isn't a zip.
    QStringList names() const { return m_entries.keys(); }

    // Returns the entry's bytes. Returns empty when the entry is missing or damaged, when it holds
    // more than `maxBytes` compressed or inflated, or once `cancel` turns true.
    QByteArray read(const QString &name, qint64 maxBytes, const std::atomic_bool *cancel = nullptr);

    // Returns the entry's first `maxBytes` bytes, or all of it when it's shorter, reading and
    // inflating little more than that. Returns empty when the entry is missing or damaged, or
    // once `cancel` turns true.
    QByteArray readStart(const QString &name, qint64 maxBytes, const std::atomic_bool *cancel = nullptr);

    // The bytes read so far: each entry's bytes as read from the file, plus what they inflated to
    // when deflated. Counts entries that read empty because they passed `maxBytes`, were damaged,
    // or ran past the end of the file.
    qint64 bytesRead() const { return m_bytesRead; }

private:
    struct Entry {
        quint16 method = zipformat::kStored;
        qint64 compressed = 0;
        qint64 localHeader = 0;
    };

    void readDirectory();
    // Reads `compressedBytes` of the entry's data and inflates up to `inflateLimit` bytes of it,
    // counting both in bytesRead. A stored entry stops at Ended when `compressedBytes` covers all
    // of it, and at Limit otherwise.
    Inflation readEntry(const Entry &entry, qint64 compressedBytes, qint64 inflateLimit, const std::atomic_bool *cancel);

    QFile m_file;
    QMap<QString, Entry> m_entries;
    qint64 m_bytesRead = 0;
};

// Replaces the entry `name` of the zip at `path` with `bytes`, stored uncompressed (#518). Copies
// every other entry's data as it is, without inflating it. Writes a new zip and puts it in place
// of the old one only once the new zip is whole. Returns empty on success. Otherwise it returns
// the reason and leaves the file unchanged. The reasons are: no such entry, not a zip, damaged,
// or Zip64.
QString replaceZipEntry(const QString &path, const QString &name, const QByteArray &bytes);

// Inflates a raw deflate stream, one without a zlib header. Returns empty when the stream is
// damaged or ends early, when the result would pass `maxBytes`, or once `cancel` turns true.
// Sets `inflated` to the bytes it inflated, even when it then returns empty.
QByteArray inflateCapped(QByteArrayView deflated, qint64 maxBytes, const std::atomic_bool *cancel = nullptr,
                         qint64 *inflated = nullptr);

} // namespace visualis
