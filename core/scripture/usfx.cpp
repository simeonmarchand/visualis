#include "scripture/usfx.h"

#include "scripture/books.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>

#include <optional>
#include <utility>

namespace visualis {

namespace {

// Elements whose content is dropped: footnotes, cross-references, headings, metadata.
const QSet<QStringView> &skipped()
{
    static const QSet<QStringView> s{u"f", u"fe", u"x", u"s", u"toc", u"id", u"h", u"ide", u"rem",
                                     u"fig", u"languageCode", u"periph", u"generated"};
    return s;
}

// Formatting kept in markup: element -> tag.
QString markupTag(QStringView element)
{
    if (element == u"wj")
        return QStringLiteral("wj");   // words of Jesus
    if (element == u"add")
        return QStringLiteral("i");    // words the translators added (KJV italics)
    if (element == u"nd")
        return QStringLiteral("sc");   // the divine name in small caps
    return {};
}

// Paragraph styles that are titles, not the start of a paragraph of text. "r" is a line of
// parallel references under a heading (BSB).
bool startsParagraph(QStringView style)
{
    static const QSet<QStringView> titles{u"mt", u"mt1", u"mt2", u"ms", u"ms1", u"mr", u"cl", u"r"};
    return !titles.contains(style);
}

const QChar kPilcrow(0x00B6);

QString plain(const QString &raw)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    static const QRegularExpression beforePunctuation(QStringLiteral(" ([,.;:!?\\x{2019}\\x{201D})])"));
    QString t = raw;
    t.replace(space, QStringLiteral(" "));
    t = t.trimmed();
    t.replace(beforePunctuation, QStringLiteral("\\1"));
    return t;
}

QString tidyMarkup(const QString &raw)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    static const QRegularExpression aroundBreak(QStringLiteral("\\s*<br>\\s*"));
    static const QRegularExpression afterOpen(QStringLiteral("<(wj|i|sc)> "));
    static const QRegularExpression beforeClose(QStringLiteral(" </(wj|i|sc)>"));
    static const QRegularExpression empty(QStringLiteral("<(wj|i|sc)></\\1>"));
    static const QRegularExpression rejoined(QStringLiteral("</(wj|i|sc)>( ?)<\\1>"));   // a span split by a footnote
    static const QRegularExpression beforePunctuation(QStringLiteral(" ([,.;:!?\\x{2019}\\x{201D})])"));
    QString m = raw;
    m.replace(space, QStringLiteral(" "));
    // A space at the edge of a span moves outside it: "<wj> For" is " <wj>For", "red </wj>said"
    // is "red</wj> said". Nested spans need more than one pass.
    for (QString before; before != m;) {
        before = m;
        m.replace(afterOpen, QStringLiteral(" <\\1>"));
        m.replace(beforeClose, QStringLiteral("</\\1> "));
    }
    m.replace(space, QStringLiteral(" "));
    m = m.trimmed();
    m.replace(aroundBreak, QStringLiteral("<br>"));
    while (m.startsWith(QLatin1String("<br>")))
        m.remove(0, 4);
    while (m.endsWith(QLatin1String("<br>")))
        m.chop(4);
    m.replace(empty, QString());
    m.replace(rejoined, QStringLiteral("\\2"));
    m.replace(beforePunctuation, QStringLiteral("\\1"));
    return m;
}

// Larger than any chapter or verse number, so that a wrong number can't fill in millions of verses.
constexpr int kMaxNumber = 999;
// Deeper nesting of elements than any Bible has. Each verse opens the spans around it again.
constexpr qsizetype kMaxDepth = 100;

// Reads "5a" as 5.
QStringView withoutPartLetter(QStringView number)
{
    const bool lettered = number.size() > 1 && number.back() >= u'a' && number.back() <= u'z'
                          && number[number.size() - 2].isDigit();
    return lettered ? number.chopped(1) : number;
}

class Importer
{
public:
    explicit Importer(const UsfxOptions &options) : m_options(options) {}

    UsfxImport run(QIODevice &in)
    {
        QXmlStreamReader xml(&in);
        while (!xml.atEnd() && m_error.isEmpty()) {
            checkStop(xml);
            switch (xml.readNext()) {
            case QXmlStreamReader::StartElement:
                start(xml);
                break;
            case QXmlStreamReader::EndElement:
                end(xml.name());
                break;
            case QXmlStreamReader::Characters:
                append(xml);
                break;
            case QXmlStreamReader::DTD:   // its entities could expand a small file into gigabytes
                fail(xml, QStringLiteral("it declares a DTD, which a USFX Bible doesn't"));
                break;
            default:
                break;
            }
            checkSizes(xml);
        }
        if (m_error.isEmpty() && xml.hasError())
            fail(xml, QStringLiteral("the file isn't whole, or is damaged (%1)").arg(xml.errorString()));
        if (m_error.isEmpty())
            flush();
        UsfxImport out;
        if (m_error.isEmpty() && !fillGaps(out.verses))
            m_error = tooManyVerses();
        if (!m_error.isEmpty()) {
            out.verses.clear();
            out.error = m_error;
            return out;
        }
        out.droppedPieces = m_dropped;
        return out;
    }

private:
    // Some translations leave a verse out by skipping its number (BSB has no marker for Acts
    // 8:37). Each skipped number inside a chapter gets an empty row, as a verse left out with a
    // marker does, so lookups and side-by-side pairing see the gap.
    // Returns false when that makes more than maxVerses.
    bool fillGaps(QList<UsfxVerse> &out) const
    {
        out.reserve(m_rows.size());
        const UsfxVerse *previous = nullptr;   // the last verse row (not a title)
        for (const UsfxVerse &row : m_rows) {
            if (row.verse > 0) {
                if (previous && previous->book == row.book && previous->chapter == row.chapter)
                    for (int v = previous->verseEnd + 1; v < row.verse; ++v)
                        out << UsfxVerse{row.book, row.chapter, v, v};
                previous = &row;
            }
            out << row;
            if (out.size() > m_options.maxVerses)
                return false;
        }
        return true;
    }

    QString tooManyVerses() const { return QStringLiteral("it has more than %1 verses").arg(m_options.maxVerses); }

    void checkStop(QXmlStreamReader &xml)
    {
        if (m_options.stop && *m_options.stop)
            fail(xml, QStringLiteral("stopped"));
    }

    void checkDepth(QXmlStreamReader &xml, qsizetype depth)
    {
        if (depth > kMaxDepth)
            fail(xml, QStringLiteral("it has too many elements inside each other"));
    }

    void checkSizes(QXmlStreamReader &xml)
    {
        if (m_rows.size() > m_options.maxVerses)
            fail(xml, tooManyVerses());
        checkDepth(xml, m_open.size());
        if (m_markup.size() > maxMarkupLength())
            fail(xml, tooLong(openVerse()));
    }

    // The markup escapes characters and adds tags to the text.
    qint64 maxMarkupLength() const { return 1024 + qint64(m_options.maxVerseLength) * 8; }
    // The verse being read, or 0 in a title.
    int openVerse() const { return !m_title && m_verse ? m_verse->first : 0; }

    // As skipCurrentElement(), but it stops when asked and at the depth limit.
    void skip(QXmlStreamReader &xml)
    {
        for (qsizetype depth = 1; depth > 0 && !xml.atEnd() && m_error.isEmpty();) {
            checkStop(xml);
            xml.readNext();
            if (xml.isStartElement())
                checkDepth(xml, m_open.size() + ++depth);
            else if (xml.isEndElement())
                --depth;
        }
    }

    QString tooLong(int verse) const
    {
        return QStringLiteral("%1 %2:%3 is longer than %4 characters")
            .arg(m_book).arg(m_chapter).arg(verse).arg(m_options.maxVerseLength);
    }

    bool inText() const { return m_verse || m_title; }

    void start(QXmlStreamReader &xml)
    {
        const QStringView tag = xml.name();
        const QXmlStreamAttributes attrs = xml.attributes();
        if (tag == u"book") {
            flush();
            m_verse.reset();
            m_book = attrs.value(u"id").toString();
            m_chapter = 0;
            m_pendingParagraph = false;   // an introduction's paragraphs don't carry into the text
            if (m_options.canonOnly && !scriptureBookByCode(m_book)) {
                skip(xml);
                return;
            }
        } else if (tag == u"c") {
            flush();
            m_verse.reset();
            bool ok = false;
            m_chapter = attrs.value(u"id").toInt(&ok);
            if (!ok || m_chapter < 1 || m_chapter > kMaxNumber)
                fail(xml, QStringLiteral("%1: a chapter number '%2'").arg(m_book, attrs.value(u"id")));
        } else if (tag == u"v") {
            flush();
            startVerse(xml, attrs.value(u"id"));
        } else if (tag == u"ve") {
            flush();
            m_verse.reset();
        } else if (tag == u"d" && !m_verse) {
            flush();
            m_title = true;
            reopenSpans();
        } else if ((tag == u"q" || tag == u"qs") && m_verse && !m_text.isEmpty()) {
            m_markup += QLatin1String("<br>");
        } else if (tag == u"p" && !m_verse && startsParagraph(attrs.value(u"style"))) {
            m_pendingParagraph = true;
        }

        if (skipped().contains(tag)) {
            // skip() also reads its end element, so nothing is pushed for it.
            skip(xml);
            return;
        }
        const QString wrap = markupTag(tag);
        m_open << wrap;
        if (!wrap.isEmpty() && inText())
            m_markup += QLatin1Char('<') + wrap + QLatin1Char('>');
    }

    void end(QStringView tag)
    {
        if (m_open.isEmpty())
            return;
        const QString wrap = m_open.takeLast();
        if (!wrap.isEmpty() && inText())
            m_markup += QLatin1String("</") + wrap + QLatin1Char('>');
        if (tag == u"d" && m_title) {
            flush();
            m_title = false;
        }
    }

    void startVerse(QXmlStreamReader &xml, QStringView id)
    {
        const qsizetype dash = id.indexOf(u'-');
        bool okStart = false, okEnd = true;
        const int first = withoutPartLetter(dash < 0 ? id : id.left(dash)).toInt(&okStart);
        const int last = dash < 0 ? first : withoutPartLetter(id.mid(dash + 1)).toInt(&okEnd);
        if (!okStart || !okEnd || first < 1 || last < first || last > kMaxNumber || m_chapter < 1) {
            fail(xml, QStringLiteral("%1 %2: a verse number '%3'").arg(m_book).arg(m_chapter).arg(id));
            return;
        }
        m_verse = std::pair{first, last};
        m_paragraph = m_pendingParagraph;
        m_pendingParagraph = false;
        reopenSpans();
    }

    // A span that started before this verse (<wj> around several verses) is opened again,
    // so every verse's markup stands on its own.
    void reopenSpans()
    {
        for (const QString &wrap : std::as_const(m_open))
            if (!wrap.isEmpty())
                m_markup += QLatin1Char('<') + wrap + QLatin1Char('>');
    }

    void append(QXmlStreamReader &xml)
    {
        const QStringView read = xml.text();
        if (read.isEmpty())
            return;
        if (!inText()) {
            if (!read.trimmed().isEmpty())
                ++m_dropped;
            return;
        }
        if (m_text.size() + read.size() > m_options.maxVerseLength)   // before it's copied
            return fail(xml, tooLong(openVerse()));
        QString s = read.toString();
        if (s.contains(kPilcrow)) {   // KJV paragraph marks become the paragraph flag
            m_paragraph = true;
            s.remove(kPilcrow);
        }
        m_text += s;
        m_markup += s.toHtmlEscaped().replace(QLatin1String("&quot;"), QLatin1String("\""));
    }

    // Ends the verse or title being read and stores it.
    void flush()
    {
        if (inText()) {
            // Close spans still open, so the markup is balanced; reopenSpans starts the next verse.
            for (auto it = m_open.crbegin(); it != m_open.crend(); ++it)
                if (!it->isEmpty())
                    m_markup += QLatin1String("</") + *it + QLatin1Char('>');
            store();
        }
        m_text.clear();
        m_markup.clear();
        m_paragraph = false;
    }

    void store()
    {
        const QString text = plain(m_text);
        const QString markup = tidyMarkup(m_markup);
        // A verse with no text is kept: some translations leave verses out (WEB Acts 8:37 is only
        // a footnote), and the app must know the verse exists to show that. A title needs text.
        if (m_title && text.isEmpty())
            return;
        const int verse = m_title ? 0 : m_verse->first;
        const int verseEnd = m_title ? 0 : m_verse->second;
        const QString key = QStringLiteral("%1 %2:%3").arg(m_book).arg(m_chapter).arg(verse);
        if (const auto it = m_index.constFind(key); it != m_index.cend()) {
            // The same verse again, after something that ended it: join the parts.
            UsfxVerse &row = m_rows[*it];
            if (row.text.size() + text.size() > m_options.maxVerseLength
                || row.markup.size() + markup.size() > maxMarkupLength()) {
                m_error = tooLong(verse);
                return;
            }
            row.verseEnd = qMax(row.verseEnd, verseEnd);
            // In place: a copy of the whole verse for each of its parts could take hours on a crafted file.
            for (const auto &[whole, part] : {std::pair{&row.text, &text}, std::pair{&row.markup, &markup}}) {
                if (!whole->isEmpty() && !part->isEmpty())
                    *whole += QLatin1Char(' ');
                *whole += *part;
            }
            return;
        }
        m_index.insert(key, m_rows.size());
        m_rows << UsfxVerse{m_book, m_chapter, verse, verseEnd, m_paragraph, text, markup};
    }

    void fail(QXmlStreamReader &xml, const QString &what)
    {
        if (m_error.isEmpty())
            m_error = QStringLiteral("Line %1: %2").arg(xml.lineNumber()).arg(what);
    }

    const UsfxOptions m_options;
    QString m_book;
    int m_chapter = 0;
    std::optional<std::pair<int, int>> m_verse;   // first and last verse while inside one
    bool m_title = false;                          // inside a <d> psalm title
    bool m_paragraph = false;
    bool m_pendingParagraph = false;               // a paragraph opened between verses
    QString m_text;
    QString m_markup;
    QStringList m_open;                            // the markup tag of each open element, or ""
    QList<UsfxVerse> m_rows;
    QHash<QString, qsizetype> m_index;
    int m_dropped = 0;
    QString m_error;
};

} // namespace

UsfxImport importUsfx(QIODevice &in, const UsfxOptions &options)
{
    return Importer(options).run(in);
}

} // namespace visualis
