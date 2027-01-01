#pragma once

#include <QObject>
#include <QRectF>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <cmath>

// What the slide editor (SlideEditorShell, #181) edits: a document of slides drawn through a
// template's text regions, with per-slide style overrides. SongEditor is one, and PassageEditor
// (a reading, #206) another. Nothing here is about songs: credits, arrangements and
// CCLI stay on SongEditor and its SongDocumentPanel. It holds only what the shell's QML calls.
class SlideSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("SlideSession is an interface: use SongEditor or PassageEditor")
    // Names the open document; it changes when another one opens.
    Q_PROPERTY(QString documentId READ documentId NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    // titleChanged when it may have changed: SongEditor with every fieldsReset, PassageEditor
    // only when it did (a reading can be retitled while its reference stays, #256).
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    // Whether the slides themselves can be edited: added, retyped, restyled. A reading's can't
    // (PassageEditor): they're made from the Bible again each time.
    Q_PROPERTY(bool slidesEditable READ slidesEditable CONSTANT)
    // {key, groupId, indexInGroup, text, groupLabel, groupColor, content, overrides, enabled,
    // backgroundId, hasBackground, notes, hasNotes} per slide, in play order. `key` names the slide.
    Q_PROPERTY(QVariantList previewSlides READ previewSlides NOTIFY changed)
    // The slides selected, by key; selectionChanged also follows every `changed`.
    Q_PROPERTY(QStringList selectedKeys READ selectedKeys NOTIFY selectionChanged)
    // The slide on the stage: the first selected, else the first in play order ("" for none).
    Q_PROPERTY(QString activeSlideKey READ activeSlideKey NOTIFY selectionChanged)
    // {id, name, takesSlideText} for each region of the template that the first selected slide
    // renders with (#544), else of the document's template. takesSlideText is true when a slide can
    // set its own text for the region (#504).
    Q_PROPERTY(QVariantList regions READ regions NOTIFY inspectedTemplateChanged)
    Q_PROPERTY(double safeAreaX READ safeAreaX NOTIFY inspectedTemplateChanged)
    Q_PROPERTY(double safeAreaY READ safeAreaY NOTIFY inspectedTemplateChanged)
    // The output's width divided by its height. The view that owns the canvas sets it. Until then it is 0, and a
    // turned box can't be dragged or aligned (#401) unless its slide's template has its own shape (#603).
    Q_PROPERTY(double outputAspect READ outputAspect WRITE setOutputAspect NOTIFY outputAspectChanged)
    Q_PROPERTY(bool hasCopiedStyle READ hasCopiedStyle NOTIFY styleClipboardChanged)
    Q_PROPERTY(QString regionId READ regionId WRITE selectRegion NOTIFY selectionChanged)
    // The first selected slide's style in that region, as it shows, with the template JSON's keys.
    Q_PROPERTY(QVariantMap slideStyle READ slideStyle NOTIFY selectionChanged)
    // How that style's text gets its size (#402), as textScalingName.
    Q_PROPERTY(QString slideScaling READ slideScaling NOTIFY selectionChanged)
    // The paths any selected slide overrides, and those whose value differs between them.
    Q_PROPERTY(QStringList overriddenProperties READ overriddenProperties NOTIFY selectionChanged)
    Q_PROPERTY(QStringList mixedProperties READ mixedProperties NOTIFY selectionChanged)
    // Whether resetSlides would change any selected slide, in any region (#544).
    Q_PROPERTY(bool slidesResettable READ slidesResettable NOTIFY selectionChanged)
    // The first selected slide's text transition {kind, ms}; overridden by any, mixed between them.
    Q_PROPERTY(QVariantMap slideTransition READ slideTransition NOTIFY selectionChanged)
    Q_PROPERTY(bool slideTransitionOverridden READ slideTransitionOverridden NOTIFY selectionChanged)
    Q_PROPERTY(bool slideTransitionMixed READ slideTransitionMixed NOTIFY selectionChanged)
    Q_PROPERTY(int maxTransitionMs READ maxTransitionMs CONSTANT)
    // Per-slide metadata (#180).
    Q_PROPERTY(bool slideEnabled READ slideEnabled NOTIFY selectionChanged)
    Q_PROPERTY(bool slideEnabledMixed READ slideEnabledMixed NOTIFY selectionChanged)
    Q_PROPERTY(QString slideBackgroundId READ slideBackgroundId NOTIFY selectionChanged)
    Q_PROPERTY(bool slideBackgroundMixed READ slideBackgroundMixed NOTIFY selectionChanged)
    // The first selected slide's own template (#531), or "" when the slide uses the song's or the
    // item's template. Only song slides can have one.
    Q_PROPERTY(QString slideTemplateId READ slideTemplateId NOTIFY selectionChanged)
    Q_PROPERTY(QString slideNotes READ slideNotes NOTIFY selectionChanged)
    Q_PROPERTY(bool slideNotesMixed READ slideNotesMixed NOTIFY selectionChanged)
    // The selected slides' SlideSettings (#567), for the slide menus and the label (#405). It is {} if the
    // slides have none, as in a reading.
    Q_PROPERTY(QVariantMap slideSettings READ slideSettings NOTIFY selectionChanged)
    Q_PROPERTY(int maxSlideNotesLength READ maxSlideNotesLength CONSTANT)
    // Whether the selected region takes a slide's own text, and whether any selected slide has
    // its own text for it (#504).
    Q_PROPERTY(bool regionTakesSlideText READ regionTakesSlideText NOTIFY selectionChanged)
    Q_PROPERTY(bool slideRegionTextOverridden READ slideRegionTextOverridden NOTIFY selectionChanged)

public:
    using QObject::QObject;

    double outputAspect() const { return m_outputAspect; }
    void setOutputAspect(double aspect)
    {
        if (!std::isfinite(aspect) || aspect <= 0 || aspect == m_outputAspect)
            return;
        m_outputAspect = aspect;
        emit outputAspectChanged();
    }

    virtual bool slidesEditable() const { return true; }
    virtual QString documentId() const = 0;
    virtual bool loaded() const = 0;
    virtual QString title() const = 0;
    virtual QVariantList previewSlides() const = 0;
    virtual QStringList selectedKeys() const = 0;
    virtual QString activeSlideKey() const = 0;
    virtual QVariantList regions() const = 0;
    virtual double safeAreaX() const = 0;
    virtual double safeAreaY() const = 0;
    virtual bool hasCopiedStyle() const = 0;
    virtual QString regionId() const = 0;
    virtual void selectRegion(const QString &id) = 0;
    virtual QVariantMap slideStyle() const = 0;
    virtual QString slideScaling() const = 0;
    virtual QStringList overriddenProperties() const = 0;
    virtual QStringList mixedProperties() const = 0;
    virtual bool slidesResettable() const = 0;
    virtual QVariantMap slideTransition() const = 0;
    virtual bool slideTransitionOverridden() const = 0;
    virtual bool slideTransitionMixed() const = 0;
    virtual int maxTransitionMs() const = 0;
    virtual bool slideEnabled() const = 0;
    virtual bool slideEnabledMixed() const = 0;
    virtual QString slideBackgroundId() const = 0;
    virtual bool slideBackgroundMixed() const = 0;
    virtual QString slideTemplateId() const { return {}; }
    virtual QString slideNotes() const = 0;
    virtual bool slideNotesMixed() const = 0;
    virtual QVariantMap slideSettings() const { return {}; }
    virtual int maxSlideNotesLength() const = 0;
    virtual bool regionTakesSlideText() const = 0;
    virtual bool slideRegionTextOverridden() const = 0;

    // Slide CRUD. Keys are the previewSlides keys; "" or false when refused.
    Q_INVOKABLE virtual QString addSlide(const QString &groupId = {}, int afterIndex = -1) = 0;
    Q_INVOKABLE virtual QString addGroup(const QString &label, const QString &color = {}) = 0;
    Q_INVOKABLE virtual QString duplicateSlide(const QString &key) = 0;
    Q_INVOKABLE virtual bool removeSlide(const QString &key) = 0;
    // The slide clipboard (#530).
    Q_INVOKABLE virtual bool copySlide(const QString &key) = 0;
    Q_INVOKABLE virtual bool cutSlide(const QString &key) = 0;
    Q_INVOKABLE virtual QString pasteSlide(const QString &afterKey) = 0;
    Q_INVOKABLE virtual bool setSlideText(const QString &key, const QString &text) = 0;
    Q_INVOKABLE virtual QString splitSlideText(const QString &key, const QString &text, int cursorPosition) = 0;
    // Sets one slide's own text for a fixed-text region (#504), in place of the template's text.
    Q_INVOKABLE virtual bool setSlideRegionText(const QString &key, const QString &regionId, const QString &text) = 0;
    // Puts every selected slide back on the template's text for the selected region.
    Q_INVOKABLE virtual void resetSlideRegionText() = 0;

    // The active region's frame on every selected slide (#178, #179). Returns {frame, snapX, snapY}.
    // Below 0, X snaps at the default distance and Y snaps at X's distance. `keepAspect` works
    // as it does in canvasDraggedFrame (#400). A turned box needs `outputAspect` unless its slide's template
    // has its own shape (#603), and its rotation comes from the slide's own style (#401).
    Q_INVOKABLE virtual QVariantMap dragSlideFrame(const QRectF &start, int edges, double dx, double dy,
                                                   bool snap = true, double snapThresholdX = -1.0,
                                                   double snapThresholdY = -1.0, bool keepAspect = false) = 0;
    // What dragSlideFrame would return, changing nothing and signalling nothing, so a drag
    // previews on the canvas and saves once on release.
    Q_INVOKABLE virtual QVariantMap previewDragFrame(const QRectF &start, int edges, double dx, double dy,
                                                     bool snap = true, double snapThresholdX = -1.0,
                                                     double snapThresholdY = -1.0, bool keepAspect = false) const = 0;
    // Sets the active region's width or height on every selected slide from the Box tab's Width
    // or Height field (#400). resizedFrame resizes each slide's frame from that slide's own frame.
    Q_INVOKABLE virtual void resizeSelectedFrame(Qt::Orientation orientation, double size, bool keepAspect) = 0;
    Q_INVOKABLE virtual QVariantMap nudgeSlideFrame(double dx, double dy, bool snap = false) = 0;
    Q_INVOKABLE virtual void alignSelectedFrame(const QString &edge) = 0;
    // Resets the box's frame, rotation and flips to the template's.
    Q_INVOKABLE virtual void resetSlideFrame() = 0;

    // Style of the selected region on every selected slide.
    Q_INVOKABLE virtual bool copySlideStyle(const QString &key = {}) = 0;
    Q_INVOKABLE virtual bool pasteSlideStyle() = 0;
    Q_INVOKABLE virtual void setSlideTextSize(double maxSize, bool fixed) = 0;
    Q_INVOKABLE virtual void setSlideScaling(const QString &scaling) = 0;
    Q_INVOKABLE virtual void resetSlideScaling() = 0;
    Q_INVOKABLE virtual void setSlideProperty(const QString &path, const QVariant &value) = 0;
    Q_INVOKABLE virtual void resetSlideProperty(const QString &path) = 0;
    Q_INVOKABLE virtual void resetSlides() = 0;
    // For the canvas's menus (#571). These apply to the selected slides. If none is selected, they apply to the active
    // slide, because the menus select that one before they act.
    // Returns {box, text}, which say whether resetSlideFrame and resetSlideRegionText would change anything once
    // `regionId` is the selected region.
    Q_INVOKABLE virtual QVariantMap boxResets(const QString &regionId) const = 0;
    Q_INVOKABLE virtual bool shownSlidesResettable() const = 0;   // whether resetSlides would change anything
    Q_INVOKABLE virtual void setSlideTransition(const QVariantMap &change) = 0;
    Q_INVOKABLE virtual void resetSlideTransition() = 0;
    Q_INVOKABLE virtual void setSlideEnabled(bool enabled) = 0;
    // An asset id, a color "#RRGGBB" (#399), or "" for none. Anything else changes nothing.
    Q_INVOKABLE virtual void setSlideBackground(const QString &backgroundId) = 0;
    Q_INVOKABLE virtual void setSlideNotes(const QString &notes) = 0;
    // Makes a SlideChange to the selected slides, as one undo step. A refused change is logged and changes
    // nothing.
    Q_INVOKABLE virtual void changeSlides(const QVariantMap &) {}

    // Selects the slide alone, or with `extend` adds it to the selection or takes it out.
    Q_INVOKABLE virtual void selectSlide(const QString &key, bool extend) = 0;
    Q_INVOKABLE virtual void clearSelection() = 0;
    // Saves an edit that's waiting to; false if it couldn't be.
    Q_INVOKABLE virtual bool flush() = 0;

signals:
    void changed();
    void fieldsReset();
    void titleChanged();
    void selectionChanged();
    // Emitted when regions and safeArea* change. Either their template is a different one, or it
    // was edited. In SongEditor, it follows the first selected slide (#544).
    void inspectedTemplateChanged();
    void styleClipboardChanged();
    void leavingDocument();   // about to open another document: apply what hasn't been yet
    void outputAspectChanged();

private:
    double m_outputAspect = 0.0;
};

// A SlideSession whose slides are shown but not edited (slidesEditable is false), such as a
// reading's, which come from the Bible: every slide edit is refused, and there is no slide
// style, transition, background, notes or label to show. It has no slide edits to save.
class ReadOnlySlideSession : public SlideSession
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ReadOnlySlideSession is an interface: use PassageEditor")

public:
    // Its template changes only with the document.
    explicit ReadOnlySlideSession(QObject *parent = nullptr) : SlideSession(parent)
    {
        connect(this, &SlideSession::changed, this, &SlideSession::inspectedTemplateChanged);
    }

    bool slidesEditable() const override { return false; }
    bool hasCopiedStyle() const override { return false; }
    QVariantMap slideStyle() const override { return {}; }
    QString slideScaling() const override { return {}; }
    QStringList overriddenProperties() const override { return {}; }
    QStringList mixedProperties() const override { return {}; }
    bool slidesResettable() const override { return false; }
    QVariantMap slideTransition() const override { return {}; }
    bool slideTransitionOverridden() const override { return false; }
    bool slideTransitionMixed() const override { return false; }
    int maxTransitionMs() const override { return 0; }
    bool slideEnabled() const override { return true; }
    bool slideEnabledMixed() const override { return false; }
    QString slideBackgroundId() const override { return {}; }
    bool slideBackgroundMixed() const override { return false; }
    QString slideNotes() const override { return {}; }
    bool slideNotesMixed() const override { return false; }
    int maxSlideNotesLength() const override { return 0; }
    bool regionTakesSlideText() const override { return false; }
    bool slideRegionTextOverridden() const override { return false; }

    QString addSlide(const QString &, int) override { return {}; }
    QString addGroup(const QString &, const QString &) override { return {}; }
    QString duplicateSlide(const QString &) override { return {}; }
    bool removeSlide(const QString &) override { return false; }
    bool copySlide(const QString &) override { return false; }
    bool cutSlide(const QString &) override { return false; }
    QString pasteSlide(const QString &) override { return {}; }
    bool setSlideText(const QString &, const QString &) override { return false; }
    QString splitSlideText(const QString &, const QString &, int) override { return {}; }
    bool setSlideRegionText(const QString &, const QString &, const QString &) override { return false; }
    void resetSlideRegionText() override {}
    QVariantMap dragSlideFrame(const QRectF &, int, double, double, bool, double, double, bool) override { return {}; }
    QVariantMap previewDragFrame(const QRectF &, int, double, double, bool, double, double, bool) const override { return {}; }
    void resizeSelectedFrame(Qt::Orientation, double, bool) override {}
    QVariantMap nudgeSlideFrame(double, double, bool) override { return {}; }
    void alignSelectedFrame(const QString &) override {}
    void resetSlideFrame() override {}
    bool copySlideStyle(const QString &) override { return false; }
    bool pasteSlideStyle() override { return false; }
    void setSlideTextSize(double, bool) override {}
    void setSlideScaling(const QString &) override {}
    void resetSlideScaling() override {}
    void setSlideProperty(const QString &, const QVariant &) override {}
    void resetSlideProperty(const QString &) override {}
    void resetSlides() override {}
    QVariantMap boxResets(const QString &) const override { return {}; }
    bool shownSlidesResettable() const override { return false; }
    void setSlideTransition(const QVariantMap &) override {}
    void resetSlideTransition() override {}
    void setSlideEnabled(bool) override {}
    void setSlideBackground(const QString &) override {}
    void setSlideNotes(const QString &) override {}
    bool flush() override { return true; }
};
