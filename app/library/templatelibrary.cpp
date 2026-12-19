#include "library/templatelibrary.h"

#include "library/songlibrary.h"

#include <QJSEngine>
#include <QLoggingCategory>
#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

Q_LOGGING_CATEGORY(lcTemplates, "visualis.templates")

TemplateLibrary::TemplateLibrary(SongLibrary *songs)
    : QObject(songs)
    , m_songs(songs)
    , m_templates(templateSet({}))
{
    connect(songs, &SongLibrary::libraryChanged, this, [this] {
        emit libraryChanged();
        reload();
    });
    reload();
}

TemplateLibrary *TemplateLibrary::create(QQmlEngine *qml, QJSEngine *)
{
    TemplateLibrary *templates = qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary")->templateLibrary();
    QJSEngine::setObjectOwnership(templates, QJSEngine::CppOwnership);   // SongLibrary's child
    return templates;
}

Library *TemplateLibrary::library() const
{
    return m_songs ? m_songs->library() : nullptr;
}

TemplateStore::Result TemplateLibrary::save(Template &tmpl, TemplateStore::Lock lock)
{
    Library *lib = library();
    if (!lib)
        return {false, QStringLiteral("The library isn't open.")};
    const TemplateStore::Result r = TemplateStore(*lib).save(tmpl, lock);
    if (r.ok)
        reload();
    return r;
}

TemplateStore::Result TemplateLibrary::remove(const QUuid &id)
{
    Library *lib = library();
    if (!lib)
        return {false, QStringLiteral("The library isn't open.")};
    const TemplateStore::Result r = TemplateStore(*lib).remove(id);
    if (r.ok)
        reload();
    return r;
}

void TemplateLibrary::reload()
{
    QList<Template> stored;
    if (Library *lib = library()) {
        const TemplateStore store(*lib);
        for (const TemplateSummary &summary : store.list()) {
            if (summary.builtIn)
                continue;
            QStringList warnings;
            const std::optional<Template> t = store.load(summary.id, &warnings);
            for (const QString &w : std::as_const(warnings))
                qCWarning(lcTemplates).noquote() << QStringLiteral("template \"%1\":").arg(summary.name) << w;
            if (t)
                stored << *t;
        }
    }
    m_templates = templateSet(stored);

    std::sort(stored.begin(), stored.end(), [](const Template &a, const Template &b) {
        const int byName = a.name.compare(b.name, Qt::CaseInsensitive);
        return byName != 0 ? byName < 0 : a.id < b.id;
    });
    QVariantList entries, scriptureEntries, stageEntries, titleEntries;
    for (const Template &t : builtInTemplates() + stored) {
        QVariantList &list = t.kind == TemplateKind::Stage       ? stageEntries
                             : t.kind == TemplateKind::Title     ? titleEntries
                             : t.kind == TemplateKind::Scripture ? scriptureEntries
                                                                 : entries;
        list.append(QVariantMap{{"id", t.id.toString(QUuid::WithoutBraces)}, {"name", t.name},
                                {"kind", templateKindName(t.kind)}, {"builtIn", isBuiltInTemplate(t.id)},
                                {"hasReference", t.region(kReferenceRegionId) != nullptr}});
    }
    const bool listChanged = entries != m_entries || scriptureEntries != m_scriptureEntries
                             || stageEntries != m_stageEntries || titleEntries != m_titleEntries;
    m_entries = entries;
    m_scriptureEntries = scriptureEntries;
    m_stageEntries = stageEntries;
    m_titleEntries = titleEntries;
    emit templatesChanged();
    if (listChanged)
        emit entriesChanged();
}
