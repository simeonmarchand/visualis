#include "deck/deckreport.h"

#include <QtTest>

using namespace visualis;

// Tests the deck report (#348): advice for a deck that wasn't added, and warnings for one that was.
class DeckReportTest : public QObject
{
    Q_OBJECT

private slots:
    // A deck that wasn't added gets advice, unless the error message is enough on its own.
    void eachFailureHasItsAdvice_data()
    {
        QTest::addColumn<DeckFailure>("failure");
        QTest::addColumn<QString>("advice");
        QTest::newRow("no converter") << DeckFailure::NoConverter << "libreoffice.org";
        QTest::newRow("unreadable") << DeckFailure::Unreadable << "opens in PowerPoint or Keynote";
        QTest::newRow("converter failed") << DeckFailure::ConverterFailed << "Try again.";
        QTest::newRow("too many pages") << DeckFailure::TooManyPages << "Split the deck";
        QTest::newRow("render failed") << DeckFailure::RenderFailed << "Export the deck";
        QTest::newRow("store failed") << DeckFailure::StoreFailed << "free space";
        QTest::newRow("not a deck") << DeckFailure::NotADeck << "";
        QTest::newRow("cancelled") << DeckFailure::Cancelled << "";
        QTest::newRow("none") << DeckFailure::None << "";
    }

    void eachFailureHasItsAdvice()
    {
        QFETCH(DeckFailure, failure);
        QFETCH(QString, advice);
        const QString given = deckAdvice(failure);
        QVERIFY2(advice.isEmpty() ? given.isEmpty() : given.contains(advice), qPrintable(given));
    }

    void aTimedOutDeckIsToldToTryAgain()
    {
        QCOMPARE(deckAdvice(DeckFailure::TimedOut),
                 QStringLiteral("LibreOffice's first run after it's installed or updated can be slow. Try again. If it "
                                "times out again, export the deck as a PDF from PowerPoint or Keynote and add the PDF, "
                                "which needs no converter."));
    }

    // An added deck's warnings list the fonts LibreOffice replaced and say why the notes are
    // missing or cut.
    void theWarningsListTheMissingFontsAndNotes()
    {
        const FontReport fonts{{"Brand Sans", "Montserrat Bold"}, {}};
        QCOMPARE(deckWarnings("Sermon.pptx", fonts, "Slides 2 and 3 have notes over 2000 characters."),
                 QStringLiteral("These fonts in the deck aren't installed on this computer, so LibreOffice drew their "
                                "text in another font. Lines may wrap or sit differently than in the deck:\n"
                                "    Brand Sans\n"
                                "    Montserrat Bold\n"
                                "Install them, then re-import the deck. Or export the deck as a PDF on the computer "
                                "that made it, and add the PDF.\n\n"
                                "Slides 2 and 3 have notes over 2000 characters."));
        QCOMPARE(deckWarnings("Sermon.pptx", {{}, "Couldn't check the deck's fonts: it's damaged."}, {}),
                 QStringLiteral("Couldn't check the deck's fonts: it's damaged."));
    }

    // #518: a deck converted without its embedded fonts says so before the fonts that were replaced.
    void theWarningsSayTheEmbeddedFontsWereLeftOut()
    {
        const FontReport fonts{{"Lobster"}, {}, "LibreOffice couldn't convert the deck with its embedded fonts, so "
                                                "Visualis converted it without them."};
        QCOMPARE(deckWarnings("Sermon.pptx", fonts, {}),
                 QStringLiteral("LibreOffice couldn't convert the deck with its embedded fonts, so Visualis converted it "
                                "without them.\n\n"
                                "These fonts in the deck aren't installed on this computer, so LibreOffice drew their "
                                "text in another font. Lines may wrap or sit differently than in the deck:\n"
                                "    Lobster\n"
                                "Install them, then re-import the deck. Or export the deck as a PDF on the computer "
                                "that made it, and add the PDF."));
    }

    // A PowerPoint deck whose package can't be read gives one reason for its fonts and notes.
    void oneReasonForFontsAndNotesIsGivenOnce()
    {
        const QString why = QStringLiteral("LibreOffice took longer than 60 seconds.");
        QCOMPARE(deckWarnings("Sermon.ppt", {{}, "Couldn't check the deck's fonts: " + why},
                              "Couldn't read the deck's notes: " + why),
                 "Couldn't read the deck's fonts or notes: " + why);
        // Each different reason is listed.
        QCOMPARE(deckWarnings("Sermon.pptx", {{}, "Couldn't check the deck's fonts: it's damaged."},
                              "Couldn't read the deck's notes: one is too long."),
                 QStringLiteral("Couldn't check the deck's fonts: it's damaged.\n\n"
                                "Couldn't read the deck's notes: one is too long."));
    }

    void aCleanDeckHasNoWarnings()
    {
        QCOMPARE(deckWarnings("Sermon.pptx", {}, {}), QString());
    }

    // Visualis reads fonts and notes from PowerPoint decks only. Not reading them isn't a warning
    // for a Keynote or OpenDocument deck. Otherwise every such deck would come in "with warnings".
    void aDeckWhoseFontsArentReadHasNoWarnings()
    {
        const QString why = QStringLiteral("Visualis reads the fonts and notes of PowerPoint decks only.");
        for (const QString deck : {"Sermon.key", "Sermon.odp"})
            QCOMPARE(deckWarnings(deck, {{}, "Couldn't check the deck's fonts: " + why},
                                  "Couldn't read the deck's notes: " + why),
                     QString());
    }
};

QTEST_GUILESS_MAIN(DeckReportTest)
#include "tst_deckreport.moc"
