#pragma once

#include "presentation/decksource.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QUuid>

#include <functional>
#include <optional>

template <typename T> class QFutureWatcher;

// Watches the open service's decks for a change since they were imported (#347). The service
// list uses it to mark the item before the service, and the pre-service check (#354) reads
// state() instead of reading the files itself. It scans on its own thread, once at the start and
// then every few seconds. It polls because an editor saving a deck replaces the file, and a file
// system watch can miss the replacement. A tick waits for the scan in progress. New sources
// abandon the scan in progress and start a new one, as MediaPreflight does, leaving at most one
// thread behind per change of sources. While a scan hangs on a network volume that stopped
// answering, the marks and state() stop updating until the list of decks changes.
class DeckWatch : public QObject
{
    Q_OBJECT

public:
    explicit DeckWatch(QObject *parent = nullptr);

    // Watches `sources` instead and scans them now. An empty list stops the watch.
    void watch(const QList<visualis::DeckSource> &sources);
    // The deck of service item `item`, when it has one.
    std::optional<visualis::DeckSource> source(const QUuid &item) const;
    // Unknown until the watch has scanned the item's deck.
    visualis::DeckState state(const QUuid &item) const { return m_states.value(item, visualis::DeckState::Unknown); }

    // Whether the look in hand has run for over two intervals (2 s at least), as on a network
    // volume that stopped answering. state() is then from the last look that finished, and may be
    // old.
    bool stalled() const { return m_stalled; }
    // When the last look finished; invalid until one has.
    QDateTime lastLooked() const { return m_lastLooked; }

    // How often to scan again. For tests.
    void setInterval(int ms);
    // For tests: how a deck's state is read, deckState otherwise. It runs on the look's thread.
    void setLook(std::function<visualis::DeckState(const visualis::DeckSource &)> look) { m_look = std::move(look); }

signals:
    // An item's state changed, or the watch stalled or recovered.
    void changed();

private:
    using States = QHash<QUuid, visualis::DeckState>;
    void look();
    void stop();
    // Returns whether the states changed, and so whether it emitted `changed`.
    bool take(const States &states);

    QHash<QUuid, visualis::DeckSource> m_sources;   // by item
    States m_states;
    QTimer m_timer;
    QTimer m_stallTimer;   // runs while a look does, for two intervals
    QFutureWatcher<States> *m_watcher = nullptr;
    bool m_stalled = false;
    QDateTime m_lastLooked;
    std::function<visualis::DeckState(const visualis::DeckSource &)> m_look = visualis::deckState;
};
