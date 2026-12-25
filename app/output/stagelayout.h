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

// One region as a map {id, name, source, style, clockFormat, text, wraps, onPill, dimsWhenCleared,
// hidden}. `wraps` and `onPill` come from regionSourceLook for the region's source.
QVariantMap stageRegionMap(const visualis::TextRegion &region);
// The regions of `tmpl` that the stage draws, in the drawing order stageRegionMap gives them.
// Hidden regions are left out (#522). The template editor lists hidden boxes too, so ThemeView.qml
// leaves them out of the canvas preview itself. A change to which boxes the stage draws must
// change both places.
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
    // The width divided by the height that the layout is drawn at (#437). 0 means it fills the screen it's on.
    Q_PROPERTY(double layoutAspect READ layoutAspect NOTIFY changed)
    // Whether the layout draws stage messages (#373). It needs a Message box that isn't hidden.
    Q_PROPERTY(bool showsMessages READ showsMessages NOTIFY changed)
    // Why the chosen template isn't the one drawn, for the operator; "" when it is.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    explicit StageLayout(TemplateLibrary *templates, QObject *parent = nullptr);
    static StageLayout *create(QQmlEngine *qml, QJSEngine *);

    // Returns the aspect a layout has on a screen of `screenAspect`. A layout with no aspect of its own gets
    // the screen's (#437). A binding passes both in, so the result updates when either changes.
    Q_INVOKABLE static double aspectOn(double layoutAspect, double screenAspect)
    {
        return layoutAspect > 0 ? layoutAspect : screenAspect;
    }

    // Saves the choice and draws it. "" goes back to Default.
    Q_INVOKABLE void choose(const QString &templateId);

    // Chooses a layout for a command (#428). Returns false and changes nothing when that layout is already drawn, or
    // when the library has no such stage template. choose() would draw Default for a missing template.
    bool switchTo(const QUuid &layout);

    QString templateId() const { return m_chosen; }
    QString drawnId() const { return m_drawn.id.toString(QUuid::WithoutBraces); }
    QString name() const { return m_drawn.name; }
    QVariantList regions() const { return m_regions; }
    QString backgroundColor() const { return m_drawn.backgroundColor; }
    double layoutAspect() const { return m_drawn.stageShape.aspect(); }
    // The sources of the boxes that aren't hidden, in drawing order.
    QList<visualis::RegionSource> sources() const;
    // Whether a box that isn't hidden shows `source`.
    bool shows(visualis::RegionSource source) const;
    bool showsMessages() const { return shows(visualis::RegionSource::Message); }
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
