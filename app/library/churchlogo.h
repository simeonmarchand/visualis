#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// The church logo (#360): an image from the media library that go to logo shows on the
// audience output. Stored in the open library's settings (kChurchLogoSetting), so it follows
// the library SongLibrary has open. LiveState gets it from here (livestateqml.h), and the
// outputs read it from LiveState.
class ChurchLogo : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The logo's asset id without braces; empty for none.
    Q_PROPERTY(QString assetId READ assetId NOTIFY assetIdChanged)
    // Why the last choice wasn't saved, for Settings to show. Empty after one that was.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    explicit ChurchLogo(SongLibrary *songs, QObject *parent = nullptr);
    static ChurchLogo *create(QQmlEngine *qml, QJSEngine *);

    QString assetId() const { return m_assetId; }
    QString report() const { return m_report; }

    // Makes `id` ("" for none) the logo and saves it without waiting on another program's
    // lock. A choice that can't be saved changes nothing, returns false, and says why in report.
    Q_INVOKABLE bool choose(const QString &id);

signals:
    void assetIdChanged();
    void reportChanged();

private:
    void reload();
    void setReport(const QString &why);

    QPointer<SongLibrary> m_songs;
    QString m_assetId;
    QString m_report;
};
