#include "scripture/expansion.h"

#include "scripture/itempassage.h"

#include <QJsonObject>
#include <QRegularExpression>

namespace visualis {

namespace {

QString unescaped(QString s)
{
    // The importer escapes only these (usfx.cpp); quotes stay as they are.
    return s.replace(QLatin1String("&lt;"), QLatin1String("<"))
        .replace(QLatin1String("&gt;"), QLatin1String(">"))
        .replace(QLatin1String("&amp;"), QLatin1String("&"));
}

// "Lord God" as L<font size="2">ORD</font> G<font size="2">OD</font>: StyledText's size 2
// is 80% of the text's size.
QString smallCaps(const QString &escaped)
{
    const QString text = unescaped(escaped);
    QString out, small;
    auto flush = [&] {
        if (!small.isEmpty())
            out += QStringLiteral("<font size=\"2\">%1</font>").arg(small.toUpper().toHtmlEscaped());
        small.clear();
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c.isLetter() && i > 0 && text[i - 1].isLetter()) {
            small += c;
            continue;
        }
        flush();
        out += QString(c.toUpper()).toHtmlEscaped();
    }
    flush();
    return out;
}

// The number a slide shows before a verse, smaller than the text: StyledText has no superscript.
QString verseNumber(const Verse &verse)
{
    const QString n = verse.verseEnd > verse.verse ? QStringLiteral("%1–%2").arg(verse.verse).arg(verse.verseEnd)
                                                   : QString::number(verse.verse);
    return QStringLiteral("<font size=\"1\">%1</font>").arg(n);
}

// A slide's passage as StyledText, as the splitter laid it out. A whole verse keeps its
// markup; part of a cut verse is plain, since the markup can't be cut where the text was.
QString styledSlide(const Passage &passage, const PassageSlide &slide, const ScriptureOptions &options)
{
    QStringList parts;
    for (const SlideVerse &sv : slide.verses) {
        const Verse &verse = passage.verses[sv.index];
        QString shown;
        if (!sv.continued && verse.verse > 0 && (options.verseNumbers || verse.missing))
            shown = verseNumber(verse);
        const bool whole = !sv.continued && sv.text == verse.text && !verse.markup.isEmpty();
        const QString text = whole ? styledVerseMarkup(verse.markup, options) : sv.text.toHtmlEscaped();
        if (!text.isEmpty())
            shown += (shown.isEmpty() ? QString() : QStringLiteral(" ")) + text;
        if (!shown.isEmpty())
            parts << shown;
    }
    return parts.join(QLatin1Char(' '));
}

// The verses a slide holds, for its group label: "John 3:16–17". A psalm title isn't a verse,
// so a slide holding only one is labelled with its chapter.
QList<VerseRange> slideRanges(const Passage &passage, const PassageSlide &slide)
{
    QList<VerseRange> ranges;
    for (const SlideVerse &sv : slide.verses) {
        const Verse &v = passage.verses[sv.index];
        const int end = qMax(v.verse, v.verseEnd);
        if (!ranges.isEmpty() && ranges.last().book == v.book) {
            VerseRange &r = ranges.last();
            if (v.verse == 0)
                continue;
            if (!r.startVerse) {   // so far only a title
                r.startVerse = v.verse;
                r.startChapter = v.chapter;
            }
            r.endChapter = v.chapter;
            r.endVerse = end;
            continue;
        }
        VerseRange r{v.book, v.chapter, std::nullopt, v.chapter, std::nullopt};
        if (v.verse > 0) {
            r.startVerse = v.verse;
            r.endVerse = end;
        }
        ranges << r;
    }
    return ranges;
}

// Measures a slide with the attribution on a line after it, as liveItem draws it in a
// template with no attribution region.
class WithAttribution : public TextMeasure
{
public:
    WithAttribution(const TextMeasure &measure, const QString &attribution)
        : m_measure(measure), m_suffix(QChar(QChar::LineSeparator) + attribution)
    {
    }
    bool fits(const QString &text, double size) const override { return m_measure.fits(text + m_suffix, size); }

private:
    const TextMeasure &m_measure;
    QString m_suffix;
};

// Each verse once, on the slide its first part is on.
QList<ReadingVerse> readingVerses(const Passage &passage, const QList<PassageSlide> &slides)
{
    QList<ReadingVerse> out;
    for (int s = 0; s < slides.size(); ++s) {
        for (int v = 0; v < slides[s].verses.size(); ++v) {
            const SlideVerse &sv = slides[s].verses[v];
            if (sv.continued)
                continue;
            const Verse &verse = passage.verses[sv.index];
            const QString number = verse.verse == 0 ? QString()
                                   : verse.verseEnd > verse.verse ? QStringLiteral("%1–%2").arg(verse.verse).arg(verse.verseEnd)
                                                                  : QString::number(verse.verse);
            out << ReadingVerse{verseId(verse), number, verse.text, s, v == 0};
        }
    }
    return out;
}

bool option(const QJsonObject &o, const char *key, bool fallback)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isBool() ? v.toBool() : fallback;
}

} // namespace

QStringList readingTranslations(const QJsonObject &passage, const QString &churchDefault, const QString &fallback)
{
    const QStringList chosen = itempassage::translations(passage);
    QStringList out{chosen.isEmpty() ? churchDefault : chosen.first()};
    if (!fallback.isEmpty() && out.first().compare(fallback, Qt::CaseInsensitive) != 0)
        out << fallback;
    return out;
}

ScriptureOptions scriptureOptions(const Template &tmpl)
{
    ScriptureOptions out;
    const QJsonObject o = tmpl.extra.value(QStringLiteral("scripture")).toObject();
    out.verseNumbers = option(o, "verseNumbers", out.verseNumbers);
    out.wordsOfJesusInRed = option(o, "wordsOfJesusInRed", out.wordsOfJesusInRed);
    out.translatorsItalics = option(o, "translatorsItalics", out.translatorsItalics);
    out.lordInSmallCaps = option(o, "lordInSmallCaps", out.lordInSmallCaps);
    out.psalmTitles = option(o, "psalmTitles", out.psalmTitles);
    static const QRegularExpression color(QStringLiteral("^#([0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"));
    if (const QString c = o.value(QStringLiteral("wordsOfJesusColor")).toString(); color.match(c).hasMatch())
        out.wordsOfJesusColor = c;
    out.attributionOnEverySlide = o.value(QStringLiteral("attribution")).toString() != QLatin1String("last_slide");
    out.attributionInPassage = !tmpl.region(QStringLiteral("attribution"));
    return out;
}

QString styledVerseMarkup(const QString &markup, const ScriptureOptions &options)
{
    static const QRegularExpression tag(QStringLiteral("<(/?)(wj|i|sc|br)>"));
    QString out;
    bool inSmallCaps = false;
    qsizetype at = 0;
    auto text = [&](const QString &escaped) {
        out += inSmallCaps && options.lordInSmallCaps ? smallCaps(escaped) : escaped;
    };
    for (auto it = tag.globalMatch(markup); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        text(markup.mid(at, m.capturedStart() - at));
        at = m.capturedEnd();
        const bool close = !m.captured(1).isEmpty();
        const QString name = m.captured(2);
        if (name == QLatin1String("br"))
            out += QLatin1Char(' ');
        else if (name == QLatin1String("sc"))
            inSmallCaps = !close;
        else if (name == QLatin1String("i") && options.translatorsItalics)
            out += close ? QStringLiteral("</i>") : QStringLiteral("<i>");
        else if (name == QLatin1String("wj") && options.wordsOfJesusInRed)
            out += close ? QStringLiteral("</font>") : QStringLiteral("<font color=\"%1\">").arg(options.wordsOfJesusColor);
    }
    text(markup.mid(at));
    return out;
}

ScriptureExpansion expandScripture(const ServiceItem &item, VerseSource &source,
                                   const QList<ScriptureTranslation> &translations, const ScriptureOptions &options,
                                   const RegionStyle &mainStyle, const TextMeasure &measure)
{
    ScriptureExpansion out;
    const QString reference = (item.body.trimmed().isEmpty() ? item.title : item.body).trimmed();
    if (reference.isEmpty()) {
        out.warnings << QStringLiteral("The reading has no reference, so it has no slides.");
        return out;
    }
    const ParsedReference parsed = parseReference(reference);
    if (!parsed.ok()) {
        out.warnings << QStringLiteral("Couldn't read the reference \"%1\": %2").arg(reference.left(80), parsed.error);
        return out;
    }

    // The first translation that has the passage; why the ones before it didn't.
    std::optional<Passage> passage;
    ScriptureTranslation used;
    QStringList problems;
    for (const ScriptureTranslation &t : translations) {
        PassageResult r = source.verses(t.abbrev, parsed.ranges);
        if (r.ok()) {
            passage = std::move(r.passage);
            used = t;
            break;
        }
        problems << r.error;
    }
    const QString shown = formatReference(parsed.ranges);
    if (!passage) {
        out.warnings << QStringLiteral("%1 can't be shown: %2")
                            .arg(shown, problems.isEmpty() ? QStringLiteral("no translation") : problems.join(QStringLiteral("; ")));
        return out;
    }
    if (!problems.isEmpty())
        out.warnings << QStringLiteral("%1 shows in %2: %3").arg(shown, used.abbrev, problems.join(QStringLiteral("; ")));

    if (!options.psalmTitles)
        passage->verses.removeIf([](const Verse &v) { return v.verse == 0; });
    if (passage->verses.size() > kMaxScriptureVerses) {
        out.warnings << QStringLiteral("%1 is %2 verses long, so only the first %3 show.")
                            .arg(shown).arg(passage->verses.size()).arg(kMaxScriptureVerses);
        passage->verses.resize(kMaxScriptureVerses);
    }
    SplitOptions split;
    split.maxSize = mainStyle.maxSize;
    split.minSize = mainStyle.minSize;
    split.verseNumbers = options.verseNumbers;
    split.breaks = itempassage::breaks(item.passage);
    const QString attribution = used.attribution.toHtmlEscaped();
    const QList<PassageSlide> slides = options.attributionInPassage
        ? splitPassage(*passage, WithAttribution(measure, used.attribution), split)
        : splitPassage(*passage, measure, split);

    Song song;
    song.title = item.title.trimmed().isEmpty() ? formatReference(parsed.ranges) : item.title;
    song.defaultTemplate = builtInScriptureTemplateId();
    QHash<QString, int> starts;   // how many slides so far start with each verse
    for (int i = 0; i < slides.size(); ++i) {
        const PassageSlide &slide = slides[i];
        const QString label = formatReference(slideRanges(*passage, slide));
        Group g;
        // Named from the item and the verse it starts with (and which of the slides starting
        // there it is: a cut verse's later parts, or a verse the reference names twice), not
        // its place, so a re-split leaves the slides after a moved break as they were and
        // what's live keeps its place.
        const QString first = verseId(passage->verses[slide.verses[0].index]);
        g.id = QUuid::createUuidV5(item.id, QStringLiteral("%1/%2").arg(first).arg(starts[first]++));
        g.label = label;
        g.slides = {slide.text};
        g.regionText.insert(QStringLiteral("main"), styledSlide(*passage, slide, options));
        g.regionText.insert(QStringLiteral("reference"), label.toHtmlEscaped());
        if (options.attributionOnEverySlide || i == slides.size() - 1)
            g.regionText.insert(QStringLiteral("attribution"), attribution);
        song.groups << g;
    }
    out.song = song;
    out.translation = used.abbrev;
    out.verses = readingVerses(*passage, slides);
    return out;
}

} // namespace visualis
