#pragma once

#include "library/guardedsetting.h"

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
    // The reason the last change wasn't saved, for Settings to show. Empty after a change that
    // saved.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // Why the library's number couldn't be read (#611), or "" when it was read. Until it can be read, there's
    // no number.
    Q_PROPERTY(QString readProblem READ readProblem NOTIFY readProblemChanged)
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)

public:
    static constexpr int kMaxLength = 40;

    explicit CcliLicense(SongLibrary *songs);
    // The instance SongLibrary owns, so QML and the renderers share one number.
    static CcliLicense *create(QQmlEngine *qml, QJSEngine *);

    // Reads the number from the open library. If another program has locked the library, it retries until it
    // can read the number.
    void reload();

    QString number() const { return m_number; }
    QString report() const { return m_report; }
    QString readProblem() const { return m_setting.problem(); }
    static int maxLength() { return kMaxLength; }

    // Makes `number` the license, with its spaces collapsed. "" clears it. It saves without
    // waiting on another program's lock. When the number is too long or the save fails, it
    // changes nothing, returns false, and puts the reason in report.
    Q_INVOKABLE bool setNumber(const QString &number);

signals:
    // `late` means that a retry read the number, so the operator did nothing. What's live must then stay as
    // it is on screen.
    void numberChanged(bool late);
    void reportChanged();
    void readProblemChanged();

private:
    void read(bool late);
    void show(const QString &number, bool late);
    void setReport(const QString &why);

    SongLibrary *m_songs;   // the parent
    GuardedSetting m_setting;
    QString m_number;
    QString m_report;
};
