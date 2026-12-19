#pragma once

#include "deck/deckconvert.h"

#include <QString>

namespace visualis {

// The deck report (#348). ServiceList puts it after the report line in `reportDetails`.

// Advice for the operator about a deck that wasn't added because of `failure`. Returns "" when
// the error message is enough on its own.
QString deckAdvice(DeckFailure failure);
// Warnings for `deck`, which was added. They say when LibreOffice drew it without its embedded
// fonts, list the fonts LibreOffice replaced, say why the fonts weren't checked, and say why the
// notes are missing or cut. Returns "" when there are no warnings. Also returns "" for a deck
// whose fonts and notes Visualis doesn't read (fontsAreChecked).
QString deckWarnings(const QString &deck, const FontReport &fonts, const QString &notesProblem);
// Warnings for an added folder of slide images (#515). They list the `skipped` files and say
// that the slides have no speaker notes.
QString imageFolderWarnings(const QStringList &skipped);

} // namespace visualis
