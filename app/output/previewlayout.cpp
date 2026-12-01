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
    // Unlike the stage output, which must show something, the preview falls back to the audience.
    TemplateChoice choice;
    if (!m_chosen.isEmpty() && m_songs)
        choice = chooseStageTemplate(m_songs->templateLibrary()->templates(), m_chosen);
    const bool drawn = !m_chosen.isEmpty() && m_songs && choice.problem.isEmpty();
    m_shown = drawn ? m_chosen : QString();
    m_regions = drawn ? stageRegionMaps(choice.tmpl) : QVariantList();
    emit changed();
}
