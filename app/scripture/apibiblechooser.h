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

// Settings > Bibles > Choose translations… (#208). Lists the English Bibles that the church's API.Bible key can use,
// and which of them are the church's translations. Nothing changes until apply().
class ApiBibleChooser : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, abbrev, name, notice, chosen, problem} for each Bible that matches `search`, licensed ones first. A Bible
    // with a `problem` can't be ticked.
    Q_PROPERTY(QVariantList bibles READ bibles NOTIFY changed)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    // Why the choice couldn't be saved, or why there is no list. Without a list, `bibles` still has the library's own
    // translations, so that they can be removed without a working key.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // {names, users, unchecked, isDefault} for the library's translations that are now unticked. `names` has their
    // abbreviations. `users` has the services with a reading that chose one of them. `unchecked` is true when those
    // services couldn't be read. `isDefault` is true when one of them is the church's default.
    Q_PROPERTY(QVariantMap removal READ removal NOTIFY changed)
    Q_PROPERTY(bool edited READ edited NOTIFY changed)

public:
    ApiBibleChooser(SongLibrary *songs, BibleLibrary *bibles, ApiBibles *api, QObject *parent = nullptr);
    static ApiBibleChooser *create(QQmlEngine *qml, QJSEngine *);

    QVariantList bibles() const;
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    bool loading() const { return m_loading; }
    QString problem() const { return !m_problem.isEmpty() ? m_problem : m_noList; }
    QVariantMap removal() const { return m_removal; }
    bool edited() const { return m_chosen != m_registered; }

    // Requests the list again, and resets the ticks to the library's translations.
    Q_INVOKABLE void load();
    Q_INVOKABLE void setChosen(const QString &id, bool chosen);
    // Registers the ticked translations and removes the others. On failure it changes nothing, sets `problem` and
    // returns false.
    Q_INVOKABLE bool apply();
    // Clears the list, and ignores one that was requested but hasn't arrived.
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
    QString m_noList;   // why the list didn't come
    bool m_loading = false;
};
