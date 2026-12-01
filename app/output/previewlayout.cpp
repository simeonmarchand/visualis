#include "previewlayout.h"

#include "library/library.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "outputcontroller.h"
#include "stagelayout.h"

#include <QQmlEngine>

using namespace visualis;

namespace {

// A library setting beside the operator's last open service.
const QString kSettingKey = QStringLiteral("operator.preview");

} // namespace

PreviewLayout::PreviewLayout(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    TemplateLibrary *templates = songs->templateLibrary();
    // Another library's templates follow at once, with templatesChanged.
    connect(templates, &TemplateLibrary::libraryChanged, this, &PreviewLayout::readChoice);
    connect(templates, &TemplateLibrary::templatesChanged, this, &PreviewLayout::refresh);
    connect(templates, &TemplateLibrary::entriesChanged, this, &PreviewLayout::listOptions);
    readChoice();
    refresh();
    listOptions();
}

PreviewLayout *PreviewLayout::create(QQmlEngine *qml, QJSEngine *)
{
    return new PreviewLayout(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void PreviewLayout::choose(const QString &id)
{
    if (id == m_chosen)
        return;
    m_chosen = id;
    refresh();
    // Shown either way: if the library is busy or gone, the choice lasts until quit and setSetting logs why.
    if (Library *library = m_songs ? m_songs->library() : nullptr)
        library->setSetting(kSettingKey, id);
    else
        qCWarning(lcOutput) << "No library is open, so the preview's choice won't be kept.";
}

void PreviewLayout::listOptions()
{
    m_options = QVariantList{QVariantMap{{"id", QString()}, {"name", tr("Audience")}}}
                + m_songs->templateLibrary()->stageEntries();
    emit optionsChanged();
}

void PreviewLayout::readChoice()
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    m_chosen = library ? library->setting(kSettingKey) : QString();
}

void PreviewLayout::refresh()
{
    const QUuid id = QUuid::fromString(m_chosen);
    Template drawn;   // a null id: the audience
    if (!id.isNull() && m_songs) {
        // Short of the pick, the stage output would draw Default; the preview shows the audience.
        const TemplateChoice choice = chooseStageTemplate(m_songs->templateLibrary()->templates(), m_chosen);
        if (choice.tmpl.id == id)
            drawn = choice.tmpl;
    }
    if (drawn == m_drawn)
        return;
    m_drawn = drawn;
    m_regions = m_drawn.id.isNull() ? QVariantList() : stageRegionMaps(m_drawn);
    emit changed();
}
