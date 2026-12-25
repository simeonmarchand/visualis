#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

// The word on the live slide's mark (#577). It is LIVE while the audience sees the slide. Otherwise it
// says why they don't. Every tile, row and item header reads it here, so they always agree. Other code
// decides which slide gets the mark.
class LiveMark : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(State state READ state NOTIFY changed)
    // The word for `state`, such as "CLEARED".
    Q_PROPERTY(QString text READ text NOTIFY changed)
    // The longest of those words, for a view that reserves space for the mark (#578).
    Q_PROPERTY(QString longestText READ longestText CONSTANT)
    // The longest word that names a cover. Clear All always has room for it (#582).
    Q_PROPERTY(QString longestCoverText READ longestCoverText CONSTANT)
    // Whether the audience sees the slide. If they do, the mark says LIVE.
    Q_PROPERTY(bool onScreen READ onScreen NOTIFY changed)
    // Why the audience doesn't see the live slide. It ends a sentence such as "Live, but cleared" (#578).
    // Empty while the audience sees the slide.
    Q_PROPERTY(QString offScreenReason READ offScreenReason NOTIFY changed)
    // What Edit and Reflow say about a live document: "On screen now", or "Live, but " and the reason.
    Q_PROPERTY(QString sentence READ sentence NOTIFY changed)
    // Whether black or the logo covers the audience output, whatever is live.
    Q_PROPERTY(bool covered READ covered NOTIFY changed)
    // The mark for the whole output and its word, for the right rail and the toolbar's Clear All. It counts
    // everything that's on, such as a background with no slide, or a prop (#376). Cleared means nothing is on.
    Q_PROPERTY(State outputState READ outputState NOTIFY changed)
    Q_PROPERTY(QString outputText READ outputText NOTIFY changed)

public:
    // Stream is a lower third whose route sends it only to the livestream (#387).
    enum State { Live, Cleared, Black, Logo, Stream };
    Q_ENUM(State)

    explicit LiveMark(visualis::LiveState *live, QObject *parent = nullptr);
    static LiveMark *create(QQmlEngine *qml, QJSEngine *);
    // The current `state` for `live`, for code that has no LiveMark.
    static State stateOf(const visualis::LiveState &live);
    // The same, and the current `outputState`, but ignoring black and the logo (#580).
    static State uncoveredStateOf(const visualis::LiveState &live);
    static State uncoveredOutputStateOf(const visualis::LiveState &live);
    // The same as `uncoveredOutputStateOf`, but ignoring the props (#376), which only the audience sees.
    static State uncoveredLayersStateOf(const visualis::LiveState &live);

    State state() const { return m_state; }
    QString text() const;
    static QString longestText();
    static QString longestCoverText();
    bool onScreen() const { return m_state == Live; }
    QString offScreenReason() const;
    QString sentence() const;
    State outputState() const { return m_outputState; }
    QString outputText() const;
    bool covered() const { return m_state == Black || m_state == Logo; }

signals:
    void changed();

private:
    void update();

    QPointer<visualis::LiveState> m_live;
    State m_state = Cleared;
    State m_outputState = Cleared;
};
