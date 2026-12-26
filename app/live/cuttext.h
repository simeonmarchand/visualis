#pragma once

#include "live/liveitem.h"

#include <QHash>
#include <QObject>
#include <QQueue>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <optional>

class QJSEngine;
class QQmlEngine;

// CutText finds the slides whose text the audience output cuts off (#583). It measures each text region
// once for the shape it's drawn at and stores the answer. It measures in short slices on the GUI
// thread. Asking for a slide that it hasn't measured queues that slide. The answers come in batches. A
// slide asked for during one batch waits for the next, so typing in Edit or Reflow can't delay the slides
// asked for before it.
class CutText : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // This number goes up when a view may have to change its mark. A binding that reads it stays current.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    enum class Answer { Unknown, Fits, Cut };
    using Measure = std::function<bool(const visualis::ContentRegion &region, QSize outputSize)>;

    // This limit is higher than the number of regions in a service. Past the limit, CutText forgets every
    // answer, and the callers ask again.
    static constexpr int kKept = 20000;

    explicit CutText(Measure isCut, QObject *parent = nullptr);
    static CutText *create(QQmlEngine *qml, QJSEngine *);

    int revision() const { return m_revision; }
    // Sets the size to measure at when a slide's template has no shape of its own (#603). An empty size is ignored.
    void setOutputSize(QSize size);
    // Returns Cut as soon as one region is known to be cut. Returns Fits only when every region is known.
    // Content that goes only to the livestream always fits, because the audience output doesn't draw it.
    Answer answerFor(const visualis::Content &content);
    // Returns the sorted ids of the regions that are known to be cut.
    QStringList cutRegions(const visualis::Content &content);
    // Returns a sentence that says what is cut, or "" when nothing is known to be cut.
    Q_INVOKABLE QString messageFor(const visualis::Content &content);
    bool busy() const { return !m_batch.isEmpty() || !m_queue.isEmpty(); }

signals:
    void revisionChanged();
    // Emitted when a batch of answers is in, or when CutText forgets all of them. Any caller that has an
    // Unknown asks again.
    void answersChanged();

private:
    // This holds a region's text and everything else that decides whether the text is cut.
    struct Key {
        QSize size;   // to measure at
        QString text;
        bool styled = false;
        visualis::RegionStyle style;

        bool operator==(const Key &) const = default;
        // Dragging a style slider in Edit adds a key for each step, all with the same text. So the hash also
        // uses style fields. It leaves out the frame, because QRectF's == is approximate. Two frames that
        // compare equal could hash differently.
        friend size_t qHash(const Key &key, size_t seed = 0)
        {
            const visualis::RegionStyle &s = key.style;
            return qHashMulti(seed, key.size.width(), key.text, s.fontFamily, s.weight, s.maxSize, s.minSize, s.letterSpacing,
                              s.lineHeight, s.boxPadding());
        }
    };

    // A region waiting to be measured at `size`.
    struct Question {
        visualis::ContentRegion region;
        QSize size;
    };

    std::optional<bool> known(const visualis::ContentRegion &region, QSize size);
    void measureSlice();
    void raiseRevision();

    Measure m_isCut;
    QSize m_size;
    QHash<Key, std::optional<bool>> m_known;   // no value: queued
    QQueue<Question> m_batch;   // being measured
    QQueue<Question> m_queue;   // asked for since the batch began
    bool m_batchHasCut = false;
    QTimer m_timer;
    int m_revision = 0;
};
