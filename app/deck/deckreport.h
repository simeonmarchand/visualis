#pragma once

#include "deck/deckconvert.h"

#include <QString>

namespace visualis {

// The deck report (#348). ServiceList puts it after the report line in `reportDetails`.

// Advice for the operator about a deck that wasn't added because of `failure`. Returns "" when
// the error message is enough on its own.
QString deckAdvice(DeckFailure failure);
// Warnings for a deck that was added. They list the fonts LibreOffice replaced, say why the
// fonts weren't checked, and say why the notes are missing or cut. Returns "" when there are
// no warnings.
QString deckWarnings(const FontReport &fonts, const QString &notesProblem);

} // namespace visualis
