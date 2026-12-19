#pragma once

#include "presentation/presentationstore.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;

namespace visualis {
class Library;
class LiveState;
}

// The library's presentations (#491): the list the sidebar shows, and deleting them. A deck
// becomes a presentation when it's added to a service (#345); removing the item keeps it, so
// this is where the operator reuses it in another service or deletes it with its slide files.
// The library itself is SongLibrary's; this follows it.
class PresentationLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY presentationsChanged)
    // The presentations whose title matches the search, sorted by title. Each map has id, title,
    // thumbnail (the first slide's file URL, or empty), details ("2 slides, in 1 service") and
    // services (how many services show it).
    Q_PROPERTY(QVariantList presentations READ presentations NOTIFY presentationsChanged)
    // How many presentations no service shows, whatever the search.
    Q_PROPERTY(int unusedCount READ unusedCount NOTIFY presentationsChanged)
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    PresentationLibrary(SongLibrary *songs, ServiceList *services, visualis::LiveState *live,
                        QObject *parent = nullptr);
    static PresentationLibrary *create(QQmlEngine *qml, QJSEngine *);

    // The titles of the services that show the presentation, newest first, for the delete dialog.
    Q_INVOKABLE QStringList usedBy(const QString &id) const;
    // Deletes the presentation and the slide files nothing else uses. Refused while it's live,
    // since its slide files are on screen. Items that show it stay, showing nothing.
    Q_INVOKABLE bool remove(const QString &id);
    // Deletes every presentation no service shows, except a live one. Returns false when
    // nothing could be deleted; `report` says what happened either way.
    Q_INVOKABLE bool removeUnused();

    QString search() const { return m_search; }
    void setSearch(const QString &search);
    QVariantList presentations() const;
    int unusedCount() const;
    QString report() const { return m_report; }

signals:
    void presentationsChanged();
    void reportChanged();

private:
    visualis::Library *library() const;
    void reload();
    // After a delete: reads the list again and refreshes the services, whose items may have
    // shown what was deleted.
    void deleted();
    // The presentation the live item shows; null when the live item isn't a presentation.
    QUuid livePresentation() const;
    void setReport(const QString &report);

    QPointer<SongLibrary> m_songs;
    QPointer<ServiceList> m_services;
    QPointer<visualis::LiveState> m_live;
    QList<visualis::PresentationStore::Summary> m_list;
    QString m_search;
    QString m_report;
};
