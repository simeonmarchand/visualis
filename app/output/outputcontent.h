#pragma once

#include "live/livestate.h"

#include <QPointer>
#include <QString>

class BackgroundPlayer;
class LivestreamLook;
class OutputController;
class StageLayout;

// What each output draws from the live state, whether or not it is on a display.
struct OutputContent
{
    QPointer<OutputController> outputs;
    QPointer<visualis::LiveState> live;
    QPointer<StageLayout> stage;
    QPointer<LivestreamLook> livestream;
    QPointer<BackgroundPlayer> player;

    // Whether the output `role` draws anything from the live state. The stage still draws a cleared slide,
    // dimmed.
    bool drawsAnything(const QString &role) const;
    // The same, but a cleared slide on the stage doesn't count (#580).
    bool hasSomethingLive(const QString &role) const;
    // Whether the output shows a prop (#376). The stage shows one only in a mirror of the audience.
    bool showsProps(const QString &role) const;
};
