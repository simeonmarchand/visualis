#pragma once

#include "deck/zipreader.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// The namespace of r:id and other references to relationships, or its name in decks saved as
// "Strict Open XML".
bool isOfficeRelationships(QStringView uri);
// PresentationML's namespace, or its name in decks saved as "Strict Open XML".
bool isPresentationMl(QStringView uri);

// Reads a .pptx's parts and follows their relationships (#484, #346). It caps each part it reads,
// whatever size the zip states, and caps the total of the parts it reads, so a damaged or
// crafted deck can't make the import allocate much memory or stay busy for long (#488).
class PptxPackage
{
public:
    // Larger than any slide's XML. Pictures and videos are parts too, but the readers never read them.
    static constexpr qint64 kMaxPartBytes = 16 * 1024 * 1024;
    // The cap on the total size of all the parts one import reads.
    static constexpr qint64 kMaxBytesRead = 256 * 1024 * 1024;

    PptxPackage(const QString &path, const std::atomic_bool *cancel, qint64 maxBytesRead = kMaxBytesRead);

    QStringList parts() const { return m_zip.names(); }

    // Why what was read can't be used: the file isn't a zip, the read was cancelled, or the parts
    // read passed `maxBytesRead`. Parts read after a cancel or past the budget are empty, so
    // check this after reading. Empty when every read completed.
    QString error() const;

    // Returns an XML part's text. Returns empty when the part is missing, damaged or over
    // kMaxPartBytes, after a cancel, or once the parts read add up to `maxBytesRead`. Also returns
    // empty when the part isn't UTF-8 or UTF-16 or declares a DTD, which Open Packaging
    // Conventions forbid: a DTD's entities could expand a small part into gigabytes of text.
    // The bytes decide the encoding, never the part's XML declaration, so parse the text this
    // returns. The last part read may pass `maxBytesRead` by up to twice kMaxPartBytes, counting
    // the bytes read from the file and the bytes they inflate to.
    QString read(const QString &part);

    // Returns the first `maxBytes` bytes of a part, which may be binary, such as an embedded font
    // (#518). Returns empty when the part is missing or damaged, after a cancel, or once the parts
    // read add up to `maxBytesRead`. Unlike read(), passing the budget here isn't an error().
    QByteArray readStart(const QString &part, qint64 maxBytes);

    // Returns the target of `part`'s relationship of type `type`, such as "slideLayout" or
    // "theme". Returns empty when there is none.
    QString related(const QString &part, const QString &type);

    // The targets of `part`'s relationships, by relationship id, as `r:id` attributes refer to them.
    QHash<QString, QString> relationshipTargets(const QString &part);

    // The presentation part, ppt/presentation.xml in most decks. Empty when there is none.
    QString presentation();

    // The deck's slide parts in the order of presentation.xml's slide list, which is the order the
    // deck shows them in. Empty when the deck has no presentation part.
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
    // `part`'s relationships, read from its .rels part in the _rels/ folder beside it.
    QList<Relationship> relationshipsOf(const QString &part);

    ZipReader m_zip;
    const std::atomic_bool *m_cancel;
    qint64 m_maxBytesRead;
    bool m_overBudget = false;
};

} // namespace visualis
