#include "output/platformdisplay.h"

#include "output/displaykeys.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWindow>

#include <algorithm>

#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#include <IOKit/pwr_mgt/IOPMLib.h>

namespace {

// Returns the displays macOS lists as connected, asleep or awake, including mirrors. Returns
// nothing if the call fails.
std::optional<QList<CGDirectDisplayID>> onlineDisplays()
{
    constexpr uint32_t maxDisplays = 32;
    CGDirectDisplayID ids[maxDisplays];
    uint32_t count = 0;
    if (CGGetOnlineDisplayList(maxDisplays, ids, &count) != kCGErrorSuccess)
        return std::nullopt;
    return QList<CGDirectDisplayID>(ids, ids + count);
}

} // namespace

std::optional<quint64> videoMemoryInUse()
{
    static const id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device)
        return std::nullopt;
    return device.currentAllocatedSize;
}

bool DisplaySleepBlocker::setActive(bool active)
{
    if (active == isActive())
        return true;
    if (!active) {
        IOPMAssertionRelease(m_id);
        m_id = 0;
        return true;
    }
    IOPMAssertionID id = kIOPMNullAssertionID;
    const IOReturn result = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep,
                                                        kIOPMAssertionLevelOn,
                                                        CFSTR("Visualis is presenting to an output display"), &id);
    if (result != kIOReturnSuccess)
        return false;
    m_id = id;
    return true;
}

DisplaySleepWatcher::DisplaySleepWatcher(QObject *parent)
    : QObject(parent)
{
    // Asleep already if every online display is (the app started on a sleeping Mac).
    if (const auto ids = onlineDisplays(); ids && !ids->isEmpty())
        m_asleep = std::all_of(ids->cbegin(), ids->cend(), [](CGDirectDisplayID d) { return CGDisplayIsAsleep(d); });

    NSNotificationCenter *center = NSWorkspace.sharedWorkspace.notificationCenter;
    const auto observe = [&](NSNotificationName name, bool asleep) {
        id observer = [center addObserverForName:name object:nil queue:NSOperationQueue.mainQueue
                                      usingBlock:^(NSNotification *) { setAsleep(asleep); }];
        m_observers.append([observer retain]);
    };
    observe(NSWorkspaceScreensDidSleepNotification, true);
    observe(NSWorkspaceScreensDidWakeNotification, false);
}

DisplaySleepWatcher::~DisplaySleepWatcher()
{
    NSNotificationCenter *center = NSWorkspace.sharedWorkspace.notificationCenter;
    for (void *observer : m_observers) {
        [center removeObserver:static_cast<id>(observer)];
        [static_cast<id>(observer) release];
    }
}

void DisplaySleepWatcher::setAsleep(bool asleep)
{
    if (asleep == m_asleep)
        return;
    m_asleep = asleep;
    emit displaysAsleepChanged(asleep);
}

std::optional<QString> displayKey(const QScreen *screen)
{
    // Uses the online list, which Qt builds its screens from. The active list leaves out sleeping
    // displays, so a display asleep at launch got its name as its key (#294).
    const auto ids = onlineDisplays();
    if (!ids)
        return std::nullopt;
    QList<visualis::SystemDisplay> listed;
    for (CGDirectDisplayID d : *ids) {
        const CGRect b = CGDisplayBounds(d);
        listed.append({.bounds = QRectF(b.origin.x, b.origin.y, b.size.width, b.size.height).toRect(),
                       .mirrorsAnother = CGDisplayMirrorsDisplay(d) != kCGNullDirectDisplay,
                       .vendor = CGDisplayVendorNumber(d),
                       .model = CGDisplayModelNumber(d),
                       .serial = CGDisplaySerialNumber(d)});
    }
    return visualis::displayKeyAt(listed, screen->geometry(), screen->name());
}

void raiseAboveMenuBar(QWindow *window)
{
    // Only a cocoa window's id is an NSView. The tests' offscreen windows have no NSView.
    if (QGuiApplication::platformName() != QLatin1String("cocoa"))
        return;
    NSView *view = reinterpret_cast<NSView *>(window->winId());
    view.window.level = NSStatusWindowLevel;
    // Stay on this display in every Space, and don't follow the operator into Mission Control.
    view.window.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces
                                   | NSWindowCollectionBehaviorStationary
                                   | NSWindowCollectionBehaviorIgnoresCycle;
}
