#pragma once

#include "template/template.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// What the right rail's live preview shows (#162): the audience output, or a stage template as
// the stage output would draw it. Only a choice of view: it owns no live state and never changes
// what an output shows (plan 5.2). Saved in the library; a choice that can't be drawn (deleted,
// unknown, not a stage template) shows the audience instead.
class PreviewLayout : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, name} for the picker: Audience (id "") first, then TemplateLibrary.stageEntries.
    Q_PROPERTY(QVariantList options READ options NOTIFY optionsChanged)
    // What's shown: "" for the audience, else the stage template drawn.
    Q_PROPERTY(QString shownId READ shownId NOTIFY changed)
    // The shown stage template's regions as {id, source, style}, as StageLayout.regions; empty for the audience.
    Q_PROPERTY(QVariantList regions READ regions NOTIFY changed)

public:
    explicit PreviewLayout(SongLibrary *songs, QObject *parent = nullptr);
    static PreviewLayout *create(QQmlEngine *qml, QJSEngine *);

    // Shows `id` ("" for the audience) and saves it without waiting on the library's lock.
    Q_INVOKABLE void choose(const QString &id);

    QVariantList options() const { return m_options; }
    QString shownId() const { return m_drawn.id.isNull() ? QString() : m_drawn.id.toString(QUuid::WithoutBraces); }
    QVariantList regions() const { return m_regions; }

signals:
    void changed();
    void optionsChanged();

private:
    void listOptions();
    void readChoice();
    void refresh();

    QPointer<SongLibrary> m_songs;
    QString m_chosen;
    QVariantList m_options;
    visualis::Template m_drawn;
    QVariantList m_regions;
};
