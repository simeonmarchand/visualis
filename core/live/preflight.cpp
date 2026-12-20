#include "live/preflight.h"

#include <QSet>

namespace visualis {

namespace {

// Problems are only what a finished check found.
bool broken(const MediaChecks &checks, const QUuid &asset)
{
    const auto c = checks.constFind(asset);
    return c != checks.constEnd() && !c->ok() && c->status != MediaStatus::Stopped;
}

} // namespace

QList<MediaUse> mediaUses(const LiveItem &item)
{
    using Source = SlideBackground::Source;
    QList<MediaUse> out;
    QSet<QUuid> seen;
    for (const LiveSlide &s : item.slides) {
        const QUuid asset = s.background ? s.background->background.mediaAsset() : QUuid();   // a color has no file
        if (asset.isNull() || seen.contains(asset))
            continue;
        seen.insert(asset);
        switch (s.background->source) {
        case Source::Item:
            out << MediaUse{asset, MediaUse::Owner::Item, {}};
            break;
        case Source::Slide:
            out << MediaUse{asset, MediaUse::Owner::Slide, s.slide.groupLabel};
            break;
        case Source::Group:
            out << MediaUse{asset, MediaUse::Owner::Group, s.slide.groupLabel};
            break;
        case Source::Song:
            out << MediaUse{asset, MediaUse::Owner::Song, {}};
            break;
        case Source::Template:
            out << MediaUse{asset, MediaUse::Owner::Template, {}, item.templateOf(s).name};
            break;
        case Source::Service:   // backgroundOrDefault's, never on an item's slides
            break;
        }
    }
    return out;
}

QList<QUuid> preflightAssets(const QList<LiveItem> &items, const BackgroundRef &serviceDefault)
{
    QList<QUuid> out;
    QSet<QUuid> seen;
    const auto take = [&](const QUuid &id) {
        if (!id.isNull() && !seen.contains(id)) {
            seen.insert(id);
            out << id;
        }
    };
    take(serviceDefault.mediaAsset());
    for (const LiveItem &item : items) {
        for (const MediaUse &use : mediaUses(item))
            take(use.asset);
    }
    return out;
}

ItemPreflight itemPreflight(const LiveItem &item, const MediaChecks &checks)
{
    ItemPreflight out;
    if (item.notInLibrary)
        out.missing = QStringLiteral("Shows nothing: its song or presentation isn't in the library. "
                                     "Add it again, or remove this item.");
    for (const MediaUse &use : mediaUses(item)) {
        if (!broken(checks, use.asset))
            continue;
        const QString &why = checks[use.asset].message;
        switch (use.owner) {
        case MediaUse::Owner::Item:
            out.problems << why;
            out.canRelink = true;
            out.brokenAsset = use.asset;
            out.brokenTarget = item.source && item.source->kind == ServiceItem::Kind::Media
                                   ? ItemPreflight::OwnMedia::Media
                                   : ItemPreflight::OwnMedia::Background;
            break;
        case MediaUse::Owner::Slide:
            out.problems << QStringLiteral("A slide's background in \"%1\": %2 Change it in the song editor.")
                                .arg(use.group, why);
            break;
        case MediaUse::Owner::Group:
            out.problems << QStringLiteral("The song's background for \"%1\": %2 Change it in the song editor.")
                                .arg(use.group, why);
            break;
        case MediaUse::Owner::Song:
            out.problems << QStringLiteral("The song's background: %1 Change it in the song editor.").arg(why);
            break;
        case MediaUse::Owner::Template:
            out.problems << QStringLiteral("The background of the template \"%1\": %2 Change it in Theme mode.")
                                .arg(use.templateName, why);
            break;
        }
    }
    return out;
}

QString mediaTrouble(const MediaChecks &checks, const QUuid &asset)
{
    if (!broken(checks, asset))
        return {};
    switch (checks[asset].status) {
    case MediaStatus::HashMismatch:
    case MediaStatus::Undecodable:
        return QStringLiteral("Damaged");
    case MediaStatus::UnknownId:
    case MediaStatus::InvalidPath:
    case MediaStatus::Missing:
        return QStringLiteral("Missing");
    case MediaStatus::Ok:
    case MediaStatus::Stopped:
        break;
    }
    return {};
}

QString defaultBackgroundProblem(const BackgroundRef &serviceDefault, const MediaChecks &checks)
{
    const QUuid asset = serviceDefault.mediaAsset();   // null for none or a color, which has no file
    if (asset.isNull() || !broken(checks, asset))
        return {};
    return QStringLiteral("The service's default background: %1").arg(checks[asset].message);
}

QString preflightSummary(const QList<LiveItem> &items, const BackgroundRef &serviceDefault, const MediaChecks &checks)
{
    int missing = 0, media = 0, templates = 0;
    for (const LiveItem &item : items) {
        const ItemPreflight p = itemPreflight(item, checks);
        if (!p.missing.isEmpty())
            ++missing;
        if (!p.problems.isEmpty())
            ++media;
        if (item.templateFellBack)
            ++templates;
    }
    QStringList lines;
    if (missing == 1)
        lines << QStringLiteral("1 item shows nothing: its song or presentation isn't in the library.");
    else if (missing > 1)
        lines << QStringLiteral("%1 items show nothing: their songs or presentations aren't in the library.").arg(missing);
    if (media == 1)
        lines << QStringLiteral("1 item has missing or damaged media.");
    else if (media > 1)
        lines << QStringLiteral("%1 items have missing or damaged media.").arg(media);
    if (templates == 1)
        lines << QStringLiteral("1 item's template is missing.");
    else if (templates > 1)
        lines << QStringLiteral("%1 items' templates are missing.").arg(templates);
    if (const QString d = defaultBackgroundProblem(serviceDefault, checks); !d.isEmpty())
        lines << d;
    return lines.join(' ');
}

} // namespace visualis
