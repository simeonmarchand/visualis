#pragma once

#include "presentation/decksource.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QUuid>

#include <optional>

template <typename T> class QFutureWatcher;

// Watches the open service's decks for a change since they were imported (#347), so the
// service list can mark the item before the service, and the pre-service check (#354) can read
// state() instead of looking at the files itself. It looks on a thread of its own, now and then
// every few seconds: an editor saving a deck replaces the file, which a file system watch can
// lose. A tick waits for the look in hand. New sources drop the look in hand and start again, as
// MediaPreflight does, so a look that hangs on a network volume that stopped answering is left
// behind, one thread per change of sources at most, and never stops the watch.
class DeckWatch : public QObject
{
    Q_OBJECT

public:
    explicit DeckWatch(QObject *parent = nullptr);

    // Watches `sources` instead, and looks at them now. An empty list stops the watch.
    void watch(const QList<visualis::DeckSource> &sources);
    // The deck of service item `item`, when it has one.
    std::optional<visualis::DeckSource> source(const QUuid &item) const;
    // Unknown until the item's deck has been looked at.
    visualis::DeckState state(const QUuid &item) const { return m_states.value(item, visualis::DeckState::Unknown); }

    // For tests: how often to look again.
    void setInterval(int ms) { m_timer.setInterval(ms); }

signals:
    // An item's state changed.
    void changed();

private:
    using States = QHash<QUuid, visualis::DeckState>;
    void look();
    void stop();
    void take(const States &states);

    QHash<QUuid, visualis::DeckSource> m_sources;   // by item
    States m_states;
    QTimer m_timer;
    QFutureWatcher<States> *m_watcher = nullptr;
};
