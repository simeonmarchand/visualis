#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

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
    // Why the last choice wasn't saved, which Settings shows. It is empty after a choice that saved.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    explicit ChurchLogo(SongLibrary *songs, QObject *parent = nullptr);
    static ChurchLogo *create(QQmlEngine *qml, QJSEngine *);

    QString assetId() const { return m_assetId; }
    QString report() const { return m_report; }

    // Makes `id` the logo, or clears the logo when `id` is empty. Saves it without waiting on
    // another program's lock. When the save fails, it changes nothing, returns false, and puts
    // the reason in report.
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
