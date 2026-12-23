#pragma once

#include "library/library.h"
#include "song.h"
#include "songmatch.h"

#include <QList>
#include <QSqlDatabase>
#include <functional>
#include <optional>

namespace visualis {

// Called by folder imports before each file, and once more at the end (done == total). Return
// false to stop: the import ends after the file in hand, reporting what it did so far.
using ImportProgress = std::function<bool(int done, int total)>;

struct SongSummary {
    QUuid id;
    QString title;
};

struct SongText {
    QUuid id;
    QString title;
    QStringList slides;   // every group's slides, groups in order
    // Their overrides, parallel to `slides`, with {} for a slide that has none. They hold each
    // slide's own box text (#504).
    QList<QJsonObject> slideOverrides;
};

// Reads and writes songs in a Library. A song is saved whole, in one transaction, so a
// half-written song never reaches the database.
class SongStore
{
public:
    explicit SongStore(Library &library);
    const Library &library() const { return m_library; }

    struct Result {
        bool ok = true;
        QString error;      // for the operator
        bool busy = false;  // NowOrBusy: another program holds the write lock; try again
    };

    // Saves the song, its groups, and its arrangements. Gives new songs, groups, and
    // arrangements ids, and sets the timestamps. Rejects arrangements that use another
    // song's groups or a group that doesn't exist, and songs over the limits in songlimits.h.
    // Inside a caller's transaction or Batch; on its own, use saveAlone.
    Result save(Song &song);
    // save() as a transaction of its own; a failure leaves `song` as it was. With NowOrBusy
    // (the GUI thread) it never waits for the write lock: `busy` if another program has it.
    // Not inside a Batch.
    Result saveAlone(Song &song, Library::Transaction::Lock lock);
    // Saves only the slide overrides of a song already in the library, and its updated time
    // (#95: the song editor's style edits, from the GUI thread during a service). With
    // NowOrBusy it never waits for the write lock: if another program holds it, it fails at
    // once with `busy` set. Refuses a song or group the library doesn't have, a group whose
    // slides changed there since `song` was loaded, and overrides over the limits.
    Result saveSlideOverrides(Song &song, Library::Transaction::Lock lock = Library::Transaction::Lock::NowOrBusy);
    // The same for several songs in one transaction (#567): it saves every song, or none.
    Result saveSlideOverrides(QList<Song> &songs, Library::Transaction::Lock lock = Library::Transaction::Lock::NowOrBusy);
    std::optional<Song> load(const QUuid &id) const;
    // Updates only an existing song's Planning Center link and credits (pco_song_id,
    // ccli_number, authors, copyright): no lyrics, arrangements, or timestamps. Inside a
    // caller's transaction it lands or rolls back with it (#103), and alone it's a transaction
    // of its own. Refuses a song that isn't in the library.
    Result updatePcoLink(const Song &song);
    // Deletes the song with its groups and arrangements. Never waits on another program's lock:
    // that's `busy`.
    Result remove(const QUuid &id);
    // Every song, sorted by title, ignoring case.
    QList<SongSummary> list() const;
    // Every song with what matching a Planning Center song needs (#55).
    QList<SongCandidate> matchCandidates() const;
    // Every title, in no order: cheaper than list() for duplicate checks. Nullopt if the read failed.
    std::optional<QStringList> titles() const;
    // Up to `limit` songs' titles and slide texts, in id order, starting after `after` (null:
    // from the first), so global search (#160) can read them a few at a time between events.
    // A group whose slides aren't readable JSON adds none. Never waits on another program's
    // lock (Library::writeNow); nothing if the read fails.
    std::optional<QList<SongText>> texts(const QUuid &after, int limit) const;

    struct PaletteRemap {
        Result result;
        int changed = 0;   // groups recolored; 0 when it had already run
        bool ran = false;  // this call did the remap, even if it changed nothing
    };
    // Runs once per library, for #266. For each group whose label is a known kind and whose color
    // is still that kind's pre-#266 default, it sets the color to defaultGroupColor(). Hand-picked
    // colors stay. The same transaction records that the remap ran, so a later run changes
    // nothing, even for a color someone sets back to an old default. If the database is busy or
    // the remap fails, nothing changes and nothing is recorded, so the next call runs it again.
    PaletteRemap remapOldGroupColors(Library::Transaction::Lock lock = Library::Transaction::Lock::NowOrBusy);

    // Several saves in one transaction, so they cost one disk sync (imports, #77). Each
    // save() inside it still lands or fails whole, but none is durable until commit(). Rolled
    // back if destroyed uncommitted.
    class Batch
    {
    public:
        explicit Batch(SongStore &store);
        ~Batch();
        Batch(const Batch &) = delete;
        Batch &operator=(const Batch &) = delete;
        Result commit();

    private:
        QSqlDatabase m_db;
        bool m_open = false;
    };

private:
    Library &m_library;
};

} // namespace visualis
