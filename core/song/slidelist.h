#pragma once

#include "song.h"

#include <QList>
#include <QString>
#include <QUuid>

#include <optional>
#include <utility>

namespace visualis {

// One slide as the operator steps through it: the text plus where it sits in the song.
struct SongSlide {
    QString text;           // empty for a blank slide (Intro, Interlude)
    QUuid groupId;
    QString groupLabel;
    QString groupColor;     // "#rrggbb" or empty
    int step = 0;           // index into the arrangement's sequence: tells repeats of a group apart
    int indexInGroup = 0;   // 0-based
    int groupSlideCount = 1;
    QHash<QString, QString> regionText;   // its group's (Group::regionText)
    QString image;                        // a presentation slide's (Group::slideImages)

    bool isBlank() const { return text.trimmed().isEmpty(); }
    bool operator==(const SongSlide &) const = default;
};

// The song editor and Show mode's grid name a song's slide for QML as "groupId/index".
QString slideKey(const QUuid &group, int indexInGroup);
// The group and index a key from slideKey() names, or nothing for text that isn't a key.
std::optional<std::pair<QUuid, int>> parseSlideKey(QStringView key);
// The same, or nothing if `song` has no such slide.
std::optional<std::pair<QUuid, int>> slideIn(const Song &song, QStringView key);

// One slide of a stored song: the song, and the slide's group and index in that group, as
// slideKey() names them. A slide's hot key (#532) names its slide this way.
struct SongSlideRef
{
    QUuid song;
    QUuid group;
    int index = 0;
    friend bool operator==(const SongSlideRef &, const SongSlideRef &) = default;
};

// The slides to step through for a song, in order (Song::playOrder picks the arrangement).
//  - A repeated group appears again at each step that uses it.
//  - A group with no slides gives one blank slide, so there's still something to land on.
//  - A step whose group no longer exists is skipped.
//  - An arrangement with no steps gives no slides; the caller should tell the operator.
//  - A song over songlimits (songlimits.h), or that would expand to more than
//    kPlayedSlides, gives no slides and says why in `error`; nothing large is allocated.
QList<SongSlide> songSlides(const Song &song, const QUuid &arrangement = {}, QString *error = nullptr);

// The slides for a song played in an order given by label, such as a service's Planning
// Center sequence (ServiceItem::customSequence). Labels are matched to groups with
// matchSequence (labels.h). A label for a section that has no lyrics (Intro, Turnaround,
// Interlude, Ending...) and no group of its own gives one blank slide, labelled as given,
// with a null group id (P3 finding 9). Other unmatched labels are skipped; the import
// lists them for the operator (#55).
QList<SongSlide> songSlides(const Song &song, const QStringList &sequence, QString *error = nullptr);

// Whether a label names a section that has no lyrics: Intro, Interlude, Ending, Blank...
bool isLyricless(const QString &label);

} // namespace visualis
