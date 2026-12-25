#pragma once

#include "live/itemtiming.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/prop.h"
#include "live/stagemessage.h"
#include "live/stagetimer.h"
#include "service/service.h"
#include "song/song.h"
#include "template/template.h"

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <optional>

namespace visualis {

// What's live, saved on every change so a restart after a crash comes back to the same
// slide (plan 5.9 "live state journal", #25). The whole song is kept, not just its id, so
// recovery doesn't depend on the library opening.
struct LiveSnapshot
{
    std::optional<Song> song;   // none when no song is live
    QUuid arrangement;
    int slideIndex = -1;
    bool textCleared = false;
    BackgroundLayer background;
    // The journal held a background as a file URL, from before the background layer (#98).
    // It can't be restored; the caller logs it.
    bool skippedBackgroundUrl = false;
    QUuid service;              // the live service, if one is being run (#51)
    QUuid item;                 // the service item the song is, if it came from one
    // The service that item came from (#156), when another has been opened since. Older
    // journals don't have it: it's `service` then.
    QUuid liveService;
    // True when the live item is a service item in no service, which is a looked-up passage
    // (#416). Without this flag, a null liveService would read as `service`. Older journals
    // lack the flag, so it reads as false.
    bool fromNoService = false;
    // What recovery renders the song with again (#93): the service item, overrides and all,
    // and the templates it rendered with (LiveItem::templatesUsed), except built-ins. Older
    // journals have no item and kept at most the item's template and a reading's reference template.
    std::optional<ServiceItem> serviceItem;
    QList<Template> templates;
    QString ccliLicense;        // what its credit line showed (#362); older journals: none
    // The text layer held on screen under a slide that carries none (a media or lower-third item, #128).
    // Older journals don't have it.
    std::optional<Content> heldContent;
    // The lower-third layer held on screen across another slide (#385), and whether the lower-third
    // layer was cleared. Older journals don't have them.
    std::optional<Content> heldLowerThird;
    bool lowerThirdCleared = false;
    // Black or the logo over the outputs (#360). Older journals don't have it: none.
    LiveState::Cover cover = LiveState::Cover::None;
    // The stage message (#373). Older journals don't have it.
    LiveStageMessage stageMessage;
    // The props that were up (#376), the bottom one first. Older journals don't have them.
    PropList props;
    // The stage timer (#372). Older journals don't have it.
    LiveStageTimer stageTimer;
    // The live service item's time (#562). It means nothing when nothing is live, so isEmpty()
    // ignores it. Older journals don't have it.
    LiveItemTiming itemTiming;
    // Parts of the journal that couldn't be read and were skipped or fell back to defaults;
    // the caller logs them.
    QStringList warnings;
    QDateTime savedAt;          // UTC

    bool isEmpty() const
    {
        return !song && !serviceItem && background.background.isNull() && !heldLowerThird && stageMessage.isNull()
               && stageTimer.isNull() && props.isEmpty();
    }
};

QByteArray snapshotToJson(const LiveSnapshot &snapshot);

struct SnapshotResult
{
    std::optional<LiveSnapshot> snapshot;
    QString error;   // why it couldn't be read; the caller starts fresh
};
SnapshotResult snapshotFromJson(const QByteArray &json);

// Writes atomically (a temporary file renamed into place), so a crash mid-write leaves the
// previous journal, never half of one.
bool writeJournal(const QString &path, const LiveSnapshot &snapshot, QString *error = nullptr);
SnapshotResult readJournal(const QString &path);

} // namespace visualis
