#pragma once

#include "live/awakeclock.h"
#include "live/liveitem.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QQmlEngine;

namespace visualis {

class LiveState;

// How far a live box's scrolling text has moved along its path (#599). At phase 0 the text is still outside the box. At
// phase 1 it has left on the other side, and the next pass starts.
struct ScrollPass
{
    Q_GADGET
    QML_VALUE_TYPE(scrollPass)

public:
    Q_INVOKABLE double phaseAt(double awakeMs) const;

    double startedAt = 0;   // when the first pass started, by the awake clock
    double ms = 0;          // the length of a pass

    bool operator==(const ScrollPass &) const = default;
};

} // namespace visualis

// Stores the time at which each live text layer's scrolling text started (#599). Every live view reads the times from
// this one object, so all views show the text at the same phase, whatever their size and whenever they opened. The
// length of a pass comes from the shape of the slide's template (#603), or from the audience output if the template
// has no shape. If each view used its own shape, the views would scroll out of step.
//
// Each region has its own start time. Its text starts when it goes live and when it shows again after a clear. The text
// keeps its phase while the next slide has the same text in the same region. A notice that a template puts on every
// slide therefore keeps scrolling while the lyrics change. The text also keeps its phase when its style or the output's
// shape changes.
class TextScroll : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit TextScroll(visualis::LiveState *live, QObject *parent = nullptr);
    static TextScroll *create(QQmlEngine *qml, QJSEngine *);

    // Returns a scrollPass by region id for each region of `layer` that scrolls. `layer` is "content" or "lowerThird",
    // the same values as AudienceLyrics.liveLayer. This reads LiveState first, so a view gets the new times even if it
    // receives LiveState.changed() before this object does.
    Q_INVOKABLE QVariantMap passes(const QString &layer);
    // The awake clock's time in milliseconds.
    Q_INVOKABLE double now() const { return double(m_clock()); }
    // Returns the offset for the next frame. A view draws the text at the time `elapsed` + `offset`, where `elapsed` is
    // an animation's own time. The animation's time advances evenly from frame to frame, and the clock's reading in each
    // frame doesn't. The offset closes the gap to the clock in small steps, or in one step after a sleep or a stall.
    Q_INVOKABLE double steer(double elapsed, double offset) const;

    // Sets the shape of the audience output. Ignores an invalid shape.
    void setOutputAspect(qreal aspect);
    // Replaces the clock, for tests.
    void setClock(std::function<qint64()> awakeMs) { m_clock = std::move(awakeMs); }

signals:
    // Sent when the length of a pass changes because the output's shape changed. A change of LiveState doesn't send this.
    void outputChanged();

private:
    struct Moving {
        visualis::ContentRegion region;
        QSize output;
        visualis::ScrollPass pass;
    };
    using Layer = QHash<QString, Moving>;   // by region id, only the regions that scroll
    void follow();
    void followLayer(Layer &layer, const visualis::Content &content, bool cleared);

    QPointer<visualis::LiveState> m_live;
    std::function<qint64()> m_clock = awakeMs;
    QSize m_output;
    Layer m_content;
    Layer m_lowerThird;
};
