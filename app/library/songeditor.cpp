#include "library/songeditor.h"

#include "library/cclilicense.h"
#include "library/grouplibrary.h"
#include "library/songlibrary.h"
#include "live/airguard.h"
#include "live/liveitem.h"
#include "live/slidechange.h"
#include "song/labels.h"
#include "song/lyricspaste.h"
#include "song/slidelist.h"
#include "song/songlimits.h"
#include "song/songtext.h"
#include "template/overrides.h"
#include "template/templatejson.h"

#include <QLoggingCategory>
#include <QQmlEngine>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace visualis;

Q_LOGGING_CATEGORY(lcSongEditor, "visualis.songs.editor")

namespace {

constexpr int kMaxRetryMs = 2000;   // how far retries back off while the library is busy
const QString kNothingToUndo = QStringLiteral(
    "This song was changed outside the editor, so there's nothing to undo. It shows that version now.");

// Returns the background a setter got (#399). When `id` isn't a background, it logs that and
// returns nullopt, so a bad value never clears a saved background.
std::optional<BackgroundRef> chosenBackground(const QString &id)
{
    const std::optional<BackgroundRef> background = parseBackground(id);
    if (!background)
        qCWarning(lcSongEditor).noquote() << QStringLiteral("ignored a background that isn't one: \"%1\"").arg(id);
    return background;
}

// Returns typed or pasted text with every line break as "\n".
QString normalizedNewlines(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text;
}

QString idText(const QUuid &id)
{
    return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces);
}

// A song opens with its default arrangement, else its first arrangement, else none, which
// means the song's play order.
QUuid openingArrangement(const Song &song)
{
    return song.defaultArrangement.isNull() && !song.arrangements.isEmpty() ? song.arrangements.first().id
                                                                             : song.defaultArrangement;
}

// Returns `label` as it should appear on a new group in `song`. If `label` has no number and
// the song already has a group of that kind and language, the label gets the next number so
// sequence matching can tell the groups apart. matchSequence counts an unnumbered group as 1.
// The number goes at the end ("Spanish - Bridge 2"), or before a language written last
// ("Bridge 2 Tamil"), where parseLabel reads it. A label neither form parses back stays as it is.
QString numberedLabel(const QString &label, const Song &song)
{
    const SectionLabel wanted = parseLabel(label);
    if (wanted.number)
        return label;
    int highest = 0;
    for (const Group &g : song.groups) {
        const SectionLabel other = parseLabel(g.label);
        if (other.kind == wanted.kind && other.language == wanted.language)
            highest = std::max(highest, other.number.value_or(1));
    }
    if (highest == 0)
        return label;
    const QString number = QString::number(highest + 1);
    const qsizetype lastSpace = label.lastIndexOf(QLatin1Char(' '));
    QStringList candidates{label + QLatin1Char(' ') + number};
    if (lastSpace > 0)
        candidates << label.left(lastSpace) + QLatin1Char(' ') + number + label.mid(lastSpace);
    for (const QString &candidate : std::as_const(candidates)) {
        if (parseLabel(candidate) == SectionLabel{wanted.kind, highest + 1, wanted.language, wanted.known})
            return candidate;
    }
    return label;
}

// Returns whether `group` has the same slides in the same places in both copies of a song.
bool sameSlides(const Song &a, const Song &b, const QUuid &group)
{
    const Group *x = a.group(group);
    const Group *y = b.group(group);
    return x && y && x->slides == y->slides && x->slideOverrides == y->slideOverrides;
}

} // namespace

SongEditor::SongEditor(QObject *parent)
    : SlideSession(parent)
    , m_history([](const Song &a, const Song &b) { return sameContent(a, b); })
{
    // A song's title is one of its fields, typed in the same form, so it resets with them.
    connect(this, &SlideSession::fieldsReset, this, &SlideSession::titleChanged);
    m_styleSave.setSingleShot(true);
    m_styleSave.setInterval(kSaveDelayMs);
    connect(&m_styleSave, &QTimer::timeout, this, &SongEditor::flush);
    m_songRetry.setSingleShot(true);
    m_songRetry.setInterval(kSaveDelayMs);
    connect(&m_songRetry, &QTimer::timeout, this, [this] { save(); });
    connect(this, &SongEditor::changed, this, &SongEditor::selectionChanged);
    // Do this before QML's handlers run, so they read the refitted region.
    connect(this, &SongEditor::selectionChanged, this, &SongEditor::followInspectedTemplate);
}

// At quit the outputs are closing too, so the last style edit waits out another program's
// lock instead of being lost. Mid-service saves never wait (flush()).
SongEditor::~SongEditor()
{
    switch (m_pending) {
    case Pending::None:
        return;
    case Pending::SongRefused:   // waiting won't help
        qCWarning(lcSongEditor).noquote() << QStringLiteral("the last edits to \"%1\" were not saved: %2").arg(m_song.title, m_error);
        return;
    case Pending::Style:
    case Pending::StyleBusy:
    case Pending::SongBusy:
        break;
    }
    if (m_library)
        disconnect(m_library, nullptr, this, nullptr);   // nothing to follow now
    const bool whole = m_pending == Pending::SongBusy;   // the whole save takes a style edit too
    const SongStore::Result r = !m_library ? SongStore::Result{false, QStringLiteral("the library isn't open")}
                              : whole      ? m_library->saveSong(m_song, Library::Transaction::Lock::Wait)
                                           : m_library->saveSlideOverrides(m_song, Library::Transaction::Lock::Wait);
    if (!r.ok)
        qCWarning(lcSongEditor).noquote() << (whole ? QStringLiteral("the last edits to \"%1\" were not saved: %2")
                                                    : QStringLiteral("the last style edit to \"%1\" was not saved: %2"))
                                                 .arg(m_song.title, r.error);
}

SongLibrary *SongEditor::library() const
{
    QQmlEngine *engine = qmlEngine(this);
    return engine ? engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary") : nullptr;
}

const GroupMatcher &SongEditor::groupList() const
{
    static const GroupMatcher builtIn;
    const SongLibrary *songs = library();
    return songs ? songs->groupLibrary()->matcher() : builtIn;
}

QString SongEditor::songId() const
{
    return idText(m_song.id);
}

void SongEditor::setSongId(const QString &id)
{
    followLibrary();
    m_wantedSongId.reset();
    if (!leaveSong()) {
        m_wantedSongId = id;   // stay with the edit the busy library hasn't taken yet, then open it
        return;
    }
    SongLibrary *lib = library();
    const std::optional<Song> song = lib ? lib->loadSong(QUuid::fromString(id)) : std::nullopt;
    showSong(song, song || id.isEmpty() ? QString() : QStringLiteral("That song is no longer in the library."));
}

void SongEditor::followLibrary()
{
    SongLibrary *lib = library();
    // Here, not in the constructor: the library comes from the QML engine, set after it.
    if (!lib || m_followsTemplates)
        return;
    connect(lib, &SongLibrary::templatesChanged, this, &SongEditor::changed);   // the preview, and the region edited
    connect(lib->ccliLicenseSetting(), &CcliLicense::numberChanged, this, &SongEditor::changed);   // the preview's credit
    connect(lib, &SongLibrary::libraryChanged, this, &SongEditor::libraryReplaced);
    connect(lib, &SongLibrary::heldEditsWanted, this, [this](QStringList *held) {
        if (!leaveSong())
            held->append(m_song.title);
    });
    connect(lib, &SongLibrary::unsavedEditsWanted, this, [this](QHash<QUuid, QString> *unsaved) {
        if (m_pending != Pending::None)
            unsaved->insert(m_song.id, QStringLiteral("Song \"%1\"").arg(m_song.title));
    });
    connect(lib, &SongLibrary::slidesEditWanted, this, [this](const QVariantMap &slides, QString *refusal) {
        const QStringList keys = slides.value(songId()).toStringList();
        if (keys.isEmpty())
            return;
        if (const std::optional<Refusal> held = settleForEdit(keys))
            *refusal = QStringLiteral("\"%1\": %2").arg(m_song.title, held->reason);
    });
    // Show changed slides of this song along with other songs (#567). Without this, the session's next
    // style edit would overwrite the change with its old overrides. After the session's own save, the
    // two songs already match.
    connect(lib, &SongLibrary::slideOverridesSaved, this, [this](const QList<Song> &songs) {
        for (const Song &song : songs) {
            if (song.id == m_song.id && !sameContent(song, m_song))
                showStored(song, {});
        }
    });
    m_followsTemplates = true;
    m_library = lib;
}

void SongEditor::libraryReplaced()
{
    // Nothing held for the old library is saved into the new one, and undo mustn't write the old
    // library's edits into it either, even when it has this song.
    if (m_pending != Pending::None && m_pending != Pending::SongRefused)
        qCWarning(lcSongEditor).noquote()
            << QStringLiteral("the last edits to \"%1\" were not saved: the library changed").arg(m_song.title);
    m_wantedSongId.reset();
    setPending(Pending::None);
    SongLibrary *lib = library();
    if (!lib || !lib->library() || m_song.id.isNull()) {
        resetHistory();   // closed: the song reloads when a library opens
        return;
    }
    // A restore (#351) or another library: show the song as this library has it.
    const std::optional<Song> song = lib->loadSong(m_song.id);
    showSong(song, song ? QString() : QStringLiteral("That song is no longer in the library."));
}

bool SongEditor::leaveSong()
{
    emit leavingDocument();   // typing not yet applied is applied now, to this song
    flush();
    if (m_pending == Pending::SongBusy)
        save();   // one more try before leaving it
    if (holdsBusyEdit())
        return false;
    if (m_pending == Pending::SongRefused)
        qCWarning(lcSongEditor).noquote() << QStringLiteral("the last edits to \"%1\" were not saved: %2").arg(m_song.title, m_error);
    setPending(Pending::None);
    return true;
}

void SongEditor::showSong(const std::optional<Song> &song, const QString &error)
{
    m_song = song.value_or(Song{});
    m_selected.clear();
    m_arrangement = openingArrangement(m_song);
    // Kept as stored, but left out of what shows: say so.
    m_warnings = oversizedSlideOverrideWarnings(m_song);
    m_error = error;
    resetHistory();
    emit changed();
    emit fieldsReset();
    emit lyricsReset();
}

void SongEditor::save(const QString &mergeKey, const std::optional<QList<SlideRef>> &selectedBefore, qint64 mergeMs)
{
    SongLibrary *lib = library();
    // From the GUI thread, often mid-service: never wait on another program's lock.
    finishSave(lib ? lib->saveSong(m_song) : SongStore::Result{false, QStringLiteral("no library")},
               mergeKey, selectedBefore, mergeMs);
}

void SongEditor::finishSave(const SongStore::Result &r, const QString &mergeKey,
                            const std::optional<QList<SlideRef>> &selectedBefore, qint64 mergeMs)
{
    const bool held = m_pending == Pending::SongBusy || m_pending == Pending::SongRefused;
    if (r.ok)
        m_error.clear();
    else if (r.busy)
        m_error = QStringLiteral("Not saved yet: the library is in use by another program. Trying again.");
    else
        m_error = QStringLiteral("Couldn't save: %1").arg(r.error);
    if ((r.ok || r.busy) && m_history.commit(m_song, selectedBefore.value_or(m_selected), mergeKey, mergeMs))
        emit historyChanged();
    pruneSelection();
    // A style edit waiting is saved with the rest; or, if that failed, by the next save that works.
    setPending(r.ok ? Pending::None : r.busy ? Pending::SongBusy : Pending::SongRefused);
    if (m_pending == Pending::SongRefused)
        emit historyChanged();   // a refused edit, even one joining an earlier refusal, turns Undo on
    emit changed();
    if (held && r.ok)
        emit heldEditSaved();
}

void SongEditor::setPending(Pending next)
{
    const Pending was = std::exchange(m_pending, next);
    const bool again = was == next;
    if ((was == Pending::SongRefused) != (next == Pending::SongRefused))
        emit historyChanged();   // canUndo follows a refused edit
    const auto backOff = [again](QTimer &timer) {
        timer.setInterval(again ? std::min(timer.interval() * 2, kMaxRetryMs) : 2 * kSaveDelayMs);
        timer.start();
    };
    switch (next) {
    case Pending::None:
    case Pending::SongRefused:
        for (QTimer *timer : {&m_styleSave, &m_songRetry}) {
            timer->stop();
            timer->setInterval(kSaveDelayMs);
        }
        break;
    case Pending::Style:
        if (!m_styleSave.isActive())
            m_styleSave.start();   // not restarted by later edits, so a long drag still saves as it goes
        break;
    case Pending::StyleBusy:
        backOff(m_styleSave);
        break;
    case Pending::SongBusy:
        m_styleSave.stop();
        m_styleSave.setInterval(kSaveDelayMs);
        backOff(m_songRetry);
        break;
    }
    if (!m_wantedSongId)
        return;
    if (next == Pending::None && m_error.isEmpty())   // queued: the edit that saved finishes on this song first
        QMetaObject::invokeMethod(this, &SongEditor::openWantedSong, Qt::QueuedConnection);
    else if (next == Pending::None || next == Pending::SongRefused)
        m_wantedSongId.reset();   // stay, with the reason showing, rather than drop the edit unseen
}

bool SongEditor::holdsBusyEdit() const
{
    return m_pending == Pending::Style || m_pending == Pending::StyleBusy || m_pending == Pending::SongBusy;
}

void SongEditor::openWantedSong()
{
    if (m_wantedSongId && !holdsBusyEdit())
        setSongId(*std::exchange(m_wantedSongId, std::nullopt));
}

QString SongEditor::lyrics() const
{
    return lyricsText(m_song);
}

void SongEditor::setTitle(const QString &title)
{
    if (!loaded() || title.trimmed().isEmpty() || title.trimmed() == m_song.title)
        return;
    m_song.title = title.trimmed();
    save();
    emit fieldsReset();
}

QVariantMap SongEditor::credits() const
{
    QVariantMap map;
    for (const auto &[name, field] : kCreditFields)
        map.insert(QLatin1String(name), m_song.credits.*field);
    return map;
}

void SongEditor::setCredits(const QVariantMap &fields)
{
    Credits credits = m_song.credits;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        const auto field = std::find_if(kCreditFields.begin(), kCreditFields.end(),
                                        [&it](const auto &f) { return it.key() == QLatin1String(f.first); });
        if (field == kCreditFields.end())
            qCWarning(lcSongEditor).noquote() << QStringLiteral("unknown song detail \"%1\" was not saved").arg(it.key());
        else
            credits.*field->second = it->toString().trimmed();
    }
    if (!loaded() || credits == m_song.credits)
        return;
    m_song.credits = credits;
    save();
    emit fieldsReset();
}

void SongEditor::applyLyrics(const QString &text)
{
    if (!loaded() || text == lyricsText(m_song))
        return;
    const QList<SlideRef> selectedBefore = m_selected;
    takeLyrics(text);
    // Reflow applies typing at each pause. The pauses of one burst of typing make one undo step.
    save(QStringLiteral("lyrics"), selectedBefore, kTypingMergeMs);
}

SongStore::Result SongEditor::saveLyrics(const QString &text, Library::Transaction::Lock lock)
{
    SongLibrary *lib = library();
    if (!loaded() || !lib)
        return {false, QStringLiteral("The song isn't open.")};
    if (text == lyricsText(m_song))
        return {true, {}};
    const Song song = m_song;
    const QList<SlideRef> selected = m_selected;
    const QStringList warnings = m_warnings;
    const QUuid arrangement = m_arrangement;
    takeLyrics(text);
    const SongStore::Result r = lib->saveSong(m_song, lock);
    if (r.ok) {
        finishSave(r, QStringLiteral("lyrics"), selected, kTypingMergeMs);
    } else {
        m_song = song;
        m_selected = selected;
        m_warnings = warnings;
        m_arrangement = arrangement;
    }
    return r;
}

void SongEditor::takeLyrics(const QString &text)
{
    LyricsEdit edit = applyLyricsText(m_song, text, groupList().list());
    m_song = edit.song;
    m_warnings = edit.warnings;
    // Each selected slide to where it is now, matched as its style was (#124); a slide that's
    // gone leaves the selection.
    QList<SlideRef> selected;
    for (const SlideRef &s : std::as_const(m_selected)) {
        if (const qsizetype now = edit.slidesWere.value(s.group).indexOf(s.index); now >= 0)
            selected << SlideRef{s.group, int(now)};
    }
    m_selected = selected;
    fitArrangement();
}

QString SongEditor::slideKeyAt(const QString &text, int position) const
{
    // applyLyricsText keeps the text's group order, so the nth group in the text is the nth
    // here once applied. Before that (mid typing pause) a group added or removed above shifts
    // the count, so the label must match too, as applyLyricsText matches it. That can't catch a
    // slide break typed above the cursor in the same group, or a shift between two groups with
    // the same label: the highlight is a slide off until the pause applies the text. Display only.
    const LyricsPosition at = lyricsPositionAt(text, position);
    if (at.group < 0 || at.group >= m_song.groups.size())
        return {};
    const Group &g = m_song.groups[at.group];
    if (g.label.compare(at.label, Qt::CaseInsensitive) != 0 || at.slide >= g.slides.size())
        return {};
    return slideKey(g.id, at.slide);
}

int SongEditor::slideStart(const QString &text, const QString &key) const
{
    const std::optional<SlideRef> slide = parseSlideKey(key);
    if (!slide)
        return -1;
    const auto g = std::find_if(m_song.groups.cbegin(), m_song.groups.cend(),
                                [&](const Group &group) { return group.id == slide->group; });
    const int group = int(g - m_song.groups.cbegin());

    QList<int> lines{0};
    for (qsizetype at = text.indexOf(QLatin1Char('\n')); at >= 0; at = text.indexOf(QLatin1Char('\n'), at + 1))
        lines << int(at + 1);
    // A group is found by its place, so none can be told while one is added or removed.
    if (lyricsPositionAt(text, int(text.size())).group + 1 != m_song.groups.size())
        return -1;
    // The text has the slides in order, so a binary search over its lines finds one in a few reads.
    const auto firstLineOf = [&](int wantedGroup, int wantedSlide) {
        return std::partition_point(lines.cbegin(), lines.cend(), [&](int line) {
            const LyricsPosition at = lyricsPositionAt(text, line);
            return std::pair(at.group, at.slide) < std::pair(wantedGroup, wantedSlide);
        });
    };
    const auto start = firstLineOf(group, slide->index);
    if (start == lines.cend() || slideKeyAt(text, *start) != key)
        return -1;
    // While the group has a different number of slides in the text, the key can name a different slide there.
    const int lastLine = *std::prev(firstLineOf(group + 1, 0));
    return lyricsPositionAt(text, lastLine).slide + 1 == g->slides.size() ? *start : -1;
}

QVariantList SongEditor::groups() const
{
    QVariantList list;
    for (const Group &g : m_song.groups) {
        const bool arranged = m_song.arrangements.isEmpty()
            || std::any_of(m_song.arrangements.cbegin(), m_song.arrangements.cend(),
                           [&](const Arrangement &a) { return a.sequence.contains(g.id); });
        list.append(QVariantMap{{"id", idText(g.id)}, {"label", g.label}, {"color", g.color},
                                {"slideCount", g.slides.size()}, {"arranged", arranged},
                                {"backgroundId", g.defaultBackground.toString()}});
    }
    return list;
}

void SongEditor::renameGroup(const QString &id, const QString &label)
{
    Group *g = m_song.group(QUuid::fromString(id));
    if (!g || label.trimmed().isEmpty() || label.trimmed() == g->label)
        return;
    g->label = label.trimmed();
    save();
    emit lyricsReset();   // the header in the text changes too
}

void SongEditor::setGroupColor(const QString &id, const QString &color)
{
    Group *g = m_song.group(QUuid::fromString(id));
    if (!g || color == g->color)
        return;
    g->color = color;
    save();
}

void SongEditor::setGroupBackground(const QString &id, const QString &backgroundId)
{
    Group *g = m_song.group(QUuid::fromString(id));
    const std::optional<BackgroundRef> background = chosenBackground(backgroundId);
    if (!g || !background || *background == g->defaultBackground)
        return;
    g->defaultBackground = *background;
    save();
}

QString SongEditor::backgroundId() const
{
    return m_song.defaultBackground.toString();
}

void SongEditor::setBackgroundId(const QString &id)
{
    const std::optional<BackgroundRef> background = chosenBackground(id);
    if (!loaded() || !background || *background == m_song.defaultBackground)
        return;
    m_song.defaultBackground = *background;
    save();
}

QString SongEditor::artworkId() const
{
    return idText(m_song.artwork);
}

void SongEditor::setArtworkId(const QString &id)
{
    const QUuid asset = QUuid::fromString(id);
    if (!loaded() || asset == m_song.artwork)
        return;
    m_song.artwork = asset;
    save();
}

void SongEditor::removeGroup(const QString &id)
{
    if (!m_song.group(QUuid::fromString(id)))
        return;
    m_song.removeGroup(QUuid::fromString(id));
    save();
    emit lyricsReset();
}

QVariantList SongEditor::arrangements() const
{
    QVariantList list;
    const QUuid def = m_song.defaultArrangement.isNull() && !m_song.arrangements.isEmpty()
        ? m_song.arrangements.first().id : m_song.defaultArrangement;
    for (const Arrangement &a : m_song.arrangements)
        list.append(QVariantMap{{"id", idText(a.id)}, {"name", a.name}, {"isDefault", a.id == def}, {"groupIds", stepGroupIds(a.sequence)}});
    return list;
}

QString SongEditor::arrangementId() const
{
    return idText(m_arrangement);
}

void SongEditor::selectArrangement(const QString &id)
{
    const QUuid uuid = QUuid::fromString(id);
    if (uuid == m_arrangement || (!uuid.isNull() && !m_song.arrangement(uuid)))
        return;
    m_arrangement = uuid;
    emit changed();
}

Arrangement *SongEditor::shownArrangement(bool create)
{
    for (Arrangement &a : m_song.arrangements) {
        if (a.id == m_arrangement)
            return &a;
    }
    if (!create || !loaded())
        return nullptr;
    Arrangement a{QUuid::createUuid(), QStringLiteral("Default"), {}, {}};
    for (const Group &g : m_song.groups)
        a.sequence << g.id;
    m_song.arrangements << a;
    m_arrangement = a.id;
    return &m_song.arrangements.last();
}

QVariantList SongEditor::sequence() const
{
    QVariantList list;
    for (const QUuid &id : m_song.playOrder(m_arrangement)) {
        if (const Group *g = m_song.group(id))
            list.append(QVariantMap{{"groupId", idText(g->id)}, {"label", g->label}, {"color", g->color}});
    }
    return list;
}

QVariantList SongEditor::previewSlides() const
{
    return slidesOf(m_song, m_arrangement);
}

QVariantList SongEditor::groupSlides() const
{
    // Played through an arrangement of its own: each group once, in order.
    Song once = m_song;
    Arrangement eachOnce{QUuid::createUuid(), QStringLiteral("Each group once"), {}, {}};
    for (const Group &g : m_song.groups)
        eachOnce.sequence << g.id;
    once.arrangements = {eachOnce};   // in place of the song's, so the song's limits still hold
    return slidesOf(once, eachOnce.id);
}

QVariantList SongEditor::slidesOf(const Song &song, const QUuid &arrangement) const
{
    // Through the song's template, as it will show (#93), keeping disabled slides visible for Edit mode (#180).
    SongLibrary *songs = library();
    const QList<LiveSlide> slides = liveSong(song, arrangement, templates(),
                                             songs ? songs->ccliLicense() : QString(), /*includeDisabled=*/true).slides;
    QVariantList list = slideMaps(slides, /*songGroups=*/false);
    for (int i = 0; i < list.size(); ++i) {
        const SongSlide &s = slides[i].slide;
        const Group *g = song.group(s.groupId);
        const QJsonObject shown = g ? slideOverrideAsShown(g->slideOverride(s.indexInGroup)) : QJsonObject();
        const QString slideBg = overrideBackground(shown).toString();
        QVariantMap map = list[i].toMap();
        map.insert("key", slideKey(s.groupId, s.indexInGroup));
        map.insert("groupId", idText(s.groupId));
        map.insert("indexInGroup", s.indexInGroup);
        map.insert("overrides", overrides::propertyCount(shown));
        map.insert("enabled", slides[i].enabled);
        map.insert("backgroundId", slideBg);
        map.insert("hasBackground", !slideBg.isEmpty());
        map.insert("notes", slides[i].notes);
        map.insert("hasNotes", !slides[i].notes.trimmed().isEmpty());
        map.insert("label", toVariantMap(overrides::slideLabel(shown)));
        list[i] = map;
    }
    return list;
}

TemplateSet SongEditor::templates() const
{
    SongLibrary *songs = library();
    return songs ? songs->templates() : templateSet({});
}

Template SongEditor::songTemplate() const
{
    return chooseTemplate(templates(), m_song.defaultTemplate).tmpl;
}

Template SongEditor::slideTemplate(const QJsonObject &shown) const
{
    const TemplateSet set = templates();
    const Template song = chooseTemplate(set, m_song.defaultTemplate).tmpl;
    return chooseSlideTemplate(song, set, overrideTemplateId(shown));   // as liveSong picks it
}

Template SongEditor::inspectedTemplate() const
{
    return slideTemplate(selectedOverrides().value(0));   // none selected: the song's
}

QVariantList SongEditor::regions() const
{
    QVariantList list;
    for (const TextRegion &r : inspectedTemplate().regions)
        list.append(QVariantMap{{"id", r.id}, {"name", r.name}, {"takesSlideText", overrides::takesSlideText(r)}});
    return list;
}

double SongEditor::safeAreaX() const
{
    return inspectedTemplate().safeAreaX;
}

double SongEditor::safeAreaY() const
{
    return inspectedTemplate().safeAreaY;
}

QString SongEditor::templateTransitionText() const
{
    return transitionText(songTemplate().transitions.content);
}

void SongEditor::selectRegion(const QString &id)
{
    if (id == m_regionId || !inspectedTemplate().region(id))
        return;
    m_regionId = id;
    emit selectionChanged();
}

void SongEditor::followInspectedTemplate()
{
    Template t = inspectedTemplate();
    if (!t.region(m_regionId))
        m_regionId = t.regions.value(0).id;
    if (t != m_inspectedTemplate) {
        m_inspectedTemplate = std::move(t);
        emit inspectedTemplateChanged();
    }
}

QStringList SongEditor::selectedKeys() const
{
    QStringList keys;
    for (const SlideRef &s : m_selected)
        keys << slideKey(s.group, s.index);
    return keys;
}

QString SongEditor::activeSlideKey() const
{
    const QList<QUuid> order = m_song.playOrder(m_arrangement);
    for (const SlideRef &s : m_selected) {
        if (order.contains(s.group) && groupOf(s))
            return slideKey(s.group, s.index);
    }
    for (const QUuid &gid : order) {
        if (const Group *g = m_song.group(gid); g && !g->slides.isEmpty())
            return slideKey(g->id, 0);
    }
    return {};
}

const Group *SongEditor::groupOf(const SlideRef &slide) const
{
    const Group *g = m_song.group(slide.group);
    return g && slide.index >= 0 && slide.index < g->slides.size() ? g : nullptr;
}

std::optional<SongEditor::SlideRef> SongEditor::parseSlideKey(const Song &song, const QString &key)
{
    const auto slide = slideIn(song, key);
    return slide ? std::optional(SlideRef{slide->first, slide->second}) : std::nullopt;
}

bool SongEditor::commitSlideMutation(Song &&candidate, const QList<SlideRef> &nextSelection)
{
    if (const QString err = songLimitError(candidate); !err.isEmpty()) {
        m_error = QStringLiteral("Couldn't save: %1").arg(err);
        emit changed();
        return false;
    }
    const Song prevSong = m_song;
    const QList<SlideRef> prevSelected = m_selected;
    const Pending prevPending = m_pending;
    m_song = std::move(candidate);
    m_selected = nextSelection;
    save({}, prevSelected);
    if (m_pending == Pending::SongRefused) {   // not recorded
        // Back to the song as it was, with what it hadn't saved yet still waiting to.
        m_song = prevSong;
        m_selected = prevSelected;
        setPending(prevPending);
        emit changed();
        return false;
    }
    emit lyricsReset();
    return true;
}

void SongEditor::selectSlide(const QString &key, bool extend)
{
    const std::optional<SlideRef> slide = parseSlideKey(key);
    if (!slide)
        return;
    if (!extend)
        m_selected = {*slide};
    else if (!m_selected.removeOne(*slide))
        m_selected << *slide;
    m_history.breakMerge();   // an edit to these slides is a step of its own
    emit selectionChanged();
}

QString SongEditor::addSlide(const QString &groupId, int afterIndex)
{
    if (!loaded())
        return {};
    QUuid gid;
    if (!groupId.isEmpty()) {
        gid = QUuid::fromString(groupId);
        if (gid.isNull() || !m_song.group(gid))
            return {};
    } else if (const std::optional<SlideRef> active = parseSlideKey(activeSlideKey())) {
        gid = active->group;
    } else if (const QList<QUuid> order = m_song.playOrder(m_arrangement); !order.isEmpty()) {
        gid = order.last();
    } else if (!m_song.groups.isEmpty()) {
        gid = m_song.groups.last().id;
    } else {
        const QString created = addGroup(QStringLiteral("Verse 1"));
        return created.isEmpty() ? QString() : created + QStringLiteral("/0");
    }
    Song candidate = m_song;
    Group *g = candidate.group(gid);
    if (!g)
        return {};
    g->fitSlideOverrides();
    const int insertAt = afterIndex >= 0 && afterIndex < g->slides.size() ? afterIndex + 1 : int(g->slides.size());
    g->slides.insert(insertAt, QString());
    g->slideOverrides.insert(insertAt, QJsonObject());
    if (!commitSlideMutation(std::move(candidate), {SlideRef{gid, insertAt}}))
        return {};
    return slideKey(gid, insertAt);
}

QString SongEditor::addGroup(const QString &label, const QString &color)
{
    if (!loaded())
        return {};
    const QString trimmed = label.trimmed().isEmpty() ? QStringLiteral("Verse") : label.trimmed();
    Song candidate = m_song;
    Group g;
    g.id = QUuid::createUuid();
    g.label = numberedLabel(trimmed, candidate);
    g.color = color.isEmpty() ? groupList().color(trimmed) : color;
    g.slides = {QString()};
    g.slideOverrides = {QJsonObject()};
    candidate.groups << g;
    // Match Song::playOrder(m_arrangement): append to the effective arrangement when arrangements exist.
    auto findArrangement = [&](const QUuid &id) -> Arrangement * {
        for (Arrangement &a : candidate.arrangements) {
            if (a.id == id)
                return &a;
        }
        return nullptr;
    };
    Arrangement *effective = findArrangement(m_arrangement);
    if (!effective)
        effective = findArrangement(candidate.defaultArrangement);
    if (!effective && !candidate.arrangements.isEmpty())
        effective = &candidate.arrangements.first();
    if (effective)
        effective->sequence << g.id;
    if (!commitSlideMutation(std::move(candidate), {SlideRef{g.id, 0}}))
        return {};
    return idText(g.id);
}

SongEditor::CopiedSlide SongEditor::slideAt(const SlideRef &ref) const
{
    const Group *g = groupOf(ref);
    // Copy only the overrides the slide shows (#124), so an oversized stored override is never copied.
    return {g->slides[ref.index], slideOverrideAsShown(g->slideOverride(ref.index))};
}

void SongEditor::setCopiedSlide(CopiedSlide slide)
{
    const bool had = hasCopiedSlide();
    m_copiedSlide = std::move(slide);
    if (!had)
        emit slideClipboardChanged();
}

QString SongEditor::insertSlideAfter(const SlideRef &ref, const CopiedSlide &slide)
{
    Song candidate = m_song;
    Group *g = candidate.group(ref.group);
    g->fitSlideOverrides();
    const int insertAt = ref.index + 1;
    g->slides.insert(insertAt, slide.text);
    g->slideOverrides.insert(insertAt, slide.overrides);
    if (!commitSlideMutation(std::move(candidate), {SlideRef{ref.group, insertAt}}))
        return {};
    return slideKey(ref.group, insertAt);
}

QString SongEditor::duplicateSlide(const QString &key)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    return loaded() && ref ? insertSlideAfter(*ref, slideAt(*ref)) : QString();
}

bool SongEditor::copySlide(const QString &key)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    if (!loaded() || !ref)
        return false;
    setCopiedSlide(slideAt(*ref));
    return true;
}

bool SongEditor::cutSlide(const QString &key)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    if (!loaded() || !ref)
        return false;
    CopiedSlide cut = slideAt(*ref);
    if (!removeSlide(key))
        return false;
    setCopiedSlide(std::move(cut));
    return true;
}

QString SongEditor::slideText(const QString &key) const
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    return ref ? groupOf(*ref)->slides[ref->index] : QString();
}

QString SongEditor::pasteSlide(const QString &afterKey)
{
    const std::optional<SlideRef> ref = parseSlideKey(afterKey);
    return loaded() && ref && m_copiedSlide ? insertSlideAfter(*ref, *m_copiedSlide) : QString();
}

bool SongEditor::removeSlide(const QString &key)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    if (!loaded() || !ref)
        return false;
    Song candidate = m_song;
    Group *g = candidate.group(ref->group);
    g->fitSlideOverrides();
    g->slides.removeAt(ref->index);
    g->slideOverrides.removeAt(ref->index);
    QList<SlideRef> nextSelected;
    if (g->slides.isEmpty()) {
        candidate.removeGroup(ref->group);
    } else {
        const int next = std::min(ref->index, int(g->slides.size()) - 1);
        nextSelected = {SlideRef{ref->group, next}};
    }
    return commitSlideMutation(std::move(candidate), nextSelected);
}

bool SongEditor::moveSlide(const QString &key, const QString &targetGroupId, int targetIndex)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    const QUuid targetUid = QUuid::fromString(targetGroupId);
    if (!loaded() || !ref || targetUid.isNull())
        return false;
    Song candidate = m_song;
    Group *src = candidate.group(ref->group);
    Group *dst = candidate.group(targetUid);
    if (!src || !dst)
        return false;
    src->fitSlideOverrides();
    QList<SlideRef> nextSelected;
    if (src == dst) {
        const int dstIdx = std::clamp(targetIndex, 0, int(src->slides.size()) - 1);
        if (dstIdx == ref->index)
            return true;
        src->slides.move(ref->index, dstIdx);
        src->slideOverrides.move(ref->index, dstIdx);
        nextSelected = {SlideRef{src->id, dstIdx}};
    } else {
        dst->fitSlideOverrides();
        const QString text = src->slides.takeAt(ref->index);
        const QJsonObject ov = src->slideOverrides.takeAt(ref->index);
        const int dstIdx = std::clamp(targetIndex, 0, int(dst->slides.size()));
        dst->slides.insert(dstIdx, text);
        dst->slideOverrides.insert(dstIdx, ov);
        if (src->slides.isEmpty())
            candidate.removeGroup(ref->group);
        nextSelected = {SlideRef{targetUid, dstIdx}};
    }
    return commitSlideMutation(std::move(candidate), nextSelected);
}

bool SongEditor::setSlideText(const QString &key, const QString &text)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    if (!loaded() || !ref)
        return false;
    const QString normalized = normalizedNewlines(text);
    const Group *current = m_song.group(ref->group);
    if (current->slides[ref->index] == normalized)
        return true;
    Song candidate = m_song;
    Group *g = candidate.group(ref->group);
    g->fitSlideOverrides();
    g->slides[ref->index] = normalized;
    return commitSlideMutation(std::move(candidate), m_selected);
}

bool SongEditor::setSlideRegionText(const QString &key, const QString &regionId, const QString &text)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    if (!loaded() || !ref)
        return false;
    const QString normalized = normalizedNewlines(text);
    // There's no merge key, so commits on two slides make two undo steps.
    return editSlides({*ref}, [&](QJsonObject &o) -> QString {
        const Template t = slideTemplate(o);
        const TextRegion *region = t.region(regionId);
        if (!region || !overrides::takesSlideText(*region))
            return QStringLiteral("Only a box added to the template takes a slide's own text.");
        if (overrides::regionText(o, regionId).value_or(region->text) == normalized)
            return {};
        return overrides::setRegionText(o, regionId, normalized);
    });
}

void SongEditor::resetSlideRegionText()
{
    editSelectedRegion([this](QJsonObject &o, const Template &) {
        overrides::resetRegionText(o, m_regionId);
        return QString();
    });
}

QString SongEditor::splitSlideAt(const QString &key, int cursorPosition)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    if (!loaded() || !ref)
        return {};
    return splitSlideText(key, m_song.group(ref->group)->slides[ref->index], cursorPosition);
}

QString SongEditor::splitSlideText(const QString &key, const QString &text, int cursorPosition)
{
    const std::optional<SlideRef> ref = parseSlideKey(key);
    if (!loaded() || !ref)
        return {};
    const QString normalized = normalizedNewlines(text);
    Song candidate = m_song;
    Group *g = candidate.group(ref->group);
    g->fitSlideOverrides();
    const int pos = std::clamp(cursorPosition, 0, int(normalized.size()));
    const QString before = normalized.left(pos).trimmed();
    const QString after = normalized.mid(pos).trimmed();
    const int insertAt = ref->index + 1;
    const QJsonObject overrideCopy = slideOverrideAsShown(g->slideOverrides[ref->index]);
    g->slides[ref->index] = before;
    g->slides.insert(insertAt, after);
    g->slideOverrides.insert(insertAt, overrideCopy);
    if (!commitSlideMutation(std::move(candidate), {SlideRef{ref->group, insertAt}}))
        return {};
    return slideKey(ref->group, insertAt);
}

QVariantMap SongEditor::previewDragFrame(const QRectF &start, int edges, double dx, double dy,
                                         bool snap, double snapThresholdX, double snapThresholdY,
                                         bool keepAspect) const
{
    const std::optional<RegionStyle> style = firstSelectedStyle();
    if (!style)
        return {};
    const std::optional<SnappedFrame> res = canvasDraggedFrame(start, Qt::Edges(edges), {dx, dy}, snap,
                                                               snapThresholdX, snapThresholdY, keepAspect,
                                                               boxTurn(style->rotation, inspectedTemplate().shape.aspectOn(outputAspect())));
    if (!res)
        return {};
    return {
        {QStringLiteral("frame"), res->frame},
        {QStringLiteral("snapX"), res->snapX},
        {QStringLiteral("snapY"), res->snapY},
    };
}

QVariantMap SongEditor::dragSlideFrame(const QRectF &start, int edges, double dx, double dy,
                                       bool snap, double snapThresholdX, double snapThresholdY, bool keepAspect)
{
    const QVariantMap preview = previewDragFrame(start, edges, dx, dy, snap, snapThresholdX, snapThresholdY,
                                                 keepAspect);
    if (preview.isEmpty())
        return {};
    const QRectF dragged = preview.value(QStringLiteral("frame")).toRectF();
    editSelectedRegion([&](QJsonObject &o, const Template &t) -> QString {
        const std::optional<RegionStyle> style = effectiveStyle(t, m_regionId, o);
        const QRectF f = frameKeptOnOutput(dragged, style ? style->rotation : 0.0);
        return overrides::setProperties(o, m_regionId, {{QStringLiteral("frame.x"), f.x()},
                                                        {QStringLiteral("frame.y"), f.y()},
                                                        {QStringLiteral("frame.w"), f.width()},
                                                        {QStringLiteral("frame.h"), f.height()}});
    }, frameMergeKey());
    return preview;
}

QVariantMap SongEditor::nudgeSlideFrame(double dx, double dy, bool snap)
{
    const std::optional<RegionStyle> style = firstSelectedStyle();
    if (!style)
        return {};
    constexpr int kAll = int(Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge);
    return dragSlideFrame(style->frame, kAll, dx, dy, snap);
}

void SongEditor::alignSelectedFrame(const QString &edge)
{
    const std::optional<FrameAlign> align = frameAlignFromName(edge);
    if (!align)
        return;
    const QString path = isHorizontal(*align) ? QStringLiteral("frame.x") : QStringLiteral("frame.y");
    editSelectedRegion([&](QJsonObject &o, const Template &t) -> QString {
        const std::optional<RegionStyle> style = effectiveStyle(t, m_regionId, o);
        if (!style)
            return {};
        const QRectF f = alignedFrame(style->frame, *align, t.safeAreaX, t.safeAreaY,
                                      boxTurn(style->rotation, t.shape.aspectOn(outputAspect())));
        return overrides::setProperty(o, m_regionId, path, isHorizontal(*align) ? f.x() : f.y());
    });
}

void SongEditor::resizeSelectedFrame(Qt::Orientation orientation, double size, bool keepAspect)
{
    editSelectedRegion([&](QJsonObject &o, const Template &t) -> QString {
        const std::optional<RegionStyle> style = effectiveStyle(t, m_regionId, o);
        if (!style)
            return {};
        const std::optional<QRectF> f = resizedFrame(style->frame, orientation, size, keepAspect, style->rotation);
        if (!f)
            return QStringLiteral("%1 isn't a size").arg(size);
        // With the lock off, only the field's side changes, so the other side keeps following the template.
        // A turned box keeps its center (#401), so its position changes along with its size.
        const bool turned = style->rotation != 0;
        QList<std::pair<QString, QJsonValue>> changes;
        if (keepAspect || orientation == Qt::Horizontal) {
            changes.append({QStringLiteral("frame.w"), f->width()});
            if (turned)
                changes.append({QStringLiteral("frame.x"), f->x()});
        }
        if (keepAspect || orientation == Qt::Vertical) {
            changes.append({QStringLiteral("frame.h"), f->height()});
            if (turned)
                changes.append({QStringLiteral("frame.y"), f->y()});
        }
        return overrides::setProperties(o, m_regionId, changes);
    }, frameMergeKey());
}

void SongEditor::resetSlideFrame()
{
    editSelectedRegion([&](QJsonObject &o, const Template &) -> QString {
        for (const QString &path : overrides::placementProperties())
            overrides::resetProperty(o, m_regionId, path);
        return {};
    });
}

bool SongEditor::copySlideStyle(const QString &key)
{
    if (!loaded())
        return false;
    std::optional<SlideRef> source;
    if (!key.isEmpty())
        source = parseSlideKey(key);
    else if (!m_selected.isEmpty() && groupOf(m_selected.first()))
        source = m_selected.first();
    else
        source = parseSlideKey(activeSlideKey());
    if (!source)
        return false;
    const Group *g = groupOf(*source);
    const QJsonObject shown = slideOverrideAsShown(g->slideOverride(source->index));
    if (!slideTemplate(shown).region(m_regionId))
        return false;
    const QJsonObject region = shown.value(QStringLiteral("regions")).toObject().value(m_regionId).toObject();
    QJsonObject copied;
    for (const QString &path : overrides::overriddenProperties(shown, m_regionId)) {
        const QJsonValue v = overrides::propertyValue(region, path);
        if (!v.isUndefined())
            overrides::setProperty(copied, QStringLiteral("_"), path, v);
    }
    m_copiedRegionStyle = copied.value(QStringLiteral("regions")).toObject().value(QStringLiteral("_")).toObject();
    if (!m_hasCopiedStyle) {
        m_hasCopiedStyle = true;
        emit styleClipboardChanged();
    }
    return true;
}

bool SongEditor::pasteSlideStyle()
{
    if (!m_hasCopiedStyle)
        return false;
    const QJsonObject sourceWrapper{{QStringLiteral("regions"), QJsonObject{{QStringLiteral("_"), m_copiedRegionStyle}}}};
    const QStringList toSet = overrides::overriddenProperties(sourceWrapper, QStringLiteral("_"));
    return editSelectedRegion([&](QJsonObject &o, const Template &t) -> QString {
        for (const QString &path : overrides::regionProperties())
            overrides::resetProperty(o, m_regionId, path);
        for (const QString &path : toSet) {
            const QJsonValue v = overrides::propertyValue(m_copiedRegionStyle, path);
            if (const QString err = overrides::setProperty(o, m_regionId, path, v); !err.isEmpty())
                return err;
        }
        // The pasted properties and this slide's template together can give a position that isn't allowed at
        // the box's rotation. The paste then moves the box onto the output.
        return keepFrameOnOutput(o, t);
    });
}

void SongEditor::setSlideTextSize(double maxSize, bool fixed)
{
    if (!std::isfinite(maxSize))
        return;
    editSelectedRegion([&](QJsonObject &o, const Template &t) -> QString {
        const std::optional<RegionStyle> style = effectiveStyle(t, m_regionId, o);
        if (!style)
            return {};
        if (const QString err = overrides::setProperty(o, m_regionId, QStringLiteral("maxSize"), maxSize); !err.isEmpty())
            return err;
        if (const std::optional<double> minSize = minSizeForTextSize(*style, maxSize, fixed)) {
            if (const QString err = overrides::setProperty(o, m_regionId, QStringLiteral("minSize"), *minSize); !err.isEmpty())
                return err;
        }
        return {};
    }, QStringLiteral("size:") + m_regionId);
}

void SongEditor::setSlideScaling(const QString &scaling)
{
    if (const std::optional<TextScaling> chosen = textScalingFromName(scaling)) {
        editSelectedRegion([&](QJsonObject &o, const Template &t) {
            return overrides::setTextScaling(o, m_regionId, t, *chosen);
        });
    }
}

void SongEditor::resetSlideScaling()
{
    editSelectedRegion([&](QJsonObject &o, const Template &t) { return overrides::resetTextScaling(o, m_regionId, t); });
}

void SongEditor::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    m_history.breakMerge();
    emit selectionChanged();
}

void SongEditor::selectAllSlides()
{
    QList<SlideRef> all;
    if (const std::optional<SlideRef> active = parseSlideKey(activeSlideKey()))
        all << *active;   // first, so it stays the active slide
    for (const QUuid &gid : m_song.playOrder(m_arrangement)) {
        const Group *g = m_song.group(gid);
        for (int i = 0; g && i < g->slides.size(); ++i) {
            if (const SlideRef slide{gid, i}; !all.contains(slide))
                all << slide;
        }
    }
    if (all == m_selected)
        return;
    m_selected = all;
    m_history.breakMerge();
    emit selectionChanged();
}

void SongEditor::pruneSelection()
{
    m_selected.removeIf([this](const SlideRef &s) { return !groupOf(s); });
}

QList<QJsonObject> SongEditor::overridesOf(const QList<SlideRef> &slides) const
{
    QList<QJsonObject> out;
    for (const SlideRef &s : slides) {
        if (const Group *g = groupOf(s))
            out << slideOverrideAsShown(g->slideOverride(s.index));   // the inspector shows what the output does (#124)
    }
    return out;
}

std::optional<RegionStyle> SongEditor::firstSelectedStyle() const
{
    const QList<QJsonObject> selected = selectedOverrides();
    if (!loaded() || selected.isEmpty())
        return std::nullopt;
    return effectiveStyle(slideTemplate(selected.first()), m_regionId, selected.first());
}

QVariantMap SongEditor::slideStyle() const
{
    const std::optional<RegionStyle> style = firstSelectedStyle();
    return style ? regionStyleToJson(*style).toVariantMap() : QVariantMap();
}

QList<SongEditor::SlideRef> SongEditor::shownSlides() const
{
    if (!m_selected.isEmpty())
        return m_selected;
    const std::optional<SlideRef> active = parseSlideKey(activeSlideKey());
    return active ? QList{*active} : QList<SlideRef>();
}

QList<QJsonObject> SongEditor::overridesWithRegion(const QList<SlideRef> &slides, const QString &regionId) const
{
    QList<QJsonObject> out = overridesOf(slides);
    out.removeIf([&](const QJsonObject &o) { return !slideTemplate(o).region(regionId); });
    return out;
}

QList<QJsonObject> SongEditor::selectedOverridesWithRegion() const
{
    return overridesWithRegion(m_selected, m_regionId);
}

QStringList SongEditor::overriddenProperties() const
{
    QStringList out;
    for (const QJsonObject &o : selectedOverridesWithRegion())
        out << overrides::overriddenProperties(o, m_regionId);
    out.removeDuplicates();
    out.sort();
    return out;
}

QStringList SongEditor::mixedProperties() const
{
    QList<QJsonObject> styles;
    for (const QJsonObject &o : selectedOverrides()) {
        if (const std::optional<RegionStyle> style = effectiveStyle(slideTemplate(o), m_regionId, o))
            styles << regionStyleToJson(*style);
    }
    QStringList out;
    for (const QString &path : overrides::regionProperties()) {
        for (const QJsonObject &style : styles) {
            if (overrides::propertyValue(style, path) != overrides::propertyValue(styles.first(), path)) {
                out << path;
                break;
            }
        }
    }
    return out;
}

static bool anyResettable(const QList<QJsonObject> &slides)
{
    return std::any_of(slides.cbegin(), slides.cend(), [](const QJsonObject &o) {
        QJsonObject reset = o;
        overrides::resetAll(reset);
        return reset != o;
    });
}

static bool anyOwnText(const QList<QJsonObject> &slides, const QString &regionId)
{
    return std::any_of(slides.cbegin(), slides.cend(),
                       [&](const QJsonObject &o) { return overrides::regionText(o, regionId).has_value(); });
}

static bool anyOwnPlacement(const QList<QJsonObject> &slides, const QString &regionId)
{
    const QStringList &placement = overrides::placementProperties();
    return std::any_of(slides.cbegin(), slides.cend(), [&](const QJsonObject &o) {
        const QStringList set = overrides::overriddenProperties(o, regionId);
        return std::any_of(placement.cbegin(), placement.cend(), [&](const QString &path) { return set.contains(path); });
    });
}

bool SongEditor::slidesResettable() const
{
    return anyResettable(selectedOverrides());
}

bool SongEditor::shownSlidesResettable() const
{
    return anyResettable(overridesOf(shownSlides()));
}

QVariantMap SongEditor::boxResets(const QString &regionId) const
{
    const QList<QJsonObject> slides = overridesWithRegion(shownSlides(), regionId);
    return {{"box", anyOwnPlacement(slides, regionId)}, {"text", anyOwnText(slides, regionId)}};
}

SlideSettings SongEditor::selectedSettings() const
{
    QList<SlideSource> slides;
    for (const QJsonObject &o : selectedOverrides())
        slides << SlideSource{m_song.defaultTemplate, o};
    return visualis::slideSettings(slides, templates());
}

QVariantMap SongEditor::slideSettings() const
{
    return toVariantMap(selectedSettings());
}

QVariantMap SongEditor::slideTransition() const
{
    const std::optional<Transition> transition = selectedSettings().transition;
    return transition ? transitionToJson(*transition).toVariantMap() : QVariantMap();
}

bool SongEditor::slideTransitionOverridden() const
{
    return selectedSettings().transitionOverridden;
}

bool SongEditor::slideTransitionMixed() const
{
    return selectedSettings().transitionMixed;
}

int SongEditor::maxTransitionMs() const
{
    return templatelimits::kMaxTransitionMs;
}

bool SongEditor::slideEnabled() const
{
    return selectedSettings().enabled;
}

bool SongEditor::slideEnabledMixed() const
{
    return selectedSettings().enabledMixed;
}

QString SongEditor::slideBackgroundId() const
{
    return selectedSettings().background.toString();
}

bool SongEditor::slideBackgroundMixed() const
{
    return selectedSettings().backgroundMixed;
}

QString SongEditor::slideTemplateId() const
{
    return idText(selectedSettings().templateId);
}

QString SongEditor::slideNotes() const
{
    const QList<QJsonObject> selected = selectedOverrides();
    return selected.isEmpty() ? QString() : overrides::slideNotes(selected.first());
}

bool SongEditor::slideNotesMixed() const
{
    const QList<QJsonObject> selected = selectedOverrides();
    if (selected.size() < 2)
        return false;
    const QString first = overrides::slideNotes(selected.first());
    return std::any_of(selected.cbegin() + 1, selected.cend(),
                       [&first](const QJsonObject &o) { return overrides::slideNotes(o) != first; });
}

bool SongEditor::regionTakesSlideText() const
{
    const Template t = inspectedTemplate();
    const TextRegion *region = t.region(m_regionId);
    return region && overrides::takesSlideText(*region);
}

bool SongEditor::slideRegionTextOverridden() const
{
    return anyOwnText(selectedOverridesWithRegion(), m_regionId);
}

int SongEditor::maxSlideNotesLength() const
{
    return overrides::kMaxNotesLength;
}

bool SongEditor::editSelected(const std::function<QString(QJsonObject &)> &edit, const QString &mergeKey)
{
    return editSlides(m_selected, edit, mergeKey);
}

bool SongEditor::editSelectedRegion(const std::function<QString(QJsonObject &, const Template &)> &edit,
                                    const QString &mergeKey)
{
    if (!loaded())
        return false;
    QList<SlideRef> slides;
    QString regionName;
    int lacking = 0;
    for (const SlideRef &s : std::as_const(m_selected)) {
        const Group *g = groupOf(s);
        if (!g)
            continue;
        const Template t = slideTemplate(slideOverrideAsShown(g->slideOverride(s.index)));
        if (const TextRegion *r = t.region(m_regionId)) {
            slides << s;
            regionName = r->name;
        } else {
            ++lacking;
        }
    }
    if (slides.isEmpty())
        return false;
    QStringList notes;
    if (lacking == 1)
        notes << QStringLiteral("1 selected slide wasn't changed: its template has no box \"%1\".").arg(regionName);
    else if (lacking > 1)
        notes << QStringLiteral("%1 selected slides weren't changed: their templates have no box \"%2\".")
                     .arg(lacking).arg(regionName);
    return editSlides(slides, [&](QJsonObject &o) { return edit(o, slideTemplate(o)); }, mergeKey, notes);
}

bool SongEditor::editSlides(const QList<SlideRef> &slides, const std::function<QString(QJsonObject &)> &edit,
                            const QString &mergeKey, const QStringList &notes)
{
    if (!loaded())
        return false;
    QList<std::pair<SlideRef, QJsonObject>> edited;
    QStringList problems;
    for (const SlideRef &s : slides) {
        const Group *g = groupOf(s);
        if (!g)
            continue;
        const QJsonObject was = slideOverrideAsShown(g->slideOverride(s.index));
        QJsonObject next = was;
        if (const QString why = edit(next); !why.isEmpty()) {
            problems << why;
            continue;
        }
        // Rules between properties, on the style it would show with. A problem it already had (an
        // imported override) isn't this edit's. The check judges both against the template the
        // slide shows with after the edit (#544). So a template pick adds no problem that the
        // slide's overrides didn't already have there.
        const Template t = slideTemplate(next);
        QStringList before, after;
        effectiveStyle(t, m_regionId, was, &before);
        effectiveStyle(t, m_regionId, next, &after);
        for (const QString &w : std::as_const(after)) {
            if (!before.contains(w))
                problems << w;
        }
        if (next != was)   // so a hidden oversized one goes only when what the slide shows changes
            edited.append({s, next});
    }
    if (!problems.isEmpty()) {
        problems.removeDuplicates();
        m_warnings = problems;
        emit changed();   // a control showing the refused value goes back
        return false;
    }
    if (edited.isEmpty()) {
        if (!notes.isEmpty() && notes != m_warnings) {   // nothing to save, but a slide was skipped
            m_warnings = notes;
            emit changed();
        }
        return true;
    }
    for (const auto &[slide, next] : std::as_const(edited)) {
        Group *g = m_song.group(slide.group);
        g->fitSlideOverrides();
        g->slideOverrides[slide.index] = next;
    }
    styleEdited(mergeKey, notes);
    return true;
}

void SongEditor::setSlideProperty(const QString &path, const QVariant &value)
{
    const QJsonValue v = QJsonValue::fromVariant(value);
    editSelectedRegion([&](QJsonObject &o, const Template &t) {
        const QString err = overrides::setProperty(o, m_regionId, path, v);
        return err.isEmpty() && path == QLatin1String("rotation") ? keepFrameOnOutput(o, t) : err;
    }, QStringLiteral("style:%1:%2").arg(m_regionId, path));
}

void SongEditor::resetSlideProperty(const QString &path)
{
    editSelectedRegion([&](QJsonObject &o, const Template &t) {
        overrides::resetProperty(o, m_regionId, path);
        return path == QLatin1String("rotation") ? keepFrameOnOutput(o, t) : QString();
    });
}

QString SongEditor::keepFrameOnOutput(QJsonObject &o, const Template &t) const
{
    // This doesn't use effectiveStyle, which has already replaced a frame that isn't allowed.
    const QJsonObject own = o.value("regions").toObject().value(m_regionId).toObject();
    const RegionStyle style = applyRegionProperties(t.region(m_regionId)->style, own, {}, nullptr);
    const QRectF kept = frameKeptOnOutput(style.frame, style.rotation);
    QList<std::pair<QString, QJsonValue>> moved;
    if (kept.x() != style.frame.x())
        moved.append({QStringLiteral("frame.x"), kept.x()});
    if (kept.y() != style.frame.y())
        moved.append({QStringLiteral("frame.y"), kept.y()});
    return overrides::setProperties(o, m_regionId, moved);
}

void SongEditor::resetSlides()
{
    editSelected([](QJsonObject &o) {
        overrides::resetAll(o);
        return QString();
    });
}

void SongEditor::changeSlides(const QVariantMap &change)
{
    const SlideChange wanted = slideChange(change, templates());
    if (!wanted.edit) {
        qCWarning(lcSongEditor).noquote() << wanted.why;
        return;
    }
    // A drag on the transition's length is one undo step.
    const auto transition = change.constFind("transition");
    editSelected(wanted.edit, transition == change.cend() ? QString()
                     : QStringLiteral("transition:") + QStringList(transition->toMap().keys()).join(QLatin1Char(',')));
}

void SongEditor::setSlideTransition(const QVariantMap &change)
{
    changeSlides({{QStringLiteral("transition"), change}});
}

void SongEditor::resetSlideTransition()
{
    changeSlides({{QStringLiteral("resetTransition"), true}});
}

void SongEditor::setSlideEnabled(bool enabled)
{
    changeSlides({{QStringLiteral("enabled"), enabled}});
}

void SongEditor::setSlideBackground(const QString &backgroundId)
{
    changeSlides({{QStringLiteral("background"), backgroundId}});
}

void SongEditor::setSlideTemplate(const QString &templateId)
{
    changeSlides({{QStringLiteral("template"), templateId}});
}

bool SongEditor::selectSlidesOf(const QString &songId, const QStringList &slideKeys)
{
    m_slideRefusal.clear();
    const QUuid id = QUuid::fromString(songId);
    const auto refuse = [&](const Refusal &refusal) {
        qCWarning(lcSongEditor).noquote()
            << (slideKeys.size() == 1
                    ? QStringLiteral("slide %1 of %2 wasn't selected: %3").arg(slideKeys.first(), songId, refusal.why)
                    : QStringLiteral("%1 slides of %2 weren't selected: %3").arg(slideKeys.size()).arg(songId, refusal.why));
        m_slideRefusal = refusal.reason;
        return false;
    };
    if (id.isNull() || id != m_song.id) {
        // This runs before leaving this song, so a slide that can't be selected leaves Edit as it was.
        SongLibrary *lib = library();
        const std::optional<Song> song = lib && !id.isNull() ? lib->loadSong(id) : std::nullopt;
        if (!song)
            return refuse({QStringLiteral("the song isn't in the library"), QStringLiteral("This song is no longer in the library.")});
        if (!slidesIn(*song, slideKeys))
            return refuse(slidesChanged(QStringLiteral("the song has no such slide"), slideKeys));
        followLibrary();
        // Unlike setSongId, this refuses while an edit is busy. It keeps any song that Edit is
        // waiting to open.
        if (!leaveSong())
            return refuse(libraryBusy());
        showSong(song, {});
    } else if (const std::optional<Refusal> held = settleForEdit(slideKeys)) {
        return refuse(*held);
    }
    m_wantedSongId.reset();   // the operator's latest choice
    m_selected = *slidesIn(m_song, slideKeys);
    m_history.breakMerge();   // an edit to these slides is a step of its own
    emit selectionChanged();
    selectRegion(kMainRegionId);   // the text Show mode shows, for the menu's text style items
    return true;
}

std::optional<QList<SongEditor::SlideRef>> SongEditor::slidesIn(const Song &song, const QStringList &keys)
{
    QList<SlideRef> slides;
    for (const QString &key : keys) {
        const std::optional<SlideRef> slide = parseSlideKey(song, key);
        if (!slide)
            return std::nullopt;
        if (!slides.contains(*slide))
            slides << *slide;
    }
    return slides;
}

SongEditor::Refusal SongEditor::slidesChanged(const QString &why, const QStringList &keys)
{
    return {why, keys.size() == 1 ? QStringLiteral("The song's slides have changed. Select the slide again.")
                                  : QStringLiteral("The song's slides have changed. Select the slides again.")};
}

SongEditor::Refusal SongEditor::libraryBusy()
{
    return {QStringLiteral("the library is busy"), QStringLiteral("The library is in use by another program. Try again soon.")};
}

std::optional<SongEditor::Refusal> SongEditor::settleForEdit(const QStringList &keys)
{
    // While the library holds an edit or has refused one, the open song differs from the stored song that
    // the tile showed. That edit may have removed the slide, so a missing slide is reported last.
    flush();
    const std::optional<QList<SlideRef>> slides = slidesIn(m_song, keys);
    if (!retryKeepsSlides(slides))
        return slidesChanged(QStringLiteral("an edit saved just now changed the slides of its group"), keys);
    if (holdsBusyEdit())
        return libraryBusy();
    if (m_pending == Pending::SongRefused)
        return Refusal{QStringLiteral("the open song has edits that weren't saved"),
                       QStringLiteral("The last edit wasn't saved. Undo it in Edit, then try again.")};
    if (!slides)
        return slidesChanged(QStringLiteral("the song has no such slide"), keys);
    return std::nullopt;
}

bool SongEditor::retryKeepsSlides(const std::optional<QList<SlideRef>> &slides)
{
    if (m_pending != Pending::SongBusy)
        return true;
    SongLibrary *lib = library();
    const std::optional<Song> shown = lib ? lib->loadSong(m_song.id) : std::nullopt;
    save();   // one more try, as before leaving a song
    return m_pending != Pending::None
        || (shown && slides && std::all_of(slides->cbegin(), slides->cend(), [&](const SlideRef &slide) {
               return sameSlides(*shown, m_song, slide.group);
           }));
}

void SongEditor::setSlideNotes(const QString &notes)
{
    const QString normalized = normalizedNewlines(notes);
    editSelected([&normalized](QJsonObject &o) {
        return overrides::setSlideNotes(o, normalized);
    }, QStringLiteral("notes"));
}

void SongEditor::styleEdited(const QString &mergeKey, const QStringList &notes)
{
    // After a refused whole-song edit, this edit joins it: the first undo drops both. Undo may
    // turn on here, if the refused state matched the last step until now.
    if (m_pending == Pending::SongRefused || m_history.commit(m_song, m_selected, mergeKey))
        emit historyChanged();
    m_warnings = notes;
    if (m_pending == Pending::None)
        setPending(Pending::Style);   // a save already waiting takes this edit too
    emit changed();
}

bool SongEditor::flush()
{
    switch (m_pending) {
    case Pending::None:
        return true;
    // An edit that didn't save (save()) is in m_song too. Saving only the overrides would be
    // refused against the stored slides and lose it; the next whole save takes both.
    case Pending::SongBusy:
    case Pending::SongRefused:
        return false;
    case Pending::Style:
    case Pending::StyleBusy:
        break;
    }
    SongLibrary *lib = library();
    const SongStore::Result r = lib ? lib->saveSlideOverrides(m_song) : SongStore::Result{false, QStringLiteral("The library isn't open.")};
    if (r.ok) {
        m_error.clear();
        setPending(Pending::None);
        emit changed();
        return true;
    }
    if (r.busy) {
        m_error = QStringLiteral("Not saved yet: the library is in use by another program. Trying again.");
        setPending(Pending::StyleBusy);
        emit changed();
        return false;
    }
    // Show what the library has, so the editor never shows what didn't save. Logged too: the
    // error shown goes when another song opens (#124).
    qCWarning(lcSongEditor).noquote() << QStringLiteral("the style edit to \"%1\" was not saved: %2").arg(m_song.title, r.error);
    m_error = r.error;
    setPending(Pending::None);   // with m_error set, a song picked meanwhile is dropped
    if (!lib || !lib->library()) {
        // Closed for a restore (#351): keep the song, which shows as stored when a library opens.
        emit changed();
        return false;
    }
    showStored(lib->loadSong(m_song.id), r.error);
    return false;
}

QString SongEditor::templateId() const
{
    return idText(m_song.defaultTemplate.isNull() ? builtInLyricsTemplateId() : m_song.defaultTemplate);
}

void SongEditor::setTemplateId(const QString &id)
{
    // The built-in is stored as none, so the song follows whatever the built-in is.
    QUuid uuid = QUuid::fromString(id);
    if (isBuiltInTemplate(uuid))
        uuid = QUuid();
    if (!loaded() || uuid == m_song.defaultTemplate)
        return;
    m_song.defaultTemplate = uuid;
    save();
}

QString SongEditor::addArrangement(const QString &name)
{
    if (!loaded())
        return {};
    Arrangement a{QUuid::createUuid(), name.trimmed().isEmpty() ? QStringLiteral("New arrangement") : name.trimmed(), {}, {}};
    for (const Group &g : m_song.groups)
        a.sequence << g.id;
    m_song.arrangements << a;
    m_arrangement = a.id;
    save();
    return idText(a.id);
}

void SongEditor::renameArrangement(const QString &id, const QString &name)
{
    for (Arrangement &a : m_song.arrangements) {
        if (a.id == QUuid::fromString(id) && !name.trimmed().isEmpty() && a.name != name.trimmed()) {
            a.name = name.trimmed();
            save();
            return;
        }
    }
}

void SongEditor::removeArrangement(const QString &id)
{
    const QUuid uuid = QUuid::fromString(id);
    if (!m_song.arrangement(uuid))
        return;
    m_song.arrangements.removeIf([&](const Arrangement &a) { return a.id == uuid; });
    if (m_song.defaultArrangement == uuid)
        m_song.defaultArrangement = QUuid();
    if (m_arrangement == uuid)
        m_arrangement = m_song.arrangements.isEmpty() ? QUuid() : m_song.arrangements.first().id;
    save();
}

void SongEditor::makeDefaultArrangement(const QString &id)
{
    const QUuid uuid = QUuid::fromString(id);
    if (!m_song.arrangement(uuid) || m_song.defaultArrangement == uuid)
        return;
    m_song.defaultArrangement = uuid;
    save();
}

void SongEditor::addStep(const QString &groupId)
{
    if (!m_song.group(QUuid::fromString(groupId)))
        return;
    if (Arrangement *a = shownArrangement(true)) {
        a->sequence << QUuid::fromString(groupId);
        save();
    }
}

void SongEditor::removeStep(int index)
{
    Arrangement *a = shownArrangement(true);
    if (!a || index < 0 || index >= a->sequence.size())
        return;
    a->sequence.removeAt(index);
    save();
}

void SongEditor::moveStep(int index, int delta)
{
    Arrangement *a = shownArrangement(true);
    const int to = index + delta;
    if (!a || index < 0 || index >= a->sequence.size() || to < 0 || to >= a->sequence.size())
        return;
    a->sequence.move(index, to);
    save();
}

bool SongEditor::deleteSong()
{
    SongLibrary *lib = library();
    if (!loaded() || !lib)
        return false;
    if (!lib->removeSong(songId())) {
        // Edit hides the sidebar, where the report shows. An error about an unsaved edit stays.
        if (m_error.isEmpty()) {
            m_error = lib->report();
            emit changed();
        }
        return false;
    }
    m_error.clear();              // about the save that no longer matters
    if (m_wantedSongId == songId())
        m_wantedSongId.reset();   // reopening the song just deleted would fail and leave the window empty
    setPending(Pending::None);    // nothing left to save; opens the song picked meanwhile
    m_song = Song{};
    m_arrangement = QUuid();
    m_selected.clear();
    resetHistory();
    emit changed();
    emit fieldsReset();
    emit lyricsReset();
    if (!m_wantedSongId)
        emit emptied();
    return true;
}

void SongEditor::fitArrangement()
{
    // This is null for a song that had no arrangements. An undo, a redo or another program can add some (#593).
    if (!m_song.arrangement(m_arrangement))
        m_arrangement = openingArrangement(m_song);
}

void SongEditor::resetHistory()
{
    m_history.reset(m_song);
    emit historyChanged();
}

bool SongEditor::hasRefusedEdit() const
{
    // The baseline itself can be refused: an edit recorded while the library was busy and refused
    // on the retry, or an undo whose save was refused. Undo then steps back past it.
    return m_pending == Pending::SongRefused && !sameContent(m_song, m_history.baseline());
}

void SongEditor::undo()
{
    // A whole-song edit the library refused is in m_song but not in the history: undo drops it
    // first, back to the last step, rather than taking the step before with it.
    if (hasRefusedEdit()) {
        m_history.breakMerge();
        showStep(History::Step{m_history.baseline(), m_selected});
    } else if (m_history.canUndo() && !takeOutsideChange(kNothingToUndo)) {
        showStep(m_history.undo({m_song, m_selected}));
    }
}

bool SongEditor::undoChangesAir(const OnAir &onAir) const
{
    // After a refused edit, undo goes back to the baseline. The library and the live copy never had that edit.
    const Song *after = hasRefusedEdit() ? &m_history.baseline() : m_history.nextUndo();
    return after && onAir.changingSong(m_history.baseline(), *after);
}

bool SongEditor::redoChangesAir(const OnAir &onAir) const
{
    const Song *after = m_history.nextRedo();
    return after && onAir.changingSong(m_history.baseline(), *after);
}

void SongEditor::endTypingStep()
{
    m_history.breakMerge();
}

void SongEditor::redo()
{
    if (!canRedo())
        return;
    if (m_pending == Pending::SongRefused) {   // the refused edit isn't a step to come back to
        Song last = m_history.baseline();
        keepStoreFields(last, m_song);
        m_song = std::move(last);
    }
    if (!takeOutsideChange(kNothingToUndo))
        showStep(m_history.redo({m_song, m_selected}));
}

void SongEditor::showStep(std::optional<History::Step> step)
{
    if (!step)
        return;
    keepStoreFields(step->doc, m_song);
    m_song = std::move(step->doc);
    m_selected = std::move(step->selection);
    fitArrangement();
    m_warnings.clear();
    save();   // the history's own state: nothing new to record
    emit historyChanged();
    emit fieldsReset();
    emit lyricsReset();
}

void SongEditor::refreshFromLibrary()
{
    if (loaded())
        takeOutsideChange({});
}

bool SongEditor::takeOutsideChange(const QString &changed)
{
    flush();
    // With an unsaved edit the copies differ anyway. The pending save writes the whole song, as it
    // would without undo.
    SongLibrary *lib = library();
    if (m_pending != Pending::None || !lib)
        return false;
    const std::optional<Song> stored = lib->loadSong(m_song.id);
    if (stored && sameContent(*stored, m_song))
        return false;
    qCInfo(lcSongEditor).noquote() << QStringLiteral("\"%1\" changed outside the editor; its undo history is cleared").arg(m_song.title);
    showStored(stored, stored ? changed : QStringLiteral("That song is no longer in the library."));
    return true;
}

void SongEditor::showStored(const std::optional<Song> &stored, const QString &error)
{
    const Song before = m_song;
    m_song = stored.value_or(Song{});   // gone: nothing to edit, so no later save puts it back
    m_error = error;
    fitArrangement();
    pruneSelection();
    resetHistory();
    emit changed();
    if (m_song.title != before.title || m_song.credits != before.credits)
        emit fieldsReset();
    if (lyricsText(m_song) != lyricsText(before))
        emit lyricsReset();
}
