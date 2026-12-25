#pragma once

#include "live/countdown.h"
#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <optional>
#include <utility>

class QJSEngine;
class QQmlEngine;

// Moves the live service item through its slides by itself, if the item has a slide timer (#377).
//
// The time starts when a command takes a slide of the item live, and each slide gets the full time. That is
// its own time (#602) if it has one, else the item's. The operator's actions always take priority. The time
// stops while black, the logo or a test pattern is on screen, and after the operator clears a layer. A step
// would undo that, as Next does. When the time starts again, the slide gets its full time. After a crash the
// item is paused.
class SlideTimer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether the live item has a slide timer and there is a slide to go to. Also true while the timer is
    // paused or waiting.
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    // What happens next, for example "Next slide in 0:07", "Paused" or "Waiting". Empty unless active.
    Q_PROPERTY(QString text READ text NOTIFY changed)

public:
    // `patternUp` returns whether a test pattern is on screen. Call update() when that changes.
    SlideTimer(visualis::LiveState *live, std::function<bool()> patternUp, QObject *parent = nullptr);
    static SlideTimer *create(QQmlEngine *qml, QJSEngine *);

    bool active() const { return m_shown.active; }
    bool paused() const { return m_shown.paused; }
    QString text() const { return m_shown.text; }

    // Pauses the timer, or starts it again with the slide's full time. LiveState::toggleSlideTimer()
    // calls this. Returns false when the live item has no slide timer or there is no slide to go to.
    bool toggle();

    // Reads the live state, then starts or stops the countdown. This runs inside LiveState's signals, so it
    // never takes a slide live itself. The countdown does that when it is over.
    void update();
    // Takes the next slide live if the current slide's time is over. The timer calls this. Tests also call
    // it, with their own clock.
    void stepIfDue();
    void setClock(std::function<qint64()> awakeMs) { m_countdown.setClock(std::move(awakeMs)); }

signals:
    void changed();

private:
    // The values the operator sees.
    struct Shown {
        bool active = false;
        bool paused = false;
        QString text;
        bool operator==(const Shown &) const = default;
    };

    void slideWentLive();
    // Starts the live item's run. The layers that are already cleared don't delay it.
    void run();
    // Whether the operator has to start the live item. They paused it, its run ended, or nobody has started
    // it since a crash.
    bool isPaused() const;
    // Whether the step has to wait for the operator to show something again.
    bool waits() const;
    // Updates the values the operator sees. The countdown calls only this.
    void show();

    QPointer<visualis::LiveState> m_live;
    std::function<bool()> m_patternUp;

    QUuid m_item;             // the last item that ran. After a crash the live item isn't it.
    bool m_paused = false;    // the operator paused m_item
    // m_item came to a slide with nowhere to go. An edit can give it somewhere to go, but doesn't start it.
    bool m_ended = false;
    // The layers that were cleared before the slide went live and are still cleared.
    visualis::LiveState::Layers m_cleared;
    // The live state as last read.
    std::optional<visualis::SlideAdvance> m_advance;
    std::pair<QUuid, int> m_slide;   // its group and its index there
    int m_seconds = 0;               // how long that slide stays: its own time, or the item's
    visualis::LiveState::AutoStep m_step;
    bool m_waits = false;

    Countdown m_countdown;   // the slide's time, stopped while it stands still
    Shown m_shown;
};
