#include "output/platformdisplay.h"

#include <QScreen>

std::optional<QString> displayKey(const QScreen *screen)
{
    return screen->name();
}

std::optional<quint64> videoMemoryInUse()
{
    return std::nullopt;
}

void raiseAboveMenuBar(QWindow *) {}

bool DisplaySleepBlocker::setActive(bool)
{
    return true;   // not implemented off macOS yet
}

DisplaySleepWatcher::DisplaySleepWatcher(QObject *parent) : QObject(parent) {}
DisplaySleepWatcher::~DisplaySleepWatcher() = default;
void DisplaySleepWatcher::setAsleep(bool) {}
