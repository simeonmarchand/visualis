#pragma once

#include "live/liveitem.h"
#include "media/mediaresolve.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

namespace visualis {

// The missing-media preflight (#100, GLOSSARY.md "Preflight"): what a service will show,
// checked before the service so a missing or damaged file is a warning in the service list,
// not a surprise on Sunday. These read what's already been verified; verifying (verifyMedia)
// runs on a worker in the app.

// Each asset's verification, by asset id. An asset that isn't in it hasn't been checked yet.
using MediaChecks = QHash<QUuid, MediaCheck>;

// An asset an item's slides carry, and who set it there, so the operator knows where to fix it.
struct MediaUse {
    enum class Owner {
        Item,    // a media item's asset, or the item's background in this service
        Slide,   // a slide's own background, on the song; `group` is its group's label
        Group,   // a group's default background, on the song
        Song,    // the song's default background
        Template,   // the background of the template a slide renders with (#535, #531)
    };
    QUuid asset;
    Owner owner = Owner::Item;
    QString group;          // Slide, Group: the group's label
    QString templateName;   // Template: the template's name

    bool operator==(const MediaUse &) const = default;
};

// The distinct assets the item's slides carry, in slide order.
QList<MediaUse> mediaUses(const LiveItem &item);

// Every distinct asset a service with these items and default background would show.
// A color default has no file, so it isn't one.
QList<QUuid> preflightAssets(const QList<LiveItem> &items, const BackgroundRef &serviceDefault);

struct ItemPreflight {
    enum class OwnMedia { None, Media, Background };

    QStringList problems;     // one line per broken asset, for the operator
    // The line telling the operator that the item shows nothing because its song or presentation
    // isn't in the library (#528). Empty for any other item.
    QString missing;
    bool canRelink = false;   // the broken one is the item's own, so the service list can relink it
    QUuid brokenAsset;        // when canRelink: the item's own asset that failed verification
    OwnMedia brokenTarget = OwnMedia::None;   // when canRelink: whether brokenAsset is a media ref or an item background

    bool operator==(const ItemPreflight &) const = default;
};

// What's wrong with the item's media as `checks` found it. An asset not checked yet, or
// whose check was stopped, is no problem yet. It also says whether the item shows nothing
// because its song or presentation isn't in the library, as LiveItem::notInLibrary decides.
ItemPreflight itemPreflight(const LiveItem &item, const MediaChecks &checks);

// The mark a tile shows for `asset` after a finished check (#407). It is "Missing" when the asset
// has no file, and "Damaged" when the file doesn't match what was imported or doesn't decode.
// Otherwise it is "", for an asset that is fine or not checked yet.
QString mediaTrouble(const MediaChecks &checks, const QUuid &asset);

// What's wrong with the service's default background, for the operator; empty when nothing is.
QString defaultBackgroundProblem(const BackgroundRef &serviceDefault, const MediaChecks &checks);

// One line for the whole service. It counts the items that show nothing because their song or
// presentation isn't in the library, and the items with broken media or a missing template. It
// also names the default background's problem. #93 shows an item with a missing template using
// the built-in template. The line is empty when nothing is wrong.
QString preflightSummary(const QList<LiveItem> &items, const BackgroundRef &serviceDefault,
                         const MediaChecks &checks);

} // namespace visualis
