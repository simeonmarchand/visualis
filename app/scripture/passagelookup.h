#pragma once

#include "live/liveitem.h"
#include "service/service.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class BibleLibrary;
class QQmlEngine;
class QJSEngine;
class ServiceList;
namespace visualis {
class LiveState;
}

// A passage the operator looks up and takes live without adding it to a service (#416). It
// goes live as a reading that belongs to no service. It is expanded the same way ServiceList
// expands the service's readings, so the journal keeps it and its slides as it does for a
// reading. Next stops at its last slide, as it does for a library song. Show mode lists it
// while ServiceList's showSource is Passage.
class PassageLookup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // One {reference, query, translation} per looked-up passage, newest first. `reference` is in display
    // form, such as "Romans 8:28–39", and `query` is what the operator typed. `translation` is the one it was
    // looked up in, or the church's default for an entry saved before #637. The history is
    // saved, so a series read week to week is still there. It holds at most kMaxHistory
    // entries, with each passage once per translation.
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    // Whether Show mode lists the last looked-up passage, plus that passage's reference, slides
    // and live item id. The slides are in slideMaps form. While the passage is live they are the
    // live item's own. Otherwise they use the current templates and Bibles. Compare the id with
    // LiveState.itemId.
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QVariantList slides READ slides NOTIFY changed)
    Q_PROPERTY(QString itemId READ itemId NOTIFY changed)

public:
    static constexpr int kMaxHistory = 20;

    PassageLookup(ServiceList *services, visualis::LiveState *live, BibleLibrary *bibles, QObject *parent = nullptr);
    static PassageLookup *create(QQmlEngine *qml, QJSEngine *);

    // Shows `reference`, as typed, live from its first slide in `translation`, or in the church's
    // default when that's empty. Adds it to the history and lists it in Show mode. Returns false when the
    // reference can't be read or has nothing to show. Then nothing changes, and reported() says
    // why. The default can show its fallback instead, as a reading does. A picked translation that can't show
    // the passage is refused, because the operator asked for that translation (#637). A passage from API.Bible is also
    // refused when its text isn't on this Mac, even in the default translation. This function never fetches the text.
    Q_INVOKABLE bool show(const QString &reference, const QString &translation = {});
    // Takes the listed passage live at `slide`. Returns false when no passage is listed or
    // there's no such slide. When the passage can't be shown, reported() says why, as for show().
    Q_INVOKABLE bool goLive(int slide);
    // Lists the passage looked up that's live in Show mode again, at no cost to what's on
    // screen. False when what's live isn't one.
    Q_INVOKABLE bool listLive();
    // Adds the listed passage to the open service as a reading, after the selected item.
    Q_INVOKABLE bool addToService();

    QVariantList history() const;
    // A passage in the saved history. `translation` is empty when the passage uses the church's default.
    struct Saved {
        QString query;
        QString translation;
    };
    static QList<Saved> saved();
    bool shown() const;
    QString title() const;
    QVariantList slides() const;
    QString itemId() const;

signals:
    void historyChanged();
    void changed();
    // What the operator should see about the last lookup: why it was refused, or what its
    // expansion warned about. Empty when it went live with nothing to say. The banner shows it,
    // as it shows LiveState's refusals, whatever page the sidebar is on.
    void reported(const QString &message);

private:
    // Expands and renders the passage now. `refusal`, when given, says why it can't go live and
    // stays empty when it can.
    visualis::LiveItem render(const visualis::ServiceItem &item, QString *refusal = nullptr) const;
    void remember(const QString &reference, const QString &query, const QString &translation);
    // Why `translation` didn't show `item`, when the expansion of `item` doesn't use `translation`.
    QString whyNotIn(const QString &translation, const visualis::ServiceItem &item) const;
    bool refuse(const QString &why);   // reports it; false
    void report(const QStringList &warnings);   // what the banner says about the passage now
    bool isLive() const;   // the listed passage is what's on screen
    QList<visualis::LiveSlide> listedSlides() const;
    void announce();   // emits changed()

    QPointer<ServiceList> m_services;
    QPointer<visualis::LiveState> m_live;
    QPointer<BibleLibrary> m_bibles;
    QString m_default;   // the default translation the history was last announced with
    QList<visualis::LiveSlide> m_announced;   // the slides when `changed` was last emitted
    bool m_wasShown = false;   // what `changed` last announced
    bool m_wasLive = false;
    bool m_warned = false;   // the last report was a warning about the live passage
    visualis::ServiceItem m_item;   // the passage looked up last; a null id before the first
};
