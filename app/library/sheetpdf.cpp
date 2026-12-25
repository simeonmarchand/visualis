#include "library/sheetpdf.h"

#include <QAbstractTextDocumentLayout>
#include <QCoreApplication>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextLayout>

using namespace visualis;

namespace {

// Sizes in points.
constexpr qreal kMargin = 54;
constexpr qreal kIndent = 26;   // an item's number stands left of its title
constexpr qreal kTitleSize = 20, kHeadingSize = 14, kTextSize = 12, kDetailSize = 10, kCreditSize = 9;

// Marks a block that stays on the page of the one after it.
constexpr int kKeepWithNext = QTextFormat::UserProperty + 1;

// Qt takes a document's vertical margins, frame margin and tabs in the default dots per inch and scales
// them to the device. It takes a block's left margin and text indent in the device's own dots.
qreal documentUnits(qreal points)
{
    static const qreal perPoint = QImage(1, 1, QImage::Format_ARGB32).logicalDpiY() / 72.0;
    return points * perPoint;
}

struct Style {
    qreal size = kTextSize;
    bool bold = false;
    qreal above = 0, below = 0;
    bool keepWithNext = false;
    bool newPage = false;
};

class SheetBuilder
{
public:
    SheetBuilder(QTextDocument &doc, const QPagedPaintDevice &device)
        : m_cursor(&doc)
        , m_dotsPerPoint(device.logicalDpiX() / 72.0)
        , m_contentWidth(device.width() / m_dotsPerPoint - 2 * kMargin)
    {
    }

    // Starts a block. A Row has columns for an item's number, title and planned length, and an Indented block
    // lines up with the title.
    enum class Columns { None, Row, Indented };
    void start(const Style &style, Columns columns = Columns::None)
    {
        QTextBlockFormat block;
        block.setTopMargin(documentUnits(style.above));
        block.setBottomMargin(documentUnits(style.below));
        block.setProperty(kKeepWithNext, style.keepWithNext);
        if (style.newPage)
            block.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        if (columns != Columns::None)
            block.setLeftMargin(kIndent * m_dotsPerPoint);
        if (columns == Columns::Row) {
            block.setTextIndent(-kIndent * m_dotsPerPoint);
            block.setTabPositions({QTextOption::Tab(documentUnits(kIndent), QTextOption::LeftTab),   // from the line's start
                                   QTextOption::Tab(documentUnits(m_contentWidth), QTextOption::RightTab)});
        }
        if (m_empty)
            m_cursor.setBlockFormat(block);
        else
            m_cursor.insertBlock(block);
        m_empty = false;
        m_style = style;
    }

    // `text` as typed. Its line breaks stay inside the block.
    void add(const QString &text) { add(text, m_style.bold); }
    void add(QString text, bool bold)
    {
        QTextCharFormat format;
        format.setFontPointSize(m_style.size);
        format.setFontWeight(bold ? QFont::Bold : QFont::Normal);
        format.setForeground(Qt::black);   // the palette's text is white in dark mode
        m_cursor.insertText(text.replace(u'\n', QChar(QChar::LineSeparator)), format);
    }

    void paragraph(const QString &text, const Style &style)
    {
        start(style);
        add(text);
    }

private:
    QTextCursor m_cursor;
    qreal m_dotsPerPoint;
    qreal m_contentWidth;   // points
    bool m_empty = true;
    Style m_style;
};

void addRows(SheetBuilder &out, const PrintSheet &sheet)
{
    for (const PrintRow &row : sheet.rows) {
        if (row.heading) {
            out.paragraph(row.title, {.size = kHeadingSize, .bold = true, .above = 10, .below = 4, .keepWithNext = true});
            continue;
        }
        const bool detail = !row.detail.isEmpty();
        out.start({.below = detail ? 0.0 : 6.0, .keepWithNext = detail}, SheetBuilder::Columns::Row);
        out.add(QStringLiteral("%1\t").arg(row.number));
        out.add(row.title, true);
        if (!row.length.isEmpty())
            out.add(u'\t' + row.length);
        if (detail) {   // its own block, because a right tab takes in all the text up to the block's end
            out.start({.size = kDetailSize, .below = 6}, SheetBuilder::Columns::Indented);
            out.add(row.detail);
        }
    }
    if (!sheet.total.isEmpty()) {
        out.start({.bold = true, .above = 4}, SheetBuilder::Columns::Row);
        out.add(u'\t' + QCoreApplication::translate("SheetPrinter", "Planned total") + u'\t' + sheet.total);
    }
}

void addBlocks(SheetBuilder &out, const QList<PrintBlock> &blocks, bool keepLastWithNext)
{
    for (qsizetype i = 0; i < blocks.size(); ++i) {
        out.start({.below = 10, .keepWithNext = keepLastWithNext && i == blocks.size() - 1});
        if (!blocks[i].label.isEmpty())
            out.add(blocks[i].label + u'\n', true);
        out.add(blocks[i].text);
    }
}

void addWords(SheetBuilder &out, const PrintWords &words, bool newPage)
{
    if (!words.title.isEmpty())
        out.paragraph(words.title, {.size = kHeadingSize, .bold = true, .above = 12, .below = 4, .keepWithNext = true,
                                    .newPage = newPage});
    if (!words.detail.isEmpty())
        out.paragraph(words.detail, {.size = kDetailSize, .below = 8, .keepWithNext = true});
    const bool credits = !words.credits.isEmpty();
    addBlocks(out, words.blocks, credits && words.notPlayed.isEmpty());
    if (!words.notPlayed.isEmpty()) {
        out.paragraph(QCoreApplication::translate("SheetPrinter", "Not in this order"),
                      {.size = kDetailSize, .above = 6, .below = 6, .keepWithNext = true});
        addBlocks(out, words.notPlayed, credits);
    }
    if (credits)
        out.paragraph(words.credits.join(u'\n'), {.size = kCreditSize, .below = 6});
}

// The page that line `line` of `block` is on.
int pageOfLine(const QTextBlock &block, int line, qreal pageHeight)
{
    const QTextLayout *layout = block.layout();
    return int((layout->position().y() + layout->lineAt(line).y()) / pageHeight);
}

// The height of the blocks from `first` to `last` when no page break is inside them.
qreal unbrokenHeight(const QTextBlock &first, const QTextBlock &last)
{
    qreal height = 0;
    for (QTextBlock b = first;; b = b.next()) {
        for (int i = 0; i < b.layout()->lineCount(); ++i)
            height += b.layout()->lineAt(i).height();
        if (b == last)
            return height;
    }
}

// Starts a new page before each block that would cross onto the next one. A block marked kKeepWithNext moves
// along with the one after it. Blocks longer than a page run on, but their titles stay with their first line.
// (QTextBlockFormat's nonBreakableLines only turns off word wrap.)
void keepBlocksTogether(QTextDocument &doc)
{
    const qreal pageHeight = doc.pageSize().height();
    const qreal room = pageHeight - 2 * kMargin * doc.documentLayout()->paintDevice()->logicalDpiY() / 72.0;
    doc.documentLayout()->documentSize();   // lays the document out
    for (QTextBlock first = doc.begin(); first.isValid();) {
        QTextBlock last = first;
        while (last.blockFormat().boolProperty(kKeepWithNext) && last.next().isValid())
            last = last.next();
        const int lastLine = unbrokenHeight(first, last) <= room ? last.layout()->lineCount() - 1 : 0;
        if (pageOfLine(first, 0, pageHeight) != pageOfLine(last, lastLine, pageHeight)) {
            QTextCursor cursor(first);
            QTextBlockFormat format = first.blockFormat();
            format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
            cursor.setBlockFormat(format);
            doc.documentLayout()->documentSize();
        }
        first = last.next();
    }
}

} // namespace

QPageSize paperFor(QLocale::MeasurementSystem system)
{
    return QPageSize(system == QLocale::ImperialUSSystem ? QPageSize::Letter : QPageSize::A4);
}

std::unique_ptr<QTextDocument> layOutSheet(const PrintSheet &sheet, QPagedPaintDevice &device, const QFont &font)
{
    auto doc = std::make_unique<QTextDocument>();
    doc->setUndoRedoEnabled(false);
    doc->documentLayout()->setPaintDevice(&device);
    doc->setDefaultFont(font);
    QTextFrameFormat frame = doc->rootFrame()->frameFormat();
    frame.setMargin(documentUnits(kMargin));
    doc->rootFrame()->setFrameFormat(frame);
    doc->setPageSize(QSizeF(device.width(), device.height()));

    SheetBuilder out(*doc, device);
    out.paragraph(sheet.title, {.size = kTitleSize, .bold = true, .below = sheet.subtitle.isEmpty() ? 12.0 : 2.0,
                                .keepWithNext = true});
    if (!sheet.subtitle.isEmpty())
        out.paragraph(sheet.subtitle, {.below = 12});
    addRows(out, sheet);
    for (qsizetype i = 0; i < sheet.words.size(); ++i)
        addWords(out, sheet.words[i], i == 0 && !sheet.rows.isEmpty());
    keepBlocksTogether(*doc);
    return doc;
}

QString writeSheetPdf(const PrintSheet &sheet, const QString &path, const QPageSize &paper, const QFont &font,
                      const std::atomic_bool &stop)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    {
        QPdfWriter writer(&file);
        writer.setTitle(sheet.title);
        writer.setCreator(QStringLiteral("Visualis"));
        writer.setResolution(600);
        writer.setPageSize(paper);
        writer.setPageMargins({});   // the document has its own
        const std::unique_ptr<QTextDocument> doc = layOutSheet(sheet, writer, font);
        QPainter painter(&writer);
        const QSizeF page = doc->pageSize();
        const int pages = doc->pageCount();
        const qreal margin = kMargin * writer.logicalDpiY() / 72.0;
        QFont numberFont = font;
        numberFont.setPointSizeF(kCreditSize);
        for (int i = 0; i < pages && !stop; ++i) {
            if (i > 0)
                writer.newPage();
            painter.save();
            painter.translate(0, -i * page.height());
            QAbstractTextDocumentLayout::PaintContext context;
            context.clip = QRectF(QPointF(0, i * page.height()), page);
            context.palette.setColor(QPalette::Text, Qt::black);
            painter.setClipRect(context.clip);
            doc->documentLayout()->draw(&painter, context);
            painter.restore();
            painter.setFont(numberFont);
            painter.setPen(Qt::black);
            painter.drawText(QRectF(margin, page.height() - margin, page.width() - 2 * margin, margin / 2),
                             Qt::AlignRight | Qt::AlignBottom,
                             QCoreApplication::translate("SheetPrinter", "%1 of %2").arg(i + 1).arg(pages));
        }
    }
    if (stop)
        return {};   // the file is dropped, not committed
    return file.commit() ? QString() : file.errorString();
}
