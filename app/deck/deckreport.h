#pragma once

#include "deck/deckconvert.h"

#include <QString>

namespace visualis {

// The deck report (#348), which ServiceList puts after the report line in `reportDetails`.

// What the operator can do about a deck that wasn't added for `failure`, or "" when the error
// says all there is.
QString deckAdvice(DeckFailure failure);
// For a deck that was added: the fonts LibreOffice replaced, why they weren't checked, and why
// its notes are missing or cut. "" when there's nothing to say.
QString deckWarnings(const FontReport &fonts, const QString &notesProblem);

} // namespace visualis
