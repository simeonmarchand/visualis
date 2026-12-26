#include "scripture/passageeditor.h"

#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "scripture/reference.h"
#include "scripture/translationstore.h"
#include "template/overrides.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

QString idText(const QUuid &id) { return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces); }

} // namespace

PassageEditor::PassageEditor(QObject *parent)
    : ReadOnlySlideSession(parent)
{
}

PassageEditor::PassageEditor(SongLibrary *songs, ServiceList *services, BibleLibrary *bibles, QObject *parent)
    : ReadOnlySlideSession(parent), m_songs(songs), m_services(services), m_bibles(bibles)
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

void PassageEditor::setActive(bool active)
{
    if (active == m_active)
        return;
    m_active = active;
    emit activeChanged();
    if (m_active && m_stale)
        reload();
}

void PassageEditor::reload()
{
    if (!m_active) {
        m_stale = true;
        return;
    }
    m_stale = false;
    const std::optional<ServiceItem> before = m_reading ? std::optional(m_reading->item()) : std::nullopt;
    const QString titleBefore = title();
    m_reading = m_services ? m_services->reading(m_itemId) : std::nullopt;
    const QList<LiveSlide> shown = m_reading ? m_reading->live.slides : QList<LiveSlide>{};
    m_slides = slideMaps(shown, /*songGroups=*/false);
    QStringList keys;
    for (int i = 0; i < m_slides.size(); ++i) {
        // A reading's group has one slide: the group's id names it.
        const SongSlide &s = shown[i].slide;
        QVariantMap map = m_slides[i].toMap();
        keys << idText(s.groupId);
        map.insert("key", keys.last());
        map.insert("groupId", idText(s.groupId));
        map.insert("indexInGroup", s.indexInGroup);
        map.insert("overrides", 0);
        map.insert("enabled", true);
        map.insert("backgroundId", QString());
        map.insert("hasBackground", false);
        map.insert("notes", QString());
        map.insert("hasNotes", false);
        map.insert("label", QVariantMap());
        m_slides[i] = map;
    }
    // A re-split keeps the slides whose first verse stayed (expansion.h), so they stay selected.
    m_selected.removeIf([&](const QString &key) { return !keys.contains(key); });
    const Template tmpl = m_reading ? m_reading->live.drawnTemplate() : Template{};
    if (!tmpl.region(m_regionId))
        m_regionId = tmpl.regions.value(0).id;
    emit changed();
    emit selectionChanged();
    if (!m_reading || !before || before->id != m_reading->item().id
        || readingReference(*before) != readingReference(m_reading->item()))
        emit fieldsReset();
    // Not with fieldsReset: a reading with a body can be retitled while its reference stays (#256).
    if (title() != titleBefore)
        emit titleChanged();
}

QString PassageEditor::title() const
{
    return m_reading ? m_reading->item().title : QString();
}

QString PassageEditor::reference() const
{
    return m_reading ? readingReference(m_reading->item()) : QString();
}

QStringList PassageEditor::warnings() const
{
    return m_reading ? m_reading->expansion.warnings : QStringList();
}

QVariantList PassageEditor::translations() const
{
    QVariantList out;
    if (!m_reading)
        return out;
    const QJsonObject &passage = m_reading->item().passage;
    const QStringList shownIn = m_reading->expansion.translations;
    QStringList own = itempassage::translations(passage);
    // The single layout shows its first only, so only that one is ticked: ticking another
    // replaces it (itempassage::chooseTranslation).
    if (itempassage::layout(passage) == PassageLayout::Single && own.size() > 1)
        own.resize(1);
    const QStringList chosen = own.isEmpty()
        ? QStringList{m_bibles ? m_bibles->defaultTranslation() : QString::fromLatin1(TranslationStore::kDefaultTranslation)}
        : own;
    QStringList listed;
    const QVariantList church = m_bibles ? m_bibles->translations() : QVariantList();
    for (const QVariant &v : church) {
        const QVariantMap t = v.toMap();
        const QString abbrev = t.value("abbrev").toString();
        const bool isChosen = chosen.contains(abbrev, Qt::CaseInsensitive);
        if (!t.value("ready").toBool() && !isChosen)
            continue;   // one the church can't show is listed only while the reading picks it
        listed << abbrev;
        const bool shown = shownIn.contains(abbrev, Qt::CaseInsensitive);
        // What shows for it, when it's picked: shownIn is in the same order as `chosen`.
        const auto picked = std::find_if(chosen.cbegin(), chosen.cend(), [&](const QString &c) {
            return c.compare(abbrev, Qt::CaseInsensitive) == 0;
        });
        const QString showingFor = picked != chosen.cend() ? shownIn.value(picked - chosen.cbegin()) : QString();
        // Where each translation's text comes from (spec section 6): bundled, pasted (#207), and
        // API caches (#208) as they land.
        const bool pastable = t.value("source").toString() == QLatin1String("Pasted");
        const bool pasted = pastable && !itempassage::pastedText(passage, abbrev).isEmpty();
        // Pasted for other verses than the reading names now (#210): kept, never shown.
        const bool pastedForOther = pasted && !itempassage::pastedFits(passage, abbrev, readingReference(m_reading->item()));
        QString status;
        if (!t.value("ready").toBool())
            status = t.value("status").toString();
        else if (t.value("bundled").toBool())
            status = tr("Bundled");
        else if (t.value("installed").toBool())
            status = tr("Installed");
        else if (pastable)
            status = pasted ? tr("Pasted") : tr("Needs pasted text");
        else
            status = tr("Needs fetching");
        if (!shown && !showingFor.isEmpty())
            status = tr("Showing the fallback, %1").arg(showingFor);
        // Why the fallback shows: the reference names other verses than the paste (#210).
        if (pastedForOther) {
            status = tr("Pasted for %1, not %2")
                         .arg(shownReference(itempassage::pastedFor(passage, abbrev)),
                              shownReference(readingReference(m_reading->item())));
            if (!shown && !showingFor.isEmpty())
                status += tr("; showing %1").arg(showingFor);
        }
        out << QVariantMap{{"abbrev", abbrev}, {"name", t.value("name")}, {"chosen", isChosen}, {"shown", shown},
                           {"pastable", pastable}, {"pasted", pasted}, {"pastedForOther", pastedForOther},
                           {"status", status}};
    }
    // Picked once but no longer in the church's list (renamed, removed): still shown, so it
    // can be taken out.
    for (const QString &abbrev : own) {
        if (!listed.contains(abbrev, Qt::CaseInsensitive))
            out << QVariantMap{{"abbrev", abbrev}, {"name", abbrev}, {"chosen", true}, {"shown", false},
                               {"pastable", false}, {"pasted", false}, {"pastedForOther", false},
                               {"status", tr("Not in this library")}};
    }
    return out;
}

bool PassageEditor::ownTranslations() const
{
    return m_reading && !itempassage::translations(m_reading->item().passage).isEmpty();
}

QString PassageEditor::layout() const
{
    return itempassage::layoutName(m_reading ? itempassage::layout(m_reading->item().passage) : PassageLayout::Single);
}

QVariantList PassageEditor::verses() const
{
    QVariantList out;
    if (!m_reading)
        return out;
    const QHash<QString, SlideBreak> moved = itempassage::breaks(m_reading->item().passage);
    for (const ReadingVerse &v : m_reading->expansion.verses)
        out << QVariantMap{{"id", v.id}, {"number", v.number}, {"text", v.text}, {"slide", v.slide},
                           {"startsSlide", v.startsSlide}, {"continued", v.continued},
                           {"moved", !v.continued && moved.contains(v.id)}};
    return out;
}

bool PassageEditor::breaksMoved() const
{
    return m_reading && !itempassage::breaks(m_reading->item().passage).isEmpty();
}

bool PassageEditor::setReference(const QString &text)
{
    if (!m_reading)
        return false;
    if (text.trimmed() == readingReference(m_reading->item()))
        return true;
    return m_services->setReadingReference(m_services->openId(), itemId(), text);
}

bool PassageEditor::chooseTranslation(const QString &abbrev, bool chosen)
{
    return m_reading && m_services->chooseReadingTranslation(m_services->openId(), itemId(), abbrev, chosen);
}

bool PassageEditor::setLayout(const QString &layout)
{
    return m_reading && m_services->setReadingLayout(m_services->openId(), itemId(), layout);
}

bool PassageEditor::setSlideStart(const QString &verseId, bool startsSlide)
{
    return m_reading && m_services->setReadingBreak(m_services->openId(), itemId(), verseId, startsSlide);
}

bool PassageEditor::resetBreaks()
{
    return m_reading && m_services->resetReadingBreaks(m_services->openId(), itemId());
}

bool PassageEditor::setPastedText(const QString &abbrev, const QString &text)
{
    return m_reading && m_services->setReadingPastedText(m_services->openId(), itemId(), abbrev, text);
}

QString PassageEditor::pastedText(const QString &abbrev) const
{
    // Text for other verses isn't offered to edit: saved again, it would show as these (#210).
    if (!m_reading || !itempassage::pastedFits(m_reading->item().passage, abbrev, readingReference(m_reading->item())))
        return {};
    return itempassage::pastedText(m_reading->item().passage, abbrev);
}

QString PassageEditor::pastedFor(const QString &abbrev) const
{
    return pastedText(abbrev).isEmpty() ? QString() : itempassage::pastedFor(m_reading->item().passage, abbrev);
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
    if (m_reading) {
        const Template drawn = m_reading->live.drawnTemplate();
        for (const TextRegion &r : drawn.regions)
            list.append(QVariantMap{{"id", r.id}, {"name", r.name}, {"takesSlideText", overrides::takesSlideText(r)}});
    }
    return list;
}

double PassageEditor::safeAreaX() const
{
    return m_reading ? m_reading->live.tmpl.safeAreaX : Template{}.safeAreaX;
}

double PassageEditor::safeAreaY() const
{
    return m_reading ? m_reading->live.tmpl.safeAreaY : Template{}.safeAreaY;
}

void PassageEditor::selectRegion(const QString &id)
{
    if (id == m_regionId || !m_reading || !m_reading->live.drawnTemplate().region(id))
        return;
    m_regionId = id;
    emit selectionChanged();
}

void PassageEditor::selectSlide(const QString &key, bool extend)
{
    const bool known = std::any_of(m_slides.cbegin(), m_slides.cend(),
                                   [&](const QVariant &s) { return s.toMap().value("key").toString() == key; });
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
