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

// Which slides have text that the audience output cuts off (#583). It measures each text region once
// for the audience output's shape, in short slices on the GUI thread, and remembers the answer. Asking
// for a slide it hasn't measured queues it.
class CutText : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Goes up when a view may have to ask again. A binding that reads it stays current.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    enum class Answer { Unknown, Fits, Cut };
    using Measure = std::function<bool(const visualis::ContentRegion &region, QSize outputSize)>;

    // More regions than a service has. Past it, every answer is forgotten and asked for again.
    static constexpr int kKept = 20000;

    explicit CutText(Measure isCut, QObject *parent = nullptr);
    static CutText *create(QQmlEngine *qml, QJSEngine *);

    int revision() const { return m_revision; }
    void setAudienceAspect(qreal aspect);
    // Cut as soon as one region is known to be, and Fits only when they're all known.
    Answer answerFor(const visualis::Content &content);
    // The ids of the regions known to be cut, sorted.
    QStringList cutRegions(const visualis::Content &content);
    // What is cut, as a sentence. "" when nothing is known to be.
    Q_INVOKABLE QString messageFor(const visualis::Content &content);
    bool busy() const { return !m_queue.isEmpty(); }

signals:
    void changed();
    // The last slide asked about has its answer.
    void finished();

private:
    // A region's text and everything that decides whether it's cut, with the answer once it's in.
    struct Known {
        bool styled = false;
        visualis::RegionStyle style;
        std::optional<bool> cut;
    };

    std::optional<bool> known(const visualis::ContentRegion &region);
    void measureSlice();
    void announce();

    Measure m_isCut;
    QSize m_size{1920, 1080};
    QHash<QString, QList<Known>> m_known;   // by the region's text
    int m_count = 0;                        // entries in m_known
    QQueue<visualis::ContentRegion> m_queue;
    QTimer m_timer;
    int m_revision = 0;
};
