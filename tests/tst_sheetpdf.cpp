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

// Tests how a printed service or song is laid out, and its PDF (#432). tst_printsheet tests what it says.

namespace {

QString lines(int count, const QString &text = QStringLiteral("line"))
{
    QStringList out;
    for (int i = 1; i <= count; ++i)
        out << QStringLiteral("%1 %2").arg(text).arg(i);
    return out.join(u'\n');
}

// A sheet laid out for Letter. At 72 dots per inch the page is 612 by 792 dots.
struct LaidOut {
    QPdfWriter writer;
    std::unique_ptr<QTextDocument> doc;

    explicit LaidOut(const PrintSheet &sheet, int dpi = 72) : writer(QDir::tempPath() + "/unused.pdf")
    {
        writer.setResolution(dpi);
        writer.setPageSize(QPageSize(QPageSize::Letter));
        writer.setPageMargins({});
        doc = layOutSheet(sheet, writer, QGuiApplication::font());
    }

    // Returns the pages that hold the first and last lines of the block that contains `text`.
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
                                 "Verse 1, Chorus", "5:00", "Planned total", "1:05:00", "Order: Verse 1, Chorus",
                                 "Joy to the world\nLet earth receive", "Not in this order", "Bridge\nRepeat",
                                 "Joy — Isaac Watts\nPublic Domain"})
            QVERIFY2(text.contains(QString::fromUtf8(part)), part);
        QCOMPARE(out.doc->pageCount(), 2);   // the words start a new page
        QCOMPARE(out.pagesOf("Order: Verse 1").first, 1);
    }

    // The number has a column, the title and the detail under it share one, and the length has one. Qt
    // scales some of a block's measures to the device and not others, so this also checks the resolution
    // that prints.
    void anItemsPartsLineUp_data()
    {
        QTest::addColumn<int>("dpi");
        QTest::newRow("72") << 72;
        QTest::newRow("600") << 600;
    }
    void anItemsPartsLineUp()
    {
        QFETCH(const int, dpi);
        PrintSheet sheet{"Sunday", {}, {{false, 1, "Joy", "Verse 1, Chorus", "5:00"}, {false, 12, "Peace", "Verse 1", "4:30"}},
                         "9:30", {}};
        const LaidOut out(sheet, dpi);
        const auto check = [&](const QString &row, const QString &title, const QString &length, const QString &detail) {
            const QTextBlock block = out.doc->findBlock(out.doc->toPlainText().indexOf(row));
            const auto xIn = [&](const QTextBlock &b, qsizetype at) {   // in points from the page's left edge
                const QTextLine line = b.layout()->lineForTextPosition(int(at));
                return (b.layout()->position().x() + line.cursorToX(int(at))) * 72 / dpi;
            };
            const auto x = [&](qsizetype at) { return xIn(block, at); };
            const QString text = block.text();
            QVERIFY2(qAbs(x(0) - 54) < 2, qPrintable(QString::number(x(0))));
            QVERIFY2(qAbs(x(text.indexOf(title)) - 80) < 2, qPrintable(QString::number(x(text.indexOf(title)))));
            const qreal right = x(text.indexOf(length) + length.size());
            QVERIFY2(qAbs(right - (612 - 54)) < 2, qPrintable(QString::number(right)));
            QCOMPARE(block.layout()->lineCount(), 1);
            if (!detail.isEmpty()) {
                QCOMPARE(block.next().text(), detail);
                QVERIFY(qAbs(xIn(block.next(), 0) - 80) < 2);
            }
        };
        check("1\tJoy", "Joy", "5:00", "Verse 1, Chorus");
        check("12\tPeace", "Peace", "4:30", "Verse 1");
        check("\tPlanned total", "Planned total", "9:30", {});
    }

    // The length stays in its column, on the last line of a title that wraps, whichever way the title reads.
    void theLengthOfALongOrRightToLeftTitleLinesUp_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<int>("lineCount");
        const QString hebrew = QString::fromUtf8("\u05e9\u05d9\u05e8 ");
        QTest::newRow("wrapped") << QStringLiteral("glory to the King ").repeated(6).trimmed() << 2;
        QTest::newRow("right to left") << hebrew.trimmed() << 1;
        QTest::newRow("right to left, wrapped") << hebrew.repeated(30).trimmed() << 2;
    }
    void theLengthOfALongOrRightToLeftTitleLinesUp()
    {
        QFETCH(const QString, title);
        QFETCH(const int, lineCount);
        for (const int dpi : {72, 600}) {
            const LaidOut out({"Sunday", {}, {{false, 1, title, title.left(3), "5:00"}}, {}, {}}, dpi);
            const QTextBlock row = out.doc->begin().next();
            QCOMPARE(row.text(), QStringLiteral("1\t%1\t5:00").arg(title));
            const auto x = [&](const QTextBlock &b, const QTextLine &line, qsizetype at) {   // in points
                return (b.layout()->position().x() + line.cursorToX(int(at))) * 72 / dpi;
            };
            QCOMPARE(row.layout()->lineCount(), lineCount);
            const QTextLine first = row.layout()->lineAt(0), last = row.layout()->lineAt(lineCount - 1);
            QVERIFY2(qAbs(x(row, first, 0) - 54) < 2, qPrintable(QString::number(x(row, first, 0))));
            const qreal right = x(row, last, row.text().size());
            QVERIFY2(qAbs(right - (612 - 54)) < 2, qPrintable(QString::number(right)));
            QVERIFY(last.textStart() < row.text().lastIndexOf('\t'));   // some of the title is on the length's line
            // The detail starts under the title.
            const QTextLine detail = row.next().layout()->lineAt(0);
            const qreal left = (row.next().layout()->position().x() + detail.naturalTextRect().left()) * 72 / dpi;
            QVERIFY2(qAbs(left - 80) < 2, qPrintable(QString::number(left)));
        }
    }

    // Titles from under a line long to over one, a character at a time. Some leave a word or less on the
    // length's line, and some leave nothing.
    void theLengthLinesUpWhereverTheTitleWraps()
    {
        const QString words = QStringLiteral("to be of us ").repeated(20);
        int shortLines = 0, aloneOnItsLine = 0;
        for (int size = 60; size <= 140; ++size) {
            const QString title = words.left(size).trimmed();
            const LaidOut out({"Sunday", {}, {{false, 1, title, {}, "5:00"}}, {}, {}});
            const QTextBlock row = out.doc->begin().next();
            const QTextLine last = row.layout()->lineAt(row.layout()->lineCount() - 1);
            const qreal right = row.layout()->position().x() + last.cursorToX(int(row.text().size()));
            QVERIFY2(qAbs(right - (612 - 54)) < 2, qPrintable(QStringLiteral("%1: %2").arg(title).arg(right)));
            const QString onLine = row.text().mid(last.textStart()).section(u'\t', 0, 0).trimmed();
            if (row.layout()->lineCount() > 1) {
                aloneOnItsLine += onLine.isEmpty();
                shortLines += onLine.size() == 2;
            }
        }
        QVERIFY(shortLines > 0);
        QVERIFY(aloneOnItsLine > 0);
        // A title that wraps with no length stays as it is.
        const LaidOut out({"Sunday", {}, {{false, 1, words.trimmed(), {}, {}}}, {}, {}});
        QCOMPARE(out.doc->begin().next().text(), QStringLiteral("1\t") + words.trimmed());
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
        // Every line is inside its page's margins, so no page edge cuts a line.
        const qreal height = out.doc->pageSize().height();
        const QTextBlock block = out.doc->findBlock(out.doc->toPlainText().indexOf("line 100"));
        for (int i = 0; i < block.layout()->lineCount(); ++i) {
            const QTextLine line = block.layout()->lineAt(i);
            const qreal top = std::fmod(block.layout()->position().y() + line.y(), height);
            QVERIFY2(top >= 36 && top + line.height() <= height - 36, qPrintable(QString::number(i)));
        }
    }

    // The credits can't be on the page where a group longer than a page starts, so they don't move the
    // group.
    void aLongGroupWithCreditsStartsWhereItWould_data()
    {
        QTest::addColumn<int>("count");
        for (int n : {35, 38, 40, 41, 42, 43, 44, 45, 46, 48, 200})   // from under a page to several
            QTest::newRow(qPrintable(QString::number(n))) << n;
    }
    void aLongGroupWithCreditsStartsWhereItWould()
    {
        QFETCH(const int, count);
        const QList<PrintBlock> group{{"Verse 1", lines(count)}};
        const LaidOut song({"Joy", {}, {}, {}, {{{}, {}, group, {}, {"One credit"}}}});
        QCOMPARE(song.pagesOf("Joy").first, 0);   // the first page is never blank
        if (count == 200) {
            QCOMPARE(song.pagesOf("line 1").first, 0);
            const LaidOut service({"Sunday", {}, {}, {},
                                   {{"One", {}, {{{}, lines(5, "one")}}, {}, {}}, {"Two", "Order: Verse 1", group, {}, {"Two credit"}}}});
            QCOMPARE(service.pagesOf("Two").first, 0);
            QCOMPARE(service.pagesOf("line 1").first, 0);
        }
        // Each title is on the same page as its words, and the credits are whole.
        const LaidOut pushed({"Sunday", {}, {}, {},
                              {{"One", {}, {{{}, lines(25, "one")}}, {}, {}}, {"Two", {}, group, {}, {"Credit A", "Credit B"}}}});
        QCOMPARE(pushed.pagesOf("Two").first, pushed.pagesOf("line 1").first);
        QCOMPARE(pushed.pagesOf("Credit A").first, pushed.pagesOf("Credit A").second);
        QVERIFY(pushed.doc->pageCount() <= (count == 200 ? 7 : 3));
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
