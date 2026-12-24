#pragma once

#include "output/outputcontent.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QQmlEngine;
class TestPattern;

// Decides what to ask the operator before quitting or turning the audience output off (#580). Something is
// live while the audience, the stage or the livestream shows it, by the same rules as LiveMark and
// TestPattern. After Clear All, only a stage message or timer can still be live, and only quitting asks about
// it. The dialogs are LiveQuestionDialogs, whose text follows these properties while they're open. AirGuard
// decides about edits.
class AirQuestions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The question before quitting. It names what's live and the outputs that show it. Both are "" when
    // no output on a display shows anything live.
    Q_PROPERTY(QString quitTitle READ quitTitle NOTIFY changed)
    Q_PROPERTY(QString quitMessage READ quitMessage NOTIFY changed)
    // The question before turning the audience output off. Both are "" when the audience sees nothing live
    // or the output is already off.
    Q_PROPERTY(QString audienceOffTitle READ audienceOffTitle NOTIFY changed)
    Q_PROPERTY(QString audienceOffMessage READ audienceOffMessage NOTIFY changed)

public:
    // `sessionEnding` says whether macOS is logging out, restarting or shutting down.
    AirQuestions(const OutputContent &content, TestPattern *pattern, std::function<bool()> sessionEnding,
                 QObject *parent = nullptr);
    static AirQuestions *create(QQmlEngine *qml, QJSEngine *);

    // Asks to quit. Returns true if the app can quit now. Every later call then returns true too, because the
    // app is quitting. If the operator has to be asked first, this returns false and sends quitAsked().
    Q_INVOKABLE bool requestQuit();
    // The operator chose Quit, or a test script did at launch, so requestQuit() returns true from now on.
    Q_INVOKABLE void quitAnyway() { m_quitting = true; }

    QString quitTitle() const { return m_quitTitle; }
    QString quitMessage() const { return m_quitMessage; }
    QString audienceOffTitle() const { return m_audienceOffTitle; }
    QString audienceOffMessage() const { return m_audienceOffMessage; }

    // Catches the app's Quit event, which a quit from the Dock, a logout or Qt.quit() sends. Qt handles it by
    // closing every window, the newest first. The outputs would close before the operator window could ask.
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

    OutputContent m_content;
    QPointer<TestPattern> m_pattern;
    std::function<bool()> m_sessionEnding;
    bool m_quitting = false;
    QString m_quitTitle;
    QString m_quitMessage;
    QString m_audienceOffTitle;
    QString m_audienceOffMessage;
};
