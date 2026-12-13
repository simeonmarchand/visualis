#pragma once

#include "presentation/presentation.h"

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

    // The deck a presentation was converted from, without its slides (#347).
    struct Source {
        QString path;
        DeckStamp stamp;
    };
    std::optional<Source> source(const QUuid &id) const;

private:
    Library &m_library;
};

} // namespace visualis
