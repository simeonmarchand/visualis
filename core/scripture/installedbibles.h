#pragma once

#include "library/fileswap.h"
#include "scripture/biblesource.h"
#include "scripture/bundledsource.h"
#include "scripture/translationstore.h"
#include "scripture/usfx.h"

#include <QList>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <utility>

namespace visualis {

class Library;

// Translations the church installed from a file (#418). Their text is in installed-bibles.sqlite
// in the library folder, with bibles.sqlite's schema. Why each may be used is in the registry, as
// for every translation, and only a registered one is ever shown. Backups and exports leave the
// text out, so a library restored on another Mac has the row and no text.
//
// Every change writes a whole new file beside the old one, off the GUI thread, and then swaps it
// in with one rename together with the registry's row. So a reading never waits for a write, and a
// change that fails or is stopped leaves both as they were.

QString installedBiblesPath(const QString &libraryFolder);

struct InstalledBibles {
    enum class State {
        Ok,           // also when nothing was ever installed
        Damaged,
        TooNew,       // a newer Visualis wrote it
        Unreadable,   // another program holds the file, or it isn't permitted: what's in it may be fine
    };
    State state = State::Ok;
    QList<BundledTranslation> translations;   // the ones whose text is there

    TextState textOf(const QString &abbrev) const;
};
// Doesn't wait for another program's lock.
InstalledBibles readInstalledBibles(const QString &path);

// The longest an installed translation's record can be. The attribution shows on every slide.
constexpr int kMaxAbbreviationLength = 12;
constexpr int kMaxTranslationNameLength = 100;
constexpr int kMaxAttributionLength = 300;
// Why `translation` can't be installed beside the `registered` ones, for the operator; empty when
// it can. An installed translation with the same abbreviation is replaced.
QString installProblem(const QList<BibleTranslation> &registered, const BundledTranslation &translation);

// A change to the installed translations, written and ready: the new file, and the change to the
// registry that goes with it. Nothing has changed until commit().
class StagedBibles
{
public:
    // Write the new file with `translation` in it, or without `abbrev`. Slow, and safe to call from
    // any thread. Check ok() after it.
    static std::unique_ptr<StagedBibles> withTranslation(const QString &path, const BundledTranslation &translation,
                                                         const UsfxImport &text, const std::atomic_bool *stop = nullptr);
    static std::unique_ptr<StagedBibles> without(const QString &path, const QString &abbrev,
                                                 const std::atomic_bool *stop = nullptr);
    StagedBibles(const StagedBibles &) = delete;
    StagedBibles &operator=(const StagedBibles &) = delete;

    bool ok() const { return m_error.isEmpty(); }
    QString error() const { return m_error; }   // for the operator

    // Swaps the new file in, and adds, replaces or removes the translation's row in `library`. A
    // removed default is KJV again. On failure, the text and the library are as they were. Works once.
    TranslationStore::Result commit(Library &library);

private:
    using RowChange = std::function<TranslationStore::Result(Library &)>;
    using TextChange = std::function<QString(QSqlDatabase &)>;   // returns an error, or empty
    explicit StagedBibles(RowChange changeRow) : m_changeRow(std::move(changeRow)) {}
    // Makes the new file: `change` made to a copy of the one at `path`. Without one to copy, `change` is made
    // to an empty file, or there's no new file when `needsOld`.
    void stage(const QString &path, bool needsOld, const TextChange &change, const std::atomic_bool *stop);

    const RowChange m_changeRow;
    std::unique_ptr<FileSwap> m_swap;   // null when only the row changes
    bool m_oldIsDamaged = false;
    QString m_error;
};

// Copies the name and license of each registered installed translation from its text's own record,
// where they differ: a replacement that was cut off, or a backup from before one. Doesn't write
// when nothing differs.
TranslationStore::Result refreshInstalled(Library &library, const QList<BundledTranslation> &installed);

} // namespace visualis
