#pragma once

#include "presentation/decksource.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QUuid>

template <typename T> class QFutureWatcher;

// Watches the open service's decks for a change since they were imported (#347), so the
// service list can mark the item before the service. It looks at the files on a thread of its
// own, now and then every few seconds: an editor saving a deck replaces the file, which a file
// system watch can lose. A look that hangs on a network volume is left behind, as the
// preflight's decode is (mediapreflight.h), and the next one waits for it.
class DeckWatch : public QObject
{
    Q_OBJECT

public:
    explicit DeckWatch(QObject *parent = nullptr);
    ~DeckWatch() override;

    // Watches `sources` instead, and looks at them now. Results of a look at the old ones are
    // dropped. An empty list stops the watch.
    void watch(const QList<visualis::DeckSource> &sources);
    const QList<visualis::DeckSource> &sources() const { return m_sources; }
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
    void take(const States &states);

    QList<visualis::DeckSource> m_sources;
    States m_states;
    QTimer m_timer;
    QFutureWatcher<States> *m_watcher = nullptr;
    bool m_stale = false;   // the look in hand is at sources since replaced
};
