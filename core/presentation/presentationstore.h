#pragma once

#include "presentation/presentation.h"

#include <optional>

namespace visualis {

class Library;

// Reads and writes presentations in a Library (#345). Their slide files are published by the
// caller (publishPartial), in the same step that writes the rows.
class PresentationStore
{
public:
    explicit PresentationStore(Library &library);

    // Inserts a new presentation (giving it an id, unless the caller chose one, and a created
    // time) or replaces an existing one's details and slides. Runs only inside a transaction
    // the caller opened. Empty when written; otherwise why not. Refuses a slide whose file
    // isn't its hash's.
    QString write(Presentation &presentation);
    // A slide row whose file isn't its hash's comes back with an empty `file`, so nothing is
    // ever opened outside the media folder.
    std::optional<Presentation> load(const QUuid &id) const;

private:
    Library &m_library;
};

} // namespace visualis
