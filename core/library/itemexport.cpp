#include "library/itemexport.h"
#include "library/library.h"
#include "library/libraryfiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "scripture/itempassage.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/template.h"
#include "template/templatestore.h"

#include <optional>

namespace visualis {

namespace {

// Follows the references from one item to templates, media assets and other items.
// A template is named in the overrides of a service item or slide, in Song::defaultTemplate, and in a
// reading's itempassage::referenceTemplate. Only this class lists those places.
// If you add a new place that refers to a media asset, also add it to LibraryImportWriter's remapping
// (libraryimport.cpp) and MediaStore::usedBy. usedBy leaves out a slide's own background (#607).
class ItemWalk
{
public:
    // `media` has every asset in the library.
    ItemWalk(Library &library, const QSet<QUuid> &media, ItemNeeds &needs)
        : m_library(library), m_media(media), m_needs(needs)
    {
    }

    // Each returns the item's title, or nothing when the library doesn't have the item or can't read it.
    std::optional<QString> addService(const QUuid &id);
    std::optional<QString> addSong(const QUuid &id);
    std::optional<QString> addPresentation(const QUuid &id);
    std::optional<QString> addTemplate(const QUuid &id);

private:
    void needTemplate(const QUuid &id, const QString &whose, const QString &what = QStringLiteral("its template"));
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
        m_needs.problems << QStringLiteral("%1: %2 is no longer in the library, or can't be read").arg(whose, what);
    }

    Library &m_library;
    const QSet<QUuid> &m_media;
    ItemNeeds &m_needs;
};

std::optional<QString> ItemWalk::addService(const QUuid &id)
{
    const std::optional<Service> service = ServiceStore(m_library).load(id);
    if (!service)
        return std::nullopt;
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
        needTemplate(itempassage::referenceTemplate(item.passage), whoseItem, QStringLiteral("its reference template"));
    }
    return serviceFileTitle(service->date, service->title);
}

std::optional<QString> ItemWalk::addSong(const QUuid &id)
{
    const std::optional<Song> song = SongStore(m_library).load(id);
    if (!song)
        return std::nullopt;
    if (m_needs.songs.contains(id))
        return song->title;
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
    return song->title;
}

std::optional<QString> ItemWalk::addPresentation(const QUuid &id)
{
    const std::optional<Presentation> presentation = PresentationStore(m_library).load(id);
    if (!presentation)
        return std::nullopt;
    if (m_needs.presentations.contains(id))
        return presentation->title;
    m_needs.presentations.insert(id);
    return presentation->title;
}

std::optional<QString> ItemWalk::addTemplate(const QUuid &id)
{
    const std::optional<Template> tmpl = TemplateStore(m_library).load(id);
    if (!tmpl)
        return std::nullopt;
    if (m_needs.templates.contains(id))
        return tmpl->name;
    m_needs.templates.insert(id);
    needBackground(tmpl->background, QStringLiteral("Template \"%1\"").arg(tmpl->name));
    return tmpl->name;
}

void ItemWalk::needTemplate(const QUuid &id, const QString &whose, const QString &what)
{
    if (!id.isNull() && !isBuiltInTemplate(id) && !addTemplate(id))
        gone(whose, what);
}

void ItemWalk::needMedia(const QUuid &id, const QString &whose, const QString &what)
{
    if (id.isNull())
        return;
    if (m_media.contains(id))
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
    const std::optional<QSet<QUuid>> media = MediaStore(library).ids();
    if (!media) {
        needs.error = QStringLiteral("couldn't read the library's list of media");
        return needs;
    }
    ItemWalk walk(library, *media, needs);
    std::optional<QString> title;
    switch (item.kind) {
    case ExportItem::Kind::Service: title = walk.addService(item.id); break;
    case ExportItem::Kind::Song: title = walk.addSong(item.id); break;
    case ExportItem::Kind::Presentation: title = walk.addPresentation(item.id); break;
    case ExportItem::Kind::Template:
        // A built-in template loads too, but every library has it, so there is nothing to export.
        if (!isBuiltInTemplate(item.id))
            title = walk.addTemplate(item.id);
        break;
    }
    const QString kind = kindName(item.kind);
    if (title)
        needs.folderName = QStringLiteral("Visualis %1 %2").arg(kind.first(1).toUpper() + kind.sliced(1), fileNameStem(*title));
    else
        needs.error = QStringLiteral("the %1 \"%2\" is no longer in the library, or can't be read")
                          .arg(kind, item.title);
    return needs;
}

QString serviceFileTitle(const QDate &date, const QString &title)
{
    return date.isValid() ? date.toString(Qt::ISODate) + u' ' + title : title;
}

} // namespace visualis
