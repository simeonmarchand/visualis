#include "songlimits.h"

#include "template/templatejson.h"

#include <QJsonDocument>

#include <algorithm>
#include <QLocale>

namespace visualis {

using namespace songlimits;

static_assert(kRegionTexts == templatelimits::kRegions, "a group holds text for each region a template may have");

namespace {
QString number(qint64 n) { return QLocale(QLocale::English).toString(n); }
} // namespace

QString limitError(const QString &what, qint64 count, int limit)
{
    return QStringLiteral("too many %1: %2; the limit is %3").arg(what, number(count), number(limit));
}

QString songLimitError(const Song &song)
{
    if (song.groups.size() > kGroups)
        return limitError(QStringLiteral("groups"), song.groups.size(), kGroups);
    qint64 slides = 0;
    for (const Group &g : song.groups) {
        if (g.slides.size() > kSlidesPerGroup)
            return limitError(QStringLiteral("slides in \"%1\"").arg(g.label), g.slides.size(), kSlidesPerGroup);
        slides += g.slides.size();
        for (const QString &s : g.slides) {
            if (s.size() > kCharactersPerSlide)
                return limitError(QStringLiteral("characters in a slide of \"%1\"").arg(g.label), s.size(), kCharactersPerSlide);
        }
        if (g.regionText.size() > kRegionTexts)
            return limitError(QStringLiteral("regions in \"%1\"").arg(g.label), g.regionText.size(), kRegionTexts);
        for (auto it = g.regionText.cbegin(); it != g.regionText.cend(); ++it) {
            if (it->size() > kCharactersPerSlide)
                return limitError(QStringLiteral("characters in region \"%1\" of \"%2\"").arg(it.key().left(40), g.label),
                                  it->size(), kCharactersPerSlide);
        }
    }
    if (slides > kSlides)
        return limitError(QStringLiteral("slides"), slides, kSlides);
    if (song.arrangements.size() > kArrangements)
        return limitError(QStringLiteral("arrangements"), song.arrangements.size(), kArrangements);
    for (const Arrangement &a : song.arrangements) {
        if (a.sequence.size() > kSteps)
            return limitError(QStringLiteral("steps in arrangement \"%1\"").arg(a.name), a.sequence.size(), kSteps);
    }
    return {};
}

namespace {
qint64 overrideBytes(const QJsonObject &o)
{
    return o.isEmpty() ? 0 : QJsonDocument(o).toJson(QJsonDocument::Compact).size();
}
} // namespace

bool slideOverrideTooLarge(const QJsonObject &o)
{
    return overrideBytes(o) > kSlideOverrideBytes;
}

QJsonObject slideOverrideAsShown(const QJsonObject &o)
{
    return slideOverrideTooLarge(o) ? QJsonObject() : o;
}

QString overrideLimitError(const Song &song, const StoredOverrides &stored)
{
    // An oversized override may be written back up to as many times as the library stores it,
    // so it stays where it was but isn't copied to another slide (#124).
    QHash<QByteArray, int> allowed = stored.oversized;
    qint64 total = 0;
    for (const Group &g : song.groups) {
        for (const QJsonObject &o : g.slideOverrides) {
            if (o.isEmpty())
                continue;
            const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
            if (json.size() > kSlideOverrideBytes) {
                int &left = allowed[json];
                if (left == 0)
                    return QStringLiteral("a slide of \"%1\" has too much style: %2 bytes; the limit is %3")
                        .arg(g.label, number(json.size()), number(kSlideOverrideBytes));
                --left;
            }
            total += json.size();
        }
    }
    if (const qint64 limit = std::max<qint64>(kOverrideBytes, stored.total); total > limit)
        return QStringLiteral("too much slide style: %1 bytes; the limit is %2").arg(number(total), number(limit));
    return {};
}

QStringList oversizedSlideOverrideWarnings(const Song &song)
{
    QStringList warnings;
    for (const Group &g : song.groups) {
        for (qsizetype i = 0; i < g.slideOverrides.size(); ++i) {
            if (slideOverrideTooLarge(g.slideOverrides[i]))
                warnings << QStringLiteral("slide %1 of \"%2\" has too much style (over %3 KB), so its style changes were left out")
                                .arg(i + 1).arg(g.label).arg(kSlideOverrideBytes / 1024);
        }
    }
    return warnings;
}

QStringList dropOversizedOverrides(Song &song)
{
    QStringList warnings = oversizedSlideOverrideWarnings(song);
    qint64 total = 0;
    for (Group &g : song.groups) {
        for (QJsonObject &o : g.slideOverrides) {
            o = slideOverrideAsShown(o);
            total += overrideBytes(o);
        }
    }
    if (total > kOverrideBytes) {
        warnings << QStringLiteral("\"%1\" has too much slide style (over %2 KB), so every slide's style changes were left out")
                        .arg(song.title).arg(kOverrideBytes / 1024);
        for (Group &g : song.groups)
            g.slideOverrides.fill({});
    }
    return warnings;
}

} // namespace visualis
