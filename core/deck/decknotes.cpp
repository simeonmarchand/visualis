#include "deck/decknotes.h"

#include "deck/pptxpackage.h"
#include "template/overrides.h"

#include <QXmlStreamReader>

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

// The text of a notes page's shapes, one line per paragraph.
QString notesText(const QByteArray &page)
{
    QStringList lines;
    QStringList shapeLines;   // the paragraphs of the shape being read
    QString placeholder;
    QXmlStreamReader xml(page);
    while (!xml.atEnd()) {
        const QXmlStreamReader::TokenType token = xml.readNext();
        const QStringView name = xml.name();
        if (token == QXmlStreamReader::EndElement && name == QLatin1String("sp")) {
            if (isNotesText(placeholder))
                lines << shapeLines;
            shapeLines.clear();
            placeholder.clear();
        }
        if (token != QXmlStreamReader::StartElement)
            continue;
        if (name == QLatin1String("ph"))
            placeholder = xml.attributes().value(QLatin1String("type")).toString();
        else if (name == QLatin1String("p"))
            shapeLines << QString();
        else if (name == QLatin1String("t") && !shapeLines.isEmpty())
            shapeLines.last() += xml.readElementText(QXmlStreamReader::IncludeChildElements);
        else if (name == QLatin1String("br") && !shapeLines.isEmpty())
            shapeLines.last() += QLatin1Char('\n');
    }
    return lines.join(QLatin1Char('\n')).trimmed();
}

// Whether a slide is hidden: `<p:sld show="0">`.
bool isHidden(const QByteArray &slide)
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
    for (const QString &slide : slides) {
        if (isHidden(package.read(slide)))
            continue;
        const QString page = package.related(slide, QStringLiteral("notesSlide"));
        const QString text = page.isEmpty() ? QString() : notesText(package.read(page));
        // Cut here, so a crafted deck's notes can't fill memory or the library.
        read.notes << overrides::notesWithinLimit(text);
        if (text.size() > overrides::kMaxNotesLength)
            read.cut << read.notes.size();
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
