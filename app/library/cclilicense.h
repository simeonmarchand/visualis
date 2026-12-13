#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// The church's CCLI license number (#362, plan 7.5), which a lyrics template's credit line
// shows after a song's CCLI number. Settings edits it. It is stored in the open library's
// settings, so SongLibrary owns it and it follows the library SongLibrary has open.
class CcliLicense : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Empty when the church hasn't set one.
    Q_PROPERTY(QString number READ number NOTIFY numberChanged)
    // Why the last change wasn't saved, which Settings shows. Empty after a change that saved.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)

public:
    static constexpr int kMaxLength = 40;

    explicit CcliLicense(SongLibrary *songs);
    // The instance SongLibrary owns, so QML and the renderers share one number.
    static CcliLicense *create(QQmlEngine *qml, QJSEngine *);

    QString number() const { return m_number; }
    QString report() const { return m_report; }
    static int maxLength() { return kMaxLength; }

    // Makes `number`, with its spaces collapsed, the license; "" clears it. Saves it without
    // waiting on another program's lock. When it's too long or the save fails, it changes
    // nothing, returns false, and puts the reason in report.
    Q_INVOKABLE bool setNumber(const QString &number);

signals:
    void numberChanged();
    void reportChanged();

private:
    void reload();
    void setReport(const QString &why);

    QPointer<SongLibrary> m_songs;
    QString m_number;
    QString m_report;
};
