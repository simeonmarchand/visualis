#include "scripture/installedbibles.h"

#include "library/library.h"
#include "library/libraryfiles.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>
#include <optional>

namespace visualis {

namespace {

constexpr int kVersion = 1;   // the file's user_version

// The registry's row for `t`, which replaces `old` when there is one.
BibleTranslation rowFor(const BundledTranslation &t, const std::optional<BibleTranslation> &old)
{
    BibleTranslation row = old.value_or(BibleTranslation{});
    row.abbrev = t.abbrev;
    row.name = t.name;
    row.source = QStringLiteral("installed");
    row.sourceConfig = QString::fromUtf8(QJsonDocument(QJsonObject{{"file", t.source}}).toJson(QJsonDocument::Compact));
    row.licenseBasis = t.licenseBasis;
    row.attributionShort = t.attributionShort;
    row.attributionFull = t.attributionFull;
    return row;
}

} // namespace

QString installedBiblesPath(const QString &libraryFolder)
{
    return QDir(libraryFolder).filePath(QStringLiteral("installed-bibles.sqlite"));
}

TextState InstalledBibles::textOf(const QString &abbrev) const
{
    switch (state) {
    case State::Ok:
        break;
    case State::Damaged:
        return TextState::Damaged;
    case State::TooNew:
        return TextState::TooNew;
    case State::Unreadable:
        return TextState::Unreadable;
    }
    const bool here = std::any_of(translations.cbegin(), translations.cend(),
                                  [&](const BundledTranslation &t) { return t.abbrev == abbrev; });
    return here ? TextState::Here : TextState::NotOnMac;
}

InstalledBibles readInstalledBibles(const QString &path)
{
    if (!QFileInfo::exists(path))
        return {};
    const BundledSource source(path);
    if (source.fileVersion() > kVersion)
        return {InstalledBibles::State::TooNew, {}};
    if (!source.openError().isEmpty())
        return {source.damaged() ? InstalledBibles::State::Damaged : InstalledBibles::State::Unreadable, {}};
    const QList<BundledTranslation> translations = source.translations();
    if (const QSqlError error = source.lastError(); error.isValid())   // or it would look as if none were installed
        return {saysDamaged(error) ? InstalledBibles::State::Damaged : InstalledBibles::State::Unreadable, {}};
    return {InstalledBibles::State::Ok, translations};
}

QString installProblem(const QList<BibleTranslation> &registered, const BundledTranslation &t)
{
    // Some scripts write vowels as marks (\p{M}) on a letter.
    static const QRegularExpression abbreviation(QStringLiteral("^[\\p{L}\\p{N}][\\p{L}\\p{M}\\p{N}-]*$"));
    if (t.abbrev.trimmed().isEmpty())
        return QStringLiteral("Give the translation an abbreviation.");
    if (t.abbrev.size() > kMaxAbbreviationLength)
        return QStringLiteral("The abbreviation can have at most %1 characters.").arg(kMaxAbbreviationLength);
    if (!abbreviation.match(t.abbrev).hasMatch())
        return QStringLiteral("The abbreviation can have only letters, numbers and hyphens.");
    if (const auto taken = findTranslation(registered, t.abbrev); taken && taken->bundled())
        return QStringLiteral("%1 comes with Visualis. Choose another abbreviation.").arg(taken->abbrev);
    else if (taken && !taken->installed())
        return QStringLiteral("The library already has another translation called %1. Choose another abbreviation.")
            .arg(taken->abbrev);
    if (t.name.trimmed().isEmpty())
        return QStringLiteral("Give the translation a name.");
    if (t.name.size() > kMaxTranslationNameLength)
        return QStringLiteral("The name can have at most %1 characters.").arg(kMaxTranslationNameLength);
    if (t.licenseBasis != QLatin1String("public_domain") && t.licenseBasis != QLatin1String("open_license"))
        return QStringLiteral("Choose why the church may use it.");
    if (t.licenseBasis == QLatin1String("open_license") && t.attributionFull.trimmed().isEmpty())
        return QStringLiteral("An open license needs the attribution shown on the slides.");
    if (t.attributionFull.size() > kMaxAttributionLength)
        return QStringLiteral("The attribution can have at most %1 characters.").arg(kMaxAttributionLength);
    return {};
}

std::unique_ptr<StagedBibles> StagedBibles::withTranslation(const QString &path, const BundledTranslation &translation,
                                                            const UsfxImport &text, const std::atomic_bool *stop)
{
    std::unique_ptr<StagedBibles> staged(new StagedBibles([translation](Library &library) {
        TranslationStore store(library);
        const QList<BibleTranslation> all = store.list();
        if (const QString problem = installProblem(all, translation); !problem.isEmpty())
            return TranslationStore::Result{false, problem};
        BibleTranslation row = rowFor(translation, findTranslation(all, translation.abbrev));
        return store.save(row);
    }));
    staged->stage(path, false, [&](QSqlDatabase &db) { return writeBundledTranslation(db, translation, text, stop); }, stop);
    return staged;
}

std::unique_ptr<StagedBibles> StagedBibles::without(const QString &path, const QString &abbrev, const std::atomic_bool *stop)
{
    std::unique_ptr<StagedBibles> staged(new StagedBibles([abbrev](Library &library) {
        TranslationStore store(library);
        const std::optional<BibleTranslation> old = findTranslation(store.list(), abbrev);
        if (!old || !old->installed())
            return TranslationStore::Result{false, QStringLiteral("%1 isn't an installed translation.").arg(abbrev)};
        if (const TranslationStore::Result removed = store.remove(old->id); !removed.ok)
            return removed;
        // Otherwise, installing it again later would make it the default again without telling anyone.
        const QString key = QString::fromLatin1(TranslationStore::kDefaultSetting);
        if (library.setting(key).compare(old->abbrev, Qt::CaseInsensitive) != 0)
            return TranslationStore::Result{};
        const Library::WriteNow reset = library.setSetting(key, QString::fromLatin1(TranslationStore::kDefaultTranslation));
        return TranslationStore::Result{reset.ok(), reset.error, reset.busy()};
    }));
    staged->stage(path, true, [&](QSqlDatabase &db) { return removeBundledTranslation(db, abbrev); }, stop);
    return staged;
}

void StagedBibles::stage(const QString &path, bool needsOld, const TextChange &change, const std::atomic_bool *stop)
{
    const auto failed = [this](const QString &why) {
        m_error = QStringLiteral("The installed Bibles couldn't be written: %1.").arg(why);
    };
    const auto stopped = [stop] { return stop && *stop; };
    bool hasOld = false;
    switch (readInstalledBibles(path).state) {
    case InstalledBibles::State::Ok:
        hasOld = QFileInfo::exists(path);
        break;
    case InstalledBibles::State::Damaged:
        m_oldIsDamaged = true;
        break;
    case InstalledBibles::State::TooNew:
        m_error = QStringLiteral("A newer Visualis installed this library's translations. Use that version to change them.");
        return;
    case InstalledBibles::State::Unreadable:   // a new file would lose the translations in it
        m_error = QStringLiteral("The installed Bibles can't be read right now. Another program may be using them.");
        return;
    }

    m_swap = std::make_unique<FileSwap>(path);
    if (hasOld && !stopped()) {
        QSqlError refused;
        withConnection(path, QStringLiteral("QSQLITE_OPEN_READONLY"), [&](QSqlDatabase &db) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("VACUUM INTO ?"));
            q.addBindValue(m_swap->newFile());
            if (!q.exec())
                refused = q.lastError();
            return QString();
        });
        if (saysDamaged(refused)) {   // past its first pages: as for a file that doesn't open
            m_oldIsDamaged = true;
            hasOld = false;
            m_swap = std::make_unique<FileSwap>(path);
        } else if (refused.isValid()) {
            return failed(refused.text());
        }
    }
    if (!hasOld && needsOld) {
        m_swap.reset();
        return;
    }
    const QString error = withConnection(m_swap->newFile(), {}, [&](QSqlDatabase &db) {
        QSqlQuery q(db);
        // The file is deleted if anything fails, so it needs no journal and only one sync at the end.
        q.exec(QStringLiteral("PRAGMA journal_mode = OFF"));
        q.finish();
        q.exec(QStringLiteral("PRAGMA synchronous = OFF"));
        if (const QString changed = change(db); !changed.isEmpty())
            return changed;
        return q.exec(QStringLiteral("PRAGMA user_version = %1").arg(kVersion)) ? QString() : q.lastError().text();
    });
    if (stopped())
        return failed(QStringLiteral("stopped"));
    if (!error.isEmpty())
        return failed(error);
    if (const QString unprepared = m_swap->prepare(); !unprepared.isEmpty())
        failed(unprepared);
}

TranslationStore::Result StagedBibles::commit(Library &library)
{
    if (!ok())
        return {false, m_error};
    const auto failed = [](const QString &why) {
        return TranslationStore::Result{false, QStringLiteral("The installed Bibles couldn't be changed: %1.").arg(why)};
    };
    const std::unique_ptr<FileSwap> swap = std::move(m_swap);   // puts the old file back unless finished
    m_error = QStringLiteral("This change was already tried.");   // the new file is gone after this
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, tx.error(), tx.busy()};
    if (const TranslationStore::Result changed = m_changeRow(library); !changed.ok)
        return changed;
    if (swap) {
        if (const QString error = swap->swapIn(); !error.isEmpty())
            return failed(error);
    }
    if (const QString error = tx.commit(); !error.isEmpty())
        return failed(error);
    if (swap)
        swap->finish(m_oldIsDamaged ? QStringLiteral(".damaged") : QString());   // what can't be read isn't deleted
    return {};
}

TranslationStore::Result refreshInstalled(Library &library, const QList<BundledTranslation> &installed)
{
    TranslationStore store(library);
    const QList<BibleTranslation> all = store.list();
    for (auto it = installed.cbegin(); it != installed.cend(); ++it) {
        const BundledTranslation &t = *it;
        // The newest text counts, if a build before the one that compared all letters left two.
        if (std::any_of(it + 1, installed.cend(), [&t](const BundledTranslation &newer) {
                return newer.abbrev.compare(t.abbrev, Qt::CaseInsensitive) == 0;
            }))
            continue;
        const std::optional<BibleTranslation> old = findTranslation(all, t.abbrev);
        if (!old || !old->installed())
            continue;
        BibleTranslation row = rowFor(t, old);
        if (row == *old)
            continue;
        if (const TranslationStore::Result saved = store.save(row); !saved.ok)
            return saved;
    }
    return {};
}

} // namespace visualis
