#pragma once

#include "live/awakeclock.h"
#include "live/livestate.h"
#include "live/slideadvance.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <optional>
#include <utility>

class QJSEngine;
class QQmlEngine;

// Moves the live service item through its slides by itself, if the item has a slide timer (#377).
//
// The time starts when a command takes a slide of the item live, and each slide gets the full time. The
// operator's actions always take priority. While black, the logo or a test pattern is up, or a layer is
// cleared, the time stands still, and it starts again from the full time. A step goes live as Next would,
// which uncovers the screen, so a step never happens then. After a crash the item comes back paused.
class SlideTimer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether the live item has a slide timer and there's a slide to go to. Also true while it is paused
    // or waits.
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    // What happens next, for example "Next slide in 0:07", "Paused" or "Waiting". Empty unless active.
    Q_PROPERTY(QString text READ text NOTIFY changed)

public:
    // `patternUp` returns whether a test pattern is up. Call update() when that changes.
    SlideTimer(visualis::LiveState *live, std::function<bool()> patternUp, QObject *parent = nullptr);
    static SlideTimer *create(QQmlEngine *qml, QJSEngine *);

    bool active() const { return m_shown.active; }
    bool paused() const { return m_shown.paused; }
    QString text() const { return m_shown.text; }

    // Pauses the timer, or starts it again with the slide's full time. LiveState::toggleSlideTimer()
    // calls this. Returns false when the live item has no slide timer or there's no slide to go to.
    bool toggle();

    // Reads the live state, then sets the clock and the timers. It runs inside LiveState's signals, so it
    // never takes a slide live itself. The timer does that.
    void update();
    // Takes the next slide live if this one's time is over. The timer calls this. Tests also call it, with
    // their own clock.
    void stepIfDue();
    void setClock(std::function<qint64()> awakeMs) { m_clock = std::move(awakeMs); }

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
    struct Cleared {
        bool text = false;
        bool background = false;
        bool lowerThird = false;
    };

    void slideWentLive();
    // The live item runs from now on. The layers that are cleared now don't hold it up.
    void run();
    Cleared clearedNow() const;
    // Whether the step has to wait for the operator to show something again.
    bool waits() const;
    // The slide the step takes live. Null for none.
    const visualis::LiveSlide *nextSlide() const;
    // Updates the values the operator sees. The countdown calls only this.
    void show();
    qint64 left() const;

    QPointer<visualis::LiveState> m_live;
    std::function<bool()> m_patternUp;
    std::function<qint64()> m_clock = awakeMs;

    QUuid m_item;             // the item that runs. Another live item, as after a crash, is paused.
    bool m_paused = false;    // the operator paused m_item
    Cleared m_cleared;        // the layers that have been cleared since before the slide went live
    // The live state as last read.
    std::optional<visualis::SlideAdvance> m_advance;
    std::pair<QUuid, int> m_slide;   // its group and its index there
    visualis::SlideStep m_step = visualis::SlideStep::Stay;
    bool m_waits = false;

    std::optional<qint64> m_since;   // when the slide's time started; none while it stands still
    Shown m_shown;
    QTimer m_stepTimer;
    QTimer m_textTimer;   // the next change of the countdown
};
