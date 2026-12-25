#pragma once

#include "template/template.h"
#include "template/templatestore.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// The library's templates as one snapshot (#93): what liveItem() renders with, built-ins
// included. SongLibrary owns it and it follows SongLibrary's library. Saving or removing a
// template here re-reads the snapshot and emits templatesChanged, and the service and what's
// live re-render from it. #94's editor writes through it.
class TemplateLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, name, kind, builtIn, hasReference} for the editors' lists. Built-ins come first, then the rest by name.
    // Signalled only when one of those changes, not on every save of a style, so a list
    // keeps its place while a template is being edited.
    // This list leaves out scripture, stage, title and lower-third templates, which have their own lists.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    // The same list for scripture templates (#509), with the built-in Scripture and side-by-side
    // templates first.
    Q_PROPERTY(QVariantList scriptureEntries READ scriptureEntries NOTIFY entriesChanged)
    // The same for stage templates, for the stage output's picker (#140): Default first.
    Q_PROPERTY(QVariantList stageEntries READ stageEntries NOTIFY entriesChanged)
    // The same list for title templates, which text items use (#363). The built-in Title comes first.
    Q_PROPERTY(QVariantList titleEntries READ titleEntries NOTIFY entriesChanged)
    // The same list for lower-third templates (#385). The built-in Lower Third comes first.
    Q_PROPERTY(QVariantList lowerThirdEntries READ lowerThirdEntries NOTIFY entriesChanged)

public:
    explicit TemplateLibrary(SongLibrary *songs);
    // The one SongLibrary owns, so QML and C++ share it.
    static TemplateLibrary *create(QQmlEngine *qml, QJSEngine *);

    // Every readable stored template, and the built-ins. A stored template that can't be read
    // is left out (and logged), so items using it fall back to the built-in.
    const visualis::TemplateSet &templates() const { return m_templates; }
    QVariantList entries() const { return m_lists.value(visualis::TemplateKind::Lyrics); }
    QVariantList scriptureEntries() const { return m_lists.value(visualis::TemplateKind::Scripture); }
    QVariantList stageEntries() const { return m_lists.value(visualis::TemplateKind::Stage); }
    QVariantList titleEntries() const { return m_lists.value(visualis::TemplateKind::Title); }
    QVariantList lowerThirdEntries() const { return m_lists.value(visualis::TemplateKind::LowerThird); }

    // As TemplateStore's, and the snapshot is re-read. Not ok when the library isn't open,
    // the change is refused, or (`busy`) another program is writing to the library.
    visualis::TemplateStore::Result save(visualis::Template &tmpl,
                                         visualis::TemplateStore::Lock lock = visualis::TemplateStore::Lock::NowOrBusy);
    visualis::TemplateStore::Result remove(const QUuid &id);
    // Rereads the templates so the snapshot includes another program's changes. Emits
    // templatesChanged, and emits entriesChanged if the list changed.
    void reload();

    // Whether a library is open. A restore (#351) closes it for a moment.
    bool libraryOpen() const { return library() != nullptr; }

signals:
    // Another library is open (or none): sent before its templates are read.
    void libraryChanged();
    // SongLibrary::heldEditsWanted, for the template editors: an editor saves the edit it holds,
    // and adds its template's name to `held` when the busy library won't take it yet.
    void heldEditsWanted(QStringList *held);
    void unsavedEditsWanted(QHash<QUuid, QString> *unsaved);   // SongLibrary::unsavedEditsWanted, likewise
    void templatesChanged();
    void entriesChanged();

private:
    visualis::Library *library() const;

    QPointer<SongLibrary> m_songs;
    visualis::TemplateSet m_templates;
    // Each editor's list, by kind.
    QHash<visualis::TemplateKind, QVariantList> m_lists;
};
