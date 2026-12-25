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

// Where a live box's scrolling text is on its way (#599). A phase of 0 is the start, with the text still outside the
// box. At 1 it has left on the other side, and it starts again.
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

// Keeps the time at which each live text layer's scrolling text started (#599). Every live view asks this one object,
// so they all show the same place in the path, whatever their size and whenever they opened. It uses one shape, the
// audience output's, for the length of a pass, because a length per view would let the views drift apart.
//
// Each region has its own time. Its text starts when it goes live and when it shows again after a clear. It keeps its
// place while the next slide has the same text in the same region, so a notice that a template puts on every slide runs on
// while the lyrics change. A new style or another shape keeps its place too.
class TextScroll : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit TextScroll(visualis::LiveState *live, QObject *parent = nullptr);
    static TextScroll *create(QQmlEngine *qml, QJSEngine *);

    // Returns a scrollPass by region id for each region of `layer` that scrolls. `layer` is "content" or "lowerThird",
    // as AudienceLyrics.liveLayer is. This reads LiveState first, so a view that heard its changed() before this
    // object did gets the new times.
    Q_INVOKABLE QVariantMap passes(const QString &layer);
    // The awake clock's time in milliseconds.
    Q_INVOKABLE double now() const { return double(m_clock()); }
    // A view draws the time `elapsed` + `offset`, where `elapsed` is an animation's own time. That time moves evenly
    // from frame to frame, and the clock's reading in each frame doesn't. Returns the offset for the next frame. It
    // closes the gap to the clock a little at a time, or at once after a sleep or a stall.
    Q_INVOKABLE double steer(double elapsed, double offset) const;

    // Sets the shape of the audience output. A shape that isn't valid is ignored.
    void setOutputAspect(qreal aspect);
    // Replaces the clock, for tests.
    void setClock(std::function<qint64()> awakeMs) { m_clock = std::move(awakeMs); }

signals:
    // A pass has another length because the output's shape changed. A change of LiveState doesn't send this.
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
