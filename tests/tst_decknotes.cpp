#include "deck/decknotes.h"
#include "syntheticdeck.h"

#include <QElapsedTimer>
#include <QStringEncoder>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;
using syntheticdeck::NotesSlide;
using syntheticdeck::notesPage;

// Tests reading a deck's speaker notes for the stage display (#346).
class DeckNotesTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    QString deck(const QMap<QString, QByteArray> &parts)
    {
        const QString path = m_dir.filePath(QString("deck%1.pptx").arg(++m_decks));
        if (!syntheticdeck::write(path, parts))
            qFatal("couldn't write the synthetic deck");
        return path;
    }
    QString deck(const QList<NotesSlide> &slides) { return deck(syntheticdeck::deckWithNotes(slides)); }

    // `xml` in an encoding QXmlStreamReader detects from the bytes, with a byte order mark.
    static QByteArray encoded(const QString &xml, QStringConverter::Encoding encoding)
    {
        QStringEncoder encoder(encoding, QStringConverter::Flag::WriteBom);
        return encoder(xml);
    }
    int m_decks = 0;

private slots:
    void eachSlidesNotesAreReadInTheDecksOrder()
    {
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({"Welcome"})}, {notesPage({"Point one"})},
                                                       {notesPage({"Close in prayer"})}}));
        QCOMPARE(read.error, QString());
        QCOMPARE(read.notes, (QStringList{"Welcome", "Point one", "Close in prayer"}));
    }

    // LibreOffice leaves hidden slides out of the PDF, so their notes would show with the next slide.
    void aHiddenSlideIsLeftOut()
    {
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({"Shown"})}, {notesPage({"Hidden"}), true},
                                                       {notesPage({"After"})}}));
        QCOMPARE(read.notes, (QStringList{"Shown", "After"}));
    }

    // Each paragraph is a line, a line break inside a paragraph starts a new line, and runs are joined.
    // The slide number "7" on the notes page isn't part of the notes.
    void paragraphsAndLineBreaksBecomeLines()
    {
        const QString body = "<a:p><a:r><a:t>Read </a:t></a:r><a:r><a:rPr b=\"1\"/><a:t>John 3</a:t></a:r>"
                             "<a:br/><a:r><a:t>then pause</a:t></a:r></a:p>"
                             "<a:p/>"
                             "<a:p><a:r><a:t>Ask &amp; wait</a:t></a:r></a:p>";
        const DeckNotesRead read = readDeckNotes(deck(
            {{syntheticdeck::notesPageWith(syntheticdeck::notesShape("body", body))}}));
        QCOMPARE(read.notes, QStringList{"Read John 3\nthen pause\n\nAsk & wait"});
    }

    // LibreOffice writes the notes of a deck it made as a text box, not a placeholder.
    void notesInAPlainTextBoxAreRead()
    {
        const DeckNotesRead read = readDeckNotes(deck(
            {{syntheticdeck::notesPageWith(syntheticdeck::notesShape({}, syntheticdeck::paragraphs({"Box"})))}}));
        QCOMPARE(read.notes, QStringList{"Box"});
    }

    void theHeaderFooterAndDateArentNotes()
    {
        QString shapes;
        for (const char *other : {"hdr", "ftr", "dt"})
            shapes += syntheticdeck::notesShape(other, syntheticdeck::paragraphs({other}));
        shapes += syntheticdeck::notesShape("body", syntheticdeck::paragraphs({"Notes"}));
        const DeckNotesRead read = readDeckNotes(deck({{syntheticdeck::notesPageWith(shapes)}}));
        QCOMPARE(read.notes, QStringList{"Notes"});
    }

    // A slide with no notes page, or an empty one, still takes a position, so later notes stay
    // matched to their slides.
    void aSlideWithNoNotesKeepsItsPlace()
    {
        const DeckNotesRead read = readDeckNotes(deck({{}, {notesPage({})}, {notesPage({"Last"})}}));
        QCOMPARE(read.notes, (QStringList{"", "", "Last"}));
        QVERIFY(read.unreadable.isEmpty());
    }

    // Notes past the slide-notes limit are cut while reading, so a crafted deck can't fill memory
    // or the library with them (#346 review), and the slides cut are listed for the operator.
    // Slides count from 1 in deck order, hidden ones too, as PowerPoint numbers them, because
    // the pastor shortens the notes there.
    void longNotesAreCutAtTheLimitAndListed()
    {
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({"Short"})}, {notesPage({"Hidden"}), true},
                                                       {notesPage({QString(5000, QLatin1Char('x'))})}}));
        QCOMPARE(read.notes.value(1), QString(2000, QLatin1Char('x')));
        QCOMPARE(read.cut, QList<int>{3});
    }

    // A cut never leaves half of a character that takes two UTF-16 units, such as an emoji.
    void aCutDoesntSplitACharacter()
    {
        const QString notes = QString(1999, QLatin1Char('x')) + QString::fromUtf8("\xF0\x9F\x98\x80") + "after";
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({notes})}}));
        QCOMPARE(read.notes.value(0), QString(1999, QLatin1Char('x')));
    }

    // Only the notes' own text counts toward the limit: a long footer doesn't stop the read
    // before the notes body, and doesn't make the slide's notes count as cut.
    void aLongFooterDoesntCountTowardTheLimit()
    {
        const QString shapes = syntheticdeck::notesShape("ftr", syntheticdeck::paragraphs({QString(5000, QLatin1Char('f'))}))
                               + syntheticdeck::notesShape("body", syntheticdeck::paragraphs({"Notes"}));
        const DeckNotesRead read = readDeckNotes(deck({{syntheticdeck::notesPageWith(shapes)}}));
        QCOMPARE(read.notes, QStringList{"Notes"});
        QVERIFY(read.cut.isEmpty());
    }

    // A page that stops being read early, here after 5000 spaces, counts as cut even though its
    // trimmed text is short: the rest of its notes weren't read.
    void aPageStoppedEarlyCountsAsCut()
    {
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({QString(5000, QLatin1Char(' ')), "Notes"})}}));
        QCOMPARE(read.cut, QList<int>{1});
        QVERIFY(read.unreadable.isEmpty());
    }

    // Open Packaging Conventions allow UTF-8 and UTF-16, with or without a byte order mark.
    void utf16AndUtf8PartsWithAByteOrderMarkAreRead_data()
    {
        QTest::addColumn<int>("encoding");
        QTest::addColumn<QString>("declared");
        QTest::newRow("UTF-16LE") << int(QStringConverter::Utf16LE) << "UTF-16";
        QTest::newRow("UTF-16BE") << int(QStringConverter::Utf16BE) << "UTF-16";
        QTest::newRow("UTF-8") << int(QStringConverter::Utf8) << "UTF-8";
    }
    void utf16AndUtf8PartsWithAByteOrderMarkAreRead()
    {
        QFETCH(int, encoding);
        QFETCH(QString, declared);
        QString page = QString::fromUtf8(notesPage({"Café notes"}));
        page.replace("encoding=\"UTF-8\"", "encoding=\"" + declared + "\"");
        const DeckNotesRead read = readDeckNotes(deck({{encoded(page, QStringConverter::Encoding(encoding))}}));
        QCOMPARE(read.notes, QStringList{"Café notes"});
        QVERIFY(read.unreadable.isEmpty());
    }

    // --- damaged or crafted decks: each fails soft, slide by slide ---
    // A notes page that can't be read gives that slide no notes, and the slide is listed in
    // `unreadable`, counting in deck order as `cut` does, so the operator is told.

    void notesPointingAtAMissingPartAreUnreadable()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{notesPage({"Gone"})}, {notesPage({"Kept"})}});
        QVERIFY(parts.remove("ppt/notesSlides/notesSlide2.xml"));   // the first slide shown is slide2
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QCOMPARE(read.notes, (QStringList{"", "Kept"}));
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    // A target is only ever looked up inside the zip.
    void aTargetOutsideThePackageIsntFollowed()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{notesPage({"Inside"})}, {notesPage({"Kept"})}});
        parts["ppt/slides/_rels/slide2.xml.rels"] = syntheticdeck::rels({{"notesSlide", "../../../../notes.xml"}});
        parts["notes.xml"] = notesPage({"Outside"});
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QCOMPARE(read.notes, (QStringList{"", "Kept"}));
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    // An entry in the slide list whose r:id isn't in presentation.xml.rels names no slide.
    void aSlideListEntryWithNoRelationshipIsLeftOut()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{notesPage({"One"})}});
        parts["ppt/presentation.xml"].replace("</p:sldIdLst>", "<p:sldId id=\"999\" r:id=\"rId99\"/></p:sldIdLst>");
        QCOMPARE(readDeckNotes(deck(parts)).notes, QStringList{"One"});
    }

    void aNotesPageCutOffMidElementIsEmpty()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{notesPage({"Cut off"})}, {notesPage({"Kept"})}});
        QByteArray &page = parts["ppt/notesSlides/notesSlide2.xml"];
        page.truncate(page.indexOf("Cut off") + 3);
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QCOMPARE(read.notes, (QStringList{"", "Kept"}));
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    // A page that breaks off after one whole shape gives no notes rather than part of them.
    void aNotesPageThatBreaksOffGivesNoPartialNotes()
    {
        const QString shapes = syntheticdeck::notesShape("body", syntheticdeck::paragraphs({"Whole"}))
                               + syntheticdeck::notesShape({}, syntheticdeck::paragraphs({"Broken off"}));
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{syntheticdeck::notesPageWith(shapes)},
                                                                        {notesPage({"Kept"})}});
        QByteArray &page = parts["ppt/notesSlides/notesSlide2.xml"];
        page.truncate(page.indexOf("Broken off") + 6);
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QCOMPARE(read.notes, (QStringList{"", "Kept"}));
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    // Package parts can't declare a DTD (Open Packaging Conventions, ECMA-376 Part 2), so a part
    // with one is refused before any entity in it expands. Here one 4000-character entity is
    // referenced 50,000 times, each under QXmlStreamReader's per-entity limit: 200M characters.
    void aPartWithADtdIsRefused()
    {
        QByteArray page = notesPage({"FLAT"});
        page.insert(page.indexOf("<p:notes"), "<!DOCTYPE p:notes [<!ENTITY e \"" + QByteArray(4000, 'x') + "\">]>");
        QByteArray refs;
        for (int i = 0; i < 50000; ++i)
            refs += "&e;";
        page.replace("FLAT", refs);
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{page}, {notesPage({"Kept"})}});
        QElapsedTimer timer;
        timer.start();
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QVERIFY2(timer.elapsed() < 5000, QByteArray::number(timer.elapsed()));
        QCOMPARE(read.notes, (QStringList{"", "Kept"}));
        QVERIFY(read.cut.isEmpty());
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    // Qt detects UTF-32 from the bytes too, where "<!DOCTYPE" has three zero bytes after each
    // character. The part is refused, as Open Packaging Conventions allow only UTF-8 and UTF-16.
    void aUtf32PartWithADtdIsRefused()
    {
        QString page = QString::fromUtf8(notesPage({"FLAT"}));
        page.insert(page.indexOf("<p:notes"), "<!DOCTYPE p:notes [<!ENTITY e \"" + QString(4000, 'x') + "\">]>");
        page.replace("FLAT", QString("&e;").repeated(50000));
        page.replace("encoding=\"UTF-8\"", "encoding=\"UTF-32\"");
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes(
            {{encoded(page, QStringConverter::Utf32LE)}, {notesPage({"Kept"})}});
        QElapsedTimer timer;
        timer.start();
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QVERIFY2(timer.elapsed() < 5000, QByteArray::number(timer.elapsed()));
        QCOMPARE(read.notes, (QStringList{"", "Kept"}));
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    void aUtf32PartIsRefusedEvenWithoutADtd()
    {
        QString page = QString::fromUtf8(notesPage({"Notes"}));
        page.replace("encoding=\"UTF-8\"", "encoding=\"UTF-32\"");
        const DeckNotesRead read = readDeckNotes(deck({{encoded(page, QStringConverter::Utf32BE)}}));
        QCOMPARE(read.notes, QStringList{""});
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    // The bytes decide a part's encoding, never its XML declaration, so the DTD check and the
    // parser always read the same text.
    void aPartsDeclaredEncodingIsIgnored()
    {
        QByteArray page = notesPage({"Notes"});
        page.replace("encoding=\"UTF-8\"", "encoding=\"UTF-32LE\"");
        QCOMPARE(readDeckNotes(deck({{page}})).notes, QStringList{"Notes"});
    }

    // The same in a part encoded as UTF-16, which Open Packaging Conventions also allow.
    void aUtf16PartWithADtdIsRefused()
    {
        const QString page = QString::fromUtf8(notesPage({"ENTITY"}))
                                 .replace("ENTITY", "&e;")
                                 .replace("<p:notes", "<!DOCTYPE p:notes [<!ENTITY e \"Declared\">]><p:notes")
                                 .replace("encoding=\"UTF-8\"", "encoding=\"UTF-16\"");
        QByteArray utf16("\xFF\xFE", 2);   // a little-endian byte order mark
        utf16 += QByteArray(reinterpret_cast<const char *>(page.utf16()), page.size() * 2);
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{utf16}});
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QCOMPARE(read.notes, QStringList{""});
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    // Entities that expand to a billion characters stop at QXmlStreamReader's expansion limit.
    void anEntityExpansionBombIsntExpanded()
    {
        QByteArray dtd = "<!DOCTYPE p:notes [<!ENTITY e0 \"xxxxxxxxxx\">";
        for (int i = 1; i <= 9; ++i) {
            dtd += QStringLiteral("<!ENTITY e%1 \"").arg(i).toUtf8();
            for (int j = 0; j < 10; ++j)
                dtd += QStringLiteral("&e%1;").arg(i - 1).toUtf8();
            dtd += "\">";
        }
        dtd += "]>";
        QByteArray page = notesPage({"BOMB"});
        page.insert(page.indexOf("<p:notes"), dtd);
        page.replace("BOMB", "&e9;");
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{page}, {notesPage({"Kept"})}});
        QElapsedTimer timer;
        timer.start();
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QVERIFY2(timer.elapsed() < 5000, QByteArray::number(timer.elapsed()));
        QCOMPARE(read.notes, (QStringList{"", "Kept"}));
        QCOMPARE(read.unreadable, QList<int>{1});
    }

    void aFileThatIsntAZipIsReported()
    {
        const QString path = m_dir.filePath("not-a-deck.pptx");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("plain text, not a zip");
        file.close();
        const DeckNotesRead read = readDeckNotes(path);
        QVERIFY(read.notes.isEmpty());
        QVERIFY(!read.error.isEmpty());
    }

    // Without presentation.xml's slide list, nothing says which notes go with which slide.
    void aDeckWithNoSlideListIsReported()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes({{notesPage({"Orphan"})}});
        parts.remove("ppt/presentation.xml");
        const DeckNotesRead read = readDeckNotes(deck(parts));
        QVERIFY(read.notes.isEmpty());
        QVERIFY(!read.error.isEmpty());
    }

    void aCancelledReadReturnsNoNotes()
    {
        const std::atomic_bool cancel = true;
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({"One"})}}), &cancel);
        QVERIFY(read.notes.isEmpty());
        QCOMPARE(read.error, QStringLiteral("Cancelled."));
    }

    // The read stops once a deck's parts add up to more than the budget (#488).
    void aDeckOverTheReadBudgetIsReported()
    {
        QList<NotesSlide> slides;
        for (int i = 0; i < 20; ++i)
            slides << NotesSlide{notesPage({QString(400, QLatin1Char('a' + i))})};
        const DeckNotesRead read = readDeckNotes(deck(slides), nullptr, 4096);
        QVERIFY(read.notes.isEmpty());
        QVERIFY(read.error.contains("too large"));
    }
};

QTEST_GUILESS_MAIN(DeckNotesTest)
#include "tst_decknotes.moc"
