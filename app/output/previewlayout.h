#pragma once

#include "library/savedtext.h"
#include "template/template.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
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
    // The shown stage template's background, as StageLayout.backgroundColor (#395).
    Q_PROPERTY(QString backgroundColor READ backgroundColor NOTIFY changed)
    // The shape of the stage template being shown, as StageLayout.layoutAspect (#437).
    Q_PROPERTY(double layoutAspect READ layoutAspect NOTIFY changed)
    // Says why the saved choice couldn't be read (#611). It is "" when the choice was read. Until the choice can
    // be read or the operator makes another, the preview shows the audience.
    Q_PROPERTY(QString readProblem READ readProblem NOTIFY readProblemChanged)

public:
    explicit PreviewLayout(SongLibrary *songs, QObject *parent = nullptr);
    static PreviewLayout *create(QQmlEngine *qml, QJSEngine *);
    ~PreviewLayout() override;

    // Reads the choice from the open library and shows it. If another program has locked the library, it retries
    // until it can read the choice.
    void reload();
    // Shows `id` ("" for the audience) and saves it without waiting on the library's lock: a
    // busy library is tried again until it saves, another library opens, or the app quits.
    Q_INVOKABLE void choose(const QString &id);
    // At quit: saves a pick still waiting, waiting out another program's lock, or logs why not.
    void finish();

    QVariantList options() const { return m_options; }
    QString shownId() const { return m_drawn.id.isNull() ? QString() : m_drawn.id.toString(QUuid::WithoutBraces); }
    QVariantList regions() const { return m_regions; }
    QString backgroundColor() const { return m_drawn.backgroundColor; }
    double layoutAspect() const { return m_drawn.stageShape.aspect(); }
    QString readProblem() const { return m_chosen.problem(); }

signals:
    void changed();
    void readProblemChanged();
    void optionsChanged();

private:
    void listOptions();
    void readChoice();              // of a library just opened, without drawing it
    void refresh();
    void save();                    // the pending choice, now; a busy library is tried again
    void dropPending(const QString &why);

    QPointer<SongLibrary> m_songs;
    SavedText m_chosen;
    QVariantList m_options;
    visualis::Template m_drawn;
    QVariantList m_regions;
    bool m_pending = false;         // m_chosen waits to be saved in the open library
    QTimer m_retry;                 // when it will be; backs off while the library is busy
    int m_retryMs = 0;
};
