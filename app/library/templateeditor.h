#pragma once

#include "library/edithistory.h"
#include "live/airguard.h"
#include "live/liveitem.h"
#include "template/boxgeometry.h"
#include "template/template.h"

#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QRectF>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <optional>

class CcliLicense;
class TemplateLibrary;

// Edits the library's templates for the template editor window (#94, plan 5.4): the list,
// one template's regions and safe area, and a preview of sample text through it. Edits
// apply at once and save on their own (plan 5.9: no Save button), at most every
// kSaveDelayMs so a drag or a slider doesn't write the library on every move. Saves go
// through TemplateLibrary, so what's live re-renders from them (#93). Built-in templates
// can't be edited, only duplicated.
class TemplateEditor : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    // The list is TemplateLibrary.entries.
    Q_PROPERTY(QString templateId READ templateId WRITE select NOTIFY templateChanged)
    // Its own signal, not templateChanged: a style edit mustn't rewrite a name field mid-typing.
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    Q_PROPERTY(bool builtIn READ builtIn NOTIFY templateChanged)
    // "lyrics", "scripture", "title" or "stage" (#161, #363, #509). Theme mode shows the editor for this kind.
    Q_PROPERTY(QString kind READ kind NOTIFY templateChanged)
    // The kinds whose sections are open in Theme mode's list (#554), named as in `kind`. Loading a
    // template opens its kind. This lasts as long as the editor does and is never saved.
    Q_PROPERTY(QStringList openKinds READ openKinds NOTIFY openKindsChanged)
    // One map {id, name, source, style, hidden, caption, ...} per region of the template, in the
    // order stageRegionMap gives them, hidden boxes included. `source` is the source's name, such
    // as "current_slide", or "" for a source this version doesn't know. `style` is the RegionStyle
    // that StageView draws with.
    // `removeRefusal` and `duplicateRefusal` say why the box can't be deleted or cut, or duplicated (#642). Each is ""
    // when it can be.
    // `caption` labels a stage box on the canvas (#522). It has the box's name, what the box shows
    // when the name doesn't say, and "hidden" for a hidden box.
    Q_PROPERTY(QVariantList regions READ regions NOTIFY templateChanged)
    Q_PROPERTY(QString regionId READ regionId WRITE selectRegion NOTIFY templateChanged)
    // The selected box's name (#397). It has its own signal, as `name` does, so a save can't
    // rewrite the field while the user is typing.
    Q_PROPERTY(QString regionName READ regionName NOTIFY regionNameChanged)
    // Whether removeRegion, and moveRegion by -1 or +1, would change the selected box (#397).
    Q_PROPERTY(bool regionRemovable READ regionRemovable NOTIFY templateChanged)
    Q_PROPERTY(bool canMoveUp READ canMoveUp NOTIFY templateChanged)
    Q_PROPERTY(bool canMoveDown READ canMoveDown NOTIFY templateChanged)
    // The width divided by the height of the output that the template is for. The view that owns the canvas sets it.
    // Until then it is 0.
    Q_PROPERTY(double outputAspect READ outputAspect WRITE setOutputAspect NOTIFY outputAspectChanged)
    // The width divided by the height that the template is drawn at. It comes from the template's own shape, or from
    // the output if the template has no shape. While it is 0, a turned box can't be dragged or aligned (#401).
    Q_PROPERTY(double canvasAspect READ canvasAspect NOTIFY canvasAspectChanged)
    // What the selected box shows, as in `regions` (#161).
    Q_PROPERTY(QString regionSource READ regionSource WRITE setRegionSource NOTIFY templateChanged)
    // Whether the selected stage box is kept in the template but not drawn on the stage (#522).
    // Only an editable stage template's boxes can be hidden. Setting it on any other box sets `error`.
    Q_PROPERTY(bool regionHidden READ regionHidden WRITE setRegionHidden NOTIFY templateChanged)
    // True when the stage draws the selected box on a group pill. The pill sets the box's text color,
    // and the box has no outline (#379, #519).
    Q_PROPERTY(bool regionOnPill READ regionOnPill NOTIFY templateChanged)
    // The value of showsPlainText for the selected box: whether it can show a list's markers (#600) and scroll its
    // text (#599).
    Q_PROPERTY(bool plainTextBox READ plainTextBox NOTIFY templateChanged)
    // How the selected box shows the time if it's a clock (#394), with the template JSON's keys:
    // {twelveHour: false, amPm: true, seconds: true}.
    Q_PROPERTY(QVariantMap clockFormat READ clockFormat NOTIFY templateChanged)
    // What the selected box shows if it's a fixed-text box (#395).
    Q_PROPERTY(QString fixedText READ fixedText NOTIFY templateChanged)
    // What a stage template draws behind its boxes (#395), as "#rrggbb".
    Q_PROPERTY(QString backgroundColor READ backgroundColor NOTIFY templateChanged)
    // The shape the template is drawn at (#437, #603), as TemplateShape::name. It is "" when the template fills its
    // output. A lower third always fills its output.
    Q_PROPERTY(QString shape READ shape WRITE setShape NOTIFY templateChanged)
    // The shapes the menu offers, as {shape, stageName, audienceName}, in menu order. Only the names of the first one
    // differ. It is the same list for every template, so picking another template never resets the menu. A template
    // file can have a shape that isn't in this list.
    Q_PROPERTY(QVariantList shapes READ shapes CONSTANT)
    // What a lyrics, scripture or title template's slides show when nothing else sets a background
    // (#535): an asset id, "#RRGGBB", or "" for none.
    Q_PROPERTY(QString backgroundId READ backgroundId NOTIFY templateChanged)
    // The selected region's style with the template JSON's keys (templatejson.h):
    // style.frame.x, style.shadow.opacity...
    Q_PROPERTY(QVariantMap style READ style NOTIFY templateChanged)
    // How the selected box's text gets its size (#402), as textScalingName. Text on a stage never grows.
    Q_PROPERTY(QString scaling READ scaling NOTIFY templateChanged)
    // What a stage box can show, as {source, name}, in menu order (#161).
    Q_PROPERTY(QVariantList sources READ sources CONSTANT)
    Q_PROPERTY(double safeAreaX READ safeAreaX NOTIFY templateChanged)
    Q_PROPERTY(double safeAreaY READ safeAreaY NOTIFY templateChanged)
    Q_PROPERTY(double maxSafeArea READ maxSafeArea CONSTANT)
    // Each layer's transition (#96), as in the template JSON:
    // {content: {kind: "cut", ms: 300}, background: {kind: "fade", ms: 600}}.
    Q_PROPERTY(QVariantMap transitions READ transitions NOTIFY templateChanged)
    // Which of a song's slides show the credit line (#362). The values are "none", "first",
    // "last" and "first_and_last". Only lyrics templates use it. Turning it on adds the Credit
    // region if there's none, and ends the lyrics region where the strip starts.
    Q_PROPERTY(QString creditSlides READ creditSlides WRITE setCreditSlides NOTIFY templateChanged)
    // Which outputs draw a lower-third template's slides (#387): "main", "livestream", or "both".
    // Only lower-third templates use it.
    Q_PROPERTY(QString lowerThirdRoute READ lowerThirdRoute WRITE setLowerThirdRoute NOTIFY templateChanged)
    Q_PROPERTY(int maxTransitionMs READ maxTransitionMs CONSTANT)
    // The longest a name or a fixed-text box's text can be.
    Q_PROPERTY(int maxTextLength READ maxTextLength CONSTANT)
    Q_PROPERTY(QString sampleText READ sampleText WRITE setSampleText NOTIFY sampleTextChanged)
    // The sample text through the template as edited, saved or not, as the output draws it.
    Q_PROPERTY(visualis::Content preview READ preview NOTIFY previewChanged)
    // Why the last change was refused, each property once.
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY problemsChanged)
    Q_PROPERTY(QString error READ error NOTIFY problemsChanged)
    // True when Copy Style holds a look that Paste Style can apply (#390).
    Q_PROPERTY(bool hasCopiedStyle READ hasCopiedStyle NOTIFY styleClipboardChanged)
    // Why Paste can't add the copied box to this template (#642), or "" when it can.
    Q_PROPERTY(QString pasteRefusal READ pasteRefusal NOTIFY pasteRefusalChanged)
    // Edit > Undo and Redo (#404) step through the template's edits since it was selected.
    // Selecting another template, or a change to this one outside the editor, resets the history.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)

public:
    static constexpr int kSaveDelayMs = 150;

    explicit TemplateEditor(QObject *parent = nullptr);
    ~TemplateEditor() override;

    void classBegin() override {}
    void componentComplete() override;

    QString templateId() const;
    void select(const QString &id);
    QString name() const { return m_tmpl.name; }
    bool builtIn() const;
    QString kind() const { return visualis::templateKindName(m_tmpl.kind); }
    QStringList openKinds() const { return m_openKinds; }
    QVariantList regions() const;
    QString regionId() const { return m_regionId; }
    void selectRegion(const QString &id);
    double outputAspect() const { return m_outputAspect; }
    double canvasAspect() const { return m_tmpl.shape.aspectOn(m_outputAspect); }
    void setOutputAspect(double aspect);
    QString regionName() const;
    bool regionRemovable() const;
    bool canMoveUp() const;
    bool canMoveDown() const;
    QString regionSource() const;
    QString scaling() const;
    bool regionOnPill() const;
    bool plainTextBox() const;
    bool regionHidden() const;
    void setRegionHidden(bool hidden);
    QVariantMap clockFormat() const;
    QString fixedText() const;
    QString backgroundColor() const { return m_tmpl.backgroundColor; }
    QString shape() const { return m_tmpl.shape.name(); }
    void setShape(const QString &shape);
    static QVariantList shapes();
    QString backgroundId() const { return m_tmpl.background.toString(); }
    QVariantMap style() const;
    static QVariantList sources();
    double safeAreaX() const { return m_tmpl.safeAreaX; }
    double safeAreaY() const { return m_tmpl.safeAreaY; }
    static double maxSafeArea();
    QVariantMap transitions() const;
    static int maxTransitionMs();
    static int maxTextLength();
    QString creditSlides() const { return visualis::creditSlidesName(m_tmpl.creditSlides); }
    void setCreditSlides(const QString &slides);
    QString lowerThirdRoute() const { return visualis::lowerThirdRouteName(m_tmpl.lowerThirdRoute); }
    void setLowerThirdRoute(const QString &route);
    QString sampleText() const { return m_sampleText; }
    void setSampleText(const QString &text);
    visualis::Content preview() const;
    QStringList warnings() const { return m_warnings; }
    QString error() const { return m_error; }
    bool hasCopiedStyle() const { return m_copiedStyle.has_value(); }
    QString pasteRefusal() const;

    // Creates a template that copies the built-in one of `kind`, then saves and selects it.
    // `kind` is "lyrics", "scripture", "title" or "stage". A new "scripture" template copies the
    // single-translation Scripture template, and a new "stage" template copies the Default stage layout.
    // Returns the new id, or "" if the save failed or `kind` is none of those.
    Q_INVOKABLE QString create(const QString &name, const QString &kind = QStringLiteral("lyrics"));
    // A copy of the selected template, edits and all, saved and selected.
    Q_INVOKABLE QString duplicate();
    Q_INVOKABLE void rename(const QString &name);
    // Selects the built-in afterwards. Songs using it show with the built-in (#93).
    Q_INVOKABLE bool remove();

    // Opens or closes `kind`'s section in the list. A name that isn't a kind changes nothing.
    Q_INVOKABLE void setKindOpen(const QString &kind, bool open);

    // Sets properties of the selected region, keyed as in `style`; nested objects key by key.
    // If any value isn't valid (alone, or with the rest of the style), none applies and
    // `warnings` says why.
    Q_INVOKABLE void setStyle(const QVariantMap &properties);
    // Copy Style and Paste Style (#390) copy the selected region's look but not its frame, so the
    // box that receives the paste stays where it is. The copy survives a switch to another
    // template, and a built-in template's look can be copied.
    Q_INVOKABLE void copyStyle();
    Q_INVOKABLE void pasteStyle();
    // The text size control (#390) sets maxSize. It also sets minSize to the same value when
    // `fixed` is true or when minSize would otherwise be larger than maxSize.
    Q_INVOKABLE void setTextSize(double maxSize, bool fixed);
    // Sets how the text gets its size (withTextScaling), in its own undo step. `scaling` is a name that
    // textScalingFromName accepts. Any other name changes nothing.
    Q_INVOKABLE void setTextScaling(const QString &scaling);
    // The Box align buttons (#390) put the box against the template's safe area, or center it.
    // `edge` is a name that frameAlignFromName accepts. Any other name changes nothing.
    Q_INVOKABLE void alignFrame(const QString &edge);
    Q_INVOKABLE void setSafeArea(double x, double y);
    // Changes `layer`'s transition ("content" or "background"; anything else is a programming
    // error, logged) by `change`, keyed as in `transitions`: {kind} or {ms} alone changes only
    // that. It refuses a kind transitionKindFromName doesn't recognize, or a length out of range, with
    // `warnings` saying why.
    Q_INVOKABLE void setTransition(const QString &layer, const QVariantMap &change);
    // Adds a box showing `source`, placed mid-screen and selected. `source` is a name, as in
    // `regions`. A stage box is styled like Default's box for its source (#161). Other kinds take
    // only "fixed_text", a box in the main region's look that shows the same text on every slide
    // (#397). An unknown source, or one box too many, is refused with `warnings` saying why.
    // Returns the new box's id, or "" if the editor refuses to add it.
    Q_INVOKABLE QString addRegion(const QString &source);
    // Removes the selected box and selects the one after it, or the one before if it was last.
    // A stage template's last box stays, with a warning, because a template that draws nothing
    // shows Default instead. Other kinds keep "main", the region songs draw their text in, with a
    // warning. Removing the credit region turns the credit off. Slide overrides for a removed box
    // stay stored, so a box added back with the same id gets them again. Returns false if the box stays.
    Q_INVOKABLE bool removeRegion();
    // Duplicate (#642) adds a copy of the selected box just above it, moved a little so that both can be seen, and
    // selects the copy. Like an added box, it gets an id and a name that no other box has. Returns its id, or "" with a
    // warning if the editor refuses, which `duplicateRefusal` in `regions` also explains.
    Q_INVOKABLE QString duplicateRegion();
    // Cut, Copy and Paste (#642) keep one box here, not on the Mac's clipboard, until another box is copied or another
    // library opens. A built-in template's box can be copied. Cut is a copy and removeRegion, and returns false if the
    // box stays. Paste adds the box on top, in its old place or beside the box that's exactly there, and selects it.
    // It works in any template that can show the box (`pasteRefusal`), and returns as duplicateRegion does.
    Q_INVOKABLE void copyRegion();
    Q_INVOKABLE bool cutRegion();
    Q_INVOKABLE QString pasteRegion();
    // Names the selected box (#397). The id stays the same, so slide overrides still apply to the
    // box. A blank name keeps the old one. A name too long to save is refused with a warning.
    Q_INVOKABLE void renameRegion(const QString &name);
    // Moves the selected box `by` places in the list. The list order is the drawing order, and
    // later boxes draw on top (#397). A move past either end is refused with a warning.
    Q_INVOKABLE void moveRegion(int by);
    // Bring to Front and Send to Back (#642) move the selected box to the end or the start of the list.
    Q_INVOKABLE void bringRegionToFront();
    Q_INVOKABLE void sendRegionToBack();
    // Sets what the selected box shows, by source name. Only stage templates allow this (#161).
    // Other kinds refuse it and set `error`. An unknown name is refused with a warning.
    Q_INVOKABLE void setRegionSource(const QString &source);
    // Changes the selected box's clock format by `change`, keyed as in `clockFormat`. A change of
    // {seconds: false} alone changes only seconds. It refuses an invalid value and puts the reason
    // in `warnings`.
    Q_INVOKABLE void setClockFormat(const QVariantMap &change);
    // Sets the selected box's fixed text. With a warning, refuses text too long to save or a box
    // that isn't a fixed-text box.
    Q_INVOKABLE void setFixedText(const QString &text);
    // Sets a stage template's background. Refuses anything but "#rrggbb", with a warning.
    Q_INVOKABLE void setBackgroundColor(const QString &color);
    // Sets `backgroundId` from BackgroundPicker's choice. It refuses anything that isn't a
    // background, and it refuses a stage template or a built-in.
    Q_INVOKABLE void setBackgroundId(const QString &id);
    // The region's frame after dragging `edges` (Qt.LeftEdge | ..., all four to move it) by
    // (dx, dy) from `start`, the frame when the drag began. `snap`, the thresholds and
    // `keepAspect` work as they do in canvasDraggedFrame.
    Q_INVOKABLE void dragFrame(const QRectF &start, int edges, double dx, double dy,
                               bool snap = true, double snapThresholdX = -1, double snapThresholdY = -1,
                               bool keepAspect = false);
    // What dragFrame would set, as {frame, snapX, snapY}, changing nothing: the canvas shows
    // this while a drag is under way and calls dragFrame once on release. Empty on a built-in.
    Q_INVOKABLE QVariantMap previewDragFrame(const QRectF &start, int edges, double dx, double dy,
                                             bool snap = true, double snapThresholdX = -1,
                                             double snapThresholdY = -1, bool keepAspect = false) const;
    // Sets the region's frame from the Box tab's Width or Height field (#400), as resizedFrame does.
    Q_INVOKABLE void resizeFrame(Qt::Orientation orientation, double size, bool keepAspect);

    // Saves an edit that's waiting to. False if it couldn't be saved; the edit then stays
    // here, and a busy library is tried again.
    Q_INVOKABLE bool flush();

    bool canUndo() const { return m_history.canUndo(); }
    bool canRedo() const { return m_history.canRedo(); }
    // Restores the template to its state before the last edit, or after the last undone edit,
    // selects the box that edit changed, and saves the template the same way any edit saves. If
    // the library's copy changed outside the editor, the editor shows that copy and resets its
    // history instead. The editor does the same when the library refuses a save.
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // UndoDialog calls these on every editor (#594). A template's steps don't change which slides play.
    Q_INVOKABLE void prepareUndo() {}
    Q_INVOKABLE bool undoChangesAir(const OnAir &) const { return false; }
    Q_INVOKABLE bool redoChangesAir(const OnAir &) const { return false; }

signals:
    void outputAspectChanged();
    void canvasAspectChanged();
    void templateChanged();
    void openKindsChanged();
    void nameChanged();            // another template, or the name saved or refused
    void regionNameChanged();      // another box, or its name saved or refused
    void sampleTextChanged();
    void previewChanged();
    void problemsChanged();
    void styleClipboardChanged();
    void pasteRefusalChanged();
    void historyChanged();

private:
    void follow();                 // the library's templates changed
    void load(const visualis::Template &tmpl);
    QString builtInRefusal() const;   // "" for a template that can be changed
    QString removeRefusal(const QString &regionId) const;
    // Why a copy of `region`, from a template of kind `from`, can't be added to this template, or "".
    QString addRefusal(const visualis::TextRegion &region, visualis::TemplateKind from) const;
    // Adds `region` at place `at` with an id and a name that no other box has, selects it, and returns its id.
    QString insertCopy(visualis::TextRegion region, qsizetype at);
    bool requireEditable();        // false, with `error` set, for a built-in
    qsizetype selectedIndex() const;   // the selected box's place in the list, or -1
    // requireEditable, and false for a template that isn't a stage template, with `why` as the error.
    bool requireStage(const QString &why = QStringLiteral(
                          "Only a stage template's boxes show a source."));
    // requireEditable, and false for a template of `kind`, with `why` as the error.
    bool requireNot(visualis::TemplateKind kind, const QString &why);
    // The editor saves the change after a short delay. It records the change for undo with
    // `regionBefore` as the selected box, or else the box selected now. Edits with the same
    // non-empty `mergeKey` in quick succession make one step, as EditHistory describes.
    void edited(const QString &mergeKey = {}, const std::optional<QString> &regionBefore = {});
    // The merge key for a style edit combines the box with the property keys in `style`.
    QString styleMergeKey(const QStringList &properties) const;

    // A box as Copy took it. The credit box is no use without the setting that shows it.
    struct CopiedBox {
        visualis::TextRegion region;
        visualis::TemplateKind kind;   // of the template it's from
        visualis::CreditSlides creditSlides;
    };
    std::optional<CopiedBox> selectedBox() const;
    void setCopiedBox(std::optional<CopiedBox> box);

    using History = visualis::EditHistory<visualis::Template, QString>;
    void resetHistory();   // another template, or another copy of this one
    // Saves a pending edit, then rereads the library. Then follow() shows any change made outside
    // the editor, including one by another program, and resets the history.
    void readLibraryAgain();
    void showStep(std::optional<History::Step> step);
    // Saves m_tmpl now. A busy library keeps the edit and tries again; any other failure
    // goes back to what's stored.
    bool commit();
    bool saveNew(visualis::Template &tmpl);
    void discardPending();
    void setProblems(const QStringList &warnings, const QString &error);

    QPointer<TemplateLibrary> m_library;
    QPointer<CcliLicense> m_license;   // the preview's credit line shows its number
    visualis::Template m_tmpl;
    QStringList m_openKinds;
    QString m_regionId;
    QString m_shownRegionId;       // the box and its name as regionNameChanged last signalled them
    QString m_shownRegionName;
    QString m_sampleText;
    std::optional<visualis::RegionStyle> m_copiedStyle;
    std::optional<CopiedBox> m_copiedBox;
    QStringList m_warnings;
    QString m_error;
    bool m_pending = false;        // an edit waits to be saved
    double m_outputAspect = 0.0;
    QTimer m_save;                 // when it will be; backs off while the library is busy
    History m_history;
};
