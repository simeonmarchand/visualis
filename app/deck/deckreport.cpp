#include "deck/deckreport.h"

#include <QStringList>

namespace visualis {

QString deckAdvice(DeckFailure failure)
{
    switch (failure) {
    case DeckFailure::NoConverter:   // the error already says to install LibreOffice
        return QStringLiteral("LibreOffice is free from libreoffice.org. Once it's installed, add the deck again; "
                              "File > Import PowerPoint… shows whether Visualis finds it. Or export the deck as a PDF "
                              "and add the PDF, which needs no converter.");
    case DeckFailure::Unreadable:
        return QStringLiteral("Check that the file opens in PowerPoint or Keynote, and that it has finished "
                              "downloading or syncing. Saving it again, or exporting it as a PDF and adding the PDF, "
                              "often gets past a file LibreOffice can't open.");
    case DeckFailure::ConverterFailed:
        return QStringLiteral("Try again. If it fails again, export the deck as a PDF from PowerPoint or Keynote and "
                              "add the PDF, which needs no converter.");
    case DeckFailure::TimedOut:
        return QStringLiteral("LibreOffice's first run after it's installed or updated can be slow. Try again. If it "
                              "times out again, export the deck as a PDF from PowerPoint or Keynote and add the PDF, "
                              "which needs no converter.");
    case DeckFailure::TooManyPages:
        return QStringLiteral("Split the deck, or remove the slides you won't show, then add it again.");
    case DeckFailure::RenderFailed:
        return QStringLiteral("Export the deck as a PDF again from PowerPoint or Keynote, without a password, and add "
                              "the new file.");
    case DeckFailure::StoreFailed:
        return QStringLiteral("Check that the disk the library is on has free space and that Visualis can write to "
                              "it, then try again.");
    case DeckFailure::None:
    case DeckFailure::NotADeck:   // its error already names the kinds Visualis takes
    case DeckFailure::Cancelled:
        return {};
    }
    return {};
}

QString deckWarnings(const QString &deck, const FontReport &fonts, const QString &notesProblem)
{
    // For a deck that isn't PowerPoint, the fonts and notes errors both say only that Visualis
    // doesn't read them. Warning about that would mark every Keynote deck "with warnings".
    if (!fontsAreChecked(deck))
        return {};
    QStringList parts{fonts.warning};
    if (!fonts.missing.isEmpty()) {
        QString list;
        for (const QString &font : fonts.missing)
            list += QStringLiteral("    ") + font + QLatin1Char('\n');
        parts << QStringLiteral("These fonts in the deck aren't installed on this computer, so LibreOffice drew their "
                                "text in another font. Lines may wrap or sit differently than in the deck:\n")
                     + list
                     + QStringLiteral("Install them, then re-import the deck. Or export the deck as a PDF on the "
                                      "computer that made it, and add the PDF.");
    }
    // When the deck's package can't be read, convertToImages gives the same reason for its fonts
    // and its notes. Say it once.
    const QString fontsPrefix = QStringLiteral("Couldn't check the deck's fonts: ");
    const QString notesPrefix = QStringLiteral("Couldn't read the deck's notes: ");
    if (fonts.error.startsWith(fontsPrefix) && notesProblem.startsWith(notesPrefix)
        && fonts.error.sliced(fontsPrefix.size()) == notesProblem.sliced(notesPrefix.size()))
        parts << QStringLiteral("Couldn't read the deck's fonts or notes: ") + fonts.error.sliced(fontsPrefix.size());
    else
        parts << fonts.error << notesProblem;
    parts.removeAll(QString());
    return parts.join(QStringLiteral("\n\n"));
}

QString imageFolderWarnings(const QStringList &skipped)
{
    const QString noNotes = QStringLiteral("Slide images have no speaker notes, so the stage display shows none for "
                                           "these slides.");
    if (skipped.isEmpty())
        return noNotes;
    QString list;
    for (const QString &file : skipped)
        list += QStringLiteral("    ") + file + QLatin1Char('\n');
    return QStringLiteral("These files in the folder aren't PNG or JPEG images, so they were left out:\n") + list
         + QLatin1Char('\n') + noNotes;
}

} // namespace visualis
