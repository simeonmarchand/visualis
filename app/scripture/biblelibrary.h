#pragma once

#include "library/savedtext.h"
#include "scripture/biblesource.h"
#include "scripture/installedbibles.h"
#include "scripture/translationstore.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// The library's translation registry for the Bibles settings page (Phase 4 spec section 2).
// It follows SongLibrary's library: when one opens, the translations in the bundled
// bibles.sqlite are registered in it, and the ones the church installed (#418) are found. Missing
// Bibles are reported and aren't fatal.
class BibleLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, abbrev, name, source, bundled, installed, fromApi, enabled, ready, licenseBasis, status, note, copyright,
    // publisher},
    // bundled first, then by abbreviation. `source`, `status` and `note` are for the operator.
    // `note` says what to do about an installed translation whose text can't be shown. `ready` is
    // false for a translation that is turned off or whose text can't be shown. An API.Bible translation (#208) also
    // has its `copyright` notice and its `publisher`'s site, which the terms require the app to show.
    Q_PROPERTY(QVariantList translations READ translations NOTIFY changed)
    Q_PROPERTY(QString defaultTranslation READ defaultTranslation NOTIFY changed)
    Q_PROPERTY(QString fallbackTranslation READ fallbackTranslation NOTIFY changed)
    Q_PROPERTY(QString standardTranslation READ standardTranslation CONSTANT)
    // What the operator must do before a service when the default's text isn't always on this Mac. Otherwise empty.
    Q_PROPERTY(QString defaultNote READ defaultNote NOTIFY changed)
    // Tells the operator what went wrong last, and which default or fallback couldn't be read
    // (#611) or used. It is empty when nothing is wrong.
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    BibleLibrary(SongLibrary *songs, QString biblesPath, QObject *parent = nullptr);
    static BibleLibrary *create(QQmlEngine *qml, QJSEngine *);
    // bibles.sqlite in the app bundle's Resources (next to the executable elsewhere).
    static QString bundledPath();
    QString biblesPath() const { return m_biblesPath; }
    // Where the text of the open library's translations is. After `changed`, it differs if a text changed.
    const visualis::BibleTexts &texts() const { return m_texts; }
    // The open library's translations, bundled first, as this class last read them.
    QList<visualis::BibleTranslation> registered() const;
    // The default until the church chooses one, and after the church removes the one it chose.
    static QString standardTranslation() { return QString::fromLatin1(visualis::TranslationStore::kDefaultTranslation); }
    // The default translation of `bibles`, or the standard one without a BibleLibrary.
    static QString defaultOf(const BibleLibrary *bibles) { return bibles ? bibles->defaultTranslation() : standardTranslation(); }
    // Reads the installed translations again after `abbrev` was installed or removed.
    void installedChanged(const QString &abbrev);
    // Tells it that an installed text couldn't be read just now (BibleSource::takeUnreadable). It reads the
    // installed translations again soon, until it can, and `changed` then has everything look its verses up again.
    void readInstalledSoon();
    bool readingInstalledSoon() const { return m_retry.isActive(); }
    // Sets the API.Bible text that ApiBibles has now (#208).
    void setFetched(std::shared_ptr<const visualis::FetchedChapters> fetched);
    // Reads the library's translations again after one was added, changed or removed.
    void registryChanged();

    QVariantList translations() const { return m_translations; }
    QString defaultTranslation() const { return m_default; }
    QString fallbackTranslation() const { return m_fallback; }
    QString defaultNote() const;
    QString status() const;

    // As TranslationStore's, and refused for a bundled translation missing from this build.
    Q_INVOKABLE bool setDefaultTranslation(const QString &abbrev);
    Q_INVOKABLE bool setFallbackTranslation(const QString &abbrev);
    // {ok, reference, error}: `text` read as a reference as it's typed (#206), with its display
    // form ("Romans 8:28–39") or why it can't be read.
    Q_INVOKABLE QVariantMap checkReference(const QString &text) const;
    // Why `translation` can't show `ranges` now, as a sentence for the operator that names the translation. Empty
    // when it can. All code that checks a passage before adding or showing it calls this (#637). A translation
    // whose text has to be fetched (#208) can then answer "not yet", and `changed` tells the callers to ask again.
    QString whyNotShown(const QString &translation, const QList<visualis::VerseRange> &ranges);
    // The same for `reference` as typed. Empty too when it can't be read.
    Q_INVOKABLE QString whyNotShown(const QString &translation, const QString &reference);
    // For tests: Bibles from another bibles.sqlite, registered in the open library again.
    // ServiceList follows it (changed).
    void setBiblesPath(const QString &path);

signals:
    void changed();

private:
    struct Entry {
        visualis::BibleTranslation translation;
        visualis::TextState text = visualis::TextState::Here;
        // A bundled translation can't be turned off.
        bool ready() const { return text == visualis::TextState::Here && (translation.bundled() || translation.enabled); }
    };
    static QVariantMap forQml(const Entry &entry);

    void libraryChanged();
    // A retry read a default or fallback that couldn't be read while another program had the library locked.
    void choiceReadLate();
    void registerBundled();
    void readInstalled();
    void readInstalledAgain();
    void reload();
    bool apply(const visualis::TranslationStore::Result &result);
    // Whether a choice is still unread because another program has the library locked.
    bool locked() const { return m_chosenDefault.retrying() || m_chosenFallback.retrying(); }
    // Why `abbrev`'s text can't be shown, or empty when it can.
    QString missingText(const QString &abbrev) const;
    const Entry *findEntry(const QString &abbrev) const;

    QPointer<SongLibrary> m_songs;
    QString m_biblesPath;
    QStringList m_present;   // abbreviations in bibles.sqlite
    visualis::InstalledBibles m_installed;   // as last read, which a lock doesn't change
    QString m_installedPath;                 // where m_installed was read
    visualis::BibleTexts m_texts;
    std::unique_ptr<visualis::BibleSource> m_source;   // whyNotShown's, opened on first use
    int m_revision = 0;      // of the installed texts
    std::shared_ptr<const visualis::FetchedChapters> m_fetched;
    QHash<QString, int> m_changes;   // InstalledText::changes, by abbreviation in one case
    QTimer m_retry;          // runs while an installed text couldn't be read
    QList<Entry> m_entries;
    QVariantList m_translations;   // m_entries for QML
    SavedText m_chosenDefault;
    SavedText m_chosenFallback;
    QString m_default;    // the choices that can be used, or what stands in for them
    QString m_fallback;
    QString m_status;           // what the last action or registration reported
    QString m_choiceProblems;   // a default or fallback whose text isn't here
};
