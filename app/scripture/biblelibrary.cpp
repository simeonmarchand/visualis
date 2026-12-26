#include "scripture/biblelibrary.h"

#include "library/songlibrary.h"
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

QString sourceLabel(const QString &source)
{
    static const QHash<QString, QString> labels = {
        {"bundled", "Bundled"}, {"installed", "Installed"}, {"api_esv", "ESV API"}, {"api_nlt", "NLT API"},
        {"api_bible", "API.Bible"}, {"pasted", "Pasted"}, {"licensed", "Licensed file"},
    };
    return labels.value(source, source);
}

// What to do about an installed translation whose text isn't here.
QString installedNote(InstalledBibles::State state)
{
    switch (state) {
    case InstalledBibles::State::Ok:
        break;
    case InstalledBibles::State::Damaged:
        return QStringLiteral("Its text is damaged. Install it again from its file.");
    case InstalledBibles::State::TooNew:
        return QStringLiteral("A newer Visualis installed it. Update Visualis on this Mac to use it.");
    }
    return QStringLiteral("Not installed on this Mac. Install it again from its file.");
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

// As registerBundled: a few rows from a small read-only table, and no write unless a row differs
// from its text's own record.
void BibleLibrary::readInstalled()
{
    m_installed = {};
    ++m_revision;
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return;
    m_installed = readInstalledBibles(installedBiblesPath(library->folder()));
    if (m_installed.translations.isEmpty() || locked())   // as in reload(): choiceReadLate() reads them again
        return;
    if (const TranslationStore::Result r = refreshInstalled(*library, m_installed.translations); !r.ok)
        qCWarning(lcBibles).noquote() << "couldn't refresh the installed translations:" << r.error;
}

void BibleLibrary::installedChanged()
{
    readInstalled();
    // Removing the default put KJV back.
    if (const Library *library = m_songs ? m_songs->library() : nullptr)
        m_chosenDefault.replace(library->setting(QString::fromLatin1(TranslationStore::kDefaultSetting)));
    reload();
}

void BibleLibrary::reload()
{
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
            const bool textHere = t.bundled() ? m_present.contains(t.abbrev)
                : !t.installed() || std::any_of(m_installed.translations.cbegin(), m_installed.translations.cend(),
                                                [&](const BundledTranslation &i) { return i.abbrev == t.abbrev; });
            const bool ready = textHere && (t.bundled() || t.enabled);
            if (t.installed())
                m_texts.installed << t.abbrev;
            QString status;
            if (t.bundled())
                status = ready ? QStringLiteral("Ready") : QStringLiteral("Missing from this build");
            else if (!textHere)
                status = QStringLiteral("Not on this Mac");
            else if (t.installed() && t.enabled)
                status = QStringLiteral("Ready");
            else
                status = t.enabled ? QStringLiteral("On") : QStringLiteral("Off");
            m_translations << QVariantMap{{"id", t.id}, {"abbrev", t.abbrev}, {"name", t.name},
                                          {"source", sourceLabel(t.source)}, {"bundled", t.bundled()},
                                          {"installed", t.installed()}, {"enabled", t.enabled}, {"ready", ready},
                                          {"licenseBasis", t.licenseBasis}, {"status", status},
                                          {"note", textHere || t.bundled() ? QString() : installedNote(m_installed.state)}};
        }
        if (!m_texts.installed.isEmpty()) {
            // A newer Visualis's file may not mean what this one would read in it.
            if (m_installed.state != InstalledBibles::State::TooNew)
                m_texts.installedPath = installedBiblesPath(library->folder());
            m_texts.revision = m_revision;
        }
        m_default = TranslationStore::usableDefault(all, m_chosenDefault.value());
        m_fallback = TranslationStore::usableFallback(all, m_chosenFallback.value());
        // Chosen under an earlier build whose bundle had it, or on another Mac: still the choice, but say so.
        QStringList problems;
        if (const QString place = textMissingFrom(m_default); !place.isEmpty())
            problems << QStringLiteral("The default translation, %1, isn't %2; choose another.").arg(m_default, place);
        if (const QString place = textMissingFrom(m_fallback); !place.isEmpty())
            problems << QStringLiteral("The fallback translation, %1, isn't %2; choose another.").arg(m_fallback, place);
        m_choiceProblems = problems.join(QLatin1Char('\n'));
    }
    emit changed();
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

QString BibleLibrary::textMissingFrom(const QString &abbrev) const
{
    for (const QVariant &v : m_translations) {
        const QVariantMap t = v.toMap();
        if (t.value("abbrev").toString().compare(abbrev, Qt::CaseInsensitive) != 0)
            continue;
        if (t.value("bundled").toBool() && !t.value("ready").toBool())
            return QStringLiteral("in this build");
        if (!t.value("note").toString().isEmpty())
            return QStringLiteral("installed on this Mac");
    }
    return {};
}

bool BibleLibrary::refuseMissing(const QString &abbrev)
{
    const QString place = textMissingFrom(abbrev);
    if (place.isEmpty())
        return false;
    apply({false, QStringLiteral("%1 isn't %2.").arg(abbrev, place)});
    return true;
}

bool BibleLibrary::setDefaultTranslation(const QString &abbrev)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return apply({false, QStringLiteral("The library isn't open.")});
    if (refuseMissing(abbrev))
        return false;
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
    if (refuseMissing(abbrev))
        return false;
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

void BibleLibrary::setBiblesPath(const QString &path)
{
    m_biblesPath = path;
    libraryChanged();
}
