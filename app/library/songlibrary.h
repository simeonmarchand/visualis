#pragma once

#include "song/song.h"
#include "song/songimport.h"
#include "song/songstore.h"
#include "template/template.h"

#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class QThread;
class CcliLicense;
class GroupLibrary;
class TemplateLibrary;

namespace visualis {
class Library;
class LiveState;
struct PcoSong;
class SongStore;
}

// The operator window's view of the song library: the searchable song list, the selected
// song's slides, taking a slide live, and getting songs in (ProPresenter files, Visualis
// JSON, pasted lyrics). Every write goes straight to the library; there's no Save.
class SongLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString folder READ folder NOTIFY libraryChanged)
    // Why the library couldn't be opened; empty when it's open.
    Q_PROPERTY(QString error READ error NOTIFY libraryChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY songsChanged)
    // {id, title} for songs matching the search, by title.
    Q_PROPERTY(QVariantList songs READ songs NOTIFY songsChanged)
    // The song count that heads the songs pane's list (#409): "139 songs", or "12 of 139 songs"
    // while the search hides some. It is "" when no library is open.
    Q_PROPERTY(QString countText READ countText NOTIFY songsChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedTitle READ selectedTitle NOTIFY selectionChanged)
    // {text, groupLabel, groupColor, liveIndex, songId, slideKey, groupId} per slide of the
    // selected song, in play order, including disabled slides dimmed (#533, #534).
    Q_PROPERTY(QVariantList selectedSlides READ selectedSlides NOTIFY selectionChanged)
    // What the last import or paste did, for the operator.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The report cut to a few lines for the library pane; the full one is behind Details.
    Q_PROPERTY(QString reportSummary READ reportSummary NOTIFY reportChanged)
    // An import is running or stopping (#69); "Importing 120 of 800 files…" says how far
    // it's got.
    Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)
    Q_PROPERTY(QString importProgress READ importProgress NOTIFY importProgressChanged)

public:
    explicit SongLibrary(QObject *parent = nullptr);
    ~SongLibrary() override;

    // Where the first-run setup offers to put the library: ~/Visualis, which iCloud doesn't sync.
    static QString defaultFolder();
    // Where the library was by default before #630: ~/Documents/Visualis. iCloud can sync Documents.
    static QString oldDefaultFolder();

    // Opens (or creates) the library. On failure the list is empty and `error` says why;
    // the rest of the app keeps working.
    Q_INVOKABLE bool openLibrary(const QString &folder);
    // Asks the open song and template editors to save the edits they hold, before a restore
    // (#351) closes the library. Returns the titles of the songs and templates whose edits stay
    // held because another program has the library busy. Empty when everything is saved. `unapplied` gets the
    // titles of the songs whose typing in Reflow waits for Apply (#581). Without it, they're returned too.
    QStringList saveHeldEdits(QStringList *unapplied = nullptr);
    // As saveHeldEdits(), but returns a sentence for the operator that says which edits are still
    // held, such as "Another program is using the library, so edits to "Amazing Grace" aren't
    // saved yet." Returns "" when all edits are saved.
    QString saveHeldEditsReport();
    // The songs and templates with edits that aren't in the library yet, for an export's report (#430). Each
    // id has a name such as "Song "Amazing Grace"". The call never changes what's on screen, asks the operator
    // anything or waits. It saves only Reflow typing that is waiting for the pause, and only if the song isn't
    // live. It leaves out a field in Edit or Theme that the operator is still typing in.
    QHash<QUuid, QString> unsavedEdits();
    // Returns sorted lines for the report, one for each song or template in `unsaved` that `used` returns true
    // for. `unsaved` comes from unsavedEdits().
    static QStringList unsavedLines(const QHash<QUuid, QString> &unsaved, const std::function<bool(const QUuid &)> &used);
    // Closes the library, leaving no library open and no error, so a restore (#351) can replace
    // its database. openLibrary opens it again.
    void closeLibrary();

    Q_INVOKABLE void select(const QString &id);
    // Returns {id, title} for the songs matching `query`, in the same form `songs` uses for
    // `search`. It doesn't change `search` (#341).
    Q_INVOKABLE QVariantList songsMatching(const QString &query) const;
    // Takes slide `index` of the selected song live.
    Q_INVOKABLE bool goLive(int index);
    // True when the selected library song is live (not from a service) and matches the live
    // snapshot, so Show mode's grid indexes line up with LiveState (#534).
    Q_INVOKABLE bool selectedMatchesLive() const;

    // Imports read and parse files on a worker thread (#69) and save what they read here, in
    // batches of a few milliseconds between events (#77): this library's connection is its
    // only writer, so no save ever waits on another connection's lock, and the operator
    // window and outputs keep going. One at a time: false, with nothing started,
    // while another runs or stops. When it's done the song list refreshes, `report` says what
    // it did, and importFinished() is emitted. Opening another library stops an import after
    // the file in hand, without waiting for it; its report says what it got through.
    Q_INVOKABLE bool importProPresenter(const QUrl &folder);
    Q_INVOKABLE bool importSongs(const QUrl &folder);   // a folder of Visualis JSON exports
    // Creates a song from pasted lyrics and selects it. Returns false (with `report` saying
    // why) when there's no title or no lyrics.
    Q_INVOKABLE bool createFromPaste(const QString &title, const QString &lyrics);
    // Deletes a song. What's live keeps showing (LiveState holds its own copy). Returns false (with
    // `report` saying why) when the song wasn't deleted.
    Q_INVOKABLE bool removeSong(const QString &id);
    // Closes the message (#619).
    Q_INVOKABLE void clearReport() { setReport({}); }

    // For the song editor: load a song, and save it whole (every edit saves at once).
    std::optional<visualis::Song> loadSong(const QUuid &id) const;
    // By default without waiting on another program (`busy`): the GUI thread, mid-service.
    visualis::SongStore::Result saveSong(visualis::Song &song,
                                         visualis::Library::Transaction::Lock lock = visualis::Library::Transaction::Lock::NowOrBusy);
    // Another store wrote these songs (a relink saved with its service): the list and the
    // selection show them as stored.
    void songsWritten(const QList<QUuid> &ids);
    // An import of another library's export (#540) added items of every kind, so each list reads
    // the library again.
    void notifyItemsImported();
    // Only its slide overrides (SongStore::saveSlideOverrides); by default without waiting on
    // another program.
    visualis::SongStore::Result saveSlideOverrides(visualis::Song &song,
                                                   visualis::Library::Transaction::Lock lock = visualis::Library::Transaction::Lock::NowOrBusy);

    // Changes slides of several songs at once, for Show's slide menu (#567). `slides` has a list of slide
    // keys per song id, as ShowSelection::keysBySong gives them. `change` is a SlideChange. It saves every
    // song or none, and doesn't wait for another program. It returns "", or the reason it failed, worded
    // for the operator. Undo doesn't cover it, because an undo history belongs to one song.
    // `asSeen` is what slidesAsSeen returned when the operator chose the slides. If a group that one of
    // them is in has other slides now, a key can name a different slide, so the change is refused.
    Q_INVOKABLE QString changeSlides(const QVariantMap &slides, const QVariantMap &change, const QVariantMap &asSeen);
    // Marks the stored slides of the groups `slides` are in, with a text per song id.
    Q_INVOKABLE QVariantMap slidesAsSeen(const QVariantMap &slides) const;
    // Those slides' SlideSettings, as stored.
    Q_INVOKABLE QVariantMap slideSettings(const QVariantMap &slides) const;

    // The open library, or null; for ServiceList, which keeps services in it.
    visualis::Library *library() const { return m_library.get(); }
    // The library's templates (#93), which this owns, and their snapshot.
    TemplateLibrary *templateLibrary() const { return m_templates; }
    const visualis::TemplateSet &templates() const;
    // The church-wide group list (#429). This class owns it.
    GroupLibrary *groupLibrary() const { return m_groups; }
    // The CcliLicense this library owns (#362) and its number, for the credit line that
    // liveItem() and liveSong() render. Code that renders a credit line listens to
    // CcliLicense::numberChanged.
    CcliLicense *ccliLicenseSetting() const { return m_ccliLicense; }
    QString ccliLicense() const;

    QString folder() const;
    // The folder openLibrary() last tried to open, even when opening failed (#536); empty after closeLibrary().
    QString attemptedFolder() const { return m_attemptedFolder; }
    visualis::Library::OpenError openError() const { return m_openError; }
    QString error() const { return m_error; }
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    QVariantList songs() const;
    QString countText() const;
    QString selectedId() const;
    QString selectedTitle() const;
    QVariantList selectedSlides() const;
    QString report() const { return m_report; }
    QString reportSummary() const { return summarizeReport(m_report, kReportSummaryLines); }
    bool importing() const { return m_import != nullptr; }
    QString importProgress() const;

    // Whether a title matches the search: every word of it appears, ignoring case.
    static bool matches(const QString &title, const QString &search);

signals:
    // The open library is about to close, so nothing may use it from now on. libraryChanged always follows.
    void libraryClosing();
    void libraryChanged();
    void songsChanged();
    // The stored songs changed (another library, an import, a save, a delete), not just the
    // search; always followed by songsChanged.
    void storedSongsChanged();
    // See notifyItemsImported(). Every list of library items follows it.
    void itemsImported();
    // Only these songs' slide overrides were saved. Edit mode's style, notes and box text do this, and so
    // do Show's changes to several songs. The song list doesn't change, so this signal is separate from
    // storedSongsChanged.
    void slideOverridesSaved(const QList<visualis::Song> &songs);
    // Emitted before a change to slides of several songs (#567). The song editor saves the edits it holds
    // to a song in `slides`, and sets `refusal` if the change can't be made on top of them.
    void slidesEditWanted(const QVariantMap &slides, QString *refusal);
    void selectionChanged();
    // For saveHeldEdits: an editor saves the edits it holds, and adds its song's title or
    // template's name to `held` when the busy library won't take them yet.
    // HeldTyping adds to `unapplied` the songs whose typing the operator hasn't applied (#581).
    void heldEditsWanted(QStringList *held, QStringList *unapplied);
    // For unsavedEdits. An editor adds its song or template if it has edits that aren't saved yet. The editor
    // must not save them, because saving can change what's on screen.
    void unsavedEditsWanted(QHash<QUuid, QString> *unsaved);
    void templatesChanged();
    void reportChanged();
    void importingChanged();
    void importProgressChanged();
    void importFinished();

public:
    // What an import did. Both importers' results become one of these, so the report is
    // written in one place (importReport).
    struct ImportSummary {
        QString source;   // "from ProPresenter", or empty
        QStringList imported;
        QList<std::pair<QString, QString>> skipped;   // file name, reason
        QList<std::pair<QString, QString>> failed;    // file name, error
        QStringList warnings;
        bool stopped = false;   // stopped part way: the lists say what was done before it
        int filesDone = 0;
        int filesTotal = 0;   // -1 when stopped before the files were counted
        QString noun = QStringLiteral("songs");   // what was imported: "songs", or "files" for media
        QString addedTo;   // a line on the playlist the files were added to (#419), or empty
    };
    static QString importReport(const ImportSummary &summary);
    // The first `maxLines - 1` lines and an "…and N more" line, or the report if it fits.
    static QString summarizeReport(const QString &report, int maxLines);
    static constexpr int kReportSummaryLines = 6;

    // Time spent saving imported songs per batch, before the batch commits (one disk sync).
    static constexpr int kSaveBudgetMs = 5;

private:
    // How an import lists and reads its files (on the worker), and what counts as a song
    // already in the library (when saving).
    struct ImportJob {
        QString source;
        std::function<QFileInfoList()> list;
        std::function<visualis::ImportFile(const QFileInfo &)> read;
        visualis::ImportWriter::Duplicates duplicates;
    };
    struct ImportRun;
    bool startImport(const ImportJob &job);
    void saveImported();   // one time-budgeted batch of what the worker has read
    void stopImport();     // tells the worker to stop and keeps the report so far
    void dropLibrary();    // stops an import and closes the library, with no signal
    void notifyLibraryChanged();   // after another library opened, or none
    void finishImport();
    ImportSummary importSummary() const;
    void setReport(const QString &report);
    // Re-renders the grid's previews and a song taken live from the library after its
    // template or the license changes. The live song keeps the license number it went live with,
    // unless the operator set a `newLicense` (#611).
    void renderAgain(bool newLicense = false);
    // Runs after the songs' overrides were saved. It updates what's live and the selected song, and emits
    // the signal.
    void overridesSaved(const QList<visualis::Song> &songs);
    // Updates LiveState in place when `song` is live from the library (not a service),
    // pinning the live slide by (groupId, indexInGroup).
    void updateLiveLibrarySong(const visualis::Song &song);

    std::unique_ptr<visualis::Library> m_library;
    std::unique_ptr<visualis::SongStore> m_store;
    QString m_attemptedFolder;
    visualis::Library::OpenError m_openError = visualis::Library::OpenError::None;
    QString m_error;
    QString m_search;
    std::optional<visualis::Song> m_selected;
    QString m_report;
    // The running import; null when none. The worker only touches its shared state, never
    // this object, so it can outlive it at quit.
    std::unique_ptr<ImportRun> m_import;
    QTimer m_importSave;   // saves what the worker has read, a batch at a time
    TemplateLibrary *m_templates = nullptr;   // a child; follows m_library
    GroupLibrary *m_groups = nullptr;          // a child; follows m_library
    CcliLicense *m_ccliLicense = nullptr;      // a child; follows m_library
};
