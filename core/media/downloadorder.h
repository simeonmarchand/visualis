#pragma once

#include "media/mediaresolve.h"
#include "presentation/presentation.h"
#include "service/service.h"
#include "song/song.h"

#include <QDate>
#include <QList>
#include <QStringList>
#include <QUuid>

#include <functional>
#include <optional>

namespace visualis {

// Which of the library's files to download first when they aren't on this Mac (#620).

// How many days ahead a service's media is downloaded before the rest of the library's.
inline constexpr int kComingDays = 14;
// Whether a service on `date` is from today to kComingDays ahead.
bool isComing(const QDate &date, const QDate &today);

// What a service names, for ordering downloads. It can name media the service never shows, such as the
// background of a group that isn't in the arrangement, because that only changes the order.
struct ServiceMedia {
    QDate date;
    QList<QUuid> assets;
    QList<QUuid> presentations;
};
ServiceMedia serviceMedia(const Service &service, const std::function<std::optional<Song>(const QUuid &)> &loadSong);

// The library's media as plain values, so a worker can order it.
struct LibraryMedia {
    MediaSnapshot snapshot;
    QList<Presentation> presentations;
    QList<QUuid> templateBackgrounds;
    QList<ServiceMedia> services;
};

// Every file of the library's media, relative to its media folder, each one once. The thumbnails come first,
// then the templates' backgrounds, because any song can show those. The coming services follow, soonest
// first, then the rest, newest first. Leaves out a row whose file isn't its hash's. Doesn't read the disk.
QStringList downloadOrder(const LibraryMedia &media, const QDate &today);

} // namespace visualis
