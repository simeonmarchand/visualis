#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class BackgroundPlayer;
class LivestreamLook;
class OutputController;
class QJSEngine;
class QQmlEngine;
class StageLayout;

namespace visualis {
class LiveState;
}

// The test pattern (#426) for checking a projector's focus, color and edges before a service. It
// covers everything on one output or on all of them. TestPatternItem draws it.
//
// The pattern isn't part of the live state. The slide, the background and the crash journal carry
// on under it, and ending it shows what's there. It ends when a slide goes live, so it can't
// hide a service. It also ends on Clear All, the panic action. It is never saved. An output that's
// off (#422) stays off.
class TestPattern : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The choices in order as {kind, name}. None is first.
    Q_PROPERTY(QVariantList kinds READ kinds CONSTANT)
    Q_PROPERTY(Kind kind READ kind NOTIFY changed)
    // The output the pattern is for, or "" for all of them. This is kept after the pattern ends.
    Q_PROPERTY(QString role READ role NOTIFY changed)
    // The outputs the pattern covers. This is empty when no pattern is up.
    Q_PROPERTY(QStringList coveredRoles READ coveredRoles NOTIFY changed)
    // The covered outputs that are on a display and not off. People can see the pattern on these.
    Q_PROPERTY(QStringList shownOn READ shownOn NOTIFY changed)
    // Tells the operator which pattern is up and where, e.g. "The Color bars test pattern is up on
    // Audience and Stage." This is empty when no pattern is up.
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    enum Kind { None, Identify, FocusGrid, ColorBars, GraySteps, White };
    Q_ENUM(Kind)

    TestPattern(OutputController *outputs, visualis::LiveState *live, StageLayout *stage, LivestreamLook *livestream,
                BackgroundPlayer *player, QObject *parent = nullptr);
    static TestPattern *create(QQmlEngine *qml, QJSEngine *);

    // Puts `kind` up on the output `role`, or on every output if `role` is "". None ends the pattern.
    Q_INVOKABLE void choose(TestPattern::Kind kind, const QString &role);
    // The question to ask the operator before choose() when the pattern would hide something live
    // that an output shows now. This is empty when there's nothing to ask.
    Q_INVOKABLE QString question(TestPattern::Kind kind, const QString &role) const;
    Q_INVOKABLE void stop();

    QVariantList kinds() const;
    Kind kind() const { return m_kind; }
    QString role() const { return m_role; }
    // Whether the pattern is for the output `role`. If it is, nobody sees what the output draws.
    bool covers(const QString &role) const { return m_kind != None && (m_role.isEmpty() || m_role == role); }
    // Whether people see something live on the output `role`: it's on a display and not off, no pattern
    // covers it, and it draws something live.
    bool showsLive(const QString &role) const;
    QStringList coveredRoles() const;
    QStringList shownOn() const;
    QString status() const;

signals:
    void changed();

private:
    // Whether the output `role` draws anything live now.
    bool drawsSomething(const QString &role) const;

    QPointer<OutputController> m_outputs;
    QPointer<visualis::LiveState> m_live;
    QPointer<StageLayout> m_stage;
    QPointer<LivestreamLook> m_livestream;
    QPointer<BackgroundPlayer> m_player;
    Kind m_kind = None;
    QString m_role;
};
