#include "scripture/biblelibrary.h"

#include "library/songlibrary.h"
#include "scripture/apibiblechoice.h"
#include "scripture/bundledsource.h"
#include "scripture/reference.h"

#include <QCoreApplication>
#include <QDir>
#include <QHash>
#include <QLoggingCategory>
#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

Q_LOGGING_CATEGORY(lcBibles, "visualis.bibles")

namespace {

// How soon to read an installed text again that couldn't be read. Each wait is twice the one before.
constexpr int kFirstWaitMs = 500;
constexpr int kLongestWaitMs = 4000;

QString sourceLabel(const QString &source)
{
    static const QHash<QString, QString> labels = {
        {"bundled", "Bundled"}, {"installed", "Installed"}, {"api_esv", "ESV API"}, {"api_nlt", "NLT API"},
        {"api_bible", "API.Bible"}, {"pasted", "Pasted"}, {"licensed", "Licensed file"},
    };
    return labels.value(source, source);
}

// How the Bibles page describes a translation.
struct Labels {
    QString status;   // its badge
    QString note;     // what to do about it
};

Labels labelsFor(const BibleTranslation &t, TextState text)
{
    switch (text) {
    case TextState::Here:
        if (t.bundled())
            return {QStringLiteral("Ready"), {}};
        if (!t.enabled)
            return {QStringLiteral("Off"), {}};
        return {t.installed() || t.fromApiBible() ? QStringLiteral("Ready") : QStringLiteral("On"), {}};
    case TextState::NotInBuild:
        return {QStringLiteral("Missing from this build"), {}};
    case TextState::NotOnMac:
        return {QStringLiteral("Not on this Mac"),
                QStringLiteral("Not installed on this Mac. Install it again from its file.")};
    case TextState::Damaged:
        return {QStringLiteral("Damaged"), QStringLiteral("Its text is damaged. Install it again from its file.")};
    case TextState::TooNew:
        return {QStringLiteral("Needs an update"),
                QStringLiteral("A newer Visualis installed it. Update Visualis on this Mac to use it.")};
    case TextState::Unreadable:
        return {QStringLiteral("Can't be read"),
                QStringLiteral("Another program may be using its text. Visualis keeps trying to read it.")};
    case TextState::NotFetched:   // these are a passage's, not a translation's
    case TextState::Expired:
        break;
    }
    return {};
}

} // namespace

BibleLibrary::BibleLibrary(SongLibrary *songs, QString biblesPath, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_biblesPath(std::move(biblesPath))
    , m_texts{m_biblesPath}
    , m_chosenDefault(QString::fromLatin1(TranslationStore::kDefaultSetting), tr("The saved default translation"),
                      [this] { return m_songs ? m_songs->library() : nullptr; }, [this](const SavedText::Change &change) {
                          if (change.late)
                              choiceReadLate();
                      })
    , m_chosenFallback(QString::fromLatin1(TranslationStore::kFallbackSetting), tr("The saved fallback translation"),
                       [this] { return m_songs ? m_songs->library() : nullptr; }, [this](const SavedText::Change &change) {
                           if (change.late)
                               choiceReadLate();
                       })
{
    m_retry.setSingleShot(true);
    m_retry.setInterval(kFirstWaitMs);
    m_retry.callOnTimeout(this, &BibleLibrary::readInstalledAgain);
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &BibleLibrary::libraryChanged);
    libraryChanged();
}

BibleLibrary *BibleLibrary::create(QQmlEngine *qml, QJSEngine *)
{
    return new BibleLibrary(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"), bundledPath());
}

QString BibleLibrary::bundledPath()
{
#ifdef Q_OS_MACOS
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../Resources/bibles.sqlite"));
#else
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("bibles.sqlite"));
#endif
}

void BibleLibrary::libraryChanged()
{
    m_chosenDefault.open();
    m_chosenFallback.open();
    registerBundled();
}

void BibleLibrary::choiceReadLate()
{
    if (!locked())   // otherwise the other choice is read in a moment
        registerBundled();   // which the lock prevented when the library opened
}

// Read on the GUI thread: a few rows from a small read-only table. The write doesn't wait on
// another program's lock; if it's busy, the next open registers them.
void BibleLibrary::registerBundled()
{
    m_status.clear();
    m_present.clear();
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (library) {
        const BundledSource bundled(m_biblesPath);
        const QList<BundledTranslation> translations = bundled.translations();
        for (const BundledTranslation &t : translations)
            m_present << t.abbrev;
        if (!bundled.openError().isEmpty()) {
            m_status = bundled.openError();
            qCWarning(lcBibles).noquote() << m_status;
        } else if (const TranslationStore::Result r = TranslationStore(*library).registerBundled(translations); !r.ok) {
            m_status = r.error;
            qCWarning(lcBibles).noquote() << m_status;
        } else if (!r.skipped.isEmpty()) {
            m_status = r.skipped.size() == 1
                           ? QStringLiteral("The bundled %1 wasn't added: the library already has another translation "
                                            "called that. Rename it to use the bundled one.")
                                 .arg(r.skipped.first())
                           : QStringLiteral("The bundled %1 weren't added: the library already has other translations "
                                            "called those. Rename them to use the bundled ones.")
                                 .arg(r.skipped.join(QStringLiteral(", ")));
            qCWarning(lcBibles).noquote() << m_status;
        }
    }
    readInstalled();
    reload();
}

// Like registerBundled, this reads a few rows from a small read-only table. It writes only when a
// row differs from its text's own record.
void BibleLibrary::readInstalled()
{
    using State = InstalledBibles::State;
    m_retry.stop();
    Library *library = m_songs ? m_songs->library() : nullptr;
    const QString path = library ? installedBiblesPath(library->folder()) : QString();
    const InstalledBibles read = library ? readInstalledBibles(path) : InstalledBibles();
    if (read.state == State::Unreadable) {
        m_retry.start();
        // Nothing is known to have changed, so readings that are right stay so.
        if (m_installed.state == State::Ok && m_installedPath == path)
            return;
    } else {
        m_retry.setInterval(kFirstWaitMs);
    }
    m_installed = read;
    m_installedPath = path;
    ++m_revision;
    if (m_installed.translations.isEmpty() || locked())   // as in reload(): choiceReadLate() reads them again
        return;
    if (const TranslationStore::Result r = refreshInstalled(*library, m_installed.translations); !r.ok)
        qCWarning(lcBibles).noquote() << "couldn't refresh the installed translations:" << r.error;
}

void BibleLibrary::readInstalledSoon()
{
    if (!m_retry.isActive() && !m_texts.installed.isEmpty())
        m_retry.start();
}

void BibleLibrary::readInstalledAgain()
{
    const Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return;
    m_retry.setInterval(qMin(m_retry.interval() * 2, kLongestWaitMs));
    const bool stillUnreadable =
        readInstalledBibles(installedBiblesPath(library->folder())).state == InstalledBibles::State::Unreadable;
    // A program that holds the text may hold the library too, and reload() would wait for it.
    if (stillUnreadable || locked()
        || library->readSettingNow(QString::fromLatin1(TranslationStore::kDefaultSetting)).busy) {
        m_retry.start();
        return;
    }
    readInstalled();
    reload();   // a lookup that fails again starts the next wait
}

void BibleLibrary::installedChanged(const QString &abbrev)
{
    ++m_changes[abbrev.toCaseFolded()];
    readInstalled();
    registryChanged();
}

void BibleLibrary::registryChanged()
{
    // Removing the default translation made KJV the default again.
    if (const Library *library = m_songs ? m_songs->library() : nullptr)
        m_chosenDefault.replace(library->setting(QString::fromLatin1(TranslationStore::kDefaultSetting)));
    reload();
}

void BibleLibrary::setFetched(std::shared_ptr<const FetchedChapters> fetched)
{
    if (fetched == m_fetched)
        return;
    m_fetched = std::move(fetched);
    if (m_texts.api.isEmpty())   // nothing shows it
        return;
    m_texts.fetched = m_fetched;
    emit changed();
}

void BibleLibrary::reload()
{
    m_entries.clear();
    m_translations.clear();
    m_choiceProblems.clear();
    m_default = QString::fromLatin1(TranslationStore::kDefaultTranslation);
    m_fallback = QString::fromLatin1(TranslationStore::kFallbackTranslation);
    m_texts = {m_biblesPath};
    // While another program has the library locked, a read here would block the window.
    // choiceReadLate() lists them.
    if (Library *library = m_songs && !locked() ? m_songs->library() : nullptr) {
        const QList<BibleTranslation> all = TranslationStore(*library).list();
        for (const BibleTranslation &t : all) {
            Entry entry{t, TextState::Here};
            if (t.bundled() && !m_present.contains(t.abbrev))
                entry.text = TextState::NotInBuild;
            if (t.installed()) {
                entry.text = m_installed.textOf(t.abbrev);
                // Installed since m_installed was read, perhaps: only the file can tell.
                if (entry.text == TextState::NotOnMac && m_retry.isActive())
                    entry.text = TextState::Unreadable;
                m_texts.installed << InstalledText{t.abbrev, entry.text, m_changes.value(t.abbrev.toCaseFolded())};
            }
            if (const QString id = t.apiBibleId(); !id.isEmpty() && t.enabled)
                m_texts.api << ApiText{t.abbrev, id};
            m_entries << entry;
            m_translations << forQml(entry);
        }
        if (!m_texts.installed.isEmpty()) {
            m_texts.installedPath = installedBiblesPath(library->folder());
            m_texts.revision = m_revision;
        }
        m_texts.fetched = m_fetched;
        m_default = TranslationStore::usableDefault(all, m_chosenDefault.value());
        m_fallback = TranslationStore::usableFallback(all, m_chosenFallback.value());
        // It was chosen on another Mac, or under an earlier build that bundled it. Keep the choice, but say so.
        QStringList problems;
        if (const QString why = missingText(m_default); !why.isEmpty())
            problems << QStringLiteral("The default translation can't be shown. %1 Choose another.").arg(why);
        if (const QString why = missingText(m_fallback); !why.isEmpty())
            problems << QStringLiteral("The fallback translation can't be shown. %1 Choose another.").arg(why);
        m_choiceProblems = problems.join(QLatin1Char('\n'));
    }
    emit changed();
}

QString BibleLibrary::defaultNote() const
{
    if (!findApiText(m_texts.api, m_default))
        return {};
    return QStringLiteral("%1's text comes from the internet, so connect this Mac some time before the service. "
                          "Visualis gets the readings of the next 14 days ahead of time.").arg(m_default);
}

QString BibleLibrary::status() const
{
    QStringList parts;
    for (const QString &s : {m_status, m_chosenDefault.problem(), m_chosenFallback.problem(), m_choiceProblems})
        if (!s.isEmpty())
            parts << s;
    return parts.join(QLatin1Char('\n'));
}

bool BibleLibrary::apply(const TranslationStore::Result &result)
{
    m_status = result.error;
    reload();
    return result.ok;
}

QVariantMap BibleLibrary::forQml(const Entry &entry)
{
    const BibleTranslation &t = entry.translation;
    const Labels labels = labelsFor(t, entry.text);
    const bool api = t.fromApiBible();
    return {{"fromApi", api}, {"copyright", api ? t.attributionFull : QString()},
            {"publisher", api ? publisherSite(t.abbrev, t.attributionFull) : QUrl()},
            {"id", t.id}, {"abbrev", t.abbrev}, {"name", t.name}, {"source", sourceLabel(t.source)},
            {"bundled", t.bundled()}, {"installed", t.installed()}, {"enabled", t.enabled}, {"ready", entry.ready()},
            {"licenseBasis", t.licenseBasis}, {"status", labels.status}, {"note", labels.note}};
}

QList<BibleTranslation> BibleLibrary::registered() const
{
    QList<BibleTranslation> out;
    for (const Entry &entry : m_entries)
        out << entry.translation;
    return out;
}

const BibleLibrary::Entry *BibleLibrary::findEntry(const QString &abbrev) const
{
    const auto found = std::find_if(m_entries.cbegin(), m_entries.cend(), [&](const Entry &entry) {
        return entry.translation.abbrev.compare(abbrev, Qt::CaseInsensitive) == 0;
    });
    return found != m_entries.cend() ? &*found : nullptr;
}

QString BibleLibrary::missingText(const QString &abbrev) const
{
    const Entry *entry = findEntry(abbrev);
    return entry ? visualis::missingText(entry->translation.abbrev, entry->text) : QString();
}

bool BibleLibrary::setDefaultTranslation(const QString &abbrev)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return apply({false, QStringLiteral("The library isn't open.")});
    if (const QString why = missingText(abbrev); !why.isEmpty())
        return apply({false, why});
    const TranslationStore::Result saved = TranslationStore(*library).setDefaultTranslation(abbrev);
    if (saved.ok)
        m_chosenDefault.replace(abbrev);
    return apply(saved);
}

bool BibleLibrary::setFallbackTranslation(const QString &abbrev)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return apply({false, QStringLiteral("The library isn't open.")});
    if (const QString why = missingText(abbrev); !why.isEmpty())
        return apply({false, why});
    const TranslationStore::Result saved = TranslationStore(*library).setFallbackTranslation(abbrev);
    if (saved.ok)
        m_chosenFallback.replace(abbrev);
    return apply(saved);
}

QVariantMap BibleLibrary::checkReference(const QString &text) const
{
    const ReadReference read = readReference(text);
    return {{"ok", read.ok()}, {"reference", read.display}, {"error", read.error}};
}

QString BibleLibrary::whyNotShown(const QString &translation, const QList<VerseRange> &ranges)
{
    if (m_entries.isEmpty())   // no library, or one that's locked just now: nothing is known against it
        return {};
    const Entry *entry = findEntry(translation);
    if (!entry)
        return tr("%1 isn't in this library.").arg(translation);
    const BibleTranslation &t = entry->translation;
    if (entry->text != TextState::Here)
        return visualis::missingText(t.abbrev, entry->text);
    if (!entry->ready())
        return tr("%1 is turned off.").arg(t.abbrev);
    if (t.source == QLatin1String("pasted"))
        return tr("%1 shows only text that's pasted into a reading. Add the reading, then paste its text in Edit.").arg(t.abbrev);
    if (!m_source)
        m_source = std::make_unique<BibleSource>(m_texts);
    else if (m_source->texts() != m_texts)
        m_source->setTexts(m_texts);
    const PassageResult found = m_source->verses(t.abbrev, ranges);
    if (m_source->takeUnreadable())
        readInstalledSoon();
    if (!found.ok())
        return found.error;
    const QList<Verse> &verses = found.passage.verses;
    if (std::all_of(verses.cbegin(), verses.cend(), [](const Verse &v) { return v.missing; }))
        return tr("%1 leaves out %2.").arg(t.abbrev, formatReference(ranges));
    return {};
}

QString BibleLibrary::whyNotShown(const QString &translation, const QString &reference)
{
    const ReadReference read = readReference(reference);
    return read.ok() ? whyNotShown(translation, read.ranges) : QString();
}

void BibleLibrary::setBiblesPath(const QString &path)
{
    m_biblesPath = path;
    libraryChanged();
}
