#pragma once

#include "live/liveitem.h"
#include "live/preflight.h"
#include "scripture/expansion.h"
#include "service/service.h"
#include "service/servicestore.h"

#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QHash>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class BibleLibrary;
class MediaLibrary;
class MediaPreflight;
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
    // {id, kind, title, songId, hasSlides, warnings, mediaWarnings, canRelink, songPlaceholder,
    // suggestions, pcoRemoved, templateId, backgroundId, canHaveBackground} per item of the
    // open service, in order. `mediaWarnings`: what the preflight found wrong with the media
    // it shows (#100), one line each, or ""; `canRelink`: the broken one is the item's own. `templateId`:
    // the template the item picks, or "". `backgroundId`: its background override (#99), or
    // ""; `canHaveBackground`: whether one shows (songs and text; a media item is its asset).
    // `songPlaceholder`: an imported song not linked to the library yet; `suggestions`:
    // [{id, title}] of library songs it may be (#55); `pcoRemoved`: taken out of the plan in
    // Planning Center (#56). `songId`: a song item's library song, for Edit…; "" for others.
    Q_PROPERTY(QVariantList items READ items NOTIFY serviceChanged)
    Q_PROPERTY(int selectedIndex READ selectedIndex NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedTitle READ selectedTitle NOTIFY selectionChanged)
    // The selected item's song, for the editor; empty for other kinds.
    Q_PROPERTY(QString selectedSongId READ selectedSongId NOTIFY selectionChanged)
    // {text, groupLabel, groupColor} per slide of the selected item, as LiveState steps them.
    Q_PROPERTY(QVariantList selectedSlides READ selectedSlides NOTIFY selectionChanged)
    // Whether an item is selected and the operator hasn't picked a library song since: what
    // Return takes live.
    Q_PROPERTY(bool inGrid READ inGrid NOTIFY selectionChanged)
    // Whether Show mode shows the library's song (true) or the whole open service (#156):
    // the song once the operator picks one, the service again once they pick an item or
    // open a service.
    Q_PROPERTY(bool showsLibrarySong READ showsLibrarySong NOTIFY selectionChanged)
    // What the last change or import did, when it's worth saying.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The missing-media preflight (#100): whether it's checking, and what it found for the
    // whole service ("" when nothing's wrong). Each item's lines are its `mediaWarnings`.
    Q_PROPERTY(bool preflightChecking READ preflightChecking NOTIFY preflightChanged)
    Q_PROPERTY(QString preflightSummary READ preflightSummary NOTIFY preflightChanged)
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

    Q_INVOKABLE bool createService(const QString &title);
    Q_INVOKABLE bool openService(const QString &id);
    // Service-level edits act on the service they name, open or not (#466): a sidebar row's
    // menu edits its own service without opening it. They never wait on another program's
    // lock; when it's held, or the service is gone, nothing changes and `report` says so.
    Q_INVOKABLE bool renameService(const QString &serviceId, const QString &title);
    // What's live keeps showing; if it was this service, Next stops at the end of the live
    // item. Deleting the open service closes it; deleting another leaves the open one alone.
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
    // ("Romans 8:28–39"), in the church's default translation, at `at` as addMedia. Refused,
    // with `report` saying why, when the reference can't be read.
    Q_INVOKABLE bool addScripture(const QString &serviceId, const QString &reference, int at = -1);
    Q_INVOKABLE bool removeItem(const QString &serviceId, const QString &itemId);
    // A reading's passage (#206). Each saves at once and never waits on another program's
    // lock, as setItemTemplate; each is refused for an item that isn't a reading.
    // Its reference as written: refused, with the reason in `report`, when it can't be read. A
    // title that was the reference the reading showed (its body, or its title when it has no
    // body), as written or in display form, follows; one of the operator's stays.
    // When it reads as other verses, moved slide breaks are cleared, as re-import does
    // (itempassage::referenceChanged), and pasted text for the old verses stops showing.
    Q_INVOKABLE bool setReadingReference(const QString &serviceId, const QString &itemId, const QString &reference);
    // Reports that a reference typed for a reading was lost because the reading went away
    // (another program, a re-import) before it was saved.
    Q_INVOKABLE void reportUnsavedReference(const QString &typed);
    // Reports a reference typed for a live reading and dropped on leaving it, quoting it: only
    // Return in the Reading tab changes what the audience sees.
    Q_INVOKABLE void reportLiveReferenceNotSaved(const QString &typed);
    // Its translations by abbreviation, in order; none: the church's default.
    Q_INVOKABLE bool setReadingTranslations(const QString &serviceId, const QString &itemId, const QStringList &abbrevs);
    // The Reading tab's picker (itempassage::chooseTranslation), on the reading as stored.
    Q_INVOKABLE bool chooseReadingTranslation(const QString &serviceId, const QString &itemId, const QString &abbrev,
                                              bool chosen);
    // "single", "side_by_side" or "alternating" (itempassage.h).
    Q_INVOKABLE bool setReadingLayout(const QString &serviceId, const QString &itemId, const QString &layout);
    // Reflow mode: whether the verse starts a slide (true) or joins the slide before (false).
    Q_INVOKABLE bool setReadingBreak(const QString &serviceId, const QString &itemId, const QString &verseId,
                                     bool startsSlide);
    // Back to the splitter's own breaks.
    Q_INVOKABLE bool resetReadingBreaks(const QString &serviceId, const QString &itemId);
    // Text pasted for a translation the app can't look up (#207), kept as pasted; empty takes
    // it out. Refused, with `report` saying why, over itempassage's caps.
    Q_INVOKABLE bool setReadingPastedText(const QString &serviceId, const QString &itemId, const QString &abbrev,
                                          const QString &text);
    // A reading as stored, what it expands to (its verses, translation and warnings), and its
    // slides as the grid has them (#206).
    struct Reading {
        visualis::ServiceItem item;
        visualis::ScriptureExpansion expansion;
        visualis::LiveItem live;
    };
    // Reading `itemId` of the open service, for the passage editor; none for another kind.
    std::optional<Reading> reading(const QUuid &itemId) const;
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
    // The item's background in this service (#99), "" for none of its own (songs and text
    // only); and the default of the service it names, open or not (#466). Neither waits on
    // another program's lock, as setItemTemplate. What's live changes on the next slide, not
    // at once.
    Q_INVOKABLE bool setItemBackground(const QString &serviceId, const QString &itemId, const QString &assetId);
    Q_INVOKABLE bool setServiceBackground(const QString &serviceId, const QString &assetId);
    // The arrangement a song item plays in this service (#189); "" uses the song's default.
    // Clears any Planning Center custom sequence on the item. Never waits on another program's lock.
    Q_INVOKABLE bool setItemArrangement(const QString &serviceId, const QString &itemId, const QString &arrangementId);
    // Reads a song item's arrangement id and Planning Center custom sequence directly (without
    // serializing items() maps). Returns false if `serviceId` isn't open or `itemId` isn't in it.
    bool itemArrangementInfo(const QString &serviceId, const QString &itemId,
                             QString *arrangementId, QStringList *customSequence) const;
    // For media the preflight found broken (#100): points the item's own media (a media
    // item's asset, or its background in this service) at another asset, or removes it (a
    // media item leaves the service; a background goes, so the song's own show). A song's or
    // group's own background is the song editor's to change. Neither waits on another
    // program's lock, as setItemTemplate.
    // These take the service and the item by id, as the picker saw them: the choice may land
    // after another service was opened or the item went, and then nothing changes and
    // `report` says so. The service's default has its own two, and never stands in for an
    // item that isn't there; like setServiceBackground they change the service they name,
    // open or not (#466).
    Q_INVOKABLE bool relinkItem(const QString &serviceId, const QString &itemId, const QString &assetId);
    Q_INVOKABLE bool removeMissingMedia(const QString &serviceId, const QString &itemId);
    Q_INVOKABLE bool relinkServiceBackground(const QString &serviceId, const QString &assetId);
    Q_INVOKABLE bool removeServiceBackground(const QString &serviceId);
    // Moves the item at `from` to `to` (both indexes before the move); the moved item stays
    // selected if it was, and its section unfolds so it shows.
    Q_INVOKABLE bool moveItem(int from, int to);
    // Verifies the open service's media again (#100), as opening it does. Another service's
    // is verified without opening it (#466), and `report` says what was found.
    Q_INVOKABLE bool runPreflight(const QString &serviceId);
    // Selects item `index` (-1: none) and emits itemPicked.
    Q_INVOKABLE void select(int index);
    // A click on item `index` in the sidebar: select() and operatorPicked.
    Q_INVOKABLE void pick(int index);
    // Takes item `index` of the open service live at `slide` (-1: its last slide), making
    // the open service the live one (#163) with its items as shown. Returns false without
    // changing what's live when the item has no slides or `slide` is out of range.
    Q_INVOKABLE bool goLive(int index, int slide = 0);
    // Refreshes LiveState's running service from the library without changing which service
    // is open (used after a Planning Center import and library edits).
    void syncLiveService();
    // After crash recovery put back what was live (#25): Next follows the live service as
    // stored, the live item stays the journal's copy on screen and in the grid (#176), and
    // the live service opens if nothing is open, with its live item selected.
    void resumeLive();
    // The slideMaps() of item `index`'s slides, in the order LiveState steps through them. Empty
    // when no item has that index. Show mode's whole-service grid uses it (#155).
    Q_INVOKABLE QVariantList slidesFor(int index) const;
    // Ignores an id the open service doesn't have.
    Q_INVOKABLE void setCollapsed(const QString &itemId, bool collapsed);
    // The library's song is in the grid now, not the service item.
    Q_INVOKABLE void showLibrarySong();

    // Every *.visualis-service.json in a folder, as exported (plan 5.9). Services already in
    // the library are skipped. Opens the last one imported. Songs should be imported first,
    // or their items load as placeholders.
    Q_INVOKABLE void importServices(const QUrl &folder);
    // A service another part of the app saved to the library (a Planning Center import,
    // #54): lists it and opens it, as creating one does.
    bool openAdded(const QString &id);
    // A Planning Center re-import saved into service `id`. The open service, or one the
    // operator asked to `open`, is reloaded as openAdded does; another is only listed again
    // (#466), and LiveState takes in its stored items when it's the one being run.
    void serviceReimported(const QString &id, bool open);
    // Deliberate re-link of an already-linked Song item (or Placeholder), moving the Planning
    // Center id to the chosen song in the same transaction. Not offered by Resolve.
    bool relinkSong(const QString &serviceId, const QString &itemId, const QString &songId);

    // For tests: how the preflight decodes a file (probeMedia otherwise).
    void setMediaDecode(visualis::MediaDecode decode);

    QVariantList services() const;
    QString openId() const;
    QString openTitle() const;
    QString serviceBackgroundId() const;
    bool openImported() const { return m_open && !m_open->pcoPlanId.isEmpty(); }
    QVariantList items() const;
    int selectedIndex() const { return m_selected; }
    QString selectedTitle() const;
    QString selectedSongId() const;
    QVariantList selectedSlides() const;
    bool inGrid() const { return m_selected >= 0 && !m_libraryShown; }
    bool showsLibrarySong() const { return m_libraryShown; }
    QString report() const { return m_report; }
    bool preflightChecking() const;
    QString preflightSummary() const;
    QStringList collapsed() const;

signals:
    void servicesChanged();
    void serviceChanged();
    void selectionChanged();
    void reportChanged();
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
    // Unfolds the section that holds item `index`, so an item just added or moved there shows.
    void unfoldSectionOf(int index);
    bool linkSongImpl(const QString &serviceId, const QString &itemId, const QString &songId,
                      bool allowRelink, bool keptInLibrary);
    // Whether `serviceId` is the open service; says so in `report` when not.
    bool isOpen(const QString &serviceId);
    // The id of item `itemId` in the open service `serviceId`; null and a report when either
    // is gone.
    QUuid requireItem(const QString &serviceId, const QString &itemId);
    // Applies `edit` to `itemId` in the open service as stored; reports and saves nothing if
    // another program already removed it. `edit` returns a non-empty refusal report to save
    // nothing, or empty to save.
    bool applyToOpenItem(const QUuid &itemId, const std::function<QString(visualis::Service &, qsizetype)> &edit,
                         const QString &busy);
    // applyToOpenItem for a reading of the open service `serviceId`: refused for any other kind.
    // `edit` returns a refusal, as applyToOpenItem's does.
    bool applyToReading(const QString &serviceId, const QString &itemId,
                        const std::function<QString(visualis::ServiceItem &)> &edit, const QString &busy);
    // A reading expanded and rendered, as buildLiveItems and reading() both need it.
    Reading expandReading(const visualis::ServiceItem &item, const visualis::TemplateSet &templates) const;
    // Applies `edit` to the open service as stored, without waiting on another program's
    // lock (`busy` is the report then). `edit` returns false to save nothing.
    bool applyToOpen(const std::function<bool(visualis::Service &)> &edit, const QString &busy);
    // applyToOpen for service `serviceId`, open or not: the open one's view refreshes, and
    // LiveState follows when it's the service being run. Lists the services again.
    bool applyToService(const QString &serviceId, const std::function<bool(visualis::Service &)> &edit,
                        const QString &busy);
    // Or with `decide` saying what to save, with the writes to make in the same transaction.
    bool applyToOpen(const visualis::ServiceStore::Decide &decide, const QString &busy);
    // Rebuilds the open service's slides from the library (and verifies any new media), then
    // keeps LiveState's running service in sync without changing which service is live.
    // `contentChanged`: songs or templates changed, which may touch any service, and a kept
    // live item is rendered again from what it was when it went live.
    void refresh(bool contentChanged = true);
    // The live item kept as on screen (#176), rendered again when `render`; none when the
    // live item isn't kept.
    std::optional<visualis::LiveItem> keptLive(bool render) const;
    // Ends the freeze of a reading kept through a Bibles change (the next change freezes it
    // again) and drops the kept reading's expansion warnings.
    void letGoOfKeptReading();
    // Puts the stored copy of the live service's item `itemId`, rendered again, in place of
    // the copy kept as it was on screen.
    void takeInStoredCopy(const QUuid &itemId);
    void syncLiveService(const std::optional<visualis::LiveItem> &keep, bool render);
    // The service LiveState runs: the one an item was taken live from, else the one it was given.
    QUuid runningServiceId() const;
    // `keep`, when given, stands in for the item with its id: the copy on screen (#176).
    void rebuild(const visualis::LiveItem *keep = nullptr);
    QList<visualis::LiveItem> buildLiveItems(const visualis::Service &service) const;
    void startPreflight();
    void closePreflight();
    // Once runPreflight's check of a service that isn't open is done, says what it found.
    void reportOtherPreflight();
    void stopOtherPreflight();
    // Every asset the open service shows, for the preflight.
    QList<QUuid> serviceAssets() const;
    // Reads the preflight's results into each item's problems; true when any changed.
    bool updateItemProblems();
    // Logs those of `warnings` not logged for `item` last time; returns them all.
    QStringList logNewWarnings(const visualis::ServiceItem &item, const QStringList &warnings) const;
    void followLive();
    void biblesChanged();
    // select() without itemPicked: the selection following the live item.
    void setSelection(int index);
    void setReport(const QString &report);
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
    QPointer<visualis::LiveState> m_live;
    std::unique_ptr<visualis::ServiceStore> m_store;
    QPointer<BibleLibrary> m_bibles;   // the church's default translation, for the Reading tab's picker
    std::unique_ptr<visualis::ScriptureExpander> m_scripture;   // null until followBibles
    QMetaObject::Connection m_biblesChanged;
    std::optional<visualis::Service> m_open;
    QList<visualis::LiveItem> m_liveItems;   // one per item of m_open
    QHash<QUuid, QStringList> m_loggedWarnings;   // each item's rendering warnings, as last logged
    QList<QVariantList> m_suggestions;       // one per item of m_open
    QSet<QUuid> m_collapsed;   // item ids, kept by id so a move keeps them
    QStringList m_collapsedShown;   // collapsed() as last announced by collapsedChanged
    QHash<QUuid, visualis::ItemPreflight> m_problems;   // each item's problems, as the preflight last found
    MediaPreflight *m_preflight = nullptr;
    QString m_summary;   // preflightSummary() as last announced by preflightChanged
    // runPreflight on a service that isn't open: what it shows, until the check is reported.
    struct OtherChecked {
        QUuid id;
        QString title;
        QList<visualis::LiveItem> items;
        QUuid defaultBackground;
    };
    MediaPreflight *m_otherPreflight = nullptr;
    std::optional<OtherChecked> m_otherChecked;
    QTimer *m_recheck = nullptr;   // runs the preflight once the media library has gone quiet
    int m_selected = -1;
    bool m_libraryShown = false;
    QUuid m_lastLiveItem;
    // The live item whose copy on screen stands in for the stored one until another item
    // goes live (#176): its service was reloaded, after another program may have changed it.
    // Only an edit of that item, or a Planning Center import, takes in the stored one.
    QUuid m_keptLive;
    // The live reading kept as it went live through a Bibles change (#205); null once
    // something else goes live.
    QUuid m_frozenReading;
    // What the kept reading's expansion warned about (a fallback, a cut passage), which the
    // copy on screen doesn't carry: after a Bibles change or a crash. keptLive adds them.
    QStringList m_keptWarnings;
    QString m_report;
};
