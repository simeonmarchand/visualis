#include "deck/decknotes.h"

#include "deck/pptxpackage.h"
#include "template/overrides.h"

#include <QXmlStreamReader>

#include <optional>

namespace visualis {

namespace {

// The placeholders on a notes page that aren't the notes: the slide's picture, its number, and
// the header, footer and date.
bool isNotesText(QStringView placeholder)
{
    for (const char *other : {"sldImg", "sldNum", "hdr", "ftr", "dt"}) {
        if (placeholder == QLatin1String(other))
            return false;
    }
    return true;
}

// A notes page's text, and whether reading stopped before its end.
struct PageNotes {
    QString text;
    bool stoppedEarly = false;
};

// The text of a notes page's shapes, one line per paragraph, or nothing when the page isn't
// well-formed XML: part of a page's notes is never shown as all of them. It stops reading once the
// notes' text passes twice `maxLength`, so a large page builds at most one text run more than
// that, and says so, since the text it returns may be short once trimmed. Text outside the notes,
// such as a footer, isn't counted.
std::optional<PageNotes> notesText(const QString &page, qsizetype maxLength)
{
    QStringList lines;
    QStringList shapeLines;   // the paragraphs of the shape being read
    QString placeholder;
    bool inText = false;      // inside an `<a:t>`
    qsizetype length = 0;
    QXmlStreamReader xml(page);
    while (!xml.atEnd()) {
        if (length > 2 * maxLength) {
            if (isNotesText(placeholder))
                lines << shapeLines;
            return PageNotes{lines.join(QLatin1Char('\n')).trimmed(), true};
        }
        const QXmlStreamReader::TokenType token = xml.readNext();
        const QStringView name = xml.name();
        if (token == QXmlStreamReader::Characters && inText && !shapeLines.isEmpty() && isNotesText(placeholder)) {
            shapeLines.last() += xml.text();
            length += xml.text().size();
        } else if (token == QXmlStreamReader::EndElement) {
            if (name == QLatin1String("t"))
                inText = false;
            else if (name == QLatin1String("sp")) {
                if (isNotesText(placeholder))
                    lines << shapeLines;
                shapeLines.clear();
                placeholder.clear();
            }
        } else if (token == QXmlStreamReader::StartElement) {
            if (name == QLatin1String("ph"))
                placeholder = xml.attributes().value(QLatin1String("type")).toString();
            else if (name == QLatin1String("p"))
                shapeLines << QString();
            else if (name == QLatin1String("t"))
                inText = true;
            else if (name == QLatin1String("br") && !shapeLines.isEmpty())
                shapeLines.last() += QLatin1Char('\n');
        }
    }
    if (xml.hasError())   // an empty page, which PptxPackage::read gives for one it refused, too
        return std::nullopt;
    return PageNotes{lines.join(QLatin1Char('\n')).trimmed()};
}

// Whether a slide is hidden: `<p:sld show="0">`.
bool isHidden(const QString &slide)
{
    QXmlStreamReader xml(slide);
    if (!xml.readNextStartElement())
        return false;
    const QString show = xml.attributes().value(QLatin1String("show")).toString();
    return show == QLatin1String("0") || show == QLatin1String("false");
}

} // namespace

DeckNotesRead notesIn(PptxPackage &package)
{
    const QStringList slides = package.slides();
    if (slides.isEmpty())
        return {{}, QStringLiteral("The deck's list of slides couldn't be read.")};
    DeckNotesRead read;
    for (qsizetype i = 0; i < slides.size(); ++i) {
        const QString &slide = slides[i];
        if (isHidden(package.read(slide)))
            continue;
        const QString page = package.related(slide, QStringLiteral("notesSlide"));
        if (page.isEmpty()) {   // no notes
            read.notes << QString();
            continue;
        }
        const std::optional<PageNotes> text = notesText(package.read(page), overrides::kMaxNotesLength);
        if (!text) {
            read.notes << QString();
            read.unreadable << int(i + 1);
            continue;
        }
        // Cut here, so a crafted deck's notes can't fill memory or the library.
        read.notes << overrides::notesWithinLimit(text->text);
        if (text->stoppedEarly || text->text.size() > overrides::kMaxNotesLength)
            read.cut << int(i + 1);
    }
    return read;
}

DeckNotesRead readDeckNotes(const QString &pptx, const std::atomic_bool *cancel, qint64 maxBytesRead)
{
    PptxPackage package(pptx, cancel, maxBytesRead);
    const DeckNotesRead read = notesIn(package);
    if (const QString error = package.error(); !error.isEmpty())
        return {{}, error};
    return read;
}

} // namespace visualis
