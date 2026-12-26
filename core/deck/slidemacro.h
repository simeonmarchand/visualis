#pragma once

#include <QSize>
#include <QString>
#include <QStringList>

namespace visualis {

// The LibreOffice Basic macro that draws every shown slide of a deck to a PNG (#618), and the files
// it reports through. LibreOffice can't return a macro's result, and it exits with 0 even when the
// macro fails. convertToImages in deckconvert.h runs it.

// Puts the macro in the LibreOffice profile at `profile`, which must not have been used yet, and
// marks the profile as set up. Otherwise LibreOffice's first start replaces the macro with its own
// defaults. Returns why it couldn't, or an empty string.
QString installSlideMacro(const QString &profile);

// The soffice argument that runs the macro on `deck`. It draws into `folder`, which must exist and
// be empty, at the largest size that fits in `size` and keeps the slides' shape.
QString slideMacroUrl(const QString &deck, const QString &folder, QSize size, int maxSlides);

struct SlideMacroResult {
    enum class Outcome {
        Drawn,
        NotOpened,   // LibreOffice couldn't open the deck, or it isn't a presentation
        TooMany,     // more than maxSlides shown slides; none were drawn
        Failed,      // the macro failed, or never ran
    };
    Outcome outcome = Outcome::Failed;
    int slides = 0;   // for Drawn and TooMany
    QString error;    // LibreOffice's message, for Failed
};

// What the macro reported in `folder`. Drawn means that every image it counted is there.
SlideMacroResult readSlideMacroResult(const QString &folder);

// The images in `folder`, in slide order, once readSlideMacroResult says Drawn.
QStringList slideMacroImages(const QString &folder);

} // namespace visualis
