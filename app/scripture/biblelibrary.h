#pragma once

#include "library/guardedsetting.h"
#include "scripture/translationstore.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// The library's translation registry for the Bibles settings page (Phase 4 spec section 2).
// It follows SongLibrary's library: when one opens, the translations in the bundled
// bibles.sqlite are registered in it. Missing bundled Bibles are reported, not fatal.
class BibleLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, abbrev, name, source, bundled, enabled, ready, licenseBasis, status}: bundled first,
    // then by abbreviation. `source` and `status` are for the operator. `ready` is false for a
    // bundled translation this build doesn't have, and for one that's turned off.
    Q_PROPERTY(QVariantList translations READ translations NOTIFY changed)
    Q_PROPERTY(QString defaultTranslation READ defaultTranslation NOTIFY changed)
    Q_PROPERTY(QString fallbackTranslation READ fallbackTranslation NOTIFY changed)
    // What went wrong last, for the operator, and a default or fallback that couldn't be read
    // (#611) or used; empty when all is well.
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    BibleLibrary(SongLibrary *songs, QString biblesPath, QObject *parent = nullptr);
    static BibleLibrary *create(QQmlEngine *qml, QJSEngine *);
    // bibles.sqlite in the app bundle's Resources (next to the executable elsewhere).
    static QString bundledPath();
    QString biblesPath() const { return m_biblesPath; }

    QVariantList translations() const { return m_translations; }
    QString defaultTranslation() const { return m_default; }
    QString fallbackTranslation() const { return m_fallback; }
    QString status() const;

    // As TranslationStore's, and refused for a bundled translation missing from this build.
    Q_INVOKABLE bool setDefaultTranslation(const QString &abbrev);
    Q_INVOKABLE bool setFallbackTranslation(const QString &abbrev);
    // {ok, reference, error}: `text` read as a reference as it's typed (#206), with its display
    // form ("Romans 8:28–39") or why it can't be read.
    Q_INVOKABLE QVariantMap checkReference(const QString &text) const;
    // For tests: Bibles from another bibles.sqlite, registered in the open library again.
    // ServiceList follows it (changed).
    void setBiblesPath(const QString &path);

signals:
    void changed();

private:
    void libraryChanged();
    // Reads the stored default and fallback again after another program had locked the library.
    void retry();
    void readChoices();
    void registerBundled();
    void reload();
    QString unreadChoices() const;
    bool apply(const visualis::TranslationStore::Result &result);
    // `abbrev` was picked, and `saved` says whether it was stored. If so, it's `chosen` now, though the
    // stored one may not have been read.
    bool choose(GuardedSetting &setting, QString &chosen, const QString &abbrev,
                const visualis::TranslationStore::Result &saved);
    // Whether a choice waits for another program's lock to be read.
    bool locked() const { return m_defaultSetting.retrying() || m_fallbackSetting.retrying(); }
    // Why `abbrev` can't be chosen in this build, or empty.
    QString missingFromThisBuild(const QString &abbrev) const;

    QPointer<SongLibrary> m_songs;
    QString m_biblesPath;
    QStringList m_present;   // abbreviations in bibles.sqlite
    QVariantList m_translations;
    GuardedSetting m_defaultSetting;
    GuardedSetting m_fallbackSetting;
    QString m_chosenDefault;    // as stored; "" when none is, or it couldn't be read
    QString m_chosenFallback;
    QString m_default;
    QString m_fallback;
    QString m_status;           // what the last action or registration reported
    QString m_choiceProblems;   // a default or fallback this build doesn't have
};
