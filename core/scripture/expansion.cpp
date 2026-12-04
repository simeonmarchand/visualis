#include "scripture/expansion.h"

#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <limits>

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

// "16", or "19–20" for a merged verse.
QString plainVerseNumber(const Verse &verse)
{
    return verse.verseEnd > verse.verse ? QStringLiteral("%1–%2").arg(verse.verse).arg(verse.verseEnd)
                                        : QString::number(verse.verse);
}

// The number a slide shows before a verse, smaller than the text: StyledText has no superscript.
QString verseNumber(const Verse &verse)
{
    return QStringLiteral("<font size=\"1\">%1</font>").arg(plainVerseNumber(verse));
}

// A slide's passage as plain text, as the splitter writes it: "16 For God so loved… 17 …".
QString plainSlide(const Passage &passage, const PassageSlide &slide, const ScriptureOptions &options)
{
    QStringList parts;
    for (const SlideVerse &sv : slide.verses) {
        const Verse &verse = passage.verses[sv.index];
        QString shown;
        if (!sv.continued && verse.verse > 0 && (options.verseNumbers || verse.missing))
            shown = plainVerseNumber(verse);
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

bool option(const QJsonObject &o, const char *key, bool fallback)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isBool() ? v.toBool() : fallback;
}

// The reading's reference, or why it has none, in `warnings`.
std::optional<QList<VerseRange>> readReference(const ServiceItem &item, QStringList &warnings)
{
    const QString reference = (item.body.trimmed().isEmpty() ? item.title : item.body).trimmed();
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
        g.regionText.insert(QStringLiteral("reference"), label.toHtmlEscaped());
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

// Verses a translation numbers apart from most (spike finding 5): WEB has Romans 16:25-27,
// the closing doxology, at 14:24-26, and keeps 16:25 as an empty verse.
struct MovedVerses {
    const char *book;
    int chapter, verse;       // where the translation has them
    int toChapter, toVerse;   // where most translations have them
    int count;
};
constexpr MovedVerses kMovedVerses[] = {{"ROM", 14, 24, 16, 25, 3}};

bool covers(const VerseRange &r, int chapter, int verse)
{
    const bool fromStart = chapter > r.startChapter || (chapter == r.startChapter && verse >= r.startVerse.value_or(0));
    const bool toEnd = chapter < r.endChapter
        || (chapter == r.endChapter && verse <= r.endVerse.value_or(std::numeric_limits<int>::max()));
    return fromStart && toEnd;
}

// The verses of `range` in `translation`, numbered as most translations number them, so they
// pair by number with another translation's. A translation is taken to have moved verses
// when it has text where they were moved from; only a range near them costs that lookup.
PassageResult pairableVerses(VerseSource &source, const QString &translation, const VerseRange &range)
{
    for (const MovedVerses &m : kMovedVerses) {
        if (range.book != QLatin1String(m.book))
            continue;
        QList<int> wanted;   // the moved verses the range names, by their place in the move
        bool namesOldPlace = false;
        for (int k = 0; k < m.count; ++k) {
            if (covers(range, m.toChapter, m.toVerse + k))
                wanted << k;
            namesOldPlace = namesOldPlace || covers(range, m.chapter, m.verse + k);
        }
        if (wanted.isEmpty() && !namesOldPlace)
            continue;
        const PassageResult probe = source.verses(translation, {VerseRange{range.book, m.chapter, m.verse, m.chapter, m.verse}});
        if (!probe.ok() || probe.passage.verses.isEmpty() || probe.passage.verses[0].missing)
            continue;

        PassageResult out{Passage{translation, {range}, {}}, {}};
        // The rest of the range, short of where the moved verses would be: the translation
        // has no verses there, or an empty one.
        VerseRange rest = range;
        if (rest.endChapter == m.toChapter && rest.endVerse.value_or(std::numeric_limits<int>::max()) >= m.toVerse)
            rest.endVerse = m.toVerse - 1;
        if (!(rest.startChapter == rest.endChapter && rest.startVerse.value_or(1) > rest.endVerse.value_or(0))) {
            PassageResult r = source.verses(translation, {rest});
            if (!r.ok())
                return r;
            r.passage.verses.removeIf([&](const Verse &v) {
                return v.chapter == m.chapter && v.verse >= m.verse && v.verse < m.verse + m.count;
            });
            out.passage.verses = r.passage.verses;
        }
        if (!wanted.isEmpty()) {
            PassageResult moved = source.verses(
                translation, {VerseRange{range.book, m.chapter, m.verse + wanted.first(), m.chapter, m.verse + wanted.last()}});
            if (!moved.ok())
                return moved;
            for (Verse v : moved.passage.verses) {
                v.chapter = m.toChapter;
                v.verse += m.toVerse - m.verse;
                v.verseEnd += m.toVerse - m.verse;
                out.passage.verses << v;
            }
        }
        if (out.passage.verses.isEmpty())
            out.error = QStringLiteral("%1 numbers %2 apart from most translations.").arg(translation, formatReference({range}));
        return out;
    }
    return source.verses(translation, {range});
}

// A translation a reading shows, with its verses for each range of the reference.
struct Column {
    ScriptureTranslation translation;
    QList<QList<Verse>> ranges;
};

// The verses of one row of a pairing, as one: a gap when there are none, merged when the
// row spans verses another translation merges.
Verse cell(const QList<Verse> &verses, const QString &book, int chapter, int from, int to)
{
    if (verses.isEmpty())
        return Verse{book, chapter, from, to, false, {}, {}, from > 0};
    Verse out = verses[0];
    for (qsizetype i = 1; i < verses.size(); ++i) {
        const Verse &v = verses[i];
        out.verseEnd = qMax(out.verseEnd, v.verseEnd);
        for (auto [into, part] : {std::pair{&out.text, v.text}, std::pair{&out.markup, v.markup}}) {
            if (!part.isEmpty())
                *into += (into->isEmpty() ? QString() : QStringLiteral(" ")) + part;
        }
        out.missing = out.missing && v.missing;
    }
    return out;
}

// The columns' passages, each with one verse per row: verses pair by number, a verse a
// translation leaves out is a gap, and a row spans whatever a translation merges.
QList<Passage> paired(const QList<Column> &columns, const QList<VerseRange> &ranges)
{
    QList<Passage> out;
    for (const Column &c : columns)
        out << Passage{c.translation.abbrev, ranges, {}};
    for (qsizetype r = 0; r < ranges.size(); ++r) {
        QList<qsizetype> next(columns.size(), 0);
        const auto head = [&](qsizetype c) -> const Verse * {
            const QList<Verse> &verses = columns[c].ranges[r];
            return next[c] < verses.size() ? &verses[next[c]] : nullptr;
        };
        for (;;) {
            const Verse *earliest = nullptr;
            for (qsizetype c = 0; c < columns.size(); ++c) {
                const Verse *v = head(c);
                if (v && (!earliest || std::pair{v->chapter, v->verse} < std::pair{earliest->chapter, earliest->verse}))
                    earliest = v;
            }
            if (!earliest)
                break;
            const int chapter = earliest->chapter, from = earliest->verse;
            int to = from;
            QList<QList<Verse>> cells(columns.size());
            for (bool grew = true; grew;) {
                grew = false;
                for (qsizetype c = 0; c < columns.size(); ++c) {
                    for (const Verse *v = head(c); v && v->chapter == chapter && v->verse <= to; v = head(c)) {
                        cells[c] << *v;
                        to = qMax(to, qMax(v->verse, v->verseEnd));
                        ++next[c];
                        grew = true;
                    }
                }
            }
            for (qsizetype c = 0; c < columns.size(); ++c)
                out[c].verses << cell(cells[c], ranges[r].book, chapter, from, to);
        }
    }
    return out;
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
        at += w.size() + 1;
        const auto part = std::find_if(ends.cbegin(), ends.cend(), [&](double e) { return middle < e; });
        if (std::min<qsizetype>(part - ends.cbegin(), ends.size() - 1) == k)
            mine << w;
    }
    return mine.join(QLatin1Char(' '));
}

} // namespace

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

ScriptureExpansion expandScripture(const ServiceItem &item, VerseSource &source,
                                   const QList<ScriptureTranslation> &translations, const ScriptureOptions &options,
                                   const RegionStyle &mainStyle, const TextMeasure &measure)
{
    return expandScripture(item, source, {translations}, ScriptureLayout::Single, options, mainStyle, measure);
}

ScriptureExpansion expandScripture(const ServiceItem &item, VerseSource &source,
                                   const QList<QList<ScriptureTranslation>> &shown, ScriptureLayout layout,
                                   const ScriptureOptions &options, const RegionStyle &mainStyle,
                                   const TextMeasure &measure)
{
    ScriptureExpansion out;
    const std::optional<QList<VerseRange>> ranges = readReference(item, out.warnings);
    if (!ranges)
        return out;
    const QString reference = formatReference(*ranges);
    if (layout == ScriptureLayout::SideBySide && !options.secondColumn) {
        out.warnings << QStringLiteral("Its template has no second column (main_2), so the translations alternate.");
        layout = ScriptureLayout::Alternating;
    }

    // Each translation shown: the first of its list that has the passage, and why the ones
    // before it didn't. One translation is looked up as it numbers its verses; more than one
    // in the numbering most use, so they pair.
    const bool single = layout == ScriptureLayout::Single;
    QList<Column> columns;
    for (const QList<ScriptureTranslation> &choices : single ? shown.mid(0, 1) : shown) {
        std::optional<Column> found;
        QStringList problems;
        for (const ScriptureTranslation &t : choices) {
            if (std::any_of(columns.cbegin(), columns.cend(),
                            [&](const Column &c) { return c.translation.abbrev == t.abbrev; }))
                continue;
            Column c{t, {}};
            QString error;
            if (single) {
                PassageResult r = source.verses(t.abbrev, *ranges);
                error = r.error;
                c.ranges = {r.passage.verses};
            } else {
                for (const VerseRange &range : *ranges) {
                    PassageResult r = pairableVerses(source, t.abbrev, range);
                    if (!r.ok()) {
                        error = r.error;
                        break;
                    }
                    c.ranges << r.passage.verses;
                }
            }
            if (error.isEmpty()) {
                found = c;
                break;
            }
            problems << error;
        }
        if (!found) {
            out.warnings << QStringLiteral("%1 can't be shown: %2")
                                .arg(reference, problems.isEmpty() ? QStringLiteral("no translation")
                                                                   : problems.join(QStringLiteral("; ")));
            continue;
        }
        if (!problems.isEmpty())
            out.warnings << QStringLiteral("%1 shows in %2: %3")
                                .arg(reference, found->translation.abbrev, problems.join(QStringLiteral("; ")));
        columns << *found;
    }
    if (columns.isEmpty())
        return out;

    for (Column &c : columns) {
        for (QList<Verse> &verses : c.ranges) {
            if (!options.psalmTitles)
                verses.removeIf([](const Verse &v) { return v.verse == 0; });
        }
    }
    QList<Passage> passages;
    if (single)
        passages = {Passage{columns[0].translation.abbrev, *ranges, columns[0].ranges[0]}};
    else
        passages = paired(columns, *ranges);
    if (passages[0].verses.size() > kMaxScriptureVerses) {
        out.warnings << QStringLiteral("%1 is %2 verses long, so only the first %3 show.")
                            .arg(reference).arg(passages[0].verses.size()).arg(kMaxScriptureVerses);
        for (Passage &p : passages)
            p.verses.resize(kMaxScriptureVerses);
    }

    SplitOptions split;
    split.maxSize = mainStyle.maxSize;
    split.minSize = mainStyle.minSize;
    split.verseNumbers = options.verseNumbers;
    // Splits leaving room for `attribution` when it ends the passage.
    const auto splitWith = [&](const Passage &passage, const QString &attribution) {
        return attribution.isEmpty() ? splitPassage(passage, measure, split)
                                     : splitPassage(passage, WithAttribution(measure, attribution), split);
    };
    const auto attributionInPassage = [&](qsizetype column) {
        const bool inPassage = column == 0 ? options.attributionInPassage : !options.secondAttribution;
        return inPassage ? columns[column].translation.attribution : QString();
    };

    Song song;
    song.title = item.title.trimmed().isEmpty() ? reference : item.title;
    song.defaultTemplate = layout == ScriptureLayout::SideBySide ? builtInSideBySideScriptureTemplateId()
                                                                 : builtInScriptureTemplateId();
    GroupMaker groups(item.id);
    QList<QList<int>> groupsOf(columns.size());   // each column's groups, for its attribution

    if (layout == ScriptureLayout::Alternating) {
        // The first translation's slides, each followed by the same verses in the others.
        for (const PassageSlide &slide : splitWith(passages[0], attributionInPassage(0))) {
            QList<int> rows;   // the verses that start on this slide
            for (qsizetype c = 0; c < columns.size(); ++c) {
                QList<PassageSlide> slides{slide};
                Passage passage = passages[c];
                if (c > 0) {
                    if (rows.isEmpty())
                        break;
                    passage.verses.clear();
                    for (int row : rows)
                        passage.verses << passages[c].verses[row];
                    slides = splitWith(passage, options.attributionInPassage ? columns[c].translation.attribution
                                                                             : QString());
                }
                for (const PassageSlide &s : slides) {
                    Group g = groups.make(passage, s, columns[c].translation.abbrev);
                    g.slides = {s.text};
                    g.regionText.insert(QStringLiteral("main"), styledSlide(passage, s, options));
                    groupsOf[c] << int(song.groups.size());
                    song.groups << g;
                }
                if (c == 0) {
                    for (const SlideVerse &sv : slide.verses) {
                        if (!sv.continued)
                            rows << sv.index;
                    }
                }
            }
        }
        for (qsizetype c = 0; c < columns.size(); ++c)
            attribute(song, groupsOf[c], QStringLiteral("attribution"), columns[c].translation.attribution, options);
        out.song = song;
        return out;
    }

    // Single, or side by side: one slide holds what the longer verse of each pair fits.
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
    QString measured = attributionInPassage(0);
    if (columns.size() > 1 && attributionInPassage(1).size() > measured.size())
        measured = attributionInPassage(1);
    const QList<PassageSlide> slides = splitWith(longest, measured);

    // A verse cut across slides is cut in every column, the shorter at the same places.
    QHash<int, QStringList> parts;
    for (const PassageSlide &slide : slides) {
        for (const SlideVerse &sv : slide.verses)
            parts[sv.index] << sv.text;
    }
    QHash<int, int> partsShown;
    const QStringList mainRegions{QStringLiteral("main"), QStringLiteral("main_2")};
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
        Group g = groups.make(passages[0], perColumn[0]);
        QStringList plain;
        for (qsizetype c = 0; c < columns.size(); ++c) {
            plain << plainSlide(passages[c], perColumn[c], options);
            g.regionText.insert(mainRegions[c], styledSlide(passages[c], perColumn[c], options));
            groupsOf[c] << int(song.groups.size());
        }
        g.slides = {plain.join(QLatin1Char('\n'))};
        song.groups << g;
    }
    attribute(song, groupsOf[0], QStringLiteral("attribution"), columns[0].translation.attribution, options);
    if (columns.size() > 1 && options.secondAttribution) {
        attribute(song, groupsOf[1], QStringLiteral("attribution_2"), columns[1].translation.attribution, options);
    } else if (columns.size() > 1) {
        // No region for it, so it ends the second column, as liveItem does for the first.
        out.warnings << QStringLiteral("Its template has no second attribution region (attribution_2), so %1's "
                                       "attribution shows at the end of its text.").arg(columns[1].translation.abbrev);
        attribute(song, groupsOf[1], QStringLiteral("attribution_2"), columns[1].translation.attribution, options);
        for (Group &g : song.groups) {
            const QString attribution = g.regionText.take(QStringLiteral("attribution_2"));
            if (!attribution.isEmpty())
                g.regionText[QStringLiteral("main_2")] += QStringLiteral("<br>") + attribution;
        }
    }
    out.song = song;
    return out;
}

} // namespace visualis
