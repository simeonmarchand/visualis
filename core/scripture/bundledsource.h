#pragma once

#include "scripture/usfx.h"
#include "scripture/versesource.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QString>
#include <QVariant>

#include <atomic>
#include <optional>

class QSqlQuery;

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
// the tables if needed and replacing an earlier copy of the same translation, ignoring the case of
// its abbreviation. Returns an error, or empty. Refuses a translation without a license basis.
// Once `stop` is true, it writes nothing and returns an error.
QString writeBundledTranslation(QSqlDatabase db, const BundledTranslation &translation, const UsfxImport &imported,
                                const std::atomic_bool *stop = nullptr);
// Removes the translation from `db`. It isn't an error when the translation isn't there.
QString removeBundledTranslation(QSqlDatabase db, const QString &abbrev);

// Verses found by their words (#238).
struct VerseMatches {
    QList<Verse> verses;   // at most the limit asked for
    int total = 0;         // how many matched, before the limit
};

// Whether SQLite reports that the file is damaged or isn't a database.
bool saysDamaged(const QSqlError &error);
// Whether SQLite reports that another program has the file locked.
bool saysLocked(const QSqlError &error);

// The read-only bibles.sqlite in the app bundle (KJV, BSB, WEB, LSV), or a file with its schema. Use it on
// the thread that made it, because it owns a Qt SQL connection. It never waits for another program's lock.
class BundledSource final : public VerseSource
{
public:
    explicit BundledSource(const QString &path);
    ~BundledSource() override;
    BundledSource(const BundledSource &) = delete;
    BundledSource &operator=(const BundledSource &) = delete;

    // Why the database couldn't be opened, or empty. verses() then returns it as its error.
    QString openError() const { return m_openError; }
    // Whether the file couldn't be opened because of its contents. This is false when the file is missing,
    // locked by another program or not permitted, because its text may be fine.
    bool damaged() const { return m_damaged; }
    // The file's user_version, or 0 when it couldn't be read.
    int fileVersion() const { return m_fileVersion; }
    // What SQLite reported when the last call of translations(), verses() or findVerses() couldn't read the
    // file. Invalid when it could.
    QSqlError lastError() const { return m_lastError; }
    QList<BundledTranslation> translations() const;
    // The translation a pasted whole chapter is counted in (#207): KJV, else the first; empty
    // when there's none.
    QString countingTranslation() const;

    // A psalm title (verse 0) comes with any range that includes verse 1 of its chapter.
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override;

    // Verses of `translation` with every word of `text` in them, ignoring case and accents. The
    // last word matches as the start of one ("lov" finds "loved") unless a space or punctuation
    // follows it. Those with the words as a phrase come first, then the rest, each in Bible
    // order; at most `limit`. Psalm titles aren't searched. Empty when nothing matches, `limit`
    // is under 1, or the database has no index.
    VerseMatches findVerses(const QString &translation, const QString &text, int limit) const;

private:
    QSqlDatabase database() const;
    // Runs `sql` in `q`, and steps through its rows. A failure goes to m_lastError.
    bool run(QSqlQuery &q, const QString &sql, const QVariantList &values = {}) const;
    bool next(QSqlQuery &q) const;
    std::optional<qint64> translationId(const QString &abbrev) const;
    PassageResult lookUp(const QString &translation, const QList<VerseRange> &ranges) const;

    QString m_connectionName;
    QString m_openError;
    mutable QSqlError m_lastError;
    bool m_damaged = false;
    int m_fileVersion = 0;
    bool m_canFind = false;   // the database has the full-text index
};

} // namespace visualis
