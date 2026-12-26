#include "templatejson.h"

#include "boxgeometry.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <limits>

namespace visualis {

namespace {

constexpr int kVersion = 1;
const char *kFormat = "visualis-template";

// How a value reads in a warning.
QString show(const QJsonValue &v)
{
    switch (v.type()) {
    case QJsonValue::String: return QStringLiteral("\"%1\"").arg(v.toString().left(40));
    case QJsonValue::Double: return QString::number(v.toDouble());
    case QJsonValue::Bool: return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    case QJsonValue::Null: return QStringLiteral("null");
    case QJsonValue::Array: return QStringLiteral("a list");
    case QJsonValue::Object: return QStringLiteral("an object");
    case QJsonValue::Undefined: break;
    }
    return QStringLiteral("nothing");
}

bool isColor(const QString &color)
{
    static const QRegularExpression hex(QStringLiteral("^#([0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"));
    return hex.match(color).hasMatch();
}

// Whether templateToJson writes a key: when it applies to what the template is, when its value
// isn't the default, or when the file had it. Without the last, overlaying the JSON read would keep
// the file's old value after an edit back to the default.
bool writesKey(bool applies, bool notDefault, const QJsonObject &read, const char *key)
{
    return applies || notDefault || read.contains(QLatin1String(key));
}

// Reads properties of one JSON object onto values that already hold their fallbacks. A
// missing key is silent (nothing to apply); a key with a bad value is reported.
class Reader
{
public:
    Reader(const QJsonObject &o, QString where, QStringList *warnings)
        : m_o(o), m_where(std::move(where)), m_warnings(warnings)
    {
    }

    // Within [min, max], or (min, max] with `minExclusive`.
    void number(const char *key, double min, double max, double &out, bool minExclusive = false)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        const double d = v.toDouble(std::nan(""));
        if (!v.isDouble() || !std::isfinite(d) || d < min || d > max || (minExclusive && d <= min))
            return bad(key, v, QString::number(out));
        out = d;
    }

    void integer(const char *key, int min, int max, int &out)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        const double d = v.toDouble(std::nan(""));
        if (!v.isDouble() || d != std::floor(d) || d < min || d > max)
            return bad(key, v, QString::number(out));
        out = int(d);
    }

    void boolean(const char *key, bool &out)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        if (!v.isBool())
            return bad(key, v, out ? QStringLiteral("true") : QStringLiteral("false"));
        out = v.toBool();
    }

    void text(const char *key, QString &out, bool allowEmpty = false)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        const QString s = v.toString().trimmed();
        if (!v.isString() || (!allowEmpty && s.isEmpty()) || s.size() > templatelimits::kTextLength)
            return bad(key, v, QStringLiteral("\"%1\"").arg(out));
        out = s;
    }

    // Text is shown as typed. It isn't trimmed, and it may be empty.
    void textAsTyped(const char *key, QString &out)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        if (!v.isString() || v.toString().size() > templatelimits::kTextLength)
            return bad(key, v, QStringLiteral("\"%1\"").arg(out));
        out = v.toString();
    }

    // A media asset's id or "#rrggbb" (#399). "" is none.
    void background(const char *key, BackgroundRef &out)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        const std::optional<BackgroundRef> b = v.isString() ? parseBackground(v.toString()) : std::nullopt;
        if (!b)
            return bad(key, v, QStringLiteral("none"));
        out = *b;
    }

    // "#rrggbb" or "#aarrggbb".
    void color(const char *key, QString &out) { colorWhere(key, out, isColor); }
    // "#rrggbb" only.
    void opaqueColor(const char *key, QString &out) { colorWhere(key, out, isOpaqueColor); }

    // One of `names`, whose index is the enum value.
    template <typename E>
    void choice(const char *key, const QStringList &names, E &out)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        const qsizetype i = v.isString() ? names.indexOf(v.toString()) : -1;
        if (i < 0)
            return bad(key, v, names.value(int(out)));
        out = E(i);
    }

    // A nested object; reported if the key holds something else.
    QJsonObject object(const char *key)
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (!v.isUndefined() && !v.isObject())
            bad(key, v, QStringLiteral("the default"));
        return v.toObject();
    }

    QString where(const char *key) const { return m_where + QLatin1Char('.') + QLatin1String(key); }

    void report(const QString &warning)
    {
        if (m_warnings)
            *m_warnings << warning;
    }

private:
    void colorWhere(const char *key, QString &out, bool (*valid)(const QString &))
    {
        const QJsonValue v = m_o.value(QLatin1String(key));
        if (v.isUndefined())
            return;
        if (!v.isString() || !valid(v.toString()))
            return bad(key, v, out);
        out = v.toString().toLower();
    }

    void bad(const char *key, const QJsonValue &v, const QString &fallback)
    {
        report(QStringLiteral("%1 is %2, which isn't valid; using %3").arg(where(key), show(v), fallback));
    }

    QJsonObject m_o;
    QString m_where;
    QStringList *m_warnings;
};

const QStringList kHAligns = {"left", "center", "right", "justify"};
const QStringList kVAligns = {"top", "center", "bottom"};
const QStringList kCapitalizations = {"none", "all_caps", "title_case"};
const QStringList kTextLists = {"none", "bullet", "number"};
const QStringList kScrollDirections = {"none", "left", "right"};

// `known` laid over `kept`, recursing into objects both have, so unknown keys at any depth
// survive a write.
QJsonObject overlay(QJsonObject kept, const QJsonObject &known)
{
    for (auto it = known.begin(); it != known.end(); ++it) {
        const QJsonValue old = kept.value(it.key());
        if (it->isObject() && old.isObject())
            kept[it.key()] = overlay(old.toObject(), it->toObject());
        else
            kept[it.key()] = *it;
    }
    return kept;
}

QString time(const QDateTime &t) { return t.toUTC().toString(Qt::ISODateWithMs); }

// The text's shadow and the box's shadow (#400) have the same JSON format.
QJsonObject shadowToJson(const Shadow &s)
{
    return {{"enabled", s.enabled}, {"color", s.color}, {"opacity", s.opacity}, {"blur", s.blur}, {"offset", s.offset}};
}

void readShadow(Reader &r, Shadow &s)
{
    r.boolean("enabled", s.enabled);
    r.color("color", s.color);
    r.number("opacity", 0, 1, s.opacity);
    r.number("blur", 0, 1, s.blur);
    r.number("offset", -0.1, 0.1, s.offset);
}

} // namespace

QJsonObject transitionToJson(const Transition &t)
{
    return {{"kind", transitionKindName(t.kind)}, {"ms", t.ms}};
}

Transition applyTransition(const Transition &base, const QJsonObject &json, const QString &where, QStringList *warnings)
{
    Transition t = base;
    Reader r(json, where, warnings);
    const QJsonValue kind = json.value("kind");
    if (!kind.isUndefined()) {
        const std::optional<TransitionKind> known = transitionKindFromName(kind.toString());
        t.kind = known.value_or(TransitionKind::Cut);
        if (!known)
            r.report(QStringLiteral("%1 is %2, which this version doesn't know; using a cut").arg(r.where("kind"), show(kind)));
    }
    r.integer("ms", 0, templatelimits::kMaxTransitionMs, t.ms);
    return t;
}

bool isOpaqueColor(const QString &color)
{
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    return hex.match(color).hasMatch();
}

QJsonObject clockFormatToJson(const ClockFormat &format)
{
    return {{"twelveHour", format.twelveHour}, {"amPm", format.amPm}, {"seconds", format.seconds}};
}

ClockFormat applyClockFormat(const ClockFormat &base, const QJsonObject &json, const QString &where,
                             QStringList *warnings)
{
    ClockFormat f = base;
    Reader r(json, where, warnings);
    r.boolean("twelveHour", f.twelveHour);
    r.boolean("amPm", f.amPm);
    r.boolean("seconds", f.seconds);
    return f;
}

QJsonObject regionStyleToJson(const RegionStyle &s)
{
    return {
        {"frame", QJsonObject{{"x", s.frame.x()}, {"y", s.frame.y()}, {"w", s.frame.width()}, {"h", s.frame.height()}}},
        {"fontFamily", s.fontFamily},
        {"maxSize", s.maxSize},
        {"minSize", s.minSize},
        {"growToFit", s.growToFit},
        {"weight", s.weight},
        {"italic", s.italic},
        {"underline", s.underline},
        {"strikeout", s.strikeout},
        {"capitalization", kCapitalizations.value(int(s.capitalization))},
        {"list", kTextLists.value(int(s.list))},
        {"scroll", QJsonObject{{"direction", kScrollDirections.value(int(s.scroll.direction))}, {"speed", s.scroll.speed}}},
        {"letterSpacing", s.letterSpacing},
        {"opacity", s.opacity},
        {"color", s.color},
        {"align", kHAligns.value(int(s.hAlign))},
        {"verticalAlign", kVAligns.value(int(s.vAlign))},
        {"lineHeight", s.lineHeight},
        {"shadow", shadowToJson(s.shadow)},
        {"outline", QJsonObject{{"color", s.outline.color}, {"width", s.outline.width}}},
        {"fill", QJsonObject{{"enabled", s.fill.enabled}, {"color", s.fill.color}, {"opacity", s.fill.opacity},
                             {"radius", s.fill.radius}, {"padding", s.fill.padding}, {"lines", s.fill.lines}}},
        {"boxStroke", QJsonObject{{"enabled", s.boxStroke.enabled}, {"color", s.boxStroke.color},
                                  {"width", s.boxStroke.width}}},
        {"boxShadow", shadowToJson(s.boxShadow)},
        {"rotation", s.rotation},
        {"flipH", s.flipH},
        {"flipV", s.flipV},
    };
}

RegionStyle applyRegionProperties(const RegionStyle &base, const QJsonObject &json, const QString &where,
                                  QStringList *warnings)
{
    RegionStyle s = base;
    Reader r(json, where, warnings);

    if (const QJsonObject f = r.object("frame"); !f.isEmpty()) {
        Reader fr(f, r.where("frame"), warnings);
        double x = s.frame.x(), y = s.frame.y(), w = s.frame.width(), h = s.frame.height();
        // Only a turned box can start past the edge (#401). enforceRegionConstraints checks that, since
        // the rotation may come from another layer.
        fr.number("x", -0.5, 1, x);
        fr.number("y", -0.5, 1, y);
        fr.number("w", 0, 1, w, true);
        fr.number("h", 0, 1, h, true);
        s.frame = QRectF(x, y, w, h);
    }
    r.text("fontFamily", s.fontFamily, true);   // "" is the platform's font
    r.number("maxSize", 0, 1, s.maxSize, true);
    r.number("minSize", 0, 1, s.minSize, true);
    r.boolean("growToFit", s.growToFit);
    r.integer("weight", 1, 1000, s.weight);
    r.boolean("italic", s.italic);
    r.boolean("underline", s.underline);
    r.boolean("strikeout", s.strikeout);
    r.choice("capitalization", kCapitalizations, s.capitalization);
    r.choice("list", kTextLists, s.list);
    if (const QJsonObject sc = r.object("scroll"); !sc.isEmpty()) {
        Reader scr(sc, r.where("scroll"), warnings);
        scr.choice("direction", kScrollDirections, s.scroll.direction);
        scr.number("speed", 0.02, 0.5, s.scroll.speed);
    }
    r.number("letterSpacing", -0.2, 0.5, s.letterSpacing);
    r.number("opacity", 0, 1, s.opacity);
    r.color("color", s.color);
    r.choice("align", kHAligns, s.hAlign);
    r.choice("verticalAlign", kVAligns, s.vAlign);
    r.number("lineHeight", 0, 10, s.lineHeight, true);

    if (const QJsonObject sh = r.object("shadow"); !sh.isEmpty()) {
        Reader sr(sh, r.where("shadow"), warnings);
        readShadow(sr, s.shadow);
    }
    if (const QJsonObject ol = r.object("outline"); !ol.isEmpty()) {
        Reader orr(ol, r.where("outline"), warnings);
        orr.color("color", s.outline.color);
        orr.number("width", 0, 0.1, s.outline.width);
    }
    if (const QJsonObject fl = r.object("fill"); !fl.isEmpty()) {
        Reader flr(fl, r.where("fill"), warnings);
        flr.boolean("enabled", s.fill.enabled);
        flr.color("color", s.fill.color);
        flr.number("opacity", 0, 1, s.fill.opacity);
        flr.number("radius", 0, 0.25, s.fill.radius);
        flr.number("padding", 0, 0.2, s.fill.padding);
        flr.boolean("lines", s.fill.lines);
    }
    if (const QJsonObject st = r.object("boxStroke"); !st.isEmpty()) {
        Reader str(st, r.where("boxStroke"), warnings);
        str.boolean("enabled", s.boxStroke.enabled);
        str.color("color", s.boxStroke.color);
        str.number("width", 0, 0.05, s.boxStroke.width);
    }
    if (const QJsonObject bs = r.object("boxShadow"); !bs.isEmpty()) {
        Reader bsr(bs, r.where("boxShadow"), warnings);
        readShadow(bsr, s.boxShadow);
    }
    r.number("rotation", -180, 180, s.rotation);
    r.boolean("flipH", s.flipH);
    r.boolean("flipV", s.flipV);
    return s;
}

RegionStyle enforceRegionConstraints(RegionStyle s, const RegionStyle &fallback, const QString &where,
                                     QStringList *warnings)
{
    auto report = [&](const QString &w) {
        if (warnings)
            *warnings << w;
    };
    if (!frameAllowed(s.frame, s.rotation)) {
        report(QStringLiteral("%1.frame runs off the output; using the frame it had").arg(where));
        // The fallback's frame may be allowed only with the fallback's own rotation.
        s.frame = frameKeptOnOutput(fallback.frame, s.rotation);
    }
    if (s.minSize > s.maxSize) {
        report(QStringLiteral("%1.minSize is larger than %1.maxSize; using %1.maxSize for both").arg(where));
        s.minSize = s.maxSize;
    }
    return s;
}

RegionStyle applyRegionStyle(const RegionStyle &base, const QJsonObject &json, const QString &where,
                             QStringList *warnings)
{
    return enforceRegionConstraints(applyRegionProperties(base, json, where, warnings), base, where, warnings);
}

QByteArray templateToJson(const Template &t)
{
    QJsonArray regions;
    for (const TextRegion &region : t.regions) {
        QJsonObject known = regionStyleToJson(region.style);
        known["id"] = region.id;
        known["name"] = region.name;
        // An unknown source isn't written, so the name it was read with (in `extra`) is kept.
        if (region.source != RegionSource::Unknown)
            known["source"] = regionSourceName(region.source);
        // Overlaying the clock, rather than dropping the key, keeps unknown keys inside it.
        if (writesKey(region.source == RegionSource::Clock, region.clock != ClockFormat{}, region.extra, "clock"))
            known["clock"] = clockFormatToJson(region.clock);
        if (writesKey(region.source == RegionSource::FixedText, !region.text.isEmpty(), region.extra, "text"))
            known["text"] = region.text;
        if (writesKey(false, region.hidden, region.extra, "hidden"))
            known["hidden"] = region.hidden;
        regions.append(overlay(region.extra, known));
    }
    QJsonObject o = overlay(t.extra, {
        {"format", kFormat},
        {"version", kVersion},
        {"id", t.id.isNull() ? QJsonValue() : QJsonValue(t.id.toString(QUuid::WithoutBraces))},
        {"name", t.name},
        {"kind", templateKindName(t.kind)},
        {"revision", t.revision},
        {"safeArea", QJsonObject{{"x", t.safeAreaX}, {"y", t.safeAreaY}}},
        {"transitions", QJsonObject{{"content", transitionToJson(t.transitions.content)},
                                    {"background", transitionToJson(t.transitions.background)}}},
        {"creditSlides", creditSlidesName(t.creditSlides)},
        {"regions", regions},
    });
    if (writesKey(t.kind == TemplateKind::Stage, t.backgroundColor != Template{}.backgroundColor, t.extra, "backgroundColor"))
        o["backgroundColor"] = t.backgroundColor;
    if (t.shape.isNull())
        o.remove("shape");
    else
        o["shape"] = t.shape.name();
    if (t.kind != TemplateKind::LowerThird && t.lowerThirdRoute == Template{}.lowerThirdRoute)
        o.remove("lowerThirdRoute");
    else if (writesKey(t.kind == TemplateKind::LowerThird, t.lowerThirdRoute != Template{}.lowerThirdRoute, t.extra, "lowerThirdRoute"))
        o["lowerThirdRoute"] = lowerThirdRouteName(t.lowerThirdRoute);
    if (writesKey(false, !t.background.isNull(), t.extra, "background"))
        o["background"] = t.background.toString();
    o.remove("created");
    o.remove("updated");
    if (t.created.isValid())
        o["created"] = time(t.created);
    if (t.updated.isValid())
        o["updated"] = time(t.updated);
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

TemplateJsonResult templateFromJson(const QByteArray &json)
{
    TemplateJsonResult result;
    auto fail = [&](const QString &why) {
        result.tmpl.reset();
        result.error = why;
        return result;
    };
    if (json.size() > templatelimits::kBytes)
        return fail(QStringLiteral("too large to be a template (%1 KB; the limit is %2 KB)")
                        .arg(json.size() / 1024).arg(templatelimits::kBytes / 1024));

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return fail(QStringLiteral("not valid JSON (%1 at character %2)").arg(parseError.errorString()).arg(parseError.offset));
    if (!doc.isObject())
        return fail(QStringLiteral("not a Visualis template"));
    const QJsonObject o = doc.object();
    if (o.value("format").toString() != kFormat)
        return fail(QStringLiteral("not a Visualis template (format is \"%1\")").arg(o.value("format").toString()));
    const int version = o.value("version").toInt(0);
    if (version < 1)
        return fail(QStringLiteral("the template has no valid version"));
    if (version > kVersion)
        return fail(QStringLiteral("made by a newer Visualis (template format %1; this version reads up to %2)")
                        .arg(version).arg(kVersion));

    QStringList *warnings = &result.warnings;
    Template t;
    t.extra = o;
    Reader r(o, QStringLiteral("template"), warnings);

    if (const QJsonValue id = o.value("id"); !id.isUndefined() && !id.isNull()) {
        t.id = QUuid::fromString(id.toString());
        if (t.id.isNull())
            r.report(QStringLiteral("template.id is %1, which isn't valid; it gets a new id").arg(show(id)));
    }
    t.name = QStringLiteral("Untitled template");
    if (o.value("name").toString().trimmed().isEmpty())
        r.report(QStringLiteral("the template has no name; using \"%1\"").arg(t.name));
    else
        r.text("name", t.name);
    if (const QJsonValue kind = o.value("kind"); !kind.isUndefined()) {
        if (const auto k = templateKindFromName(kind.toString()))
            t.kind = *k;
        else
            r.report(QStringLiteral("template.kind is %1, which isn't valid; using \"lyrics\"").arg(show(kind)));
    }
    r.integer("revision", 0, std::numeric_limits<int>::max(), t.revision);

    if (const QJsonObject sa = r.object("safeArea"); !sa.isEmpty()) {
        Reader sr(sa, r.where("safeArea"), warnings);
        sr.number("x", 0, templatelimits::kMaxSafeArea, t.safeAreaX);
        sr.number("y", 0, templatelimits::kMaxSafeArea, t.safeAreaY);
    }
    if (const QJsonObject tr = r.object("transitions"); !tr.isEmpty()) {
        Reader trr(tr, r.where("transitions"), warnings);
        t.transitions.content = applyTransition(t.transitions.content, trr.object("content"), trr.where("content"), warnings);
        t.transitions.background =
            applyTransition(t.transitions.background, trr.object("background"), trr.where("background"), warnings);
    }

    if (const QJsonValue credit = o.value("creditSlides"); !credit.isUndefined()) {
        if (const auto slides = creditSlidesFromName(credit.toString()))
            t.creditSlides = *slides;
        else
            r.report(QStringLiteral("%1 is %2, which isn't valid; the credit doesn't show").arg(r.where("creditSlides"), show(credit)));
    }

    if (const QJsonValue route = o.value("lowerThirdRoute"); !route.isUndefined()) {
        if (const auto parsed = lowerThirdRouteFromName(route.toString())) {
            if (t.kind != TemplateKind::LowerThird)
                r.report(QStringLiteral("%1 is %2, but only lower-third templates route outputs; ignored")
                             .arg(r.where("lowerThirdRoute"), show(route)));
            else
                t.lowerThirdRoute = *parsed;
        } else {
            r.report(QStringLiteral("%1 is %2, which isn't valid; showing on both outputs")
                         .arg(r.where("lowerThirdRoute"), show(route)));
        }
    }

    r.opaqueColor("backgroundColor", t.backgroundColor);
    if (const QJsonValue shape = o.value("shape"); !shape.isUndefined()) {
        if (t.kind == TemplateKind::LowerThird)
            r.report(QStringLiteral("%1 is %2, but a lower third always has the output's shape; ignored")
                         .arg(r.where("shape"), show(shape)));
        else if (const auto parsed = templateShapeFromName(shape.toString()))
            t.shape = *parsed;
        else
            r.report(QStringLiteral("%1 is %2, which isn't valid; the template fills the output")
                         .arg(r.where("shape"), show(shape)));
    }
    r.background("background", t.background);
    if ((t.kind == TemplateKind::Stage || t.kind == TemplateKind::LowerThird) && !t.background.isNull()) {
        r.report(t.kind == TemplateKind::Stage
                     ? QStringLiteral("%1 is \"%2\", but a stage template has a background color instead; it's dropped")
                           .arg(r.where("background"), t.background.toString())
                     : QStringLiteral("%1 is \"%2\", but a lower-third template has no background; it's dropped")
                           .arg(r.where("background"), t.background.toString()));
        t.background = {};
    }

    const QJsonValue regionsValue = o.value("regions");
    if (!regionsValue.isUndefined() && !regionsValue.isArray())
        r.report(QStringLiteral("template.regions is %1, which isn't a list; the template has no regions").arg(show(regionsValue)));
    const QJsonArray regions = regionsValue.toArray();
    if (regions.size() > templatelimits::kRegions)
        r.report(QStringLiteral("the template has %1 regions; only the first %2 are kept")
                     .arg(regions.size()).arg(templatelimits::kRegions));
    QSet<QString> ids;
    for (qsizetype i = 0; i < regions.size() && i < templatelimits::kRegions; ++i) {
        const QString where = QStringLiteral("region %1").arg(i + 1);
        if (!regions[i].isObject()) {
            r.report(QStringLiteral("%1 is %2, not a region; skipped").arg(where, show(regions[i])));
            continue;
        }
        const QJsonObject ro = regions[i].toObject();
        TextRegion region;
        region.id = ro.value("id").toString().trimmed();
        if (region.id.isEmpty() || region.id.size() > templatelimits::kTextLength) {
            r.report(QStringLiteral("%1 has no valid id; skipped").arg(where));
            continue;
        }
        if (ids.contains(region.id)) {
            r.report(QStringLiteral("%1 has the id \"%2\", like an earlier region; skipped").arg(where, region.id));
            continue;
        }
        ids.insert(region.id);
        Reader rr(ro, QStringLiteral("region \"%1\"").arg(region.id), warnings);
        rr.text("name", region.name, true);
        if (const QJsonValue source = ro.value("source"); !source.isUndefined()) {
            region.source = regionSourceFromName(source.toString());
            if (region.source == RegionSource::Unknown)
                result.kept << QStringLiteral("%1 is %2, which this version doesn't know; it draws nothing")
                                   .arg(rr.where("source"), show(source));
        }
        region.style = applyRegionStyle(RegionStyle{}, ro, QStringLiteral("region \"%1\"").arg(region.id), warnings);
        region.clock = applyClockFormat(ClockFormat{}, rr.object("clock"), rr.where("clock"), warnings);
        rr.textAsTyped("text", region.text);
        rr.boolean("hidden", region.hidden);
        region.extra = ro;
        t.regions << region;
    }

    // Read after the kind and regions. A credit that couldn't show reads as none, and the
    // reader reports why.
    if (t.creditSlides != CreditSlides::None && !showsCredit(t)) {
        r.report(QStringLiteral("%1 is \"%2\", but %3; the credit doesn't show")
                     .arg(r.where("creditSlides"), creditSlidesName(t.creditSlides),
                          t.kind != TemplateKind::Lyrics ? QStringLiteral("only lyrics templates have a credit line")
                                                         : QStringLiteral("the template has no credit region")));
        t.creditSlides = CreditSlides::None;
    }

    t.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODateWithMs);
    t.updated = QDateTime::fromString(o.value("updated").toString(), Qt::ISODateWithMs);
    result.tmpl = t;
    return result;
}

} // namespace visualis
