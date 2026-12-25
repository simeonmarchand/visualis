#pragma once

#include "library/savedtext.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// The church's CCLI license number (#362, plan 7.5). A lyrics template's credit line shows
// it after a song's CCLI number, and Settings edits it. The open library's settings store it,
// so SongLibrary owns it, and it follows whichever library SongLibrary has open.
class CcliLicense : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Empty when the church hasn't set one.
    Q_PROPERTY(QString number READ number NOTIFY numberChanged)
    // The text that Settings shows. It says why the last change wasn't saved, or else it is readProblem. It is
    // empty after a change is saved.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // Says why the library's number couldn't be read (#611). It is "" when the number was read. Until the
    // number can be read, there is no number.
    Q_PROPERTY(QString readProblem READ readProblem NOTIFY reportChanged)
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)

public:
    static constexpr int kMaxLength = 40;

    explicit CcliLicense(SongLibrary *songs);
    // The instance SongLibrary owns, so QML and the renderers share one number.
    static CcliLicense *create(QQmlEngine *qml, QJSEngine *);

    // Reads the number from the open library. If another program has locked the library, it retries until it
    // can read the number.
    void reload();

    QString number() const { return m_number.value(); }
    QString report() const { return m_report.isEmpty() ? readProblem() : m_report; }
    QString readProblem() const { return m_number.problem(); }
    static int maxLength() { return kMaxLength; }

    // Makes `number` the license, with its spaces collapsed. "" clears it. It saves without
    // waiting on another program's lock. When the number is too long or the save fails, it
    // changes nothing, returns false, and puts the reason in report.
    Q_INVOKABLE bool setNumber(const QString &number);

signals:
    // `keepLive` means that the operator didn't change the number: a retry read it, it couldn't be read, or the
    // library closed. The live item must then stay as it is on screen.
    void numberChanged(bool keepLive);
    void reportChanged();

private:
    void setReport(const QString &why);

    SongLibrary *m_songs;   // the parent
    SavedText m_number;
    QString m_report;   // why the last change wasn't saved
};
