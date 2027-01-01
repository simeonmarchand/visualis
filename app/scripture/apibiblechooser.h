#pragma once

#include "scripture/apibible.h"
#include "scripture/apibibleclient.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class ApiBibles;
class BibleLibrary;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Settings > Bibles > Choose translations… (#208): the English Bibles that the church's API.Bible key can use, and
// which of them are its translations. Nothing changes until apply().
class ApiBibleChooser : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, abbrev, name, notice, chosen, problem}: those that match `search`, the licensed ones first. One with a
    // `problem` can't be ticked.
    Q_PROPERTY(QVariantList bibles READ bibles NOTIFY changed)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    // Why the list isn't here, or why the choice couldn't be saved.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // What removing the unticked translations does to the services that use them. Empty when none are removed.
    Q_PROPERTY(QString removalNote READ removalNote NOTIFY changed)
    Q_PROPERTY(bool edited READ edited NOTIFY changed)

public:
    ApiBibleChooser(SongLibrary *songs, BibleLibrary *bibles, ApiBibles *api, QObject *parent = nullptr);
    ~ApiBibleChooser() override;
    static ApiBibleChooser *create(QQmlEngine *qml, QJSEngine *);

    QVariantList bibles() const;
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    bool loading() const { return m_loading; }
    QString problem() const { return m_problem; }
    QString removalNote() const;
    bool edited() const { return m_chosen != m_registered; }

    // Asks for the list again. The ticks start at the library's translations.
    Q_INVOKABLE void load();
    Q_INVOKABLE void setChosen(const QString &id, bool chosen);
    // Registers the ticked ones and removes the others. False, with `problem` set, when nothing was changed.
    Q_INVOKABLE bool apply();
    // Forgets the list, and stops asking for it.
    Q_INVOKABLE void cancel();

signals:
    void changed();

private:
    void arrived(const visualis::ApiBibleList &list);
    QString problemOf(const visualis::ApiBible &bible) const;
    void fail(const QString &problem);

    QPointer<SongLibrary> m_songs;
    QPointer<BibleLibrary> m_bibles;
    QPointer<ApiBibles> m_api;
    QNetworkAccessManager m_network;
    std::unique_ptr<ApiBibleClient> m_client;
    int m_load = 0;   // so that a key read for a load that was cancelled is dropped
    QList<visualis::ApiBible> m_list;
    QSet<QString> m_registered;   // ids
    QSet<QString> m_chosen;
    QString m_search;
    QString m_problem;
    bool m_loading = false;
};
