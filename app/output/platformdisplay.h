#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QtGlobal>

#include <optional>

class QScreen;
class QWindow;

// Platform-specific display and window code (macOS in platformdisplay_mac.mm).

// A display's stable identity. Qt reports only a name for the monitors tested (no serial,
// manufacturer, or model), so on macOS this is CoreGraphics' vendor:model:serial from the
// monitor's EDID. Two identical monitors without serials share a key (#20 handles that).
// Elsewhere, or for a display that reports no EDID, it is the name. It returns nothing when
// macOS no longer lists the display. In #276, macOS dropped an unplugged display from its
// active list before Qt removed its screen. The online list used now hasn't been timed.
std::optional<QString> displayKey(const QScreen *screen);

// Returns the GPU memory that all of Visualis uses now, in bytes, or nothing where the system doesn't
// report it. On macOS it's the memory that Metal has allocated on the default device, which Qt draws
// on. A 4K video frame counts once an output draws it (#425).
std::optional<quint64> videoMemoryInUse();

// Keeps the displays from idle-sleeping while it's active: the spike saw display sleep
// stall both outputs for 1.1 s (virtual-displays note, finding 8). On macOS this holds an
// IOPMAssertion (PreventUserIdleDisplaySleep), shown in `pmset -g assertions`. Releasing it
// lets the system sleep the displays as usual. No-op off macOS.
class DisplaySleepBlocker
{
public:
    DisplaySleepBlocker() = default;
    ~DisplaySleepBlocker() { setActive(false); }
    DisplaySleepBlocker(const DisplaySleepBlocker &) = delete;
    DisplaySleepBlocker &operator=(const DisplaySleepBlocker &) = delete;

    // Returns false if the system refused (the show goes on; the displays may sleep).
    bool setActive(bool active);
    bool isActive() const { return m_id != 0; }

private:
    quint32 m_id = 0;   // the assertion's id; 0 when none is held
};

// Tells when the displays go to sleep and wake (idle sleep, `pmset displaysleepnow`, lid
// close). AVFoundation delivers no video frames while every display is asleep (#61), so the
// video engine needs to know a stall then isn't a failure. On macOS this follows
// NSWorkspaceScreensDidSleep/WakeNotification; elsewhere the displays are never asleep.
class DisplaySleepWatcher : public QObject
{
    Q_OBJECT

public:
    explicit DisplaySleepWatcher(QObject *parent = nullptr);
    ~DisplaySleepWatcher() override;

    bool displaysAsleep() const { return m_asleep; }

signals:
    void displaysAsleepChanged(bool asleep);

private:
    void setAsleep(bool asleep);

    bool m_asleep = false;
    QList<void *> m_observers;   // NSWorkspace notification observers, retained
};

// Puts a borderless output window above the menu bar, Dock, and notification banners on
// its display. Qt's WindowStaysOnTopHint only reaches the floating level, which the menu
// bar (level 24) still covers. It does nothing off macOS or on a non-cocoa platform, such as
// the tests' offscreen one.
void raiseAboveMenuBar(QWindow *window);
