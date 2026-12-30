#include "media/downloadorder.h"

#include "media/mediafiles.h"
#include "template/template.h"

#include <QDateTime>
#include <QSet>

#include <algorithm>

namespace visualis {

bool isComing(const QDate &date, const QDate &today)
{
    return date.isValid() && date >= today && date <= today.addDays(kComingDays);
}

ServiceMedia serviceMedia(const Service &service, const std::function<std::optional<Song>(const QUuid &)> &loadSong)
{
    ServiceMedia out{service.date, {}, {}};
    const auto take = [&out](const QUuid &asset) {
        if (!asset.isNull())
            out.assets << asset;
    };
    take(service.defaultBackground.mediaAsset());
    for (const ServiceItem &item : service.items) {
        take(overrideBackground(item.overrides).mediaAsset());
        if (item.kind == ServiceItem::Kind::Media) {
            take(item.ref);
        } else if (item.kind == ServiceItem::Kind::Presentation) {
            out.presentations << item.ref;
        } else if (item.kind == ServiceItem::Kind::Song) {
            const std::optional<Song> song = loadSong(item.ref);
            if (!song)
                continue;
            take(song->defaultBackground.mediaAsset());
            for (const Group &group : song->groups) {
                take(group.defaultBackground.mediaAsset());
                for (const QJsonObject &slide : group.slideOverrides)
                    take(overrideBackground(slide).mediaAsset());
            }
        }
    }
    return out;
}

QStringList downloadOrder(const LibraryMedia &media, const QDate &today)
{
    QStringList order;
    QSet<QString> listed;
    const auto add = [&](const QString &file) {
        if (!file.isEmpty() && !listed.contains(file)) {
            listed.insert(file);
            order << file;
        }
    };

    struct Entry {
        QDateTime created;
        QStringList files;
    };
    QList<Entry> rest;
    QHash<QUuid, QString> assetFiles;
    QList<MediaAsset> assets;
    for (const MediaAsset &asset : media.snapshot.assets) {
        if (isValidMediaFile(asset.file, asset.contentHash))
            assets << asset;
    }
    std::ranges::sort(assets, [](const MediaAsset &a, const MediaAsset &b) { return a.created > b.created; });
    for (const MediaAsset &asset : std::as_const(assets)) {
        add(thumbnailFile(asset.contentHash));
        assetFiles.insert(asset.id, asset.file);
        rest << Entry{asset.created, {asset.file}};
    }
    QHash<QUuid, QStringList> deckFiles;
    for (const Presentation &deck : media.presentations) {
        QStringList files;
        for (const PresentationSlide &slide : deck.slides) {
            if (isValidMediaFile(slide.file, slide.contentHash))
                files << slide.file;
        }
        deckFiles.insert(deck.id, files);
        rest << Entry{deck.created, files};
    }

    for (const QUuid &asset : media.templateBackgrounds)
        add(assetFiles.value(asset));
    QList<ServiceMedia> coming;
    std::ranges::copy_if(media.services, std::back_inserter(coming),
                         [&today](const ServiceMedia &s) { return isComing(s.date, today); });
    std::ranges::stable_sort(coming, {}, &ServiceMedia::date);
    for (const ServiceMedia &service : std::as_const(coming)) {
        for (const QUuid &asset : service.assets)
            add(assetFiles.value(asset));
        for (const QUuid &deck : service.presentations) {
            for (const QString &file : deckFiles.value(deck))
                add(file);
        }
    }
    std::ranges::stable_sort(rest, std::ranges::greater{}, &Entry::created);
    for (const Entry &entry : std::as_const(rest)) {
        for (const QString &file : entry.files)
            add(file);
    }
    return order;
}

} // namespace visualis
