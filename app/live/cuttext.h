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
// for a slide it hasn't measured queues it. The answers come in batches: what is asked for during one
// waits for the next, so typing in Edit or Reflow can't hold up the slides asked for before it.
class CutText : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Goes up when a view may have to change its mark. A binding that reads it stays current.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    enum class Answer { Unknown, Fits, Cut };
    using Measure = std::function<bool(const visualis::ContentRegion &region, QSize outputSize)>;

    // More regions than a service has. Past it, every answer is forgotten and asked for again.
    static constexpr int kKept = 20000;

    explicit CutText(Measure isCut, QObject *parent = nullptr);
    static CutText *create(QQmlEngine *qml, QJSEngine *);

    int revision() const { return m_revision; }
    // The size to measure at. An empty one is ignored.
    void setOutputSize(QSize size);
    // Cut as soon as one region is known to be, and Fits only when they're all known.
    Answer answerFor(const visualis::Content &content);
    // The ids of the regions known to be cut, sorted.
    QStringList cutRegions(const visualis::Content &content);
    // What is cut, as a sentence. "" when nothing is known to be.
    Q_INVOKABLE QString messageFor(const visualis::Content &content);
    bool busy() const { return !m_batch.isEmpty() || !m_queue.isEmpty(); }

signals:
    void revisionChanged();
    // A batch of answers is in, or all of them were forgotten. Whoever has an Unknown asks again.
    void answersChanged();

private:
    // A region's text and everything that decides whether it's cut.
    struct Key {
        QString text;
        bool styled = false;
        visualis::RegionStyle style;

        bool operator==(const Key &) const = default;
        // Few regions share a text, so the rest is only compared.
        friend size_t qHash(const Key &key, size_t seed = 0) { return ::qHash(key.text, seed); }
    };

    std::optional<bool> known(const visualis::ContentRegion &region);
    void measureSlice();
    void raiseRevision();

    Measure m_isCut;
    QSize m_size;
    QHash<Key, std::optional<bool>> m_known;   // no value: queued
    QQueue<visualis::ContentRegion> m_batch;   // being measured
    QQueue<visualis::ContentRegion> m_queue;   // asked for since the batch began
    bool m_batchHasCut = false;
    QTimer m_timer;
    int m_revision = 0;
};
