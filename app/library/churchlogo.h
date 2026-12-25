#pragma once

#include "library/savedtext.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class Library;
}

// The church logo (#360) is an image from the media library that go to logo shows on the
// audience output. It is stored in the open library's settings under kChurchLogoSetting, so
// it follows the library that SongLibrary has open. LiveState gets it from here through
// livestateqml.h, and the outputs read it from LiveState.
class ChurchLogo : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The logo's asset id without braces, or empty for none.
    Q_PROPERTY(QString assetId READ assetId NOTIFY assetIdChanged)
    // The text that Settings shows. It says why the last choice wasn't saved, or else it is readProblem. It is
    // empty after a choice is saved.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // Says why the library's logo couldn't be read (#611). It is "" when the logo was read. Until the logo can
    // be read, there is no logo.
    Q_PROPERTY(QString readProblem READ readProblem NOTIFY reportChanged)

public:
    explicit ChurchLogo(SongLibrary *songs, QObject *parent = nullptr);
    static ChurchLogo *create(QQmlEngine *qml, QJSEngine *);

    // Reads the logo from the open library. If another program has locked the library, it retries until it
    // can read the logo.
    void reload();

    QString assetId() const { return m_logo.value(); }
    QString report() const { return m_report.isEmpty() ? readProblem() : m_report; }
    QString readProblem() const { return m_logo.problem(); }

    // Makes `id` the logo, or clears the logo when `id` is empty. Saves it without waiting on
    // another program's lock. When the save fails, it changes nothing, returns false, and puts
    // the reason in report.
    Q_INVOKABLE bool choose(const QString &id);

signals:
    void assetIdChanged();
    void reportChanged();

private:
    visualis::Library *library() const;
    void setReport(const QString &why);

    QPointer<SongLibrary> m_songs;
    SavedText m_logo;
    QString m_report;   // why the last choice wasn't saved
};
