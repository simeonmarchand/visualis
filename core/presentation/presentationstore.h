#pragma once

#include "presentation/presentation.h"

#include <QStringList>

#include <functional>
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

    // A presentation as the library lists it (#491).
    struct Summary {
        QUuid id;
        QString title;
        int slideCount = 0;
        QString firstSlideFile;   // relative to media/; empty when it has no slides or the row is bad
        int services = 0;         // how many services have an item that shows it
        bool operator==(const Summary &) const = default;
    };
    // Returns every presentation, sorted by title without regard to case.
    QList<Summary> list() const;
    // Returns the titles of the services with an item that shows presentation `id`, newest
    // first. The delete dialog lists them before deleting. Returns nothing when the read failed. A caller
    // must not take that for an unused presentation.
    std::optional<QStringList> usedBy(const QUuid &id) const;

    // `partials` holds the slides' copies in media/.partial/, in slide order. Publishes each copy
    // to its slide's file, then writes `presentation` as write() does. Runs only inside a
    // transaction the caller opened. Returns empty on success, otherwise the reason it failed.
    QString publishAndWrite(Presentation &presentation, const QStringList &partials);

    struct Result {
        bool ok = true;
        QString error;
        bool busy = false;   // another program holds the write lock; nothing was published
        int removed = 0;     // remove(), removeUnused(): how many presentations were deleted
    };
    // Re-import (#347) replaces presentation `id`'s slides, deck file and stamp with `fresh`'s,
    // in one transaction that doesn't wait for the write lock. The presentation keeps its id,
    // title and created time, so every item that shows it shows the new slides.
    Result replaceSlides(const QUuid &id, Presentation fresh, const QStringList &partials);
    // Deletes the presentations in one transaction that doesn't wait for the write lock (#491).
    // Then it deletes each of their slide files that no other row uses. It skips an id that isn't
    // in the library. Items that show a deleted presentation stay in their services and show
    // nothing.
    Result remove(const QList<QUuid> &ids);
    // Deletes every presentation that no service item shows, except `keep`, as remove() does.
    // The same transaction decides which presentations are unused and deletes them.
    Result removeUnused(const QUuid &keep);

private:
    // Deletes the presentations whose keys `pick` returns, in one transaction that doesn't wait
    // for the write lock. Then it deletes their slide files that no other row uses. `pick` runs
    // inside the transaction.
    Result removeWhere(const std::function<std::optional<QStringList>()> &pick);

    Library &m_library;
};

} // namespace visualis
