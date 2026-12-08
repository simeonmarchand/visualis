#pragma once

#include "scripture/usfx.h"
#include "scripture/versesource.h"

#include <QSqlDatabase>
#include <QString>

namespace visualis {

// A translation in bibles.sqlite and the record of why it may ship (plan 7.1).
struct BundledTranslation {
    QString abbrev;             // "KJV"
    QString name;               // "King James Version"
    QString licenseBasis;       // "public_domain" or "open_license"
    QString attributionShort;   // shown on slides: "LSV"
    QString attributionFull;    // the full notice, where the license asks for one
    QString source;             // the file it was built from: "englsv_usfx.xml"

    bool operator==(const BundledTranslation &) const = default;
};

// Writes `imported` into the bibles database `db` (open and writable) as `translation`, creating
// the tables if needed and replacing an earlier copy of the same translation. Returns an error,
// or empty. Refuses a translation without a license basis.
QString writeBundledTranslation(QSqlDatabase db, const BundledTranslation &translation, const UsfxImport &imported);

// The read-only bibles.sqlite in the app bundle (KJV, BSB, WEB, LSV). Use it on the thread that
// made it: it owns a Qt SQL connection.
class BundledSource final : public VerseSource
{
public:
    explicit BundledSource(const QString &path);
    ~BundledSource() override;
    BundledSource(const BundledSource &) = delete;
    BundledSource &operator=(const BundledSource &) = delete;

    // Why the database couldn't be opened, or empty. verses() then returns it as its error.
    QString openError() const { return m_openError; }
    QList<BundledTranslation> translations() const;
    // The translation a pasted whole chapter is counted in (#207): KJV, else the first; empty
    // when there's none.
    QString countingTranslation() const;

    // A psalm title (verse 0) comes with any range that includes verse 1 of its chapter.
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override;

private:
    QSqlDatabase database() const;

    QString m_connectionName;
    QString m_openError;
};

} // namespace visualis
