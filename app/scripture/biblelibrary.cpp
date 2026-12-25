#include "scripture/biblelibrary.h"

#include "library/songlibrary.h"
#include "scripture/bundledsource.h"
#include "scripture/reference.h"

#include <QCoreApplication>
#include <QDir>
#include <QHash>
#include <QLoggingCategory>
#include <QQmlEngine>

using namespace visualis;

Q_LOGGING_CATEGORY(lcBibles, "visualis.bibles")

namespace {

QString sourceLabel(const QString &source)
{
    static const QHash<QString, QString> labels = {
        {"bundled", "Bundled"}, {"api_esv", "ESV API"}, {"api_nlt", "NLT API"},
        {"api_bible", "API.Bible"}, {"pasted", "Pasted"}, {"licensed", "Licensed file"},
    };
    return labels.value(source, source);
}

} // namespace

BibleLibrary::BibleLibrary(SongLibrary *songs, QString biblesPath, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_biblesPath(std::move(biblesPath))
    , m_defaultSetting(QString::fromLatin1(TranslationStore::kDefaultSetting), [this] { retry(); })
    , m_fallbackSetting(QString::fromLatin1(TranslationStore::kFallbackSetting), [this] { retry(); })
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
    m_defaultSetting.forgetProblem();
    m_fallbackSetting.forgetProblem();
    readChoices();
    registerBundled();
}

void BibleLibrary::retry()
{
    readChoices();
    if (!locked())
        registerBundled();   // the lock kept that from happening too
}

void BibleLibrary::readChoices()
{
    const Library *library = m_songs ? m_songs->library() : nullptr;
    const QString before = unreadChoices();
    if (const std::optional<QString> chosen = m_defaultSetting.readText(library))
        m_chosenDefault = *chosen;
    if (const std::optional<QString> chosen = m_fallbackSetting.readText(library))
        m_chosenFallback = *chosen;
    if (const QString unread = unreadChoices(); !unread.isEmpty() && unread != before)
        qCWarning(lcBibles).noquote() << unread;
}

QString BibleLibrary::unreadChoices() const
{
    const QString ofDefault = m_defaultSetting.problem();
    const QString ofFallback = m_fallbackSetting.problem();
    if (!ofDefault.isEmpty() && !ofFallback.isEmpty())
        return QStringLiteral("The saved default and fallback translations couldn't be read: %1.").arg(ofDefault);
    if (!ofDefault.isEmpty())
        return QStringLiteral("The saved default translation couldn't be read: %1.").arg(ofDefault);
    if (!ofFallback.isEmpty())
        return QStringLiteral("The saved fallback translation couldn't be read: %1.").arg(ofFallback);
    return {};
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
    reload();
}

void BibleLibrary::reload()
{
    m_translations.clear();
    m_choiceProblems.clear();
    m_default = QString::fromLatin1(TranslationStore::kDefaultTranslation);
    m_fallback = QString::fromLatin1(TranslationStore::kFallbackTranslation);
    // While another program has the library locked, a read here would hold up the window. retry() lists them.
    if (Library *library = m_songs && !locked() ? m_songs->library() : nullptr) {
        const TranslationStore store(*library);
        for (const BibleTranslation &t : store.list()) {
            const bool ready = t.bundled() ? m_present.contains(t.abbrev) : t.enabled;
            QString status;
            if (t.bundled())
                status = ready ? QStringLiteral("Ready") : QStringLiteral("Missing from this build");
            else
                status = t.enabled ? QStringLiteral("On") : QStringLiteral("Off");
            m_translations << QVariantMap{{"id", t.id}, {"abbrev", t.abbrev}, {"name", t.name},
                                          {"source", sourceLabel(t.source)}, {"bundled", t.bundled()},
                                          {"enabled", t.enabled}, {"ready", ready},
                                          {"licenseBasis", t.licenseBasis}, {"status", status}};
        }
        m_default = store.defaultTranslation(m_chosenDefault);
        m_fallback = store.fallbackTranslation(m_chosenFallback);
        // Chosen under an earlier build whose bundle had it: still the choice, but say so.
        QStringList problems;
        if (const QString missing = missingFromThisBuild(m_default); !missing.isEmpty())
            problems << QStringLiteral("The default translation, %1, isn't in this build; choose another.").arg(m_default);
        if (const QString missing = missingFromThisBuild(m_fallback); !missing.isEmpty())
            problems << QStringLiteral("The fallback translation, %1, isn't in this build; choose another.").arg(m_fallback);
        m_choiceProblems = problems.join(QLatin1Char('\n'));
    }
    emit changed();
}

QString BibleLibrary::status() const
{
    QStringList parts;
    for (const QString &s : {m_status, unreadChoices(), m_choiceProblems})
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

bool BibleLibrary::choose(GuardedSetting &setting, QString &chosen, const QString &abbrev,
                          const TranslationStore::Result &saved)
{
    if (saved.ok) {
        setting.forgetProblem();
        chosen = abbrev;
        if (locked())
            readChoices();   // the lock is gone, so the other choice can be read as well
    }
    return apply(saved);
}

QString BibleLibrary::missingFromThisBuild(const QString &abbrev) const
{
    for (const QVariant &v : m_translations) {
        const QVariantMap t = v.toMap();
        if (t.value("bundled").toBool() && !t.value("ready").toBool()
            && t.value("abbrev").toString().compare(abbrev, Qt::CaseInsensitive) == 0)
            return QStringLiteral("%1 isn't in this build's bundled Bibles.").arg(t.value("abbrev").toString());
    }
    return {};
}

bool BibleLibrary::setDefaultTranslation(const QString &abbrev)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return apply({false, QStringLiteral("The library isn't open.")});
    if (const QString missing = missingFromThisBuild(abbrev); !missing.isEmpty())
        return apply({false, missing});
    return choose(m_defaultSetting, m_chosenDefault, abbrev, TranslationStore(*library).setDefaultTranslation(abbrev));
}

bool BibleLibrary::setFallbackTranslation(const QString &abbrev)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return apply({false, QStringLiteral("The library isn't open.")});
    if (const QString missing = missingFromThisBuild(abbrev); !missing.isEmpty())
        return apply({false, missing});
    return choose(m_fallbackSetting, m_chosenFallback, abbrev, TranslationStore(*library).setFallbackTranslation(abbrev));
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
