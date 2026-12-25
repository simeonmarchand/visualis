#include "library/itemexport.h"
#include "library/library.h"
#include "library/libraryfiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/template.h"
#include "template/templatestore.h"

#include <optional>

namespace visualis {

namespace {

// Follows the references from one item. Every place where an item refers to a template or a media
// asset is in three lists. Update all three when you add one: this class, LibraryImportWriter's
// remapping (libraryimport.cpp) and MediaStore::usedBy.
class ItemWalk
{
public:
    ItemWalk(Library &library, ItemNeeds &needs)
        : m_library(library), m_needs(needs), m_media(MediaStore(library).ids())
    {
    }

    // Each returns false when the library doesn't have the item or can't read it.
    bool addService(const QUuid &id);
    bool addSong(const QUuid &id);
    bool addPresentation(const QUuid &id);
    bool addTemplate(const QUuid &id);
    bool mediaListRead() const { return m_media.has_value(); }

private:
    // The first item added is the one being exported, and it names the folder.
    void nameFolder(const QString &kind, const QString &title)
    {
        if (m_needs.folderName.isEmpty())
            m_needs.folderName = QStringLiteral("Visualis %1 %2").arg(kind, fileNameStem(title));
    }
    void needTemplate(const QUuid &id, const QString &whose);
    void needMedia(const QUuid &id, const QString &whose, const QString &what);
    void needBackground(const BackgroundRef &background, const QString &whose)
    {
        needMedia(background.mediaAsset(), whose, QStringLiteral("its background"));
    }
    void needOverrides(const QJsonObject &overrides, const QString &whose)
    {
        needTemplate(overrideTemplateId(overrides), whose);
        needBackground(overrideBackground(overrides), whose);
    }
    void gone(const QString &whose, const QString &what)
    {
        m_needs.problems << QStringLiteral("%1: %2 is no longer in the library").arg(whose, what);
    }

    Library &m_library;
    ItemNeeds &m_needs;
    const std::optional<QSet<QUuid>> m_media;   // every asset in the library
};

bool ItemWalk::addService(const QUuid &id)
{
    const std::optional<Service> service = ServiceStore(m_library).load(id);
    if (!service)
        return false;
    // Most services share a title, so the name has the date too.
    nameFolder(QStringLiteral("Service"), service->date.toString(Qt::ISODate) + u' ' + service->title);
    m_needs.services.insert(id);
    const QString whose = QStringLiteral("Service \"%1\"").arg(service->title);
    needBackground(service->defaultBackground, whose);
    for (const ServiceItem &item : service->items) {
        const QString whoseItem = QStringLiteral("%1, \"%2\"").arg(whose, item.title);
        const QString shown = QStringLiteral("what it shows");
        // load() turned an item whose song or presentation is gone into a placeholder.
        if (lostFromLibrary(item)
            || (item.kind == ServiceItem::Kind::Song && !addSong(item.ref))
            || (item.kind == ServiceItem::Kind::Presentation && !addPresentation(item.ref)))
            gone(whoseItem, shown);
        else if (item.kind == ServiceItem::Kind::Media)
            needMedia(item.ref, whoseItem, shown);
        needOverrides(item.overrides, whoseItem);
    }
    return true;
}

bool ItemWalk::addSong(const QUuid &id)
{
    if (m_needs.songs.contains(id))
        return true;
    const std::optional<Song> song = SongStore(m_library).load(id);
    if (!song)
        return false;
    nameFolder(QStringLiteral("Song"), song->title);
    m_needs.songs.insert(id);
    const QString whose = QStringLiteral("Song \"%1\"").arg(song->title);
    needTemplate(song->defaultTemplate, whose);
    needBackground(song->defaultBackground, whose);
    needMedia(song->artwork, whose, QStringLiteral("its artwork"));
    for (const Group &group : song->groups) {
        const QString whoseGroup = group.label.isEmpty() ? whose : QStringLiteral("%1, %2").arg(whose, group.label);
        needBackground(group.defaultBackground, whoseGroup);
        for (qsizetype i = 0; i < group.slideOverrides.size(); ++i)
            needOverrides(group.slideOverrides[i], QStringLiteral("%1, slide %2").arg(whoseGroup).arg(i + 1));
    }
    return true;
}

bool ItemWalk::addPresentation(const QUuid &id)
{
    if (m_needs.presentations.contains(id))
        return true;
    const std::optional<Presentation> presentation = PresentationStore(m_library).load(id);
    if (!presentation)
        return false;
    nameFolder(QStringLiteral("Presentation"), presentation->title);
    m_needs.presentations.insert(id);
    return true;
}

bool ItemWalk::addTemplate(const QUuid &id)
{
    if (m_needs.templates.contains(id))
        return true;
    const std::optional<Template> tmpl = TemplateStore(m_library).load(id);
    if (!tmpl)
        return false;
    nameFolder(QStringLiteral("Template"), tmpl->name);
    m_needs.templates.insert(id);
    needBackground(tmpl->background, QStringLiteral("Template \"%1\"").arg(tmpl->name));
    return true;
}

void ItemWalk::needTemplate(const QUuid &id, const QString &whose)
{
    if (!id.isNull() && !isBuiltInTemplate(id) && !addTemplate(id))
        gone(whose, QStringLiteral("its template"));
}

void ItemWalk::needMedia(const QUuid &id, const QString &whose, const QString &what)
{
    if (id.isNull())
        return;
    if (m_media && m_media->contains(id))
        m_needs.media.insert(id);
    else
        gone(whose, what);
}

} // namespace

QString kindName(ExportItem::Kind kind)
{
    switch (kind) {
    case ExportItem::Kind::Service: return QStringLiteral("service");
    case ExportItem::Kind::Song: return QStringLiteral("song");
    case ExportItem::Kind::Presentation: return QStringLiteral("presentation");
    case ExportItem::Kind::Template: return QStringLiteral("template");
    }
    Q_UNREACHABLE_RETURN(QString());
}

ItemNeeds itemNeeds(Library &library, const ExportItem &item)
{
    ItemNeeds needs;
    ItemWalk walk(library, needs);
    if (!walk.mediaListRead()) {
        needs.error = QStringLiteral("couldn't read the library's list of media");
        return needs;
    }
    bool found = false;
    switch (item.kind) {
    case ExportItem::Kind::Service: found = walk.addService(item.id); break;
    case ExportItem::Kind::Song: found = walk.addSong(item.id); break;
    case ExportItem::Kind::Presentation: found = walk.addPresentation(item.id); break;
    // A built-in template loads too, but every library has it, so there is nothing to export.
    case ExportItem::Kind::Template: found = !isBuiltInTemplate(item.id) && walk.addTemplate(item.id); break;
    }
    if (!found)
        needs.error = QStringLiteral("the %1 \"%2\" is no longer in the library, or can't be read")
                          .arg(kindName(item.kind), item.title);
    return needs;
}

} // namespace visualis
