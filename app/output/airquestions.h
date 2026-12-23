#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>

class LivestreamLook;
class OutputController;
class QJSEngine;
class QQmlEngine;
class StageLayout;
class TestPattern;

// Decides what to ask the operator before something live goes away (#580). Something is live while the
// audience, the stage or the livestream shows it, by the same rules as LiveMark and TestPattern. After
// Clear All nothing is live, so nothing asks. The dialogs are ConfirmDialogs, whose text follows these
// properties while they're open.
class AirQuestions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The question before quitting, which names what's on and the outputs that show it. Both are "" when
    // no output on a display shows anything live.
    Q_PROPERTY(QString quitTitle READ quitTitle NOTIFY changed)
    Q_PROPERTY(QString quitMessage READ quitMessage NOTIFY changed)
    // The question before turning the audience output off. Both are "" when the audience sees nothing live
    // or the output is already off.
    Q_PROPERTY(QString audienceOffTitle READ audienceOffTitle NOTIFY changed)
    Q_PROPERTY(QString audienceOffMessage READ audienceOffMessage NOTIFY changed)
    // Goes up with every change that can change an answer below. A binding that calls one of them reads this
    // too, so it updates.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    // `sessionEnding` says whether macOS is logging out, restarting or shutting down.
    AirQuestions(OutputController *outputs, visualis::LiveState *live, TestPattern *pattern, StageLayout *stage,
                 LivestreamLook *livestream, std::function<bool()> sessionEnding, QObject *parent = nullptr);
    static AirQuestions *create(QQmlEngine *qml, QJSEngine *);

    // Whether the app may quit now. If the operator has to be asked first, this returns false and sends
    // quitAsked(). Once this returns true, it stays true, because the app is quitting.
    Q_INVOKABLE bool mayQuit();
    // The operator chose Quit, or a test script did at launch, so mayQuit() is true from now on.
    Q_INVOKABLE void quitAnyway() { m_quitting = true; }

    // Whether an edit to song `songId` changes what's on air. Edit asks first if it does.
    Q_INVOKABLE bool deletingChangesAir(const QString &songId, const QString &slideKey) const;
    Q_INVOKABLE bool disablingChangesAir(const QString &songId, const QStringList &slideKeys) const;
    Q_INVOKABLE bool removingGroupChangesAir(const QString &songId, const QString &groupId) const;
    // Whether taking one step of group `groupId` out of arrangement `arrangementId` ("" if the song has none)
    // leaves the live group out of the order that's live.
    Q_INVOKABLE bool removingStepChangesAir(const QString &songId, const QString &arrangementId, const QString &groupId) const;

    QString quitTitle() const { return m_quitTitle; }
    QString quitMessage() const { return m_quitMessage; }
    QString audienceOffTitle() const { return m_audienceOffTitle; }
    QString audienceOffMessage() const { return m_audienceOffMessage; }
    int revision() const { return m_revision; }

    // Catches the app's Quit event, which a quit from the Dock, a logout or Qt.quit() sends. Qt answers it by
    // closing every window, the newest first, so the outputs would go dark before the operator window could ask.
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void changed();
    void quitAsked();

private:
    void update();
    // The outputs that show something live now.
    QStringList liveRoles() const;
    // What those outputs show, for "Quit while … is on screen?".
    QString whatsOn(const QStringList &roles) const;
    // Whether any layer is up, even under black or the logo.
    bool layersUp() const;
    bool isLiveSong(const QString &songId) const;

    QPointer<OutputController> m_outputs;
    QPointer<visualis::LiveState> m_live;
    QPointer<TestPattern> m_pattern;
    QPointer<StageLayout> m_stage;
    std::function<bool()> m_sessionEnding;
    bool m_quitting = false;
    QString m_quitTitle;
    QString m_quitMessage;
    QString m_audienceOffTitle;
    QString m_audienceOffMessage;
    int m_revision = 0;
};
