#include "library/sheetpdf.h"

#include <QAbstractTextDocumentLayout>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QThread>
#include <QtTest>

using namespace visualis;

// How a printed service or song is laid out, and its PDF (#432). tst_printsheet tests what it says.

namespace {

QString lines(int count, const QString &text = QStringLiteral("line"))
{
    QStringList out;
    for (int i = 1; i <= count; ++i)
        out << QStringLiteral("%1 %2").arg(text).arg(i);
    return out.join(u'\n');
}

// A sheet laid out for Letter at 72 dots per inch, where the page is 612 by 792.
struct LaidOut {
    QPdfWriter writer;
    std::unique_ptr<QTextDocument> doc;

    explicit LaidOut(const PrintSheet &sheet) : writer(QDir::tempPath() + "/unused.pdf")
    {
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QPageSize::Letter));
        writer.setPageMargins({});
        doc = layOutSheet(sheet, writer, QGuiApplication::font());
    }

    // The pages that hold the first and last line of the block that contains `text`.
    std::pair<int, int> pagesOf(const QString &text) const
    {
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
            if (!b.text().contains(text))
                continue;
            const auto page = [&](int line) {
                return int((b.layout()->position().y() + b.layout()->lineAt(line).y()) / doc->pageSize().height());
            };
            return {page(0), page(b.layout()->lineCount() - 1)};
        }
        return {-1, -1};
    }
};

} // namespace

class SheetPdfTest : public QObject
{
    Q_OBJECT

private slots:
    void paperFollowsTheSystemsUnits()
    {
        QCOMPARE(paperFor(QLocale::ImperialUSSystem).id(), QPageSize::Letter);
        QCOMPARE(paperFor(QLocale::ImperialUKSystem).id(), QPageSize::A4);
        QCOMPARE(paperFor(QLocale::MetricSystem).id(), QPageSize::A4);
    }

    void theWholeSheetIsLaidOutAsTyped()
    {
        PrintSheet sheet{"Sunday <b>Morning</b>", "Sunday, 27 December 2026", {}, "1:05:00", {}};
        sheet.rows = {{true, 0, "Worship", {}, {}}, {false, 1, "Joy & <i>peace</i>", "Verse 1, Chorus", "5:00"}};
        sheet.words = {{"Joy", "Order: Verse 1, Chorus", {{"Verse 1", "Joy to the world\nLet earth receive"}},
                        {{"Bridge", "Repeat"}}, {"Joy — Isaac Watts", "Public Domain"}}};
        const LaidOut out(sheet);
        QString text = out.doc->toPlainText();
        text.replace(QChar(QChar::LineSeparator), u'\n');
        for (const char *part : {"Sunday <b>Morning</b>", "Sunday, 27 December 2026", "Worship", "Joy & <i>peace</i>",
                                 "Verse 1, Chorus", "5:00", "Total", "1:05:00", "Order: Verse 1, Chorus",
                                 "Joy to the world\nLet earth receive", "Not in this order", "Bridge\nRepeat",
                                 "Joy — Isaac Watts\nPublic Domain"})
            QVERIFY2(text.contains(QString::fromUtf8(part)), part);
        QCOMPARE(out.doc->pageCount(), 2);   // the words start a new page
        QCOMPARE(out.pagesOf("Order: Verse 1").first, 1);
    }

    void aSongStartsOnTheFirstPage()
    {
        const LaidOut out({"Joy", {}, {}, {}, {{{}, {}, {{"Verse 1", "Joy to the world"}}, {}, {}}}});
        QCOMPARE(out.doc->pageCount(), 1);
    }

    void longLinesWrapInsideTheMargins()
    {
        const QString line = QStringLiteral("glory to the newborn King ").repeated(20);
        PrintSheet sheet{"Joy", {}, {{false, 1, line, line, "5:00"}}, {}, {{line, line, {{"Verse 1", line}}, {}, {line}}}};
        const LaidOut out(sheet);
        for (QTextBlock b = out.doc->begin(); b.isValid(); b = b.next()) {
            for (int i = 0; i < b.layout()->lineCount(); ++i) {
                const qreal right = b.layout()->position().x() + b.layout()->lineAt(i).naturalTextRect().right();
                QVERIFY2(right <= 612 - 50, qPrintable(QStringLiteral("%1: %2").arg(b.text().left(20)).arg(right)));
            }
        }
    }

    void aGroupStaysOnOnePageWithItsLabel()
    {
        PrintWords words{{}, {}, {}, {}, {}};
        for (int i = 1; i <= 8; ++i)
            words.blocks << PrintBlock{QStringLiteral("Group %1").arg(i), lines(12, QStringLiteral("g%1").arg(i))};
        const LaidOut out({"Joy", {}, {}, {}, {words}});
        QVERIFY(out.doc->pageCount() > 1);
        for (int i = 1; i <= 8; ++i) {
            const auto [first, last] = out.pagesOf(QStringLiteral("Group %1").arg(i));
            QCOMPARE(first, last);
        }
    }

    void aGroupLongerThanAPagePrintsCompletely()
    {
        const LaidOut out({"Joy", {}, {}, {}, {{{}, {}, {{"Verse 1", lines(200)}, {"Chorus", "after"}}, {}, {}}}});
        const auto [first, last] = out.pagesOf("line 200");
        QCOMPARE(first, 0);
        QVERIFY(last >= 3);
        QVERIFY(out.pagesOf("after").first >= last);
        // Every line lies inside its page's margins, so none is cut by a page's edge.
        const qreal height = out.doc->pageSize().height();
        const QTextBlock block = out.doc->findBlock(out.doc->toPlainText().indexOf("line 100"));
        for (int i = 0; i < block.layout()->lineCount(); ++i) {
            const QTextLine line = block.layout()->lineAt(i);
            const qreal top = std::fmod(block.layout()->position().y() + line.y(), height);
            QVERIFY2(top >= 36 && top + line.height() <= height - 36, qPrintable(QString::number(i)));
        }
    }

    void aTitleOrHeadingIsNeverAloneAtTheBottom_data()
    {
        QTest::addColumn<int>("before");
        for (int n = 20; n < 50; ++n)
            QTest::newRow(qPrintable(QString::number(n))) << n;
    }
    void aTitleOrHeadingIsNeverAloneAtTheBottom()
    {
        QFETCH(const int, before);
        PrintSheet order{"Sunday", {}, {}, {}, {}};
        for (int i = 1; i <= before; ++i)
            order.rows << PrintRow{false, i, QStringLiteral("Item"), {}, {}};
        order.rows << PrintRow{true, 0, "Response", {}, {}} << PrintRow{false, before + 1, "Closing", "Verse 9", {}};
        const LaidOut rows(order);
        QCOMPARE(rows.pagesOf("Response").first, rows.pagesOf("Closing").first);

        const PrintSheet songs{"Sunday", {}, {}, {},
                               {{"One", {}, {{{}, lines(before)}}, {}, {"One credit"}},
                                {"Two", "Order: Verse 9", {{"Verse 9", lines(4, "nine")}}, {}, {"Two credit"}}}};
        const LaidOut words(songs);
        QCOMPARE(words.pagesOf("Two").first, words.pagesOf("nine 1").first);
        QCOMPARE(words.pagesOf("Order: ").first, words.pagesOf("nine 1").first);
        QCOMPARE(words.pagesOf("Two credit").first, words.pagesOf("nine 4").second);
    }

    void thePdfIsWrittenWholeOnAnotherThread()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("Joy.pdf");
        const PrintSheet sheet{"Joy", {}, {}, {}, {{{}, {}, {{"Verse 1", lines(200)}}, {}, {}}}};
        QString error = "not run";
        std::unique_ptr<QThread> thread(QThread::create([&, font = QGuiApplication::font()] {
            error = writeSheetPdf(sheet, path, paperFor(QLocale::MetricSystem), font, std::atomic_bool(false));
        }));
        QTest::failOnWarning();
        thread->start();
        QVERIFY(thread->wait(30'000));
        QCOMPARE(error, QString());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray pdf = file.readAll();
        QVERIFY(pdf.startsWith("%PDF-"));
        QVERIFY(pdf.trimmed().endsWith("%%EOF"));
        QVERIFY(pdf.contains("/MediaBox [0 0 595"));
        QVERIFY(pdf.contains("/Count 5") || pdf.contains("/Count 4"));
    }

    void aFailedOrStoppedWriteLeavesNoFile()
    {
        QTemporaryDir dir;
        const PrintSheet sheet{"Joy", {}, {}, {}, {}};
        const QPageSize a4(QPageSize::A4);
        const QString missing = dir.filePath("missing/Joy.pdf");
        QVERIFY(!writeSheetPdf(sheet, missing, a4, QGuiApplication::font(), std::atomic_bool(false)).isEmpty());
        QCOMPARE(writeSheetPdf(sheet, dir.filePath("Joy.pdf"), a4, QGuiApplication::font(), std::atomic_bool(true)),
                 QString());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList());
    }
};

QTEST_MAIN(SheetPdfTest)
#include "tst_sheetpdf.moc"
