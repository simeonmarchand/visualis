#pragma once

#include "library/savedtext.h"
#include "library/unsavedreferences.h"
#include "live/liveitem.h"
#include "live/preflight.h"
#include "live/preservicecheck.h"
#include "live/rendereditem.h"
#include "media/mediaresolve.h"
#include "presentation/decksource.h"
#include "presentation/presentation.h"
#include "scripture/expansion.h"
#include "service/service.h"
#include "service/servicestore.h"

#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QHash>
#include <QSet>
#include <QSize>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class BibleLibrary;
class DeckWatch;
class MediaLibrary;
class MediaPreflight;
class MissingMediaSearch;
class ServiceMediaCheck;
class QJSEngine;
class QQmlEngine;
class QTimer;
class SongLibrary;
namespace visualis {
class LiveState;
class ScriptureExpander;
}

// The operator window's services (#51, W9): the list of services, the open one's items,
// and the selected item's slides for the grid. Opening a service only views it (#163);
// taking one of its items live makes it the service LiveState runs, so Next at an item's
// last slide carries on into that service's next item. Every edit saves to the library at
// once, as songs do, and updates LiveState without moving what's live.
class ServiceList : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, title, date} for every service, newest date first.
    Q_PROPERTY(QVariantList services READ services NOTIFY servicesChanged)
    Q_PROPERTY(QString openId READ openId NOTIFY serviceChanged)
    Q_PROPERTY(QString openTitle READ openTitle NOTIFY serviceChanged)
    // The open service's default background (#99), "" for none: it fills an empty background
    // layer when a slide carries none.
    Q_PROPERTY(QString serviceBackgroundId READ serviceBackgroundId NOTIFY serviceChanged)
    // Whether the open service came from a Planning Center plan, so it can be re-imported.
    Q_PROPERTY(bool openImported READ openImported NOTIFY serviceChanged)
    // {id, kind, title, songId, hasSlides, warnings, mediaWarnings, missing, canRelink, songPlaceholder,
    // suggestions, pcoRemoved, templateId, templateKind, backgroundId, canHaveBackground} per item of the
    // open service, in order. `mediaWarnings`: what the preflight found wrong with the media
    // it shows (#100), one line each, or ""; `missing`: the preflight's line for an item
    // whose song or presentation isn't in the library (#528), or ""; `canRelink`: the broken one
    // is the item's own. `templateId`:
    // the template the item picks, or "". `templateKind`: the kind of template its Template menu lists,
    // from templateKindFor (#363). `backgroundId`: its background override (#99), or
    // ""; `canHaveBackground`: whether one shows (songs and text; a media item is its asset).
    // `songPlaceholder`: an imported song not linked to the library yet; `suggestions`:
    // [{id, title}] of library songs it may be (#55); `pcoRemoved`: taken out of the plan in
    // Planning Center (#56). `songId`: a song item's library song, for Edit…; "" for others.
    // `duration` is a media item's video length, such as "5:05" (#409). It is "" when the item
    // has no video or the length isn't known.
    // `advanceSeconds` and `advanceThen` are the item's slide timer, as setItemAdvance takes them (#377).
    // `advanceText` describes the slide timer, or is "" when the item has none. It says when some slides have
    // their own time (#602).
    // `canTakeMedia` and `canClearMedia` say whether fillWithMedia and clearItemMedia work on the item (#622).
    // `mediaId` is a media item's file, or "". `needsFile` is true for a media item that has no file yet.
    // `canReimport` is true for a presentation item whose deck file is known (#347). `deckWarning`
    // tells the operator that this file changed since it was imported, or is "".
    Q_PROPERTY(QVariantList items READ items NOTIFY serviceChanged)
    // The open service's item count and media time (servicetotals.h), or "" when no service is open.
    Q_PROPERTY(QString totals READ totals NOTIFY serviceChanged)
    Q_PROPERTY(int selectedIndex READ selectedIndex NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedTitle READ selectedTitle NOTIFY selectionChanged)
    // The selected item's song, for the editor; empty for other kinds.
    Q_PROPERTY(QString selectedSongId READ selectedSongId NOTIFY selectionChanged)
    // {text, groupLabel, groupColor} per slide of the selected item, as LiveState steps them.
    Q_PROPERTY(QVariantList selectedSlides READ selectedSlides NOTIFY selectionChanged)
    // Whether an item is selected and Show mode lists the service, not a library song or a
    // looked-up passage picked since: what Return takes live.
    Q_PROPERTY(bool inGrid READ inGrid NOTIFY selectionChanged)
    // Show mode lists one of these: the whole open service (#156), the library song the
    // operator picked, or a looked-up passage (#416). It goes back to the service when the
    // operator picks a service item or opens a service, when a service item goes live, or
    // when another library opens.
    Q_PROPERTY(ShowSource showSource READ showSource NOTIFY selectionChanged)
    // What the last change or import did, when it's worth saying.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The full text for `report` when the line alone is incomplete (#348). It holds advice for
    // a deck that wasn't added, or the warnings for a deck that was. The text starts with the
    // report line. Each new report line replaces it, so it's empty unless its own report line
    // is showing.
    Q_PROPERTY(QString reportDetails READ reportDetails NOTIFY reportChanged)
    // Whether `report` is a check's "Checking…" line, which the check's result replaces.
    Q_PROPERTY(bool reportInProgress READ reportInProgress NOTIFY reportChanged)
    // The messages that quote the references typed and not saved (UnsavedReferences, #635), or "" if there
    // are none.
    Q_PROPERTY(QString unsavedReferences READ unsavedReferences NOTIFY unsavedReferencesChanged)
    // The missing-media preflight (#100): whether it's checking, and what it found for the
    // whole service ("" when nothing's wrong). Each item's lines are its `mediaWarnings`.
    Q_PROPERTY(bool preflightChecking READ preflightChecking NOTIFY preflightChanged)
    Q_PROPERTY(QString preflightSummary READ preflightSummary NOTIFY preflightChanged)
    // Names the service's files that are still in iCloud (#631), or is "". A late file isn't a problem.
    Q_PROPERTY(QString preflightWaiting READ preflightWaiting NOTIFY preflightChanged)
    // The ids of the open service's items whose slides Show mode hides under their header
    // (#155). Kept for the session only and never saved, so collapsing can't wait on the lock.
    Q_PROPERTY(QStringList collapsed READ collapsed NOTIFY collapsedChanged)

public:
    // `media`, for the preflight; without it nothing is verified.
    ServiceList(SongLibrary *songs, visualis::LiveState *live, MediaLibrary *media = nullptr, QObject *parent = nullptr);
    ~ServiceList() override;
    static ServiceList *create(QQmlEngine *qml, QJSEngine *);
    // Where scripture items get their passages and translations (#205); until it's set, they
    // have no slides. A change to the church's translations shows at once, except in a reading
    // that's live: that one stays as it is on screen until something else goes live.
    void followBibles(BibleLibrary *bibles);
    // Reports the result of "Refresh scripture" (ApiBibles, #208).
    void reportScripture(const QString &report) { reportFromJob(report); }
    // The audience output's width divided by its height (#509). ServiceList splits readings to fit
    // that shape. A change of shape splits them again, except a live reading, as with a change of
    // translation. The value is 16:9 until set, and ServiceList ignores a value that isn't a
    // positive number. main() updates it whenever OutputController.audienceAspect changes.
    void setAudienceAspect(qreal aspect);
    // The search for files the preflight finds missing (#421). The search's result becomes the
    // report line. Until this is set, the preflight doesn't search.
    void followMissingSearch(MissingMediaSearch *search);

    // Creates and opens a service. When it returns false, `report` says why, for the New Service dialog.
    Q_INVOKABLE bool createService(const QString &title);
    Q_INVOKABLE bool openService(const QString &id);
    // Service-level edits act on the service they name, whether or not it is open (#466).
    // A sidebar row's menu edits its own service without opening it. The edits never wait on
    // another program's lock. If another program holds the lock, or the service no longer
    // exists, nothing changes and `report` gives the reason.
    Q_INVOKABLE bool renameService(const QString &serviceId, const QString &title);
    // The live output keeps showing. If the live item came from this service, Next stops at
    // the end of that item. Deleting the open service closes it. Deleting any other service
    // leaves the open one unchanged.
    Q_INVOKABLE bool removeService(const QString &serviceId);

    // New items go after the selected one (at the end when nothing is selected) and are
    // selected. A song can also go at index `at`, where it was dropped (#263). If the song
    // isn't in the library, the add is refused and `report` gives the reason.
    Q_INVOKABLE bool addSong(const QString &songId, int at = -1);
    Q_INVOKABLE bool addHeader(const QString &serviceId, const QString &title);
    // A text item; an empty body is a blank slide.
    Q_INVOKABLE bool addText(const QString &serviceId, const QString &title, const QString &body);
    // A media item showing the asset (#99), at index `at` (where it was dropped; -1: after
    // the selection, as the others).
    Q_INVOKABLE bool addMedia(const QString &serviceId, const QString &assetId, const QString &title, int at);
    // A reading (#206) of `reference` as written ("rom 8:28-39"), titled with its display form
    // ("Romans 8:28–39"), in `translation` as in visualis::newReading, at `at` as in addMedia. Refused,
    // with `report` saying why, when the reference can't be read.
    Q_INVOKABLE bool addScripture(const QString &serviceId, const QString &reference, int at = -1,
                                  const QString &translation = {});
    // Adds an item at `at`, as addMedia does, that shows a presentation already in the library
    // (#491). The item takes the presentation's title. Refuses when the presentation is gone,
    // and `report` gives the reason.
    Q_INVOKABLE bool addStoredPresentation(const QString &serviceId, const QString &presentationId, int at = -1);
    // Where a new item goes in a service: after the item `after` (null: at the top), or at the
    // end. It names that item by id, so it still holds when the list changes before the item
    // goes in, as it can while a deck converts (#345). If that item is gone, the end.
    struct Placement {
        bool atEnd = true;
        QUuid after;
    };
    // The placement for index `at` in the open service `serviceId`: after the item above it, the
    // top for 0, or the end for the list's length. -1 means after the selection, or the end when
    // nothing is selected. A service that isn't open gets its end.
    // None for an `at` outside the list.
    std::optional<Placement> placementFor(const QString &serviceId, int at) const;
    // Adds a presentation item (#345) for a converted deck, titled as the presentation, to service
    // `serviceId` where `where` says. Unlike the other adds, it leaves the selection alone: the
    // deck arrives seconds after the operator dropped it, and Return must still take live what they
    // selected since. A folded section it lands in unfolds. `partials` are the slides' copies in
    // media/.partial/, in order. Everything runs in one transaction under the library's write lock.
    // Each copy is published to its slide's file, and the presentation, its slides and the item are
    // saved. This function reports nothing. When the library is busy, it sets `busy` and publishes
    // nothing, so the caller can retry with the same copies. The caller reports a failure with
    // reportPresentationNotSaved. A failure may leave published slides with no row, and the next
    // sweep removes them (#114).
    visualis::ServiceStore::Result addPresentation(const QString &serviceId, visualis::Presentation presentation,
                                                   const QStringList &partials, const Placement &where);
    enum class ShowSource { Service, LibrarySong, Passage };
    Q_ENUM(ShowSource)
    enum class PresentationSave { Add, Reimport };
    // Reports that a deck wasn't added or re-imported, and why. For a re-import, `title` is the
    // item's title, or "" when the title isn't known. `advice` tells the operator what to do and
    // goes in `reportDetails` (#348).
    void reportPresentationNotSaved(PresentationSave save, const QString &title, const QString &why,
                                    const QString &advice = {});
    // Reports that a deck was added or re-imported. The `warnings` come from deckWarnings and go
    // in `reportDetails` (#348).
    void reportPresentationSaved(PresentationSave save, const QString &title, const QString &warnings);
    // Re-import (#347) replaces presentation `presentation`'s slides with a deck converted again
    // from its file, through PresentationStore::replaceSlides. Every item that shows the
    // presentation keeps its place and settings. Like addPresentation, it reports nothing. The
    // caller reports with reportPresentationSaved or reportPresentationNotSaved.
    visualis::ServiceStore::Result replacePresentation(const QUuid &presentation, visualis::Presentation fresh,
                                                       const QStringList &partials);
    // Presentations were deleted from the library (#491). The items that showed them now show
    // nothing.
    void presentationsDeleted();
    // The deck file of presentation item `itemId` in the open service `serviceId`, when it has one.
    std::optional<visualis::DeckSource> deckSource(const QString &serviceId, const QString &itemId) const;
    Q_INVOKABLE bool removeItem(const QString &serviceId, const QString &itemId);
    // These set a header's color and title (#412). The color is "#rrggbb", or empty for none.
    // The title is trimmed and must not be empty. Each setter saves at once and never waits on
    // another program's lock, like setItemTemplate. Each refuses an item that isn't a header and
    // puts the reason in `report`.
    Q_INVOKABLE bool setHeaderColor(const QString &serviceId, const QString &itemId, const QString &color);
    Q_INVOKABLE bool renameHeader(const QString &serviceId, const QString &itemId, const QString &title);
    // Updates a text item's title and body (#507). Trims both; an empty title defaults to
    // "Text", or "Blank" when the body is also empty, matching addText.
    Q_INVOKABLE bool editText(const QString &serviceId, const QString &itemId, const QString &title,
                              const QString &body);
    // A reading's passage (#206). Each saves at once and never waits on another program's
    // lock, as setItemTemplate; each is refused for an item that isn't a reading.
    // Its reference as written: refused, with the reason in `report`, when it can't be read. A
    // title that was the reference the reading showed (its body, or its title when it has no
    // body), as written or in display form, follows; one of the operator's stays.
    // When it reads as other verses, moved slide breaks are cleared, as re-import does
    // (itempassage::referenceChanged), and pasted text for the old verses stops showing.
    Q_INVOKABLE bool setReadingReference(const QString &serviceId, const QString &itemId, const QString &reference);
    // Quotes in `unsavedReferences` what was typed for a reading, when the Reading tab drops it. The reading
    // is `itemId`, titled `title`, in service `serviceId`. The message says why the reference wasn't saved.
    // Either the reading is live, and only Return changes what the audience sees, or the reading was removed,
    // another service was opened, the library was closed, or the save failed.
    Q_INVOKABLE void reportUnsavedReference(const QString &serviceId, const QString &itemId, const QString &title,
                                            const QString &typed);
    // Closes the messages in `unsavedReferences`.
    Q_INVOKABLE void clearUnsavedReferences() { m_unsavedReferences.clear(); }
    // Its translations by abbreviation, in order; none: the church's default.
    Q_INVOKABLE bool setReadingTranslations(const QString &serviceId, const QString &itemId, const QStringList &abbrevs);
    // The Reading tab's picker (itempassage::chooseTranslation), on the reading as stored.
    Q_INVOKABLE bool chooseReadingTranslation(const QString &serviceId, const QString &itemId, const QString &abbrev,
                                              bool chosen);
    // "single", "side_by_side" or "alternating" (itempassage.h).
    Q_INVOKABLE bool setReadingLayout(const QString &serviceId, const QString &itemId, const QString &layout);
    // The template whose reference region draws the reading's reference (#417). "" means the
    // reading's own template draws it.
    Q_INVOKABLE bool setReadingReferenceTemplate(const QString &serviceId, const QString &itemId,
                                                 const QString &templateId);
    // Reflow mode: whether the verse starts a slide (true) or joins the slide before (false).
    Q_INVOKABLE bool setReadingBreak(const QString &serviceId, const QString &itemId, const QString &verseId,
                                     bool startsSlide);
    // Back to the splitter's own breaks.
    Q_INVOKABLE bool resetReadingBreaks(const QString &serviceId, const QString &itemId);
    // Text pasted for a translation the app can't look up (#207), kept as pasted; empty takes
    // it out. Refused, with `report` saying why, over itempassage's caps.
    Q_INVOKABLE bool setReadingPastedText(const QString &serviceId, const QString &itemId, const QString &abbrev,
                                          const QString &text);
    // Reading `itemId` of the open service, for the passage editor; none for another kind.
    std::optional<visualis::RenderedItem> reading(const QUuid &itemId) const;
    // A reading expanded and rendered with the library's templates, the same way the service's
    // readings are. It also works for a reading in no service (#416).
    visualis::RenderedItem expandReading(const visualis::ServiceItem &item) const;
    // A service as stored and its items as they would go live, for printing (#432). It doesn't have to
    // be open. Returns none if it isn't in the library.
    struct RenderedService {
        visualis::Service service;
        QList<visualis::RenderedItem> items;   // one for each of the service's
        visualis::MediaSnapshot media;         // for the videos' lengths
    };
    std::optional<RenderedService> renderedService(const QUuid &id) const;
    // Resolving a placeholder (#55). Requires the stored item to still be an unresolved
    // placeholder inside the transaction so an external link is never overwritten. Linking an
    // imported song remembers its Planning Center id on the library song, so it matches at
    // once next time.
    Q_INVOKABLE bool linkSong(const QString &serviceId, const QString &itemId, const QString &songId);
    // Same as linkSong, for a song just saved from pasted lyrics: if linking refuses for any
    // reason, the report also tells the operator the new song was kept in the song library.
    Q_INVOKABLE bool linkPastedSong(const QString &serviceId, const QString &itemId, const QString &songId);
    // Keeps the item's place as one blank slide.
    Q_INVOKABLE bool leaveBlank(const QString &serviceId, const QString &itemId);
    // The template the item shows with in this service (#95); "" for the song's own. Never
    // waits on another program's lock: if one holds it, nothing changes and `report` says so.
    Q_INVOKABLE bool setItemTemplate(const QString &serviceId, const QString &itemId, const QString &templateId);
    // Which outputs draw a lower-third item in this service (#387): "main", "livestream", "both",
    // or "" to follow the item's template. Never waits on another program's lock.
    Q_INVOKABLE bool setItemLowerThirdRoute(const QString &serviceId, const QString &itemId, const QString &route);
    // Sets the item's planned length in this service (#562), in seconds, up to 24 hours. 0 goes
    // back to Planning Center's length. A header is refused. This never waits for another
    // program's lock.
    Q_INVOKABLE bool setItemPlannedLength(const QString &serviceId, const QString &itemId, int seconds);
    // Sets the item's slide timer in this service (#377). Each slide stays for `seconds`, up to an hour.
    // 0 removes the timer. `then` is what follows the last slide: "stay", "startOver" or "nextItem".
    // Refuses a header. Never waits for another program's lock.
    Q_INVOKABLE bool setItemAdvance(const QString &serviceId, const QString &itemId, int seconds, const QString &then);
    // Sets how long the item's slides `slideKeys` stay on screen (#602), in place of the `seconds` of the
    // item's slide timer. The keys are the `itemSlideKey` values from slidesFor. 0 makes the slides follow the
    // item's timer again. Refuses an item with no slide timer, and a key that names no slide of the item.
    // Never waits for another program's lock.
    Q_INVOKABLE bool setSlideTime(const QString &serviceId, const QString &itemId, const QStringList &slideKeys,
                                  int seconds);
    // Makes the item's slides `slideKeys` run the saved macro `macroId` when they're taken live (#604). The keys
    // are the same as for setSlideTime. The item stores `macroName`, and the menu shows it when the library no
    // longer has the macro. A `macroId` of "" removes the slides' macro. Refuses a key that names no slide of the
    // item. Doesn't run the macro, even when one of the slides is live. Never waits for another program's lock.
    Q_INVOKABLE bool setSlideMacro(const QString &serviceId, const QString &itemId, const QStringList &slideKeys,
                                   const QString &macroId, const QString &macroName);
    // The item's background in this service (#99), "" for none of its own (songs and text
    // only), and the default of the service it names, whether or not it is open (#466). Each is
    // an asset id or a color "#RRGGBB" (#399). Anything else is refused, and the refusal goes in
    // `report`.
    // Neither waits on another program's lock, the same as setItemTemplate. The live output
    // changes on the next slide, not immediately.
    Q_INVOKABLE bool setItemBackground(const QString &serviceId, const QString &itemId, const QString &backgroundId);
    Q_INVOKABLE bool setServiceBackground(const QString &serviceId, const QString &backgroundId);
    // The arrangement a song item plays in this service (#189); "" uses the song's default.
    // Clears any Planning Center custom sequence on the item. Never waits on another program's lock.
    Q_INVOKABLE bool setItemArrangement(const QString &serviceId, const QString &itemId, const QString &arrangementId);
    // Sets the item's own order, as labels in the format of its Planning Center order (#596). The
    // item's arrangement doesn't change. This never waits for another program to release its lock.
    bool setItemOrder(const QString &serviceId, const QString &itemId, const QStringList &labels);
    // Reads a song item's arrangement id and Planning Center custom sequence directly (without
    // serializing items() maps). Returns false if `serviceId` isn't open or `itemId` isn't in it.
    bool itemArrangementInfo(const QString &serviceId, const QString &itemId,
                             QString *arrangementId, QStringList *customSequence) const;
    // The titles of the open service's items that play arrangement `arrangementId` of song `songId`, one per
    // item. The question before the arrangement is deleted lists them (#580). `isDefault` says whether it is
    // the song's default. Items with no arrangement of their own play the default.
    Q_INVOKABLE QStringList arrangementUsedBy(const QString &songId, const QString &arrangementId, bool isDefault) const;
    // For media the preflight found broken (#100): points the item's own media (a media
    // item's asset, or its background in this service) at another asset, or removes it (a
    // media item leaves the service, or stays without a file if canClearMedia says so (#622); a
    // background goes, so the song's own show). A song's or
    // group's own background is the song editor's to change. Neither waits on another
    // program's lock, as setItemTemplate.
    // These take the service and the item by id, as the picker saw them: the choice may land
    // after another service was opened or the item went, and then nothing changes and
    // `report` says so. The service's default has its own two, and never stands in for an
    // item that isn't there. Like setServiceBackground, they change the service they name,
    // whether or not it is open (#466).
    Q_INVOKABLE bool relinkItem(const QString &serviceId, const QString &itemId, const QString &assetId);
    // Makes item `itemId` show file `assetId` from the media library (#622). canTakeMedia says which items
    // can: a plan's empty media item, a plain plan item such as "Welcome", or a media item that already has a
    // file. Everything else about the item stays the same. If this refuses, `report` gives the reason. If the
    // item is live, the screen doesn't change until the operator takes the item live again. When AirGuard says
    // that the item's file is on screen, the caller must ask the operator before calling this.
    // This changes the service it names, whether or not that service is open. It never waits for a lock that
    // another program holds. clearItemMedia works the same way.
    Q_INVOKABLE bool fillWithMedia(const QString &serviceId, const QString &itemId, const QString &assetId);
    // Clears the item's file, so the item is again what the plan made it. canClearMedia says which items can.
    Q_INVOKABLE bool clearItemMedia(const QString &serviceId, const QString &itemId);
    // Imports `file` into the media library and then gives it to the item, as fillWithMedia does. The service
    // must be open when this starts, but not when the import ends. Returns whether the import started. The item
    // doesn't change if the import fails, or if the operator changed the item or took it live meanwhile.
    // `report` then gives the reason.
    Q_INVOKABLE bool importIntoItem(const QString &serviceId, const QString &itemId, const QUrl &file);
    Q_INVOKABLE bool removeMissingMedia(const QString &serviceId, const QString &itemId);
    Q_INVOKABLE bool relinkServiceBackground(const QString &serviceId, const QString &assetId);
    Q_INVOKABLE bool removeServiceBackground(const QString &serviceId);
    // Moves the item at `from` to `to` (both indexes before the move); the moved item stays
    // selected if it was, and its section unfolds so it shows.
    Q_INVOKABLE bool moveItem(int from, int to);
    // Verifies the open service's media again, the same check that opening it runs (#100).
    // For any other service, verifies its media without opening it (#466). Either way,
    // `report` lists what the check found.
    Q_INVOKABLE bool runPreflight(const QString &serviceId);
    // Closes the message in `report` and its details (#619). Does nothing while it's in progress.
    Q_INVOKABLE void clearReport();
    // Selects item `index` (-1: none) and emits itemPicked.
    Q_INVOKABLE void select(int index);
    // A click on item `index` in the sidebar: select(), records the operator's pick for Edit/Reflow,
    // and emits operatorPicked.
    Q_INVOKABLE void pick(int index);
    // Selects item `index` after a right-click on it in the sidebar (#570). The item's menu, the Delete key and
    // Edit/Reflow then act on that item, as they do after pick(). Show keeps its list and doesn't scroll. A
    // right-click must not scroll Show, and scrolling would delay the menu.
    Q_INVOKABLE void selectForMenu(int index);
    // Decides whether switching from `currentMode` to `targetMode` opens the grid's song or
    // reading (#182, #185, #206, #505), consuming any pending operator pick. Returns
    // {kind: "reading"|"song"|"", id: "..."}. Only "edit" and "reflow" (when changing modes) take
    // a target; otherwise pending picks stay intact. `hasSongOpen` is true when a song is loaded
    // or failed to open (so a failed open keeps its error instead of switching to the grid's song).
    Q_INVOKABLE QVariantMap takeEditTarget(const QString &targetMode, const QString &currentMode,
                                           bool targetAvailable, bool hasSongOpen);
    // Consumes and returns the operator's latest pick as {kind: "reading"|"song"|"", id: "..."},
    // used when Reflow is already active and immediately opens the clicked sidebar item (#505).
    Q_INVOKABLE QVariantMap takeOperatorPick();
    // Drops any pending operator pick, e.g. after Edit… or search opened another song or reading.
    Q_INVOKABLE void clearEditPick();
    // Takes item `index` of the open service live at `slide` (-1: its last slide), making
    // the open service the live one (#163) with its items as shown. Returns false without
    // changing what's live when the item has no slides or `slide` is out of range.
    Q_INVOKABLE bool goLive(int index, int slide = 0);
    // What the Return key does (#579). It takes the selected item live at its first slide. If the item
    // is already live, the result depends on the slide's LiveMark. For LIVE and STREAM it does nothing.
    // For CLEARED, BLACK and LOGO it brings the slide back. A picture item is also CLEARED when another
    // picture has replaced it, so Return brings back the item's own picture. The mark ignores test
    // patterns, so `patternOnAudience` says whether one covers the audience output. If one does, Return
    // takes the slide live again whatever the mark is, and that ends the pattern. This returns whether it
    // took a slide live.
    Q_INVOKABLE bool takeSelectedLive(bool patternOnAudience = false);
    // Refreshes LiveState's running service from the library without changing which service
    // is open (used after a Planning Center import and library edits).
    void syncLiveService();
    // After crash recovery put back what was live (#25): Next follows the live service as
    // stored, the live item stays the journal's copy on screen and in the grid (#176), and
    // the live service opens if nothing is open, with its live item selected.
    void resumeLive();
    // Returns the slideMaps() of item `index`'s shownSlides(). Those are its slides in the order
    // LiveState steps through them, with the disabled slides in their places (#533). Returns an empty
    // list when no item has that index. Show mode's whole-service grid uses it (#155). For the grid's
    // tiles (#407), each slide also has `media`, which is true when the slide belongs to a media item
    // and has no text. Each slide also has `background`, a map of {id, color, asset, trouble, kind,
    // duration} that its tile draws. On a media slide, `id` is the slide's asset. On a text slide,
    // `id` is the background set on the slide itself or on its service item, which the outputs show
    // (#513). The tile doesn't draw a background inherited from the song, its group or the
    // service. When `id` is empty, `color` is the solid color as "#RRGGBB" (#399). `asset` is what
    // SlideImage draws, {thumbnail, scaling, kind} as in MediaLibrary.asset(), or {} when the asset
    // isn't in the library (#420). `trouble` is mediaTrouble(). On a media slide, `kind` is "image"
    // or "video", or "" when the asset isn't in the library.
    // `duration` is the item's duration. When the tile draws no background, every field is empty.
    // On a slide of a song item's stored song, `songId` is the song and `slideKey` names the slide
    // in the same format as SongEditor's slide keys. Both are "" on other slides (isStoredSongSlide).
    // `itemSlideKey` names any slide in the item, for setSlideTime and setSlideMacro. `ownSeconds` is the
    // slide's own time (#602), or 0 if it has none. `ownTime` is that time as the tile shows it, or "".
    // `macro` is the macro that the slide runs (#604), as {id, name}, or {} for none. The name is the one the
    // macro had when it was chosen.
    Q_INVOKABLE QVariantList slidesFor(int index) const;
    // Ignores an id the open service doesn't have.
    Q_INVOKABLE void setCollapsed(const QString &itemId, bool collapsed);
    // The library's song is in the grid now, not the service item.
    Q_INVOKABLE void showLibrarySong();
    // Says whether Show can list what's live. It can while the live item, song or passage still exists.
    // LiveState::origin says which of those it is. This reads the library, so call it only when you need the answer.
    Q_INVOKABLE bool canListLive() const;
    // PassageLookup's passage is now in the grid.
    void showPassage();

    // Every *.visualis-service.json in a folder, as exported (plan 5.9). Services already in
    // the library are skipped. Opens the last one imported. Songs should be imported first,
    // or their items load as placeholders.
    Q_INVOKABLE void importServices(const QUrl &folder);
    // A service another part of the app saved to the library (a Planning Center import,
    // #54): lists it and opens it, as creating one does.
    bool openAdded(const QString &id);
    // Called when a Planning Center re-import is saved into service `id`. If that service is
    // open, or `openAfter` is set, this reloads and opens it as openAdded does. Otherwise it
    // only re-lists the service (#466). If LiveState is running that service, LiveState
    // loads its stored items.
    void serviceReimported(const QString &id, bool openAfter);
    // Deliberate re-link of an already-linked Song item (or Placeholder), moving the Planning
    // Center id to the chosen song in the same transaction. Not offered by Resolve.
    bool relinkSong(const QString &serviceId, const QString &itemId, const QString &songId);

    // For tests: how the preflight decodes a file (probeMedia otherwise).
    void setMediaDecode(visualis::MediaDecode decode);
    // Tests use this to set how the preflight recognizes a file in iCloud. The default is notDownloaded.
    void setNeedsDownload(const visualis::NeedsDownload &needsDownload);
    // How often to scan the open service's decks for a change (#347). For tests.
    void setDeckCheckInterval(int ms);

    QVariantList services() const;
    QString openId() const;
    QString openTitle() const;
    // The open service with its unsaved edits. Null when no service is open.
    const visualis::Service *openService() const { return m_open ? &*m_open : nullptr; }
    QString serviceBackgroundId() const;
    bool openImported() const { return m_open && !m_open->pcoPlanId.isEmpty(); }
    QVariantList items() const;
    QString totals() const;
    int selectedIndex() const { return m_selected; }
    QString selectedTitle() const;
    QString selectedSongId() const;
    // The selected item's id when it's a scripture reading shown in the grid, else "".
    QString selectedReadingId() const;
    QVariantList selectedSlides() const;
    bool inGrid() const { return m_selected >= 0 && m_shows == ShowSource::Service; }
    ShowSource showSource() const { return m_shows; }
    bool showsLibrarySong() const { return m_shows == ShowSource::LibrarySong; }
    QString report() const { return m_report; }
    QString unsavedReferences() const { return m_unsavedReferences.text(); }
    QString reportDetails() const { return m_reportDetails; }
    bool reportInProgress() const { return m_reportInProgress; }
    bool preflightChecking() const;
    QString preflightSummary() const { return preflightReport().problems; }
    QString preflightWaiting() const { return preflightReport().waiting; }
    // What the pre-service check (#354) needs from the open service. None when no service is open.
    std::optional<visualis::ServiceCheck> serviceCheck() const;
    // These are the open service's items as they go live, in service order.
    const QList<visualis::LiveItem> &liveItems() const { return m_liveItems; }
    QStringList collapsed() const;

signals:
    void servicesChanged();
    void serviceChanged();
    // A service that isn't open was saved. For example, a deck finished converting into it after
    // the operator opened another service (#491).
    void storedServiceChanged(const QUuid &id);
    void selectionChanged();
    void reportChanged();
    void unsavedReferencesChanged();
    void preflightChanged();
    void collapsedChanged();
    // The operator picked item `index`, acted on it (added, linked...), or opened its service
    // while it's live, even when it was already selected; Show brings it into view. Not when
    // the selection follows what's live.
    void itemPicked(int index);
    // The operator clicked item `index`, and nothing else did: what Edit opens next (#182).
    void operatorPicked(int index);

private:
    void libraryChanged();
    // Inserts at `at`, or after the selection when `at` is -1, and selects the new item. If the
    // item lands in a folded section, the section unfolds so the item shows (#304). Returns false
    // for any other `at` outside the list.
    bool insert(visualis::ServiceItem item, int at = -1);
    // Like insert(), but for any service, at `where`, and without reporting. `also` holds writes
    // to make in the same transaction. `selectIt`: select the new item, as insert() does.
    visualis::ServiceStore::Result insertInto(const QUuid &service, visualis::ServiceItem item, const Placement &where,
                                              const visualis::ServiceStore::AlsoWrite &also, bool selectIt);
    // Unfolds the section that holds item `index`, so an item just added or moved there shows.
    void unfoldSectionOf(int index);
    bool linkSongImpl(const QString &serviceId, const QString &itemId, const QString &songId,
                      bool allowRelink, bool keptInLibrary);
    // Whether `serviceId` is the open service; says so in `report` when not.
    bool isOpen(const QString &serviceId);
    bool isOpenService(const QUuid &id) const;
    // No service is open any more. Clears its view, slides and preflight.
    void closeOpenService();
    // The id of item `itemId` in the open service `serviceId`; null and a report when either
    // is gone.
    QUuid requireItem(const QString &serviceId, const QString &itemId);
    // Applies `edit` to item `itemId` in the stored copy of service `serviceId`. If the item is no longer in
    // the service, this saves nothing and reports `gone`, or a general message when `gone` is empty. `edit`
    // returns a report to refuse the save, or an empty one to allow it.
    bool applyToItem(const QUuid &serviceId, const QUuid &itemId,
                     const std::function<QString(visualis::Service &, qsizetype)> &edit, const QString &busy,
                     const QString &gone = {});
    // Does what fillWithMedia says. `refusal` can refuse the stored item with a report, or returns "" to allow it.
    // `gone` is as in applyToItem.
    bool giveFile(const QString &serviceId, const QString &itemId, const QString &assetId,
                  const std::function<QString(const visualis::ServiceItem &)> &refusal, const QString &gone = {});
    // Calls applyToItem for an item of the open service.
    bool applyToOpenItem(const QUuid &itemId, const std::function<QString(visualis::Service &, qsizetype)> &edit,
                         const QString &busy);
    // Changes a setting that the item stores per slide. Calls applyToOpenItem, which runs `edit` on the item's
    // overrides for each of `slideKeys`. Refuses when there are no keys, or when a key names no slide that the
    // item has now. `refusal` can refuse the item first, as `edit` does for applyToOpenItem.
    bool editSlides(const QUuid &itemId, const QStringList &slideKeys,
                    const std::function<void(QJsonObject &overrides, const QString &slideKey)> &edit, const QString &busy,
                    const std::function<QString(const QJsonObject &overrides)> &refusal = {});
    // Calls applyToOpenItem for an item of `kind` in the open service `serviceId`. It refuses an
    // item of any other kind and reports `wrongKind`. `edit` returns a refusal the same way the
    // edit passed to applyToOpenItem does.
    bool applyToKind(const QString &serviceId, const QString &itemId, visualis::ServiceItem::Kind kind,
                     const QString &wrongKind, const std::function<QString(visualis::ServiceItem &)> &edit,
                     const QString &busy);
    // Calls applyToKind for a reading.
    bool applyToReading(const QString &serviceId, const QString &itemId,
                        const std::function<QString(visualis::ServiceItem &)> &edit, const QString &busy);
    // Reads from the library what a song or presentation item shows. Returns none for other kinds
    // of item, or when the song or presentation is gone. Readings expand through expandReading.
    // A presentation item's deck goes in `decks` when the item names one (#347).
    std::optional<visualis::Song> songFor(const visualis::ServiceItem &item, QList<visualis::DeckSource> *decks = nullptr) const;
    // A reading expanded and rendered, as buildLiveItems and reading() both need it.
    visualis::RenderedItem expandReading(const visualis::ServiceItem &item, const visualis::TemplateSet &templates) const;
    // Whether the operator has opened a service, or picked or shown something else, since the library opened.
    // If so, the last service no longer opens by itself (#611).
    bool wentElsewhere() const;
    // The church's license number changed. `keepLive` has the same meaning as in CcliLicense::numberChanged.
    void licenseChanged(bool keepLive);
    // The library is about to close. Other classes can announce changes before libraryChanged() runs, and
    // the code that handles those changes must not use m_store.
    void closeStore();
    // Requires m_scripture. Uses the translations that BibleLibrary has.
    visualis::ScriptureExpansion expandScripture(const visualis::ServiceItem &item,
                                                 const visualis::TemplateSet &templates) const;
    // Applies `edit` to the stored copy of service `id`, whether or not it is open. It does
    // not wait on another program's lock. If that lock is held, the report is `busy`. `edit`
    // returns false to save nothing. If the service is open, its view refreshes. If LiveState
    // is running the service, LiveState picks up the change.
    bool applyTo(const QUuid &id, const std::function<bool(visualis::Service &)> &edit, const QString &busy);
    // Or with `decide` saying what to save, with the writes to make in the same transaction.
    bool applyTo(const QUuid &id, const visualis::ServiceStore::Decide &decide, const QString &busy);
    // Like applyTo, but without reporting. The caller gets the store's result.
    visualis::ServiceStore::Result applyToStored(const QUuid &id, const visualis::ServiceStore::Decide &decide);
    // Rebuilds the open service's slides from the library (and verifies any new media), then
    // keeps LiveState's running service in sync without changing which service is live.
    // `contentChanged`: songs or templates changed, which may touch any service, and a kept
    // live item is rendered again from what it was when it went live. It then keeps the license
    // number it went live with, unless the operator chose a new one (#611).
    enum class LiveLicense { Own, New };
    void refresh(bool contentChanged = true, LiveLicense license = LiveLicense::Own);
    // Refreshes the open service and the live service after a song or presentation they may show
    // changed or was deleted.
    void refreshShownServices();
    // The live item kept as on screen (#176), rendered again when `render`; none when the
    // live item isn't kept.
    std::optional<visualis::LiveItem> keptLive(bool render, LiveLicense license = LiveLicense::Own) const;
    // Ends the freeze of a reading kept through a Bibles change (the next change freezes it
    // again) and drops the kept reading's expansion warnings.
    void letGoOfKeptReading();
    // Keeps nothing. The live item's stored copy shows from the next rebuild on.
    void dropKeptLive();
    // Puts the stored copy of the live service's item `itemId`, rendered again, in place of
    // the copy kept as it was on screen.
    void takeInStoredCopy(const QUuid &itemId);
    void syncLiveService(const std::optional<visualis::LiveItem> &keep, bool render);
    // Returns the service LiveState runs. That is the service the live item came from, or
    // else the service LiveState was given. Requires m_live.
    QUuid runningServiceId() const;
    // `keep`, when given, stands in for the item with its id: the copy on screen (#176).
    void rebuild(const visualis::LiveItem *keep = nullptr);
    // Renders the service's items from the library. Puts a presentation item's deck in `decks`, as songFor
    // does.
    QList<visualis::RenderedItem> renderItems(const visualis::Service &service,
                                              QList<visualis::DeckSource> *decks = nullptr) const;
    QList<visualis::LiveItem> buildLiveItems(const visualis::Service &service,
                                             QList<visualis::DeckSource> *decks = nullptr) const;
    // What the preflight found in the open service. Empty when none is open.
    visualis::PreflightReport preflightReport() const;
    // Updates the open service's Check media line while it still shows (#631).
    void updateCheckLine();
    void startPreflight();
    // The open service's Check media won't report: takes down its "Checking…" line.
    void dropReportedCheck();
    void closePreflight();
    // Every asset the open service shows, for the preflight.
    QList<QUuid> serviceAssets() const;
    // Copies the preflight's results into each item's problems and into the trouble of each asset a
    // slide shows. Returns true when any of them changed.
    bool updateItemProblems();
    // Logs those of `warnings` not logged for `item` last time; returns them all.
    QStringList logNewWarnings(const visualis::ServiceItem &item, const QStringList &warnings) const;
    void followLive();
    void biblesChanged();
    // Has the live item stay as it is on screen until another item goes live or it's edited.
    void freezeLive();
    // Renders the open service and the live service again, for the church's translations, its license number or
    // the audience output's shape. Keeps the live item as it is on screen.
    void renderAroundLive();
    // The audience output's shape at a height of 1080 lines, for ScriptureExpander.
    QSize audienceSize() const;
    // `index`, or -1 when the open service has no such item.
    int validIndex(int index) const;
    // The selected item is the one the operator picked for Edit/Reflow.
    void rememberEditPick();
    // select() without itemPicked: the selection following the live item.
    void setSelection(int index);
    UnsavedReferences::Why whyReferenceUnsaved(const QUuid &service, const QUuid &reading) const;
    // Logs the report and shows it. Nothing else may write m_report. Otherwise a check's result could
    // replace the new message.
    void setReport(const QString &report, const QString &details = {}, bool inProgress = false);
    // Reports what a Check media or a search for missing files found, and returns whether the report shows. It
    // may replace another such report or a progress line, but not any other message, which may quote an edit that
    // wasn't saved. Then it is only logged, and closing that message doesn't bring it back. A result that comes
    // after the message was closed shows (#619).
    bool reportFromJob(const QString &report, const QString &details = {});
    // Clears `report` if it's a check's "Checking…" line. A line set since stays.
    void dropProgressReport();
    void show(ShowSource source);
    // Emits serviceChanged, then collapsedChanged if the open service's collapsed items changed.
    void announceService();
    // What opening the live service does with its live item. Keep: the operator came back to
    // it, so its tiles stay what's on screen and LiveState only takes the stored order (#176).
    // Rebuild: every item from storage; the caller brings LiveState up to date.
    enum class LiveCopy { Keep, Rebuild };
    // Opens a service; `warning` gets what the caller should tell the operator, if anything.
    bool open(const QString &id, QString *warning, LiveCopy live = LiveCopy::Keep);
    // The live item's index in the open service, found by id; -1 when it isn't there or the
    // open service isn't the one being run.
    int openLiveIndex() const;

    QPointer<SongLibrary> m_songs;
    SavedText m_lastService;   // the id of the service to open when the library opens
    QPointer<visualis::LiveState> m_live;
    std::unique_ptr<visualis::ServiceStore> m_store;
    QPointer<BibleLibrary> m_bibles;   // the church's default translation, for the Reading tab's picker
    std::unique_ptr<visualis::ScriptureExpander> m_scripture;   // null until followBibles
    qreal m_audienceAspect = 16.0 / 9.0;
    QMetaObject::Connection m_biblesChanged;
    QPointer<MissingMediaSearch> m_missingSearch;
    QPointer<MediaLibrary> m_mediaLibrary;
    visualis::MediaSnapshot m_media;   // the media library's assets as last read, for running times
    std::optional<visualis::Service> m_open;
    QList<visualis::LiveItem> m_liveItems;   // one per item of m_open
    QHash<QUuid, QStringList> m_loggedWarnings;   // each item's rendering warnings, as last logged
    QList<QVariantList> m_suggestions;       // one per item of m_open
    QSet<QUuid> m_collapsed;   // item ids, kept by id so a move keeps them
    QStringList m_collapsedShown;   // collapsed() as last announced by collapsedChanged
    QHash<QUuid, visualis::ItemPreflight> m_problems;   // each item's problems, as the preflight last found
    QHash<QUuid, QString> m_troubles;   // mediaTrouble() of each asset the service shows, when it has one
    // Each asset's `background.asset` map as slidesFor last made it. The map is empty for an asset that
    // isn't in the library. It's kept because every service change rereads every item's slides, and
    // most slides share a background. It's cleared when the media changes.
    mutable QHash<QUuid, QVariantMap> m_drawnAssets;
    MediaPreflight *m_preflight = nullptr;
    visualis::PreflightReport m_announcedPreflight;   // preflightReport() as last announced by preflightChanged
    ServiceMediaCheck *m_otherCheck = nullptr;   // runPreflight on a service that isn't open
    QUuid m_shownCheck;   // the service whose Check media result `report` shows, while it shows
    QUuid m_reportedCheck;   // the open service whose runPreflight result goes in `report`
    bool m_reportIsFromJob = false;   // `report` is from a Check media or a search for missing files
    QTimer *m_recheck = nullptr;   // runs the preflight once the media library has gone quiet
    DeckWatch *m_decks = nullptr;   // the open service's decks, for a change since import (#347)
    int m_selected = -1;
    ShowSource m_shows = ShowSource::Service;
    // Pending operator pick for Edit/Reflow (#182, #185, #206, #505), set by pick() and consumed
    // when Edit/Reflow opens or another song/reading is explicitly opened.
    QString m_pickedSongId;
    QString m_pickedReadingId;
    QUuid m_lastLiveItem;
    // The live item whose copy on screen stands in for the stored one until another item
    // goes live (#176). Either its service was reloaded because another program may have changed
    // it, or the services were rendered around it (renderAroundLive). Only an edit of that item
    // other than its planned length (#562) or slide timer (#377), or a Planning Center import,
    // takes in the stored one.
    QUuid m_keptLive;
    // The live reading kept as it went live through a Bibles change (#205); null once
    // something else goes live.
    QUuid m_frozenReading;
    // What the kept reading's expansion warned about (a fallback, a cut passage), which the
    // copy on screen doesn't carry: after a Bibles change or a crash. keptLive adds them.
    QStringList m_keptWarnings;
    QString m_report;
    QString m_reportDetails;
    bool m_reportInProgress = false;
    UnsavedReferences m_unsavedReferences;
    bool m_libraryChanging = false;   // from the library's close until this list follows the one opened next
};
