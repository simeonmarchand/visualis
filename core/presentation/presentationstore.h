#pragma once

#include "presentation/presentation.h"

#include <QStringList>

#include <optional>

namespace visualis {

class Library;

// Reads and writes presentations in a Library (#345). The caller publishes the slide files
// with publishPartial, in the same step that writes the rows.
class PresentationStore
{
public:
    explicit PresentationStore(Library &library);

    // Inserts a new presentation or replaces an existing one's details and slides. A new
    // presentation gets a created time, and an id unless the caller chose one. Runs only inside
    // a transaction the caller opened. Returns empty when written, otherwise the reason it
    // wasn't. Refuses a slide whose file doesn't match its hash.
    QString write(Presentation &presentation);
    // A slide row whose file doesn't match its hash comes back with an empty `file`, so the app
    // never opens a file outside the media folder.
    std::optional<Presentation> load(const QUuid &id) const;

    // `partials` holds the slides' copies in media/.partial/, in slide order. Publishes each copy
    // to its slide's file, then writes `presentation` as write() does. Runs only inside a
    // transaction the caller opened. Returns empty on success, otherwise the reason it failed.
    QString publishAndWrite(Presentation &presentation, const QStringList &partials);

    struct Result {
        bool ok = true;
        QString error;
        bool busy = false;   // another program holds the write lock; nothing was published
    };
    // Re-import (#347) replaces presentation `id`'s slides, deck file and stamp with `fresh`'s,
    // in one transaction that doesn't wait for the write lock. The presentation keeps its id,
    // title and created time, so every item that shows it shows the new slides.
    Result replaceSlides(const QUuid &id, Presentation fresh, const QStringList &partials);

private:
    Library &m_library;
};

} // namespace visualis
