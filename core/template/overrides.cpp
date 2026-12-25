#include "overrides.h"

#include "service/service.h"
#include "templatejson.h"

#include <algorithm>

namespace visualis::overrides {

namespace {

// Every region property's path, from the template JSON's own keys.
QStringList pathsIn(const QJsonObject &o, const QString &prefix = {})
{
    QStringList out;
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QString path = prefix + it.key();
        if (it->isObject())
            out << pathsIn(it->toObject(), path + QLatin1Char('.'));
        else
            out << path;
    }
    return out;
}

// `value` at `keys` inside `o`, keeping everything else there.
QJsonObject withValue(QJsonObject o, QStringList keys, const QJsonValue &value)
{
    const QString key = keys.takeFirst();
    o[key] = keys.isEmpty() ? value : QJsonValue(withValue(o.value(key).toObject(), keys, value));
    return o;
}

// `o` without the value at `keys`, and without objects that leaves empty.
QJsonObject without(QJsonObject o, QStringList keys)
{
    const QString key = keys.takeFirst();
    if (keys.isEmpty()) {
        o.remove(key);
        return o;
    }
    const QJsonValue inner = o.value(key);
    if (!inner.isObject())
        return o;
    const QJsonObject rest = without(inner.toObject(), keys);
    if (rest.isEmpty())
        o.remove(key);
    else
        o[key] = rest;
    return o;
}

// Returns a reference as stored, without checking it. The id is null if the entry has no id, and the name is
// empty if the entry has no name.
NamedRef namedRef(const QJsonValue &stored)
{
    const QJsonObject o = stored.toObject();
    return {QUuid::fromString(o.value("id").toString()), o.value("name").toString()};
}

QJsonObject toJson(const NamedRef &ref)
{
    return {{"id", ref.id.toString(QUuid::WithoutBraces)}, {"name", ref.name}};
}

// Returns `text` cut to `limit`, never between the two halves of a surrogate pair.
QString withinLimit(const QString &text, int limit)
{
    if (text.size() <= limit)
        return text;
    const bool splitsAPair = text.at(limit - 1).isHighSurrogate();
    return text.left(limit - (splitsAPair ? 1 : 0));
}

// Whether `id` can name a region in an override.
bool isRegionId(const QString &id)
{
    return !id.trimmed().isEmpty() && id.size() <= templatelimits::kTextLength;
}

} // namespace

const QStringList &regionProperties()
{
    static const QStringList paths = [] {
        QStringList p = pathsIn(regionStyleToJson(RegionStyle{}));
        std::sort(p.begin(), p.end());
        return p;
    }();
    return paths;
}

const QStringList &placementProperties()
{
    static const QStringList paths = {"frame.x", "frame.y", "frame.w", "frame.h", "rotation", "flipH", "flipV"};
    return paths;
}

QJsonValue propertyValue(const QJsonObject &region, const QString &path)
{
    QJsonValue v = region;
    for (const QString &key : path.split(QLatin1Char('.')))
        v = v.toObject().value(key);
    return v;
}

QStringList overriddenProperties(const QJsonObject &overrides, const QString &regionId)
{
    const QJsonObject region = overrides.value("regions").toObject().value(regionId).toObject();
    QStringList out;
    for (const QString &path : pathsIn(region)) {
        if (regionProperties().contains(path))
            out << path;
    }
    std::sort(out.begin(), out.end());
    return out;
}

int propertyCount(const QJsonObject &overrides)
{
    int n = 0;
    const QJsonObject regions = overrides.value("regions").toObject();
    for (auto it = regions.begin(); it != regions.end(); ++it)
        n += overriddenProperties(overrides, it.key()).size();
    return n + (overridesTransition(overrides) ? 1 : 0) + (overrideTemplateId(overrides).isNull() ? 0 : 1);
}

QString setProperty(QJsonObject &overrides, const QString &regionId, const QString &path, const QJsonValue &value)
{
    if (!isRegionId(regionId))
        return QStringLiteral("\"%1\" isn't a region id").arg(regionId.left(40));
    if (!regionProperties().contains(path))
        return QStringLiteral("\"%1\" isn't a template property").arg(path.left(40));
    const QStringList keys = path.split(QLatin1Char('.'));
    QStringList warnings;
    applyRegionProperties(RegionStyle{}, withValue({}, keys, value), QStringLiteral("override of \"%1\"").arg(regionId),
                          &warnings);
    if (!warnings.isEmpty())
        return warnings.first();
    overrides = withValue(overrides, QStringList{QStringLiteral("regions"), regionId} + keys, value);
    return {};
}

QString setProperties(QJsonObject &overrides, const QString &regionId, const QList<std::pair<QString, QJsonValue>> &values)
{
    QJsonObject next = overrides;
    for (const auto &[path, value] : values) {
        if (const QString why = setProperty(next, regionId, path, value); !why.isEmpty())
            return why;
    }
    overrides = next;
    return {};
}

static void removeTextScaling(QJsonObject &overrides, const QString &regionId)
{
    resetProperty(overrides, regionId, QStringLiteral("minSize"));
    resetProperty(overrides, regionId, QStringLiteral("growToFit"));
}

QString setTextScaling(QJsonObject &overrides, const QString &regionId, const Template &tmpl, TextScaling scaling)
{
    const TextRegion *region = tmpl.region(regionId);
    const std::optional<RegionStyle> style = effectiveStyle(tmpl, regionId, overrides);
    if (!region || !style)
        return {};
    const RegionStyle chosen = withTextScaling(*style, scaling, region->style);
    QJsonObject edited = overrides;
    removeTextScaling(edited, regionId);
    QList<std::pair<QString, QJsonValue>> own;
    if (chosen.minSize != region->style.minSize)
        own.append({QStringLiteral("minSize"), chosen.minSize});
    if (chosen.growToFit != region->style.growToFit)
        own.append({QStringLiteral("growToFit"), chosen.growToFit});
    const QString problem = setProperties(edited, regionId, own);
    if (problem.isEmpty())
        overrides = edited;
    return problem;
}

QString resetTextScaling(QJsonObject &overrides, const QString &regionId, const Template &tmpl)
{
    const TextRegion *region = tmpl.region(regionId);
    const std::optional<RegionStyle> style = effectiveStyle(tmpl, regionId, overrides);
    if (!region || !style)
        return {};
    removeTextScaling(overrides, regionId);
    return style->maxSize == region->style.maxSize
        ? QString() : setTextScaling(overrides, regionId, tmpl, textScaling(region->style));
}

void resetProperty(QJsonObject &overrides, const QString &regionId, const QString &path)
{
    overrides = without(overrides, QStringList{QStringLiteral("regions"), regionId} + path.split(QLatin1Char('.')));
}

void resetAll(QJsonObject &overrides)
{
    QJsonObject texts;
    const QJsonObject regions = overrides.value("regions").toObject();
    for (auto it = regions.begin(); it != regions.end(); ++it) {
        if (const QJsonValue text = it->toObject().value("text"); text.isString())
            texts[it.key()] = QJsonObject{{"text", text}};
    }
    if (texts.isEmpty())
        overrides.remove("regions");
    else
        overrides["regions"] = texts;
    overrides.remove("template");
    resetTransition(overrides);
}

void setTemplate(QJsonObject &overrides, const QUuid &templateId)
{
    if (templateId.isNull())
        overrides.remove("template");
    else
        overrides["template"] = templateId.toString(QUuid::WithoutBraces);
}

void setBackground(QJsonObject &overrides, const BackgroundRef &background)
{
    if (background.isNull())
        overrides.remove("background");
    else
        overrides["background"] = background.toString();
}

std::optional<LowerThirdRoute> lowerThirdRoute(const QJsonObject &overrides, QStringList *warnings)
{
    const QJsonValue v = overrides.value("lowerThirdRoute");
    if (v.isUndefined() || v.isNull())
        return std::nullopt;
    if (v.isString()) {
        if (const auto parsed = lowerThirdRouteFromName(v.toString()))
            return parsed;
    }
    if (warnings)
        *warnings << QStringLiteral("the override's lowerThirdRoute isn't valid; using the template's route");
    return std::nullopt;
}

void setLowerThirdRoute(QJsonObject &overrides, const std::optional<LowerThirdRoute> &route)
{
    if (!route)
        overrides.remove("lowerThirdRoute");
    else
        overrides["lowerThirdRoute"] = lowerThirdRouteName(*route);
}

std::optional<int> ownPlannedSeconds(const QJsonObject &overrides)
{
    return validPlannedSeconds(overrides.value("plannedSeconds").toInt());   // 0 for text and fractions
}

void setOwnPlannedSeconds(QJsonObject &overrides, std::optional<int> seconds)
{
    if (seconds)
        overrides["plannedSeconds"] = *seconds;
    else
        overrides.remove("plannedSeconds");
}

std::optional<SlideAdvance> slideAdvance(const QJsonObject &overrides)
{
    const QJsonObject stored = overrides.value("advance").toObject();
    const std::optional<int> seconds = validAdvanceSeconds(stored.value("seconds").toInt());   // 0 for text and fractions
    if (!seconds)
        return std::nullopt;
    return SlideAdvance{*seconds,
                        advanceThenFromName(stored.value("then").toString()).value_or(SlideAdvance::Then::Stay)};
}

void setSlideAdvance(QJsonObject &overrides, const std::optional<SlideAdvance> &advance)
{
    if (!advance) {
        overrides.remove("advance");
        return;
    }
    QJsonObject stored = overrides.value("advance").toObject();
    stored["seconds"] = advance->seconds;
    if (advance->then == SlideAdvance::Then::Stay)
        stored.remove("then");
    else
        stored["then"] = advanceThenName(advance->then);
    overrides["advance"] = stored;
}

std::optional<int> ownSlideSeconds(const QJsonObject &overrides, const QString &slideKey)
{
    if (!slideAdvance(overrides))
        return std::nullopt;
    const QJsonObject times = overrides.value("advance").toObject().value("slides").toObject();
    return validAdvanceSeconds(times.value(slideKey).toInt());   // 0 for text and fractions
}

void setOwnSlideSeconds(QJsonObject &overrides, const QString &slideKey, std::optional<int> seconds)
{
    if (!slideAdvance(overrides))
        return;
    QJsonObject advance = overrides.value("advance").toObject();
    QJsonObject times = advance.value("slides").toObject();
    if (seconds)
        times[slideKey] = *seconds;
    else
        times.remove(slideKey);
    if (times.isEmpty())
        advance.remove("slides");
    else
        advance["slides"] = times;
    overrides["advance"] = advance;
}

QVariantMap toVariantMap(const std::optional<NamedRef> &ref)
{
    return ref ? toJson(*ref).toVariantMap() : QVariantMap();
}

std::optional<NamedRef> slideMacro(const QJsonObject &overrides, const QString &slideKey)
{
    const NamedRef macro = namedRef(overrides.value("macros").toObject().value(slideKey));
    return macro.id.isNull() ? std::nullopt : std::optional(macro);
}

void setSlideMacro(QJsonObject &overrides, const QString &slideKey, const std::optional<NamedRef> &macro)
{
    QJsonObject macros = overrides.value("macros").toObject();
    if (macro)
        macros[slideKey] = toJson(*macro);
    else
        macros.remove(slideKey);
    if (macros.isEmpty())
        overrides.remove("macros");
    else
        overrides["macros"] = macros;
}

void takeRunSettings(QJsonObject &to, const QJsonObject &from)
{
    for (const QString key : {"plannedSeconds", "advance", "macros"}) {
        if (from.contains(key))
            to[key] = from.value(key);
        else
            to.remove(key);
    }
}

bool slideEnabled(const QJsonObject &overrides)
{
    const QJsonValue v = overrides.value("enabled");
    return v.isBool() ? v.toBool() : true;
}

void setSlideEnabled(QJsonObject &overrides, bool enabled)
{
    if (enabled)
        overrides.remove("enabled");
    else
        overrides["enabled"] = false;
}

QString slideNotes(const QJsonObject &overrides)
{
    const QJsonValue v = overrides.value("notes");
    return v.isString() ? v.toString().left(kMaxNotesLength) : QString();
}

QString notesWithinLimit(const QString &notes)
{
    return withinLimit(notes, kMaxNotesLength);
}

QString setSlideNotes(QJsonObject &overrides, const QString &notes)
{
    if (notes.size() > kMaxNotesLength)
        return QStringLiteral("Slide notes can be at most %1 characters.").arg(kMaxNotesLength);
    if (notes.isEmpty())
        overrides.remove("notes");
    else
        overrides["notes"] = notes;
    return {};
}

std::optional<QString> slideLabelName(const QString &name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > kMaxSlideLabelNameLength)
        return std::nullopt;
    return trimmed;
}

std::optional<NamedRef> slideLabel(const QJsonObject &overrides)
{
    NamedRef label = namedRef(overrides.value("label"));
    label.name = withinLimit(label.name.trimmed(), kMaxSlideLabelNameLength);
    return label.id.isNull() || label.name.isEmpty() ? std::nullopt : std::optional(label);
}

QString setSlideLabel(QJsonObject &overrides, const std::optional<NamedRef> &label)
{
    if (!label) {
        overrides.remove("label");
        return {};
    }
    const std::optional<QString> name = slideLabelName(label->name);
    if (label->id.isNull() || !name)
        return QStringLiteral("A slide label needs an id and a name of at most %1 characters.").arg(kMaxSlideLabelNameLength);
    overrides["label"] = toJson({label->id, *name});
    return {};
}

bool takesSlideText(const TextRegion &region)
{
    return region.source == RegionSource::FixedText;
}

QMap<QString, QString> regionTexts(const QJsonObject &overrides)
{
    QMap<QString, QString> out;
    const QJsonObject regions = overrides.value("regions").toObject();
    for (auto it = regions.begin(); it != regions.end(); ++it) {
        if (const QJsonValue text = it->toObject().value("text"); text.isString())
            out.insert(it.key(), withinLimit(text.toString(), kMaxRegionTextLength));
    }
    return out;
}

std::optional<QString> regionText(const QJsonObject &overrides, const QString &regionId)
{
    const QJsonValue text = overrides.value("regions").toObject().value(regionId).toObject().value("text");
    if (!text.isString())
        return std::nullopt;
    return withinLimit(text.toString(), kMaxRegionTextLength);
}

QString setRegionText(QJsonObject &overrides, const QString &regionId, const QString &text)
{
    if (!isRegionId(regionId))
        return QStringLiteral("\"%1\" isn't a region id").arg(regionId.left(40));
    if (text.size() > kMaxRegionTextLength)
        return QStringLiteral("A box's text on a slide can be at most %1 characters.").arg(kMaxRegionTextLength);
    overrides = withValue(overrides, {QStringLiteral("regions"), regionId, QStringLiteral("text")}, text);
    return {};
}

void resetRegionText(QJsonObject &overrides, const QString &regionId)
{
    overrides = without(overrides, {QStringLiteral("regions"), regionId, QStringLiteral("text")});
}

QString setTransition(QJsonObject &overrides, const QJsonObject &transition)
{
    QStringList warnings;
    applyTransition(Transition{}, transition, QStringLiteral("transition"), &warnings);
    if (!warnings.isEmpty())
        return warnings.first();
    QJsonObject t = overrides.value("transition").toObject();
    for (auto it = transition.begin(); it != transition.end(); ++it)
        t[it.key()] = *it;
    overrides["transition"] = t;
    return {};
}

void resetTransition(QJsonObject &overrides)
{
    overrides.remove("transition");
}

bool overridesTransition(const QJsonObject &overrides)
{
    return overrides.contains("transition");
}

} // namespace visualis::overrides
