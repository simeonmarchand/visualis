#pragma once

#include "template/template.h"
#include "template/templatestore.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <optional>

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
    // {id, name, kind, builtIn} for the editors' lists: built-ins first, then by name.
    // Signalled only when one of those changes, not on every save of a style, so a list
    // keeps its place while a template is being edited.
    // This list leaves out stage and title templates, which have their own lists.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    // The same for stage templates, for the stage output's picker (#140): Default first.
    Q_PROPERTY(QVariantList stageEntries READ stageEntries NOTIFY entriesChanged)
    // The same list for title templates, which text items use (#363). The built-in Title comes first.
    Q_PROPERTY(QVariantList titleEntries READ titleEntries NOTIFY entriesChanged)

public:
    explicit TemplateLibrary(SongLibrary *songs);
    // The one SongLibrary owns, so QML and C++ share it.
    static TemplateLibrary *create(QQmlEngine *qml, QJSEngine *);

    // Every readable stored template, and the built-ins. A stored template that can't be read
    // is left out (and logged), so items using it fall back to the built-in.
    const visualis::TemplateSet &templates() const { return m_templates; }
    QVariantList entries() const { return m_entries; }
    QVariantList stageEntries() const { return m_stageEntries; }
    QVariantList titleEntries() const { return m_titleEntries; }

    // As TemplateStore's, and the snapshot is re-read. Not ok when the library isn't open,
    // the change is refused, or (`busy`) another program is writing to the library.
    visualis::TemplateStore::Result save(visualis::Template &tmpl,
                                         visualis::TemplateStore::Lock lock = visualis::TemplateStore::Lock::NowOrBusy);
    visualis::TemplateStore::Result remove(const QUuid &id);
    // The template as the library has it now, read again rather than from the snapshot, which
    // misses another program's change. Nullopt when the library isn't open or has no such template.
    std::optional<visualis::Template> loadStored(const QUuid &id) const;

signals:
    // Another library is open (or none): sent before its templates are read.
    void libraryChanged();
    void templatesChanged();
    void entriesChanged();

private:
    void reload();
    visualis::Library *library() const;

    QPointer<SongLibrary> m_songs;
    visualis::TemplateSet m_templates;
    QVariantList m_entries;
    QVariantList m_stageEntries;
    QVariantList m_titleEntries;
};
