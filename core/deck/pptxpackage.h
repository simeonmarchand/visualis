#pragma once

#include "deck/zipreader.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// Reads a .pptx's parts and follows their relationships (#484, #346). Each part read is capped,
// whatever size the zip states, and the parts read together are capped too, so a damaged or
// crafted deck can't make the import allocate much or stay busy for long (#488).
class PptxPackage
{
public:
    // Larger than any slide's XML. Pictures and videos are parts too, but the readers never read them.
    static constexpr qint64 kMaxPartBytes = 16 * 1024 * 1024;
    // All the parts one import reads, together.
    static constexpr qint64 kMaxBytesRead = 256 * 1024 * 1024;

    PptxPackage(const QString &path, const std::atomic_bool *cancel, qint64 maxBytesRead = kMaxBytesRead);

    QStringList parts() const { return m_zip.names(); }

    // Why what was read can't be used: the file isn't a zip, the read was cancelled, or the parts
    // read passed `maxBytesRead`. Parts read after a cancel or past the budget come back empty,
    // so check this after reading. Empty when the reads are whole.
    QString error() const;

    // Returns empty when the part is missing, damaged or over kMaxPartBytes, after a cancel, or
    // once the parts read add up to `maxBytesRead`. The last part read may pass it by up to twice
    // kMaxPartBytes: what it reads from the file plus what that inflates to.
    QByteArray read(const QString &part);

    // Returns the target of `part`'s relationship of type `type`, such as "slideLayout" or
    // "theme". Returns empty when there is none.
    QString related(const QString &part, const QString &type);

    // The deck's slide parts in the order the deck shows them: the order of presentation.xml's
    // slide list. Empty when the deck has no presentation part.
    QStringList slides();

private:
    struct Relationship {
        QString id;
        QString type;
        QString target;   // a part name
    };
    // The relationships listed in `relsPart` to other parts in the package. Relative targets are
    // relative to `folder`, which ends in "/", or is empty for the package's root.
    QList<Relationship> relationshipsIn(const QString &relsPart, const QString &folder);
    // `part`'s relationships, from its .rels part beside it in _rels/.
    QList<Relationship> relationshipsOf(const QString &part);

    ZipReader m_zip;
    const std::atomic_bool *m_cancel;
    qint64 m_maxBytesRead;
    bool m_overBudget = false;
};

} // namespace visualis
