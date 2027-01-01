#include "scripture/expansion.h"

#include "scripture/pairing.h"
#include "scripture/itempassage.h"
#include "scripture/reference.h"

#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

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
QString styledVerseNumber(const Verse &verse)
{
    return QStringLiteral("<font size=\"1\">%1</font>").arg(verseNumber(verse));
}

// A slide's passage as plain text, as the splitter writes it: "16 For God so loved… 17 …".
QString plainSlide(const Passage &passage, const PassageSlide &slide, const ScriptureOptions &options)
{
    QStringList parts;
    for (const SlideVerse &sv : slide.verses) {
        const Verse &verse = passage.verses[sv.index];
        QString shown;
        if (!sv.continued && verse.verse > 0 && (options.verseNumbers || verse.missing))
            shown = verseNumber(verse);
        if (!sv.text.isEmpty())
            shown += (shown.isEmpty() ? QString() : QStringLiteral(" ")) + sv.text;
        if (!shown.isEmpty())
            parts << shown;
    }
    return parts.join(QLatin1Char(' '));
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
            shown = styledVerseNumber(verse);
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

// Each verse, or part of one, on `slide`, the song's group `group`.
void addReadingVerses(QList<ReadingVerse> &out, const Passage &passage, const PassageSlide &slide, int group)
{
    for (int v = 0; v < slide.verses.size(); ++v) {
        const SlideVerse &sv = slide.verses[v];
        const Verse &verse = passage.verses[sv.index];
        out << ReadingVerse{verseId(verse), verseNumber(verse), sv.text, group, v == 0, sv.continued,
                            VerseRange{verse.book, verse.chapter, verse.verse, verse.chapter, verse.verseEnd}};
    }
}

bool option(const QJsonObject &o, const char *key, bool fallback)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isBool() ? v.toBool() : fallback;
}

// The reading's reference, or why it has none, in `warnings`.
std::optional<QList<VerseRange>> readReference(const ServiceItem &item, QStringList &warnings)
{
    const QString reference = readingReference(item);
    if (reference.isEmpty()) {
        warnings << QStringLiteral("The reading has no reference, so it has no slides.");
        return std::nullopt;
    }
    const ParsedReference parsed = parseReference(reference);
    if (!parsed.ok()) {
        warnings << QStringLiteral("Couldn't read the reference \"%1\": %2").arg(reference.left(80), parsed.error);
        return std::nullopt;
    }
    return parsed.ranges;
}

// Makes a scripture song's groups. Each is named from the item and the verse it starts with
// (and which of the slides starting there it is: a cut verse's later parts, or a verse the
// reference names twice), not its place, so a re-split leaves the slides after a moved break
// as they were and what's live keeps its place.
class GroupMaker
{
public:
    explicit GroupMaker(const QUuid &itemId) : m_itemId(itemId) {}

    // A group for `slide` of `passage`, labelled with its verses and, in alternating,
    // `translation`.
    Group make(const Passage &passage, const PassageSlide &slide, const QString &translation = {})
    {
        const QString label = formatReference(slideRanges(passage, slide));
        const QString first = verseId(passage.verses[slide.verses[0].index]);
        QString name = QStringLiteral("%1/%2").arg(first).arg(m_starts[first + QLatin1Char('/') + translation]++);
        if (!translation.isEmpty())
            name += QLatin1Char('/') + translation;
        Group g;
        g.id = QUuid::createUuidV5(m_itemId, name);
        g.label = translation.isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, translation);
        g.regionText.insert(kReferenceRegionId, label.toHtmlEscaped());
        return g;
    }

private:
    QUuid m_itemId;
    QHash<QString, int> m_starts;   // how many slides so far start with each verse
};

// Puts `attribution` in `region` of the groups at `indexes`: every one, or the last only.
void attribute(Song &song, const QList<int> &indexes, const QString &region, const QString &attribution,
               const ScriptureOptions &options)
{
    for (int k = 0; k < indexes.size(); ++k) {
        if (options.attributionOnEverySlide || k == indexes.size() - 1)
            song.groups[indexes[k]].regionText.insert(region, attribution.toHtmlEscaped());
    }
}

// Part `k` of `text`, cut at words in the same places along its length as `parts` cut the
// longer verse beside it, so the two stay side by side.
QString proportionalPart(const QString &text, const QStringList &parts, int k)
{
    qsizetype total = 0;
    QList<double> ends;   // where each part ends, as a fraction of the whole
    for (const QString &p : parts)
        ends << double(total += p.size());
    for (double &e : ends)
        e /= double(total);
    const QStringList words = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const double length = qMax<qsizetype>(1, text.simplified().size());
    QStringList mine;
    qsizetype at = 0;
    for (const QString &w : words) {
        const double middle = (at + w.size() / 2.0) / length;
        // The first word is always the first part's, so a verse doesn't look missing beside
        // a short first sentence.
        const auto part = at == 0 ? ends.cbegin()
                                  : std::find_if(ends.cbegin(), ends.cend(), [&](double e) { return middle < e; });
        at += w.size() + 1;
        if (std::min<qsizetype>(part - ends.cbegin(), ends.size() - 1) == k)
            mine << w;
    }
    return mine.join(QLatin1Char(' '));
}

} // namespace

QString readingReference(const ServiceItem &item)
{
    return (item.body.trimmed().isEmpty() ? item.title : item.body).trimmed();
}

void setReadingReference(ServiceItem &item, const ReadReference &read)
{
    Q_ASSERT(read.ok());
    const QString before = readingReference(item);
    // A title that named the old verses, in any spelling, changes to name the new verses. Any other
    // title is the operator's own, so it stays. The `title == before` check still matters when the
    // old reference can't be parsed.
    const QString title = item.title.trimmed();
    if (title.isEmpty() || title == before || sameVerses(title, before))
        item.title = read.display;
    itempassage::referenceChanged(item.passage, before, read.written);
    item.body = read.written;
}

ServiceItem newReading(const ReadReference &read, const QString &translation, const QString &churchDefault)
{
    ServiceItem item;
    item.kind = ServiceItem::Kind::Scripture;
    setReadingReference(item, read);
    if (!translation.isEmpty() && translation.compare(churchDefault, Qt::CaseInsensitive) != 0)
        itempassage::setTranslations(item.passage, {translation});
    return item;
}

QList<QStringList> readingTranslations(const QJsonObject &passage, const QString &churchDefault,
                                       const QString &fallback)
{
    QStringList chosen = itempassage::translations(passage);
    if (chosen.isEmpty())
        chosen = {churchDefault};
    else if (itempassage::layout(passage) == PassageLayout::Single)
        chosen.resize(1);
    QList<QStringList> out;
    for (const QString &abbrev : chosen) {
        QStringList tried{abbrev};
        if (!fallback.isEmpty() && abbrev.compare(fallback, Qt::CaseInsensitive) != 0)
            tried << fallback;
        out << tried;
    }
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
    out.secondColumn = tmpl.region(QStringLiteral("main_2")) != nullptr;
    out.secondAttribution = tmpl.region(QStringLiteral("attribution_2")) != nullptr;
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


namespace {

// A translation a reading shows, with its verses for each range of the reference.
struct Column {
    ScriptureTranslation translation;
    RangedVerses verses;
    qsizetype picked = 0;   // the entry of `shown` it shows for
    bool fromApiBible = false;
};

// Each translation shown: the first of its choices that has every range (one already shown
// isn't tried again), with a warning when that isn't the first. `lookUp(abbrev, range)` gives
// a range's verses. A translation none of whose choices has the passage is left out, and the
// warning says why each couldn't.
template<typename LookUp>
QList<Column> lookUpColumns(const QList<QList<ScriptureTranslation>> &shown, const QList<VerseRange> &ranges,
                            LookUp lookUp, QStringList &warnings)
{
    const QString reference = formatReference(ranges);
    QList<Column> columns;
    for (qsizetype picked = 0; picked < shown.size(); ++picked) {
        const QList<ScriptureTranslation> &choices = shown[picked];
        std::optional<Column> found;
        QStringList problems;
        for (const ScriptureTranslation &t : choices) {
            if (std::any_of(columns.cbegin(), columns.cend(),
                            [&](const Column &c) { return c.translation.abbrev == t.abbrev; })) {
                problems << QStringLiteral("%1 is already shown").arg(t.abbrev);
                continue;
            }
            Column c{t, {t.abbrev, {}}, picked};
            QString error;
            for (const VerseRange &range : ranges) {
                PassageResult r = lookUp(t.abbrev, range);
                if (!r.ok()) {
                    error = r.error;
                    break;
                }
                c.verses.ranges << r.passage.verses;
                c.fromApiBible = r.passage.fromApiBible;
            }
            if (error.isEmpty()) {
                found = c;
                break;
            }
            problems << error;
        }
        if (!found) {
            warnings << QStringLiteral("%1 can't be shown: %2")
                            .arg(reference, problems.isEmpty() ? QStringLiteral("no translation")
                                                               : problems.join(QStringLiteral("; ")));
            continue;
        }
        if (!problems.isEmpty())
            warnings << QStringLiteral("%1 shows in %2: %3")
                            .arg(reference, found->translation.abbrev, problems.join(QStringLiteral("; ")));
        columns << *found;
    }
    return columns;
}

// What every layout makes its groups with.
struct SongBuilder {
    const ScriptureOptions &options;
    const TextMeasure &measure;
    SplitOptions split;
    GroupMaker groups;
    Song song;
    QList<ReadingVerse> verses;   // the first translation's, for Reflow mode

    // `passage`'s slides, leaving room for `attribution` when it ends the passage.
    QList<PassageSlide> slides(const Passage &passage, const QString &attribution) const
    {
        return attribution.isEmpty() ? splitPassage(passage, measure, split)
                                     : splitPassage(passage, WithAttribution(measure, attribution), split);
    }
};

// Alternating: each of the first translation's slides, then the same verses in each other
// translation, split on their own. A verse cut across slides shows in the others after its
// last part.
void alternate(SongBuilder &b, const QList<Column> &columns, const QList<Passage> &passages)
{
    const auto inPassage = [&](qsizetype c) {
        return b.options.attributionInPassage ? columns[c].translation.attribution : QString();
    };
    QList<QList<int>> groupsOf(columns.size());   // each translation's groups, for its attribution
    const auto add = [&](qsizetype c, const Passage &passage, const PassageSlide &slide) {
        Group g = b.groups.make(passage, slide, columns[c].translation.abbrev);
        g.slides = {slide.text};
        g.regionText.insert(QStringLiteral("main"), styledSlide(passage, slide, b.options));
        groupsOf[c] << int(b.song.groups.size());
        b.song.groups << g;
    };

    const QList<PassageSlide> first = b.slides(passages[0], inPassage(0));
    for (qsizetype i = 0; i < first.size(); ++i) {
        add(0, passages[0], first[i]);
        addReadingVerses(b.verses, passages[0], first[i], groupsOf[0].last());
        const SlideVerse *continued =
            i + 1 < first.size() && first[i + 1].verses[0].continued ? &first[i + 1].verses[0] : nullptr;
        QList<int> rows;   // the verses that end on this slide
        for (const SlideVerse &sv : first[i].verses) {
            if (!continued || sv.index != continued->index)
                rows << sv.index;
        }
        if (rows.isEmpty())
            continue;
        for (qsizetype c = 1; c < columns.size(); ++c) {
            Passage chunk{passages[c].translation, passages[c].ranges, {}};
            for (int row : rows)
                chunk.verses << passages[c].verses[row];
            for (const PassageSlide &slide : b.slides(chunk, inPassage(c)))
                add(c, chunk, slide);
        }
    }
    for (qsizetype c = 0; c < columns.size(); ++c)
        attribute(b.song, groupsOf[c], QStringLiteral("attribution"), columns[c].translation.attribution, b.options);
}

// One translation, or side by side: a slide holds what the longer verse of each pair fits,
// and a verse cut across slides is cut in every column, the shorter at the same places.
void inColumns(SongBuilder &b, const QList<Column> &columns, const QList<Passage> &passages)
{
    Passage longest = passages[0];
    QList<qsizetype> longestFrom(longest.verses.size(), 0);   // the column each verse comes from
    for (qsizetype c = 1; c < passages.size(); ++c) {
        for (qsizetype i = 0; i < longest.verses.size(); ++i) {
            const Verse &v = passages[c].verses[i];
            if (v.text.size() > longest.verses[i].text.size()) {
                longest.verses[i] = Verse{v.book, v.chapter, v.verse, v.verseEnd, passages[0].verses[i].paragraph,
                                          v.text, v.markup, v.missing};
                longestFrom[i] = c;
            }
        }
    }
    // The attributions that end their column, where the template has no region for them.
    QString measured = b.options.attributionInPassage ? columns[0].translation.attribution : QString();
    if (columns.size() > 1 && !b.options.secondAttribution
        && columns[1].translation.attribution.size() > measured.size())
        measured = columns[1].translation.attribution;
    const QList<PassageSlide> slides = b.slides(longest, measured);

    QHash<int, QStringList> parts;   // each verse's parts, as the longer column has them
    for (const PassageSlide &slide : slides) {
        for (const SlideVerse &sv : slide.verses)
            parts[sv.index] << sv.text;
    }
    QHash<int, int> partsShown;
    const QStringList mainRegions{QStringLiteral("main"), QStringLiteral("main_2")};
    const QStringList attributionRegions{QStringLiteral("attribution"), QStringLiteral("attribution_2")};
    QList<int> made;
    for (const PassageSlide &slide : slides) {
        QList<PassageSlide> perColumn(columns.size());
        for (const SlideVerse &sv : slide.verses) {
            const int part = partsShown[sv.index]++;
            const QStringList &cut = parts[sv.index];
            for (qsizetype c = 0; c < columns.size(); ++c) {
                const QString &text = passages[c].verses[sv.index].text;
                perColumn[c].verses << SlideVerse{sv.index,
                                                  c == longestFrom[sv.index] ? sv.text
                                                  : cut.size() == 1          ? text
                                                                             : proportionalPart(text, cut, part),
                                                  sv.continued};
            }
        }
        Group g = b.groups.make(passages[0], perColumn[0]);
        addReadingVerses(b.verses, passages[0], perColumn[0], int(b.song.groups.size()));
        QStringList plain;
        for (qsizetype c = 0; c < columns.size(); ++c) {
            plain << plainSlide(passages[c], perColumn[c], b.options);
            g.regionText.insert(mainRegions[c], styledSlide(passages[c], perColumn[c], b.options));
        }
        g.slides = {plain.join(QLatin1Char('\n'))};
        made << int(b.song.groups.size());
        b.song.groups << g;
    }
    for (qsizetype c = 0; c < columns.size(); ++c)
        attribute(b.song, made, attributionRegions[c], columns[c].translation.attribution, b.options);
}

} // namespace

ScriptureExpansion expandScripture(const ServiceItem &item, VerseSource &source,
                                   const QList<ScriptureTranslation> &translations, const ScriptureOptions &options,
                                   const RegionStyle &mainStyle, const TextMeasure &measure)
{
    return expandScripture(item, source, {translations}, PassageLayout::Single, options, mainStyle, measure);
}

ScriptureExpansion expandScripture(const ServiceItem &item, VerseSource &source,
                                   const QList<QList<ScriptureTranslation>> &shown, PassageLayout layout,
                                   const ScriptureOptions &options, const RegionStyle &mainStyle,
                                   const TextMeasure &measure)
{
    ScriptureExpansion out;
    const std::optional<QList<VerseRange>> ranges = readReference(item, out.warnings);
    if (!ranges)
        return out;

    // One translation is read as it numbers its verses; more than one in the numbering most
    // use, so they pair.
    const bool single = layout == PassageLayout::Single;
    QList<Column> columns;
    if (single) {
        columns = lookUpColumns(shown.mid(0, 1), *ranges, [&](const QString &abbrev, const VerseRange &range) {
            return source.verses(abbrev, {range});
        }, out.warnings);
    } else {
        columns = lookUpColumns(shown, *ranges, [&](const QString &abbrev, const VerseRange &range) {
            return pairableVerses(source, abbrev, range);
        }, out.warnings);
    }
    if (columns.isEmpty())
        return out;
    // One translation left shows as one, across the whole screen.
    if (columns.size() == 1)
        layout = PassageLayout::Single;
    if (layout == PassageLayout::SideBySide && !options.secondColumn) {
        out.warnings << QStringLiteral("Its template has no second column (main_2), so the translations alternate.");
        layout = PassageLayout::Alternating;
    }
    // Side by side has two columns; a translation after them stood in for one that couldn't
    // show, or isn't shown.
    if (layout == PassageLayout::SideBySide && columns.size() > 2) {
        QStringList left;
        for (qsizetype c = 2; c < columns.size(); ++c)
            left << columns[c].translation.abbrev;
        out.warnings << QStringLiteral("Side by side shows two translations, so %1 isn't shown.")
                            .arg(left.join(QStringLiteral(", ")));
        columns.resize(2);
    }
    for (Column &c : columns) {
        for (QList<Verse> &verses : c.verses.ranges) {
            if (!options.psalmTitles)
                verses.removeIf([](const Verse &v) { return v.verse == 0; });
        }
    }
    QList<Passage> passages;
    if (single) {
        passages = {Passage{columns[0].translation.abbrev, *ranges, {}}};
        for (const QList<Verse> &verses : columns[0].verses.ranges)
            passages[0].verses << verses;
    } else {
        QList<RangedVerses> verses;
        for (const Column &c : columns)
            verses << c.verses;
        passages = pairVerses(verses, *ranges);
    }
    const QString reference = formatReference(*ranges);
    if (!single) {
        // A range into the next chapter, such as "John 3:40-4:3", may start past the end of its
        // first chapter in every translation. pairableVerses then returns it without that chapter.
        // Report this, as a single translation's lookup does. A range inside one chapter finds no
        // verses and reports the lookup's error. In "reaches", a merged verse that covers the start
        // counts. An end past a chapter's end stops at the last verse with no note (#340).
        for (const VerseRange &r : *ranges) {
            if (r.startVerse && r.endChapter > r.startChapter
                && std::none_of(passages[0].verses.cbegin(), passages[0].verses.cend(), [&](const Verse &v) {
                       return v.book == r.book && v.chapter == r.startChapter
                              && qMax(v.verse, v.verseEnd) >= *r.startVerse;
                   }))
                out.leftOut << QStringLiteral("%1 starts past the end of %2 in every translation shown, so none of "
                                              "%2 shows.")
                                   .arg(formatReference({r}),
                                        formatReference({VerseRange{r.book, r.startChapter, {}, r.startChapter, {}}}));
        }
    }
    // Alternating shows each verse once per translation, so they share the cap and the song
    // stays within songlimits' groups.
    const qsizetype cap = layout == PassageLayout::Alternating ? kMaxScriptureVerses / columns.size()
                                                                 : kMaxScriptureVerses;
    if (passages[0].verses.size() > cap) {
        out.leftOut << QStringLiteral("%1 is %2 verses long, so only the first %3 show.")
                           .arg(reference).arg(passages[0].verses.size()).arg(cap);
        for (Passage &p : passages)
            p.verses.resize(cap);
    }

    out.warnings << out.leftOut;

    SongBuilder b{options, measure, {}, GroupMaker(item.id), {}};
    b.split.maxSize = mainStyle.maxSize;
    b.split.minSize = mainStyle.minSize;
    b.split.verseNumbers = options.verseNumbers;
    b.split.breaks = itempassage::breaks(item.passage);
    b.song.title = item.title.trimmed().isEmpty() ? reference : item.title;
    b.song.defaultTemplate = layout == PassageLayout::SideBySide ? builtInSideBySideScriptureTemplateId()
                                                                   : builtInScriptureTemplateId();
    if (layout == PassageLayout::Alternating)
        alternate(b, columns, passages);
    else
        inColumns(b, columns, passages);
    out.song = b.song;
    out.translations = QStringList(shown.size());
    for (const Column &c : columns)
        out.translations[c.picked] = c.translation.abbrev;
    out.verses = b.verses;
    out.attribution = columns[0].translation.attribution;
    out.fromApiBible = columns[0].fromApiBible;
    return out;
}

} // namespace visualis
