#pragma once

#include "library/savedtext.h"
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
    // Tells the operator what went wrong last, and which default or fallback couldn't be read
    // (#611) or used. It is empty when nothing is wrong.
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
    // A retry read a default or fallback that couldn't be read while another program had the library locked.
    void choiceReadLate();
    void registerBundled();
    void reload();
    bool apply(const visualis::TranslationStore::Result &result);
    // Whether a choice is still unread because another program has the library locked.
    bool locked() const { return m_chosenDefault.retrying() || m_chosenFallback.retrying(); }
    // Why `abbrev` can't be chosen in this build, or empty.
    QString missingFromThisBuild(const QString &abbrev) const;

    QPointer<SongLibrary> m_songs;
    QString m_biblesPath;
    QStringList m_present;   // abbreviations in bibles.sqlite
    QVariantList m_translations;
    SavedText m_chosenDefault;
    SavedText m_chosenFallback;
    QString m_default;    // the choices that can be used, or what stands in for them
    QString m_fallback;
    QString m_status;           // what the last action or registration reported
    QString m_choiceProblems;   // a default or fallback this build doesn't have
};
