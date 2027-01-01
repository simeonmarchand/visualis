#include "scripture/apibible.h"

#include "scripture/reference.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <optional>
#include <utility>

namespace visualis {

namespace {

// Paragraph styles (USX, https://ubsicap.github.io/usx/parastyles.html) whose text isn't part of a verse: titles,
// headings, references under them, Psalm 119's letters, and introductions. The request asks for none of them.
bool isHeading(const QString &style)
{
    static const QSet<QString> headings{
        "h", "toc", "id", "ide", "rem", "sts", "usfm", "mt", "mte", "ms", "mr", "s", "sr", "r", "rq", "sp", "sd", "qa",
        "cl", "cp", "cd", "imt", "imte", "is", "ip", "ipi", "im", "imi", "ipq", "imq", "ipr", "iq", "ib", "ili", "iot", "io", "iex", "ie",
    };
    QString name = style;
    while (!name.isEmpty() && name.back().isDigit())   // "s1", "mt2"
        name.chop(1);
    return headings.contains(name);
}

// Whether the style is a poetry line. "qa" is a heading, and "qs" (Selah) is a style inside a line.
bool isPoetry(const QString &style)
{
    return style.startsWith(QLatin1Char('q'));
}

// The markup tag for a style inside a paragraph, or empty when it has none.
QString markupTag(const QString &style)
{
    if (style == QLatin1String("wj"))
        return QStringLiteral("wj");   // words of Jesus
    if (style == QLatin1String("add"))
        return QStringLiteral("i");    // words the translators added
    if (style == QLatin1String("nd") || style == QLatin1String("sc"))
        return QStringLiteral("sc");   // the divine name
    return {};
}

// Visualis may change only these spaces. Any other space, such as a no-break or thin space, belongs to the text.
bool isPlainSpace(QChar c)
{
    return c == u' ' || c == u'\n' || c == u'\r' || c == u'\t';
}

// Builds a verse's text and markup word by word. A run of spaces becomes one space, or a line break where a poetry
// line starts. Spaces at the edge of a style go outside its tags.
class VerseWriter
{
public:
    void space() { m_gap = qMax(m_gap, Gap::Space); }
    void lineBreak() { m_gap = Gap::Line; }

    void append(const QString &words, const QStringList &tags)
    {
        for (const QChar c : words) {
            if (isPlainSpace(c)) {
                space();
                continue;
            }
            startCharacter(tags);
            m_text += c;
            if (c == u'&')
                m_markup += QLatin1String("&amp;");
            else if (c == u'<')
                m_markup += QLatin1String("&lt;");
            else if (c == u'>')
                m_markup += QLatin1String("&gt;");
            else
                m_markup += c;
        }
    }

    QString text() const { return m_text; }
    QString markup() const { return m_markup + closing(0); }

private:
    enum class Gap { None, Space, Line };

    void startCharacter(const QStringList &tags)
    {
        qsizetype same = 0;
        while (same < m_open.size() && same < tags.size() && m_open[same] == tags[same])
            ++same;
        m_markup += closing(same);
        if (m_gap != Gap::None && !m_text.isEmpty()) {
            m_text += u' ';
            m_markup += m_gap == Gap::Line ? QLatin1String("<br>") : QLatin1String(" ");
        }
        m_gap = Gap::None;
        for (qsizetype i = same; i < tags.size(); ++i)
            m_markup += u'<' + tags[i] + u'>';
        m_open = tags;
    }

    // The end tags of the open styles after the first `keep`.
    QString closing(qsizetype keep) const
    {
        QString out;
        for (qsizetype i = m_open.size(); i > keep; --i)
            out += QLatin1String("</") + m_open[i - 1] + u'>';
        return out;
    }

    QString m_text;
    QString m_markup;
    QStringList m_open;
    Gap m_gap = Gap::None;
};

// This is larger than any verse number. It stops a wrong number from adding millions of empty verses.
constexpr int kMaxVerse = 999;

// Reads "17", "17-18", or a part of a verse such as "17a".
std::optional<std::pair<int, int>> readVerseNumber(const QString &number)
{
    static const QRegularExpression pattern(QStringLiteral("^(\\d{1,3})[a-z]?(?:[-\\x{2013}](\\d{1,3})[a-z]?)?$"));
    const QRegularExpressionMatch m = pattern.match(number.trimmed());
    const int first = m.captured(1).toInt();
    const int last = m.hasCaptured(2) ? m.captured(2).toInt() : first;
    if (first < 1 || last < first || last > kMaxVerse)
        return std::nullopt;
    return std::pair{first, last};
}

class ChapterReader
{
public:
    ChapterReader(const QString &book, int chapter) : m_book(book), m_chapter(chapter) {}

    // The chapter's verses, or nothing when a verse number can't be read.
    QList<Verse> read(const QJsonArray &content)
    {
        for (const QJsonValue &block : content)
            readBlock(block.toObject());
        if (m_badNumber)
            return {};
        std::stable_sort(m_rows.begin(), m_rows.end(),
                         [](const Row &a, const Row &b) { return a.verse.verse < b.verse.verse; });
        QList<Verse> out;
        for (const Row &row : std::as_const(m_rows)) {
            Verse v = row.verse;
            v.text = row.words.text();
            v.markup = row.words.markup();
            v.missing = v.verse > 0 && v.text.isEmpty();
            // A number that the translation skips gets an empty verse, as in the bundled Bibles.
            if (!out.isEmpty() && out.last().verse > 0)
                for (int n = out.last().verseEnd + 1; n < v.verse; ++n)
                    out << Verse{m_book, m_chapter, n, n, false, {}, {}, true};
            out << v;
        }
        return out;
    }

private:
    struct Row {
        Verse verse;
        VerseWriter words;
        int block = 0;   // the last block that gave it words
    };

    static QString styleOf(const QJsonObject &tag)
    {
        return tag[QLatin1String("attrs")][QLatin1String("style")].toString();
    }

    void readBlock(const QJsonObject &block)
    {
        const QString style = styleOf(block);
        if (isHeading(style))
            return;
        ++m_block;
        m_poetry = isPoetry(style);
        m_title = style == QLatin1String("d");
        m_startsParagraph = !m_title && !m_poetry;
        readItems(block[QLatin1String("items")].toArray(), {});
    }

    void readItems(const QJsonArray &items, const QStringList &tags)
    {
        for (const QJsonValue &value : items) {
            const QJsonObject item = value.toObject();
            const QString name = item[QLatin1String("name")].toString();
            if (item[QLatin1String("type")].toString() == QLatin1String("text")) {
                append(item[QLatin1String("text")].toString(), item[QLatin1String("attrs")][QLatin1String("verseId")].toString(), tags);
            } else if (name == QLatin1String("verse")) {
                startVerse(item[QLatin1String("attrs")][QLatin1String("number")].toString());
            } else if (name != QLatin1String("note") && name != QLatin1String("chapter") && name != QLatin1String("figure")) {
                const QString style = styleOf(item);
                if (style == QLatin1String("qs") || name == QLatin1String("row"))   // "Selah" has a line of its own
                    m_newLine = true;
                m_newCell = m_newCell || name == QLatin1String("cell");
                QStringList inside = tags;
                if (const QString tag = markupTag(style); !tag.isEmpty() && !tags.contains(tag))
                    inside << tag;
                readItems(item[QLatin1String("items")].toArray(), inside);
            }
        }
    }

    void startVerse(const QString &number)
    {
        const auto verses = readVerseNumber(number);
        if (!verses) {
            m_badNumber = true;
            return;
        }
        ++m_numbersSeen;
        m_title = false;
        const bool paragraph = std::exchange(m_startsParagraph, false);
        m_current = rowWith(verses->first);
        if (m_current < 0) {
            m_current = m_rows.size();
            m_rows << Row{{m_book, m_chapter, verses->first, verses->second, paragraph}, {}, m_block};
        } else {   // another part of the same verse
            Row &row = m_rows[m_current];
            row.verse.verseEnd = qMax(row.verse.verseEnd, verses->second);
            row.words.space();
        }
    }

    // The row that has verse `n`, or -1.
    qsizetype rowWith(int n) const
    {
        for (qsizetype i = m_rows.size() - 1; i >= 0; --i)
            if (m_rows[i].verse.verse <= n && n <= m_rows[i].verse.verseEnd)
                return i;
        return -1;
    }

    // The verse that a text item names ("GEN.1.1", "GEN.1.1a", "ACT.1.2-ACT.1.3"), if it's in this chapter.
    std::optional<int> verseOf(const QString &verseId) const
    {
        const QString chapter = QStringLiteral("%1.%2.").arg(m_book).arg(m_chapter);
        if (!verseId.startsWith(chapter))
            return std::nullopt;
        const auto verses = readVerseNumber(verseId.mid(chapter.size()).section(u'-', 0, 0));
        return verses ? std::optional(verses->first) : std::nullopt;
    }

    void append(const QString &words, const QString &verseId, const QStringList &tags)
    {
        qsizetype at = m_current;
        if (m_title && m_numbersSeen == 0) {
            if (m_rows.isEmpty())
                m_rows << Row{{m_book, m_chapter, 0, 0, false}, {}, m_block};
            at = 0;
        } else if (const auto n = verseOf(verseId)) {
            if (const qsizetype named = rowWith(*n); named >= 0)
                at = named;
        }
        if (at < 0)   // before any verse, so not a verse's words
            return;
        Row &row = m_rows[at];
        const bool newLine = std::exchange(m_newLine, false);
        const bool newCell = std::exchange(m_newCell, false);   // also when it starts the line, so only its first words count
        if (newLine || (row.block != m_block && m_poetry))
            row.words.lineBreak();
        else if (newCell || row.block != m_block)
            row.words.space();
        row.block = m_block;
        row.words.append(words, tags);
    }

    const QString m_book;
    const int m_chapter;
    QList<Row> m_rows;
    qsizetype m_current = -1;         // the verse whose number came last
    int m_block = 0;                  // counts the paragraphs and poetry lines
    int m_numbersSeen = 0;
    bool m_poetry = false;            // in a poetry line
    bool m_title = false;             // in a psalm title
    bool m_startsParagraph = false;   // the next verse is the first thing in its paragraph
    bool m_newLine = false;           // the next words start a line
    bool m_newCell = false;           // the next words start a cell of a table
    bool m_badNumber = false;
};

// Collects what an answer's content is made of, without its text.
struct ContentParts {
    QSet<QString> keys, types, tags, styles, attributes;
    QString verseId;     // the first
    QString badNumber;   // describes the first verse number that can't be read
    int left = 20'000;   // items to look at

    // A name from the answer, or "?" when it might be something else.
    static QString name(const QString &word)
    {
        static const QRegularExpression pattern(QStringLiteral("^[A-Za-z][A-Za-z0-9_.:-]{0,23}$"));
        return pattern.match(word).hasMatch() ? word : QStringLiteral("?");
    }
    static QString names(const QStringList &words)
    {
        QStringList out;
        for (const QString &word : words)
            if (const QString n = name(word); !out.contains(n))
                out << n;
        out.sort();
        return out.size() > 20 ? out.first(20).join(u' ') + QStringLiteral(" …") : out.join(u' ');
    }
    // A reference or a number as it is. Anything that could be words is only counted.
    static QString code(const QString &value)
    {
        static const QRegularExpression pattern(QStringLiteral("^(?=.*\\d)[A-Z0-9a-c.:,\\x{2013}-]{1,20}$"));
        return pattern.match(value).hasMatch() ? u'"' + value + u'"' : QStringLiteral("%1 characters").arg(value.size());
    }

    // The same for a value that should be a string.
    static QString code(const QJsonValue &value)
    {
        switch (value.type()) {
        case QJsonValue::String:
            return code(value.toString());
        case QJsonValue::Undefined:
            return QStringLiteral("missing");
        case QJsonValue::Double:
            return QStringLiteral("a JSON number");
        default:
            return QStringLiteral("another JSON type");
        }
    }

    void add(const QJsonArray &items, int depth = 0)
    {
        for (const QJsonValue &value : items) {
            if (--left < 0 || depth > 20)
                return;
            const QJsonObject item = value.toObject();
            const QJsonObject attrs = item[QLatin1String("attrs")].toObject();
            const QString tag = item[QLatin1String("name")].toString();
            for (const QString &key : item.keys())
                keys << key;
            types << item[QLatin1String("type")].toString();
            if (!tag.isEmpty())
                tags << tag;
            if (const QString style = attrs[QLatin1String("style")].toString(); !style.isEmpty())
                styles << style;
            for (const QString &key : attrs.keys())
                attributes << key;
            if (verseId.isEmpty())
                verseId = attrs[QLatin1String("verseId")].toString();
            if (const QJsonValue number = attrs[QLatin1String("number")];
                tag == QLatin1String("verse") && badNumber.isEmpty() && !readVerseNumber(number.toString()))
                badNumber = code(number);
            add(item[QLatin1String("items")].toArray(), depth + 1);
        }
    }
};

// The string at `localKey` in `o`, or the string at `key` when there is none.
QString localOr(const QJsonObject &o, QLatin1String localKey, QLatin1String key)
{
    const QString local = o[localKey].toString().trimmed();
    return local.isEmpty() ? o[key].toString().trimmed() : local;
}

} // namespace

ApiBibleList parseApiBibleList(const QByteArray &json)
{
    const QJsonValue data = QJsonDocument::fromJson(json).object()[QLatin1String("data")];
    ApiBibleList out;
    if (!data.isArray()) {
        out.error = QStringLiteral("API.Bible's list of Bibles can't be read.");
        return out;
    }
    const QJsonArray entries = data.toArray();
    for (const QJsonValue &value : entries) {
        const QJsonObject o = value.toObject();
        const ApiBible bible{o[QLatin1String("id")].toString(),
                             localOr(o, QLatin1String("abbreviationLocal"), QLatin1String("abbreviation")),
                             localOr(o, QLatin1String("nameLocal"), QLatin1String("name")),
                             o[QLatin1String("copyright")].toString().trimmed()};
        if (bible.id.isEmpty() || bible.abbreviation.isEmpty() || bible.name.isEmpty())
            ++out.skipped;
        else
            out.bibles << bible;
    }
    return out;
}

ApiBibleChapter parseApiBibleChapter(const QByteArray &json, const QString &book, int chapter)
{
    const QString name = formatReference({VerseRange{book, chapter, {}, chapter, {}}});
    const auto failed = [&name](const QString &why) {
        return ApiBibleChapter{{}, 0, QStringLiteral("API.Bible's answer for %1 %2.").arg(name, why)};
    };
    const QJsonObject data = QJsonDocument::fromJson(json).object()[QLatin1String("data")].toObject();
    if (!data[QLatin1String("content")].isArray())
        return failed(QStringLiteral("can't be read"));
    if (data[QLatin1String("id")].toString() != QStringLiteral("%1.%2").arg(book).arg(chapter))
        return failed(QStringLiteral("is another chapter"));
    ChapterReader reader(book, chapter);
    const QList<Verse> verses = reader.read(data[QLatin1String("content")].toArray());
    if (verses.isEmpty() || verses.last().verse == 0)
        return failed(QStringLiteral("has no verses that can be read"));
    return {verses, data[QLatin1String("verseCount")].toInt(), {}};
}

QString describeApiBibleAnswer(const QByteArray &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject())
        return QStringLiteral("not JSON, %1 bytes").arg(json.size());
    const QJsonObject top = doc.object();
    const QJsonValue data = top[QLatin1String("data")];
    if (data.isArray())
        return QStringLiteral("data is a list of %1; the first has: %2").arg(data.toArray().size())
            .arg(ContentParts::names(data.toArray().first().toObject().keys()));
    if (!data.isObject())
        return QStringLiteral("top level: %1").arg(ContentParts::names(top.keys()));
    QStringList out{QStringLiteral("data: %1").arg(ContentParts::names(data.toObject().keys()))};
    if (const QJsonValue id = data[QLatin1String("id")]; !id.isUndefined())
        out << QStringLiteral("id: %1").arg(ContentParts::code(id));
    const QJsonValue content = data[QLatin1String("content")];
    if (content.isString())
        out << QStringLiteral("content is a string of %1 characters").arg(content.toString().size());
    else if (!content.isArray())
        out << QStringLiteral("content isn't a list");
    if (!content.isArray())
        return out.join(QStringLiteral("; "));
    ContentParts parts;
    parts.add(content.toArray());
    const qsizetype blocks = content.toArray().size();
    out << (blocks == 1 ? QStringLiteral("1 block") : QStringLiteral("%1 blocks").arg(blocks));
    for (const auto &[what, found] : {std::pair{"keys", parts.keys}, std::pair{"types", parts.types},
                                      std::pair{"names", parts.tags}, std::pair{"styles", parts.styles}, std::pair{"attributes", parts.attributes}})
        out << QStringLiteral("%1: %2").arg(QLatin1String(what), ContentParts::names(found.values()));
    if (!parts.verseId.isEmpty())
        out << QStringLiteral("first verseId: %1").arg(ContentParts::code(parts.verseId));
    if (!parts.badNumber.isEmpty())
        out << QStringLiteral("a number that can't be read: %1").arg(parts.badNumber);
    return out.join(QStringLiteral("; "));
}

} // namespace visualis
