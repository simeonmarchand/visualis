#pragma once

#include "template/template.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class TemplateLibrary;

// One region as {id, name, source, style, clockFormat, text, wraps, onPill, dimsWhenCleared, hidden}.
// `wraps` and `onPill` come from the source's look in regionSourceLook.
QVariantMap stageRegionMap(const visualis::TextRegion &region);
// What the stage draws: `tmpl`'s regions in drawing order, as stageRegionMap gives them, without the
// hidden ones (#522). The template editor lists hidden boxes too, so its canvas leaves them out
// of its own preview (ThemeView.qml); a change to which boxes the stage draws changes both.
QVariantList stageRegionMaps(const visualis::Template &tmpl);

// The stage template the stage output draws (#140), chosen in Settings → Displays and saved
// with the output settings. A missing or unreadable template, or one that isn't a stage template,
// draws the built-in Default instead and `problem` says why, so a bad choice never blanks
// the stage. Follows the library: a template edited or removed there redraws here.
class StageLayout : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The template chosen, as saved; "" draws the built-in Default.
    Q_PROPERTY(QString templateId READ templateId NOTIFY changed)
    // The template drawn: the chosen one or, failing that, Default.
    Q_PROPERTY(QString drawnId READ drawnId NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    // Its regions in order, as {id, name, source, style}: what StageView draws.
    Q_PROPERTY(QVariantList regions READ regions NOTIFY changed)
    // What it draws behind them (#395), as "#rrggbb".
    Q_PROPERTY(QString backgroundColor READ backgroundColor NOTIFY changed)
    // Why the chosen template isn't the one drawn, for the operator; "" when it is.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    explicit StageLayout(TemplateLibrary *templates, QObject *parent = nullptr);
    static StageLayout *create(QQmlEngine *qml, QJSEngine *);

    // Saves the choice and draws it. "" goes back to Default.
    Q_INVOKABLE void choose(const QString &templateId);

    QString templateId() const { return m_chosen; }
    QString drawnId() const { return m_drawn.id.toString(QUuid::WithoutBraces); }
    QString name() const { return m_drawn.name; }
    QVariantList regions() const { return m_regions; }
    QString backgroundColor() const { return m_drawn.backgroundColor; }
    QString problem() const { return m_problem; }

signals:
    void changed();

private:
    // Draws what's chosen now; true if anything drawn (or `problem`) changed, and signalled.
    bool refresh();

    QPointer<TemplateLibrary> m_templates;
    QString m_chosen;
    visualis::Template m_drawn;
    QVariantList m_regions;
    QString m_problem;
};
