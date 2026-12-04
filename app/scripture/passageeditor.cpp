#include "scripture/passageeditor.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/itempassage.h"
#include "template/overrides.h"
#include "template/templatejson.h"

#include <QQmlEngine>

using namespace visualis;

namespace {

QString idText(const QUuid &id) { return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces); }

// A slide's key: its group's id. A reading's group has one slide.
QString slideKey(const QUuid &group) { return idText(group); }

} // namespace

PassageEditor::PassageEditor(QObject *parent)
    : SlideSession(parent)
{
}

PassageEditor::PassageEditor(SongLibrary *songs, ServiceList *services, BibleLibrary *bibles, QObject *parent)
    : SlideSession(parent), m_songs(songs), m_services(services), m_bibles(bibles)
{
}

// The QML engine sets itself after the constructor, so its singletons are found on first use.
SongLibrary *PassageEditor::songs() const
{
    if (m_songs)
        return m_songs;
    QQmlEngine *engine = qmlEngine(this);
    return engine ? engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary") : nullptr;
}

ServiceList *PassageEditor::services() const
{
    if (m_services)
        return m_services;
    QQmlEngine *engine = qmlEngine(this);
    return engine ? engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList") : nullptr;
}

BibleLibrary *PassageEditor::bibles() const
{
    if (m_bibles)
        return m_bibles;
    QQmlEngine *engine = qmlEngine(this);
    return engine ? engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary") : nullptr;
}

void PassageEditor::connectSources()
{
    if (m_connected)
        return;
    m_songs = songs();
    m_services = services();
    m_bibles = bibles();
    if (!m_services)
        return;
    m_connected = true;
    // An edit here, another program's, a re-import: each reaches the open service.
    connect(m_services, &ServiceList::serviceChanged, this, &PassageEditor::reload);
    if (m_songs)
        connect(m_songs, &SongLibrary::templatesChanged, this, &PassageEditor::reload);
    if (m_bibles)
        connect(m_bibles, &BibleLibrary::changed, this, &PassageEditor::reload);
}

QString PassageEditor::itemId() const
{
    return idText(m_itemId);
}

void PassageEditor::setItemId(const QString &id)
{
    const QUuid wanted = QUuid::fromString(id);
    if (wanted == m_itemId && m_connected)
        return;
    emit leavingDocument();   // a reference typed but not applied goes to the reading it was typed for
    connectSources();
    m_itemId = wanted;
    m_selected.clear();
    m_regionId.clear();
    reload();
}

void PassageEditor::reload()
{
    const QString referenceBefore = m_item ? m_item->body : QString();
    const QUuid itemBefore = m_item ? m_item->id : QUuid();
    std::optional<ServiceItem> item = m_services ? m_services->openItem(m_itemId) : std::nullopt;
    m_item = item && item->kind == ServiceItem::Kind::Scripture ? item : std::nullopt;
    m_expansion = m_item ? m_services->readingExpansion(m_itemId) : ScriptureExpansion{};
    m_preview = m_item ? liveItem(*m_item, m_expansion.song, m_songs ? m_songs->templates() : templateSet({}))
                       : LiveItem{};
    m_slides = slideMaps(m_preview.slides);
    QStringList keys;
    for (int i = 0; i < m_slides.size(); ++i) {
        QVariantMap map = m_slides[i].toMap();
        const SongSlide &s = m_preview.slides[i].slide;
        keys << slideKey(s.groupId);
        map.insert("key", keys.last());
        map.insert("groupId", idText(s.groupId));
        map.insert("indexInGroup", s.indexInGroup);
        map.insert("overrides", 0);
        map.insert("enabled", true);
        map.insert("backgroundId", QString());
        map.insert("hasBackground", false);
        map.insert("notes", QString());
        map.insert("hasNotes", false);
        m_slides[i] = map;
    }
    // A re-split keeps the slides whose first verse stayed (expansion.h), so they stay selected.
    m_selected.removeIf([&](const QString &key) { return !keys.contains(key); });
    if (!m_preview.tmpl.region(m_regionId))
        m_regionId = m_preview.tmpl.regions.value(0).id;
    emit changed();
    emit selectionChanged();
    if (!m_item || m_item->id != itemBefore || m_item->body != referenceBefore)
        emit fieldsReset();
}

QString PassageEditor::title() const
{
    return m_item ? m_item->title : QString();
}

QString PassageEditor::reference() const
{
    return m_item ? m_item->body : QString();
}

QVariantList PassageEditor::translations() const
{
    QVariantList out;
    if (!m_item)
        return out;
    const QStringList own = itempassage::translations(m_item->passage);
    const QString churchDefault = m_bibles ? m_bibles->defaultTranslation() : QString();
    const QStringList chosen = own.isEmpty() ? QStringList{churchDefault} : own;
    const QString wanted = readingTranslations(m_item->passage, churchDefault, QString()).value(0);
    QStringList listed;
    const QVariantList church = m_bibles ? m_bibles->translations() : QVariantList();
    for (const QVariant &v : church) {
        const QVariantMap t = v.toMap();
        const QString abbrev = t.value("abbrev").toString();
        const bool isChosen = chosen.contains(abbrev, Qt::CaseInsensitive);
        if (!t.value("ready").toBool() && !isChosen)
            continue;   // one the church can't show is listed only while the reading picks it
        listed << abbrev;
        const bool shown = m_expansion.translation.compare(abbrev, Qt::CaseInsensitive) == 0;
        // Each translation's text, from where it comes (spec section 6): bundled now; pasted
        // text (#207) and API caches (#208) as they land.
        QString status;
        if (!t.value("ready").toBool())
            status = t.value("status").toString();
        else if (t.value("bundled").toBool())
            status = QStringLiteral("Bundled");
        else if (t.value("source").toString() == QLatin1String("Pasted"))
            status = itempassage::pastedText(m_item->passage, abbrev).isEmpty() ? QStringLiteral("Needs pasted text")
                                                                                : QStringLiteral("Pasted");
        else
            status = QStringLiteral("Needs fetching");
        if (abbrev.compare(wanted, Qt::CaseInsensitive) == 0 && !m_expansion.translation.isEmpty() && !shown)
            status = QStringLiteral("Showing the fallback, %1").arg(m_expansion.translation);
        out << QVariantMap{{"abbrev", abbrev}, {"name", t.value("name")}, {"chosen", isChosen}, {"shown", shown},
                           {"status", status}};
    }
    // Picked once but no longer in the church's list (renamed, removed): still shown, so it
    // can be taken out.
    for (const QString &abbrev : own) {
        if (!listed.contains(abbrev, Qt::CaseInsensitive))
            out << QVariantMap{{"abbrev", abbrev}, {"name", abbrev}, {"chosen", true}, {"shown", false},
                               {"status", QStringLiteral("Not in this library")}};
    }
    return out;
}

bool PassageEditor::ownTranslations() const
{
    return m_item && !itempassage::translations(m_item->passage).isEmpty();
}

QString PassageEditor::layout() const
{
    return itempassage::layoutName(m_item ? itempassage::layout(m_item->passage) : PassageLayout::Single);
}

QVariantList PassageEditor::verses() const
{
    QVariantList out;
    const QHash<QString, SlideBreak> moved = m_item ? itempassage::breaks(m_item->passage) : QHash<QString, SlideBreak>{};
    for (const ReadingVerse &v : m_expansion.verses)
        out << QVariantMap{{"id", v.id}, {"number", v.number}, {"text", v.text}, {"slide", v.slide},
                           {"startsSlide", v.startsSlide}, {"moved", moved.contains(v.id)}};
    return out;
}

bool PassageEditor::breaksMoved() const
{
    return m_item && !itempassage::breaks(m_item->passage).isEmpty();
}

bool PassageEditor::setReference(const QString &text)
{
    if (!m_item || !m_services)
        return false;
    if (text.trimmed() == m_item->body.trimmed())
        return true;
    return m_services->setReadingReference(m_services->openId(), itemId(), text);
}

bool PassageEditor::chooseTranslation(const QString &abbrev, bool chosen)
{
    if (!m_item || !m_services || abbrev.isEmpty())
        return false;
    QStringList own = itempassage::translations(m_item->passage);
    if (itempassage::layout(m_item->passage) == PassageLayout::Single) {
        if (!chosen)
            return true;   // one translation is always chosen in the single layout
        own = {abbrev};
    } else if (chosen) {
        if (own.isEmpty() && m_bibles)
            own << m_bibles->defaultTranslation();   // the default it showed stays, and this one joins it
        if (!own.contains(abbrev, Qt::CaseInsensitive))
            own << abbrev;
    } else {
        own.removeIf([&](const QString &a) { return a.compare(abbrev, Qt::CaseInsensitive) == 0; });
    }
    return m_services->setReadingTranslations(m_services->openId(), itemId(), own);
}

bool PassageEditor::setLayout(const QString &layout)
{
    if (!m_item || !m_services)
        return false;
    return m_services->setReadingLayout(m_services->openId(), itemId(), layout);
}

bool PassageEditor::setSlideStart(const QString &verseId, bool startsSlide)
{
    if (!m_item || !m_services)
        return false;
    return m_services->setReadingBreak(m_services->openId(), itemId(), verseId, startsSlide);
}

bool PassageEditor::resetBreaks()
{
    if (!m_item || !m_services)
        return false;
    return m_services->resetReadingBreaks(m_services->openId(), itemId());
}

QString PassageEditor::activeSlideKey() const
{
    if (!m_selected.isEmpty())
        return m_selected.first();
    return m_slides.isEmpty() ? QString() : m_slides.first().toMap().value("key").toString();
}

QVariantList PassageEditor::regions() const
{
    QVariantList list;
    for (const TextRegion &r : m_preview.tmpl.regions)
        list.append(QVariantMap{{"id", r.id}, {"name", r.name}});
    return list;
}

void PassageEditor::selectRegion(const QString &id)
{
    if (id == m_regionId || !m_preview.tmpl.region(id))
        return;
    m_regionId = id;
    emit selectionChanged();
}

int PassageEditor::maxTransitionMs() const
{
    return templatelimits::kMaxTransitionMs;
}

int PassageEditor::maxSlideNotesLength() const
{
    return overrides::kMaxNotesLength;
}

QVariantMap PassageEditor::dragSlideFrame(const QRectF &start, int, double, double, bool, double, double)
{
    return {{"frame", start}, {"snapX", false}, {"snapY", false}};
}

QVariantMap PassageEditor::previewDragFrame(const QRectF &start, int, double, double, bool, double, double) const
{
    return {{"frame", start}, {"snapX", false}, {"snapY", false}};
}

void PassageEditor::selectSlide(const QString &key, bool extend)
{
    bool known = false;
    for (const QVariant &s : std::as_const(m_slides))
        known = known || s.toMap().value("key").toString() == key;
    if (!known)
        return;
    if (!extend)
        m_selected = {key};
    else if (m_selected.contains(key))
        m_selected.removeAll(key);
    else
        m_selected << key;
    emit selectionChanged();
}

void PassageEditor::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    emit selectionChanged();
}
