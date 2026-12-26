#include "live/livejournal.h"

#include "service/servicejson.h"
#include "song/songjson.h"
#include "song/songlimits.h"
#include "template/templatejson.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <cmath>

namespace visualis {

namespace {
constexpr int kVersion = 1;

QJsonObject contentToJson(const Content &content)
{
    QJsonObject regions;
    for (auto it = content.regions.cbegin(); it != content.regions.cend(); ++it) {
        QJsonObject region{
            {"text", it.value().text},
            {"style", regionStyleToJson(it.value().style)},
        };
        if (it.value().styled)
            region["styled"] = true;
        if (it.value().order != 0)
            region["order"] = it.value().order;
        regions[it.key()] = region;
    }
    QJsonObject o{
        {"transition", transitionToJson(content.transition)},
        {"regions", regions},
    };
    if (!content.shape.isNull())
        o["shape"] = content.shape.name();
    if (!content.image.isEmpty())
        o["image"] = content.image;
    if (content.route != LowerThirdRoute::Both)
        o["route"] = lowerThirdRouteName(content.route);
    if (const std::optional<LayerSong> &song = content.song) {
        o["song"] = QJsonObject{{"id", song->id.toString(QUuid::WithoutBraces)},
                                {"service", song->service.toString(QUuid::WithoutBraces)},
                                {"title", song->title},
                                {"authors", song->authors},
                                {"ccliNumber", song->ccliNumber}};
    }
    return o;
}

std::optional<Content> contentFromJson(const QJsonValue &value, QStringList *warnings)
{
    auto warn = [&](const QString &msg) {
        if (warnings)
            *warnings << msg;
    };
    if (!value.isObject()) {
        warn(QStringLiteral("held content isn't an object; held lyrics not restored"));
        return std::nullopt;
    }
    const QJsonObject o = value.toObject();
    const QJsonValue regionsVal = o.value("regions");
    if (!regionsVal.isObject()) {
        warn(QStringLiteral("held content has no regions; held lyrics not restored"));
        return std::nullopt;
    }
    const QJsonObject regions = regionsVal.toObject();
    if (regions.isEmpty()) {
        warn(QStringLiteral("held content has no regions; held lyrics not restored"));
        return std::nullopt;
    }

    Content content;
    auto takeRegion = [&](const QString &id, const QJsonValue &rv) {
        if (id.isEmpty() || id.size() > templatelimits::kTextLength) {
            warn(QStringLiteral("held content region id isn't valid; region skipped"));
            return;
        }
        if (!rv.isObject()) {
            warn(QStringLiteral("held content region \"%1\" isn't an object; region skipped").arg(id));
            return;
        }
        const QJsonObject ro = rv.toObject();
        const QJsonValue textVal = ro.value("text");
        if (!textVal.isString()) {
            warn(QStringLiteral("held content region \"%1\" has no text; region skipped").arg(id));
            return;
        }
        const QString text = textVal.toString();
        if (text.size() > songlimits::kCharactersPerSlide) {
            warn(QStringLiteral("held content region \"%1\" text is too long (%2; the limit is %3); region skipped")
                     .arg(id).arg(text.size()).arg(songlimits::kCharactersPerSlide));
            return;
        }
        RegionStyle style;
        if (ro.contains("style")) {
            if (ro.value("style").isObject()) {
                style = applyRegionStyle(RegionStyle{}, ro.value("style").toObject(),
                                         QStringLiteral("heldContent.regions.%1.style").arg(id), warnings);
            } else {
                warn(QStringLiteral("held content region \"%1\" style isn't an object; using defaults").arg(id));
            }
        }
        // Where it stacks (#397). A bad value draws it first, under the rest, and says so.
        int order = 0;
        if (const QJsonValue orderVal = ro.value("order"); !orderVal.isUndefined()) {
            const double d = orderVal.toDouble(-1);
            if (orderVal.isDouble() && d == std::floor(d) && d >= 0 && d < templatelimits::kRegions)
                order = int(d);
            else
                warn(QStringLiteral("held content region \"%1\" order isn't 0 to %2; drawing it first")
                         .arg(id).arg(templatelimits::kRegions - 1));
        }
        content.regions.insert(id, {text, style, ro.value("styled").toBool(), order});
    };

    // Take "main" first so extra keys sorting before 'm' cannot crowd out the lyrics.
    if (const auto mainIt = regions.constFind(QStringLiteral("main")); mainIt != regions.cend())
        takeRegion(mainIt.key(), mainIt.value());
    if (!content.regions.contains(QStringLiteral("main"))) {
        warn(QStringLiteral("held content has no usable \"main\" region; held lyrics not restored"));
        return std::nullopt;
    }
    bool capped = false;
    for (auto it = regions.cbegin(); it != regions.cend(); ++it) {
        if (it.key() == QStringLiteral("main"))
            continue;
        if (content.regions.size() >= templatelimits::kRegions) {
            capped = true;
            break;
        }
        takeRegion(it.key(), it.value());
    }
    if (capped) {
        warn(QStringLiteral("held content has more than %1 regions; only %1 are kept")
                 .arg(templatelimits::kRegions));
    }
    if (o.contains("shape")) {
        if (const auto shape = templateShapeFromName(o.value("shape").toString()))
            content.shape = *shape;
        else
            warn(QStringLiteral("held content shape isn't valid; the text fills the output"));
    }
    if (o.contains("image")) {
        // A presentation slide's image (#345), stored as the absolute path liveItem made.
        const QString image = o.value("image").toString();
        if (image.size() <= songlimits::kImagePath && QDir::isAbsolutePath(image))
            content.image = image;
        else
            warn(QStringLiteral("held content image isn't a file path; held slide image not restored"));
    }
    if (o.contains("transition")) {
        if (o.value("transition").isObject()) {
            content.transition = applyTransition(content.transition, o.value("transition").toObject(),
                                                 QStringLiteral("heldContent.transition"), warnings);
        } else {
            warn(QStringLiteral("held content transition isn't an object; using a cut"));
        }
    }
    if (const QJsonValue route = o.value("route"); !route.isUndefined()) {
        if (const auto parsed = lowerThirdRouteFromName(route.toString()))
            content.route = *parsed;
        else
            warn(QStringLiteral("held content route isn't valid; showing on both outputs"));
    }
    if (o.contains("song")) {
        const QJsonObject song = o.value("song").toObject();
        if (const QUuid id = QUuid::fromString(song.value("id").toString()); !id.isNull())
            content.song = LayerSong{id, QUuid::fromString(song.value("service").toString()), song.value("title").toString(),
                                     song.value("authors").toString(), song.value("ccliNumber").toString()};
        else
            warn(QStringLiteral("held content's song isn't valid; it won't count in the usage report"));
    }
    return content;
}
// Reads a template the journal stores as `value`, named `label` in warnings. Returns none and
// adds a warning if it can't read it.
std::optional<Template> templateFromJournal(const QJsonValue &value, const QString &label, QStringList *warnings)
{
    if (!value.isObject()) {
        *warnings << QStringLiteral("%1 isn't an object; skipped").arg(label);
        return std::nullopt;
    }
    const TemplateJsonResult tmpl = templateFromJson(QJsonDocument(value.toObject()).toJson());
    if (!tmpl.tmpl) {
        *warnings << QStringLiteral("%1 couldn't be read (%2); skipped").arg(label, tmpl.error);
        return std::nullopt;
    }
    for (const QString &w : tmpl.warnings)
        *warnings << QStringLiteral("%1: %2").arg(label, w);
    return tmpl.tmpl;
}

// The templates the live item rendered with. This skips a template it can't read and adds a
// warning. Whatever used that template falls back as it would for a missing template. Older
// journals kept the item's template under "template" and a reading's reference template under
// "referenceTemplate".
QList<Template> templatesFromJournal(const QJsonObject &o, QStringList *warnings)
{
    QList<Template> out;
    for (const QString key : {QStringLiteral("template"), QStringLiteral("referenceTemplate")}) {
        if (!o.contains(key))
            continue;
        if (std::optional<Template> t = templateFromJournal(o.value(key), key, warnings))
            out << *t;
    }
    const QString key = QStringLiteral("templates");
    if (!o.contains(key))
        return out;
    if (!o.value(key).isArray()) {
        *warnings << QStringLiteral("%1 isn't a list; skipped").arg(key);
        return out;
    }
    const QJsonArray list = o.value(key).toArray();
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (std::optional<Template> t = templateFromJournal(list[i], QStringLiteral("%1[%2]").arg(key).arg(i), warnings))
            out << *t;
    }
    return out;
}

} // namespace

QByteArray snapshotToJson(const LiveSnapshot &s)
{
    QJsonObject o{
        {"format", "visualis-live"},
        {"version", kVersion},
        {"slideIndex", s.slideIndex},
        {"textCleared", s.textCleared},
        {"backgroundCleared", s.background.cleared},
        {"backgroundPaused", s.background.paused},
        {"backgroundTransition", transitionToJson(s.background.transition)},
        {"savedAt", s.savedAt.toUTC().toString(Qt::ISODateWithMs)},
    };
    if (s.background.muted)
        o["backgroundMuted"] = *s.background.muted;
    if (!s.background.playlist.isNull())
        o["backgroundPlaylist"] = s.background.playlist.toString(QUuid::WithoutBraces);
    if (s.song) {
        o["song"] = QJsonDocument::fromJson(songToJson(*s.song)).object();
        o["arrangement"] = s.arrangement.toString(QUuid::WithoutBraces);
    }
    if (!s.background.background.isNull())   // an asset id, or a color (#399)
        o["backgroundAsset"] = s.background.background.toString();
    if (!s.service.isNull())
        o["service"] = s.service.toString(QUuid::WithoutBraces);
    if (!s.item.isNull())
        o["item"] = s.item.toString(QUuid::WithoutBraces);
    if (!s.liveService.isNull())
        o["liveService"] = s.liveService.toString(QUuid::WithoutBraces);
    if (s.fromNoService)
        o["fromNoService"] = true;
    if (s.serviceItem)
        o["serviceItem"] = serviceItemToJson(*s.serviceItem);
    if (!s.templates.isEmpty()) {
        QJsonArray templates;
        for (const Template &t : s.templates)
            templates << QJsonDocument::fromJson(templateToJson(t)).object();
        o["templates"] = templates;
    }
    if (!s.ccliLicense.isEmpty())
        o["ccliLicense"] = s.ccliLicense;
    if (s.heldContent && !s.heldContent->regions.isEmpty())
        o["heldContent"] = contentToJson(*s.heldContent);
    if (s.heldLowerThird && !s.heldLowerThird->regions.isEmpty())
        o["heldLowerThird"] = contentToJson(*s.heldLowerThird);
    if (s.lowerThirdCleared)
        o["lowerThirdCleared"] = true;
    if (s.cover == LiveState::Cover::Black)
        o["cover"] = "black";
    else if (s.cover == LiveState::Cover::Logo)
        o["cover"] = "logo";
    if (!s.stageMessage.isNull()) {
        QJsonObject message = stageMessageToJson(s.stageMessage.message);
        if (s.stageMessage.clearsAt.isValid())
            message["clearsAt"] = s.stageMessage.clearsAt.toUTC().toString(Qt::ISODateWithMs);
        o["stageMessage"] = message;
    }
    if (!s.props.isEmpty()) {
        QJsonArray props;
        for (const Prop &prop : s.props)
            props.append(propToJson(prop));
        o["props"] = props;
    }
    if (!s.stageTimer.isNull()) {
        QJsonObject timer = stageTimerToJson(s.stageTimer.timer);
        timer["mark"] = s.stageTimer.mark.toUTC().toString(Qt::ISODateWithMs);
        if (s.stageTimer.pausedMs)
            timer["pausedMs"] = *s.stageTimer.pausedMs;
        o["stageTimer"] = timer;
    }
    if (!s.itemTiming.isNull()) {
        o["itemTiming"] = QJsonObject{{"item", s.itemTiming.item.toString(QUuid::WithoutBraces)},
                                      {"startedAt", s.itemTiming.startedAt.toUTC().toString(Qt::ISODateWithMs)},
                                      {"plannedSeconds", s.itemTiming.plannedSeconds}};
    }
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

SnapshotResult snapshotFromJson(const QByteArray &json)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject())
        return {{}, QStringLiteral("not JSON: %1").arg(parseError.errorString())};
    const QJsonObject o = doc.object();
    if (o.value("format").toString() != "visualis-live")
        return {{}, QStringLiteral("not a live state journal")};
    if (o.value("version").toInt() > kVersion)
        return {{}, QStringLiteral("written by a newer Visualis")};

    LiveSnapshot s;
    if (o.contains("song")) {
        const SongJsonResult song = songFromJson(QJsonDocument(o.value("song").toObject()).toJson());
        if (!song.song)
            return {{}, QStringLiteral("the live song can't be read: %1").arg(song.error)};
        s.song = song.song;
        s.arrangement = QUuid::fromString(o.value("arrangement").toString());
    }
    s.slideIndex = o.value("slideIndex").toInt(-1);
    s.textCleared = o.value("textCleared").toBool();
    s.background.background = backgroundFromString(o.value("backgroundAsset").toString());
    s.background.cleared = o.value("backgroundCleared").toBool();
    s.background.paused = o.value("backgroundPaused").toBool();   // older journals: playing
    if (o.contains("backgroundMuted"))   // else as its end action says (#506)
        s.background.muted = o.value("backgroundMuted").toBool();
    s.background.playlist = QUuid::fromString(o.value("backgroundPlaylist").toString());   // older journals: none
    if (o.contains("backgroundTransition"))
        s.background.transition = applyTransition(s.background.transition, o.value("backgroundTransition").toObject(),
                                                  QStringLiteral("backgroundTransition"), nullptr);
    s.skippedBackgroundUrl = s.background.background.isNull() && !o.value("background").toString().isEmpty();
    s.service = QUuid::fromString(o.value("service").toString());
    s.item = QUuid::fromString(o.value("item").toString());
    s.liveService = QUuid::fromString(o.value("liveService").toString());
    s.fromNoService = o.value("fromNoService").toBool();
    if (o.contains("serviceItem"))
        s.serviceItem = serviceItemFromJson(o.value("serviceItem").toObject(), &s.warnings);
    // A template that can't be read leaves the item on the built-in, as a missing one does.
    s.templates = templatesFromJournal(o, &s.warnings);
    s.ccliLicense = o.value("ccliLicense").toString();
    if (o.contains("heldContent"))
        s.heldContent = contentFromJson(o.value("heldContent"), &s.warnings);
    if (o.contains("heldLowerThird"))
        s.heldLowerThird = contentFromJson(o.value("heldLowerThird"), &s.warnings);
    if (s.heldLowerThird && !s.heldLowerThird->shape.isNull()) {
        s.warnings << QStringLiteral("the held lower third has a shape, but it always has the output's shape; ignored");
        s.heldLowerThird->shape = {};
    }
    s.lowerThirdCleared = o.value("lowerThirdCleared").toBool();
    if (o.contains("cover")) {
        const QString cover = o.value("cover").toString();
        if (cover == QLatin1String("logo")) {
            s.cover = LiveState::Cover::Logo;
        } else {
            s.cover = LiveState::Cover::Black;   // what it hid stays hidden
            if (cover != QLatin1String("black"))
                s.warnings << QStringLiteral("cover \"%1\" isn't known; restored as black").arg(cover);
        }
    }
    if (o.contains("stageMessage")) {
        const QJsonValue stored = o.value("stageMessage");
        QString problem;
        if (const std::optional<StageMessage> m = stageMessageFromJson(stored, &problem))
            s.stageMessage = {{m->id, m->text, m->clearAfter, {}}, QDateTime::fromString(stored["clearsAt"].toString(), Qt::ISODateWithMs)};
        if (!problem.isEmpty())
            s.warnings << QStringLiteral("the stage message: %1").arg(problem);
    }
    if (const QJsonValue stored = o.value("props"); stored.isArray()) {
        const SavedList<Prop> props =
            savedListFromJson(savedProps(), QString::fromUtf8(QJsonDocument(stored.toArray()).toJson(QJsonDocument::Compact)));
        s.props = props.items;
        for (Prop &prop : s.props)
            prop.extra = {};
        s.warnings << props.warnings;
    } else if (!stored.isUndefined()) {
        s.warnings << QStringLiteral("the props: they can't be read");
    }
    if (o.contains("stageTimer")) {
        const QJsonValue stored = o.value("stageTimer");
        QString problem;
        const std::optional<StageTimer> timer = stageTimerFromJson(stored, &problem);
        const QDateTime mark = QDateTime::fromString(stored["mark"].toString(), Qt::ISODateWithMs);
        const QJsonValue paused = stored["pausedMs"];
        if (problem.isEmpty() && (!mark.isValid() || !(paused.isUndefined() || paused.isDouble())))
            problem = QStringLiteral("the time it had reached can't be read");
        if (problem.isEmpty()) {
            s.stageTimer = {*timer, mark, paused.isDouble() ? std::optional(paused.toInteger()) : std::nullopt};
            s.stageTimer.timer.extra = {};
        } else {
            s.warnings << QStringLiteral("the stage timer: %1").arg(problem);
        }
    }
    if (o.contains("itemTiming")) {
        const QJsonValue stored = o.value("itemTiming");
        const LiveItemTiming timing{QUuid::fromString(stored["item"].toString()),
                                    QDateTime::fromString(stored["startedAt"].toString(), Qt::ISODateWithMs),
                                    validPlannedSeconds(stored["plannedSeconds"].toInt()).value_or(0)};
        if (!timing.item.isNull() && timing.startedAt.isValid())
            s.itemTiming = timing;
        else
            s.warnings << QStringLiteral("the service item's time can't be read");
    }
    s.savedAt = QDateTime::fromString(o.value("savedAt").toString(), Qt::ISODateWithMs);
    return {s, {}};
}

bool writeJournal(const QString &path, const LiveSnapshot &snapshot, QString *error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(snapshotToJson(snapshot)) < 0 || !file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

SnapshotResult readJournal(const QString &path)
{
    QFile file(path);
    if (!file.exists())
        return {{}, {}};
    if (!file.open(QIODevice::ReadOnly))
        return {{}, file.errorString()};
    // A journal is a few KB; anything far bigger isn't one.
    if (file.size() > 4 * 1024 * 1024)
        return {{}, QStringLiteral("too large to be a live state journal")};
    return snapshotFromJson(file.readAll());
}

} // namespace visualis
