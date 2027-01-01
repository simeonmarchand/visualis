#pragma once

#include "scripture/apibible.h"

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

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
    // {names, users, unchecked, isDefault} for the library's translations that are unticked: their abbreviations, the
    // services with a reading that chose one, whether those couldn't be read, and whether the church's default is one.
    Q_PROPERTY(QVariantMap removal READ removal NOTIFY changed)
    Q_PROPERTY(bool edited READ edited NOTIFY changed)

public:
    ApiBibleChooser(SongLibrary *songs, BibleLibrary *bibles, ApiBibles *api, QObject *parent = nullptr);
    static ApiBibleChooser *create(QQmlEngine *qml, QJSEngine *);

    QVariantList bibles() const;
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    bool loading() const { return m_loading; }
    QString problem() const { return m_problem; }
    QVariantMap removal() const { return m_removal; }
    bool edited() const { return m_chosen != m_registered; }

    // Asks for the list again. The ticks start at the library's translations.
    Q_INVOKABLE void load();
    Q_INVOKABLE void setChosen(const QString &id, bool chosen);
    // Registers the ticked ones and removes the others. False, with `problem` set, when nothing was changed.
    Q_INVOKABLE bool apply();
    // Forgets the list, also one that is still on its way.
    Q_INVOKABLE void cancel();

signals:
    void changed();

private:
    void arrived(const visualis::ApiBibleList &list);
    QString problemOf(const visualis::ApiBible &bible) const;
    void findRemoval();
    void fail(const QString &problem);

    QPointer<SongLibrary> m_songs;
    QPointer<BibleLibrary> m_bibles;
    QPointer<ApiBibles> m_api;
    int m_load = 0;   // so that a list for a load that was cancelled is dropped
    QList<visualis::ApiBible> m_list;
    QSet<QString> m_registered;   // ids
    QSet<QString> m_chosen;
    QVariantMap m_removal;
    QString m_search;
    QString m_problem;
    bool m_loading = false;
};
