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

// Lists the library's presentations for the sidebar and deletes them (#491). A deck becomes
// a presentation when the operator adds it to a service (#345). Removing the item keeps the
// presentation, so the operator reuses it in another service or deletes it with its slide
// files here. SongLibrary owns the library, and this class follows it.
class PresentationLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY presentationsChanged)
    // Returns the presentations whose title matches the search, sorted by title. Each map has
    // the keys id, title, thumbnail, details and services. thumbnail is the first slide's file
    // URL, or empty. details reads "2 slides, in 1 service". services is the number of services
    // that show the presentation.
    Q_PROPERTY(QVariantList presentations READ presentations NOTIFY presentationsChanged)
    // Returns how many presentations no service shows, ignoring the search.
    Q_PROPERTY(int unusedCount READ unusedCount NOTIFY presentationsChanged)
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    PresentationLibrary(SongLibrary *songs, ServiceList *services, visualis::LiveState *live,
                        QObject *parent = nullptr);
    static PresentationLibrary *create(QQmlEngine *qml, QJSEngine *);

    // Returns the titles of the services that show the presentation, newest first, for the
    // delete dialog. A list of strings, or undefined when the library couldn't be read. The dialog must
    // tell that from a presentation nothing uses.
    Q_INVOKABLE QVariant usedBy(const QString &id) const;
    // Deletes the presentation and the slide files that nothing else uses. Refuses while the
    // presentation is live, because its slide files are on screen. Items that show it stay in
    // their services and show nothing.
    Q_INVOKABLE bool remove(const QString &id);
    // Deletes every presentation that no service shows, except a live one. Returns false when
    // it deleted nothing. Either way, `report` holds a message about what happened.
    Q_INVOKABLE bool removeUnused();
    // Closes the message (#619).
    Q_INVOKABLE void clearReport() { setReport({}); }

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
    // After a delete, reads the list again and refreshes the services, because their items may
    // have shown a deleted presentation.
    void deleted();
    // Returns the presentation the live item shows, or null when the live item isn't a
    // presentation.
    QUuid livePresentation() const;
    void setReport(const QString &report);

    QPointer<SongLibrary> m_songs;
    QPointer<ServiceList> m_services;
    QPointer<visualis::LiveState> m_live;
    QList<visualis::PresentationStore::Summary> m_list;
    QString m_search;
    QString m_report;
};
