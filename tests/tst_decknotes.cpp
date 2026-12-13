#include "deck/decknotes.h"
#include "syntheticdeck.h"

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
    int m_decks = 0;

private slots:
    void eachSlidesNotesAreReadInTheDecksOrder()
    {
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({"Welcome"})}, {notesPage({"Point one"})},
                                                       {notesPage({"Close in prayer"})}}));
        QCOMPARE(read.error, QString());
        QCOMPARE(read.notes, (QStringList{"Welcome", "Point one", "Close in prayer"}));
    }

    // LibreOffice leaves hidden slides out of the PDF, so their notes would land on the next slide.
    void aHiddenSlideIsLeftOut()
    {
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({"Shown"})}, {notesPage({"Hidden"}), true},
                                                       {notesPage({"After"})}}));
        QCOMPARE(read.notes, (QStringList{"Shown", "After"}));
    }

    // Each paragraph is a line, a line break inside one is a line too, and runs join up. The
    // slide number on the notes page ("7") isn't part of the notes.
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

    // A slide with no notes page, or an empty one, keeps its place so later notes stay in line.
    void aSlideWithNoNotesKeepsItsPlace()
    {
        const DeckNotesRead read = readDeckNotes(deck({{}, {notesPage({})}, {notesPage({"Last"})}}));
        QCOMPARE(read.notes, (QStringList{"", "", "Last"}));
    }

    // Notes longer than the slide notes' limit are cut there, as a typed note can't pass it.
    void longNotesAreCutAtTheNotesLimit()
    {
        const QString longNotes(5000, QLatin1Char('x'));
        const DeckNotesRead read = readDeckNotes(deck({{notesPage({longNotes})}}));
        QCOMPARE(read.notes.value(0), QString(2000, QLatin1Char('x')));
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

    // Without presentation.xml's slide list there's no telling which notes go with which slide.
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

    // A deck whose parts add up to more than the budget stops being read (#488).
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
