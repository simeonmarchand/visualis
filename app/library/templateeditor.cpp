#include "library/templateeditor.h"

#include "library/cclilicense.h"
#include "library/templatelibrary.h"
#include "output/stagelayout.h"
#include "template/overrides.h"
#include "template/templatejson.h"

#include <QJsonObject>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

using namespace visualis;

Q_LOGGING_CATEGORY(lcTemplateEditor, "visualis.templates.editor")

namespace {

constexpr int kMaxRetryMs = 2000;   // how far retries back off while the library is busy

// A box's caption on the stage canvas (#522): its name, what it shows when the name doesn't say,
// and whether it's hidden. For a source this version doesn't know, the caption uses the source
// picker's label.
QString regionCaption(const TextRegion &r)
{
    const QString shows = r.source == RegionSource::Unknown ? QStringLiteral("Unknown (from a later version)")
                                                           : regionSourceLabel(r.source);
    QString caption = r.name;
    if (r.name != shows)
        caption += QStringLiteral(" · ") + shows;
    if (r.hidden)
        caption += QStringLiteral(" · hidden");
    return caption;
}

// The sample slide's group. Fixed, so every preview renders the same slide.
const QUuid kSampleGroup{QStringLiteral("{b0f9c2a4-6a52-4d1e-9a39-3f0c4a1d7e21}")};

QString idText(const QUuid &id)
{
    return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces);
}

QString notASource(const QString &source)
{
    return QStringLiteral("\"%1\" isn't something a box can show.").arg(source.left(40));
}

// Why `tmpl` has no room for another box, or "".
QString limitRefusal(const Template &tmpl)
{
    return tmpl.regions.size() < templatelimits::kRegions
        ? QString() : QStringLiteral("A template can have at most %1 boxes.").arg(templatelimits::kRegions);
}

QString onlyOnStage(RegionSource source)
{
    return QStringLiteral("Only a stage box can show \"%1\".").arg(regionSourceLabel(source));
}

// `text`, or if `taken` says another box has it, the same text with the next free number after `separator`. A number
// already at its end counts on, so "text2" gives "text3".
QString numberedUntilFree(const QString &text, const QString &separator, const std::function<bool(const QString &)> &taken)
{
    if (!taken(text))
        return text;
    static const QRegularExpression numbered(QStringLiteral("^(.*\\D)(\\d{1,4})$"),
                                             QRegularExpression::DotMatchesEverythingOption);
    QString base = text;
    int n = 1;
    if (const QRegularExpressionMatch match = numbered.match(text);
        match.hasMatch() && match.captured(1).endsWith(separator)) {
        base = match.captured(1).chopped(separator.size());
        n = match.captured(2).toInt();
    }
    QString next;
    do {
        const QString suffix = separator + QString::number(++n);
        next = base.left(templatelimits::kTextLength - suffix.size()) + suffix;
    } while (taken(next));
    return next;
}

} // namespace

TemplateEditor::TemplateEditor(QObject *parent)
    : QObject(parent)
    , m_history([](const Template &a, const Template &b) { return sameContent(a, b); })
    , m_sampleText(QStringLiteral("Amazing grace, how sweet the sound\nThat saved a wretch like me"))
{
    m_save.setSingleShot(true);
    m_save.setInterval(kSaveDelayMs);
    connect(&m_save, &QTimer::timeout, this, &TemplateEditor::flush);
    connect(this, &TemplateEditor::templateChanged, this, &TemplateEditor::previewChanged);
    connect(this, &TemplateEditor::templateChanged, this, &TemplateEditor::canvasAspectChanged);
    connect(this, &TemplateEditor::templateChanged, this, &TemplateEditor::pasteRefusalChanged);
    connect(this, &TemplateEditor::outputAspectChanged, this, &TemplateEditor::canvasAspectChanged);
    connect(this, &TemplateEditor::sampleTextChanged, this, &TemplateEditor::previewChanged);
    // Only when it changes. Otherwise the name field would drop a name being typed whenever the
    // template changes, such as when the last edit saves.
    connect(this, &TemplateEditor::templateChanged, this, [this] {
        if (m_regionId != m_shownRegionId || regionName() != m_shownRegionName) {
            m_shownRegionId = m_regionId;
            m_shownRegionName = regionName();
            emit regionNameChanged();
        }
    });
    load(builtInLyricsTemplate());
}

// At quit the outputs are closing too, so the last edit waits out another program's lock
// instead of being lost. Mid-service saves never wait (commit()).
TemplateEditor::~TemplateEditor()
{
    if (!m_pending)
        return;
    discardPending();
    if (m_library)
        disconnect(m_library, nullptr, this, nullptr);   // nothing to follow now
    const TemplateStore::Result r = m_library ? m_library->save(m_tmpl, TemplateStore::Lock::Wait)
                                              : TemplateStore::Result{false, QStringLiteral("the library isn't open")};
    if (!r.ok)
        qCWarning(lcTemplateEditor).noquote() << QStringLiteral("the last edit to \"%1\" was not saved: %2").arg(m_tmpl.name, r.error);
}

// Here, not in the constructor: the library comes from the QML engine, set after it.
void TemplateEditor::componentComplete()
{
    QQmlEngine *engine = qmlEngine(this);
    m_library = engine ? engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary") : nullptr;
    m_license = engine ? engine->singletonInstance<CcliLicense *>("Visualis.Ui", "CcliLicense") : nullptr;
    if (m_license)
        connect(m_license, &CcliLicense::numberChanged, this, &TemplateEditor::previewChanged);
    if (m_library) {
        // Before the new library's templates are read: an edit made in the old one stays there,
        // even if the new one has a template with the same id (a copy).
        connect(m_library, &TemplateLibrary::libraryChanged, this, [this] {
            if (m_pending)
                qCWarning(lcTemplateEditor).noquote()
                    << QStringLiteral("the last edit to \"%1\" was not saved: the library changed").arg(m_tmpl.name);
            discardPending();
            resetHistory();   // undo mustn't write the old library's edits into this one
            setCopiedBox(std::nullopt);
        });
        connect(m_library, &TemplateLibrary::templatesChanged, this, &TemplateEditor::follow);
        // Before a restore (#351) closes the library.
        connect(m_library, &TemplateLibrary::heldEditsWanted, this, [this](QStringList *held) {
            flush();
            if (m_pending)
                held->append(m_tmpl.name);
        });
        connect(m_library, &TemplateLibrary::unsavedEditsWanted, this, [this](QHash<QUuid, QString> *unsaved) {
            if (m_pending)
                unsaved->insert(m_tmpl.id, QStringLiteral("Template \"%1\"").arg(m_tmpl.name));
        });
    }
    follow();
}

void TemplateEditor::follow()
{
    // Closed for a restore (#351): keep the template, which shows as stored when a library opens.
    if (m_library && !m_library->libraryOpen())
        return;
    const TemplateSet set = m_library ? m_library->templates() : templateSet({});
    const auto it = set.constFind(m_tmpl.id);
    if (it == set.cend()) {
        // Removed, or another library: an edit waiting for it has nowhere to go. Back to the
        // built-in of its kind, so a stage template's editor stays on stage templates.
        discardPending();
        load(builtInTemplateFor(m_tmpl.kind));
    } else if (!m_pending) {   // an edit waiting here wins over the copy just read
        const QString regionId = m_regionId;
        const QString name = m_tmpl.name;
        const bool changedOutside = !sameContent(*it, m_tmpl);   // not this editor's own save
        m_tmpl = *it;
        m_regionId = m_tmpl.region(regionId) ? regionId : m_tmpl.regions.value(0).id;
        if (changedOutside) {
            const bool hadHistory = canUndo() || canRedo();
            resetHistory();
            if (hadHistory)
                setProblems({}, QStringLiteral("This template was changed outside the editor, so there's nothing to undo. It shows that version now."));
        }
        emit templateChanged();
        if (m_tmpl.name != name)
            emit nameChanged();
    }
}

void TemplateEditor::load(const Template &tmpl)
{
    m_tmpl = tmpl;
    m_regionId = m_tmpl.regions.value(0).id;
    resetHistory();
    setKindOpen(kind(), true);
    emit templateChanged();
    emit nameChanged();
}

void TemplateEditor::setProblems(const QStringList &warnings, const QString &error)
{
    if (warnings == m_warnings && error == m_error)
        return;
    m_warnings = warnings;
    m_error = error;
    emit problemsChanged();
}

QString TemplateEditor::templateId() const
{
    return idText(m_tmpl.id);
}

void TemplateEditor::select(const QString &id)
{
    const QUuid uuid = QUuid::fromString(id);
    if (uuid == m_tmpl.id || !m_library || !m_library->templates().contains(uuid))
        return;
    if (!flush())
        return;   // stay with the edit that didn't save
    setProblems({}, {});
    load(m_library->templates().value(uuid));
}

bool TemplateEditor::builtIn() const
{
    return isBuiltInTemplate(m_tmpl.id);
}

void TemplateEditor::setKindOpen(const QString &kind, bool open)
{
    if (open == m_openKinds.contains(kind) || !templateKindFromName(kind))
        return;
    if (open)
        m_openKinds.append(kind);
    else
        m_openKinds.removeOne(kind);
    emit openKindsChanged();
}

QVariantList TemplateEditor::regions() const
{
    QVariantList regions;
    for (const TextRegion &r : m_tmpl.regions) {
        QVariantMap map = stageRegionMap(r);
        map.insert(QStringLiteral("caption"), regionCaption(r));
        map.insert(QStringLiteral("removeRefusal"), removeRefusal(r.id));
        map.insert(QStringLiteral("duplicateRefusal"), addRefusal(r, m_tmpl.kind));
        regions.append(map);
    }
    return regions;
}

void TemplateEditor::selectRegion(const QString &id)
{
    if (id == m_regionId || !m_tmpl.region(id))
        return;
    m_regionId = id;
    m_history.breakMerge();   // an edit to this box is a step of its own
    setProblems({}, m_error);
    emit templateChanged();
}

bool TemplateEditor::plainTextBox() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r && showsPlainText(m_tmpl, *r);
}

QVariantMap TemplateEditor::clockFormat() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r ? clockFormatToJson(r->clock).toVariantMap() : QVariantMap();
}

QString TemplateEditor::fixedText() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r ? r->text : QString();
}

QVariantMap TemplateEditor::style() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r ? regionStyleToJson(r->style).toVariantMap() : QVariantMap();
}

QString TemplateEditor::scaling() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    RegionStyle style = r ? r->style : RegionStyle{};
    if (m_tmpl.kind == TemplateKind::Stage)
        style.growToFit = false;
    return textScalingName(textScaling(style));
}

QVariantList TemplateEditor::sources()
{
    QVariantList list;
    for (int i = 0; i < int(RegionSource::Unknown); ++i)
        list.append(QVariantMap{{"source", regionSourceName(RegionSource(i))}, {"name", regionSourceLabel(RegionSource(i))}});
    return list;
}

double TemplateEditor::maxSafeArea()
{
    return templatelimits::kMaxSafeArea;
}

int TemplateEditor::maxTextLength()
{
    return templatelimits::kTextLength;
}

int TemplateEditor::maxTransitionMs()
{
    return templatelimits::kMaxTransitionMs;
}

QVariantMap TemplateEditor::transitions() const
{
    return {{"content", transitionToJson(m_tmpl.transitions.content).toVariantMap()},
            {"background", transitionToJson(m_tmpl.transitions.background).toVariantMap()}};
}

void TemplateEditor::setSampleText(const QString &text)
{
    if (text == m_sampleText)
        return;
    m_sampleText = text;
    emit sampleTextChanged();
}

Content TemplateEditor::preview() const
{
    // Through liveSong, as the outputs render it.
    Song sample;
    sample.title = QStringLiteral("Sample");
    sample.credits = {.ccliNumber = QStringLiteral("1234567"), .authors = QStringLiteral("Author Name"),
                      .copyright = QStringLiteral("© Year Publisher")};
    sample.groups = {Group{kSampleGroup, {}, {}, {m_sampleText}}};
    sample.defaultTemplate = m_tmpl.id;
    TemplateSet set = m_library ? m_library->templates() : templateSet({});
    // The sample is plain text even in a scripture template, whose readings show no markers (#600) and don't scroll (#599).
    Template shown = m_tmpl;
    for (TextRegion &region : shown.regions) {
        if (!showsPlainText(shown, region)) {
            region.style.list = TextList::None;
            region.style.scroll = {};
        }
    }
    set.insert(shown.id, shown);
    return liveSong(sample, {}, set, m_license ? m_license->number() : QString())
        .slides.value(0).previewContent();
}

qsizetype TemplateEditor::selectedIndex() const
{
    for (qsizetype i = 0; i < m_tmpl.regions.size(); ++i) {
        if (m_tmpl.regions[i].id == m_regionId)
            return i;
    }
    return -1;
}

QString TemplateEditor::regionName() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r ? r->name : QString();
}

bool TemplateEditor::regionRemovable() const
{
    return m_tmpl.region(m_regionId) && removeRefusal(m_regionId).isEmpty();
}

QString TemplateEditor::removeRefusal(const QString &regionId) const
{
    if (builtIn())
        return builtInRefusal();
    if (m_tmpl.regions.size() == 1)
        return QStringLiteral("A template needs at least one box.");
    if (isRequiredRegion(m_tmpl, regionId))
        return QStringLiteral("The main box shows each slide's text, so it can't be deleted.");
    return {};
}

QString TemplateEditor::addRefusal(const TextRegion &region, TemplateKind from) const
{
    if (builtIn())
        return builtInRefusal();
    if (const QString refusal = limitRefusal(m_tmpl); !refusal.isEmpty())
        return refusal;
    if (region.source == RegionSource::FixedText)
        return {};
    if (from == TemplateKind::Stage) {
        if (region.source == RegionSource::Unknown)
            return QStringLiteral("\"%1\" is from a later version of Visualis, so it can't be copied here.").arg(region.name);
        return canShowSource(m_tmpl.kind, region.source) ? QString() : onlyOnStage(region.source);
    }
    // On a stage, the main box shows the current slide. The others, such as a reading's reference, have no source there.
    if (m_tmpl.kind == TemplateKind::Stage && region.id == kMainRegionId)
        return {};
    if (!fillsRegion(m_tmpl.kind, region.id))
        return QStringLiteral("This kind of template can't show \"%1\".").arg(region.name);
    if (m_tmpl.region(region.id))
        return QStringLiteral("A template can have only one box that shows what \"%1\" does.").arg(region.name);
    return {};
}

bool TemplateEditor::canMoveUp() const
{
    return !builtIn() && selectedIndex() > 0;
}

bool TemplateEditor::canMoveDown() const
{
    const qsizetype i = selectedIndex();
    return !builtIn() && i >= 0 && i < m_tmpl.regions.size() - 1;
}

bool TemplateEditor::requireStage(const QString &why)
{
    if (!requireEditable())
        return false;
    if (m_tmpl.kind == TemplateKind::Stage)
        return true;
    setProblems({}, why);
    return false;
}

bool TemplateEditor::requireNot(TemplateKind kind, const QString &why)
{
    if (!requireEditable())
        return false;
    if (m_tmpl.kind != kind)
        return true;
    setProblems({}, why);
    return false;
}

QString TemplateEditor::regionSource() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r ? regionSourceName(r->source) : QString();
}

bool TemplateEditor::regionOnPill() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r && m_tmpl.kind == TemplateKind::Stage && regionSourceLook(r->source) == SourceLook::Pill;
}

bool TemplateEditor::requireEditable()
{
    if (!builtIn())
        return true;
    setProblems({}, builtInRefusal());
    return false;
}

QString TemplateEditor::builtInRefusal() const
{
    return builtIn() ? QStringLiteral("\"%1\" is built in and can't be changed. Duplicate it to make one you can.").arg(m_tmpl.name)
                     : QString();
}

void TemplateEditor::edited(const QString &mergeKey, const std::optional<QString> &regionBefore)
{
    if (m_history.commit(m_tmpl, regionBefore.value_or(m_regionId), mergeKey))
        emit historyChanged();
    setProblems({}, {});
    m_pending = true;
    if (!m_save.isActive())
        m_save.start();   // not restarted by later edits, so a long slider drag still saves as it goes
    emit templateChanged();
}

void TemplateEditor::discardPending()
{
    m_pending = false;
    m_save.stop();
}

void TemplateEditor::setStyle(const QVariantMap &properties)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || !requireEditable())
        return;
    const QJsonObject change = QJsonObject::fromVariantMap(properties);
    QStringList warnings;
    RegionStyle style = applyRegionProperties(r->style, change, r->id, &warnings);
    // Turning the box upright also moves a frame that sticks out onto the output, in the same edit (#401).
    // A frame in `properties` is checked without being moved.
    if (change.contains("rotation") && !change.contains("frame"))
        style.frame = frameKeptOnOutput(style.frame, style.rotation);
    style = enforceRegionConstraints(style, r->style, r->id, &warnings);
    if (!warnings.isEmpty()) {
        setProblems(warnings, {});
        emit templateChanged();   // a control showing the refused value goes back
        return;
    }
    r->style = style;
    edited(styleMergeKey(properties.keys()));
}

void TemplateEditor::copyStyle()
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    if (!r)
        return;
    const bool first = !m_copiedStyle;
    m_copiedStyle = r->style;
    if (first)
        emit styleClipboardChanged();
}

void TemplateEditor::pasteStyle()
{
    if (!m_copiedStyle)
        return;
    // Pastes go through setStyle, so a paste gets the same checks as any other edit.
    QJsonObject style = regionStyleToJson(*m_copiedStyle);
    for (const QString &path : overrides::placementProperties())
        style.remove(path.section(QLatin1Char('.'), 0, 0));   // "frame" for "frame.x"
    setStyle(style.toVariantMap());
}

void TemplateEditor::setTextSize(double maxSize, bool fixed)
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    if (!r)
        return;
    QVariantMap change{{QStringLiteral("maxSize"), maxSize}};
    if (const std::optional<double> minSize = minSizeForTextSize(r->style, maxSize, fixed))
        change.insert(QStringLiteral("minSize"), *minSize);
    setStyle(change);
}

void TemplateEditor::setTextScaling(const QString &scaling)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    const std::optional<TextScaling> chosen = textScalingFromName(scaling);
    if (!r || !chosen || !requireEditable())
        return;
    const RegionStyle style = withTextScaling(r->style, *chosen, r->style);
    if (style == r->style)
        return;
    r->style = style;
    edited({});
}

void TemplateEditor::alignFrame(const QString &edge)
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    const std::optional<FrameAlign> align = frameAlignFromName(edge);
    if (!r || !align)
        return;
    const QRectF f = alignedFrame(r->style.frame, *align, m_tmpl.safeAreaX, m_tmpl.safeAreaY,
                                  boxTurn(r->style.rotation, canvasAspect()));
    setStyle({{QStringLiteral("frame"), QVariantMap{{QStringLiteral("x"), f.x()}, {QStringLiteral("y"), f.y()}}}});
}

void TemplateEditor::resizeFrame(Qt::Orientation orientation, double size, bool keepAspect)
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    if (!r)
        return;
    const std::optional<QRectF> f = resizedFrame(r->style.frame, orientation, size, keepAspect, r->style.rotation);
    if (!f)
        return;
    QVariantMap frame{{QStringLiteral("w"), f->width()}, {QStringLiteral("h"), f->height()}};
    if (r->style.rotation != 0) {   // it keeps its center, so its position changes too
        frame.insert(QStringLiteral("x"), f->x());
        frame.insert(QStringLiteral("y"), f->y());
    }
    setStyle({{QStringLiteral("frame"), frame}});
}

void TemplateEditor::setOutputAspect(double aspect)
{
    if (!std::isfinite(aspect) || aspect <= 0 || aspect == m_outputAspect)
        return;
    m_outputAspect = aspect;
    emit outputAspectChanged();
}

void TemplateEditor::setSafeArea(double x, double y)
{
    if (!requireEditable())
        return;
    auto valid = [](double v) { return std::isfinite(v) && v >= 0 && v <= templatelimits::kMaxSafeArea; };
    if (!valid(x) || !valid(y)) {
        setProblems({QStringLiteral("The safe area can be 0 to %1% of the output on each side.")
                         .arg(templatelimits::kMaxSafeArea * 100)}, {});
        emit templateChanged();
        return;
    }
    m_tmpl.safeAreaX = x;
    m_tmpl.safeAreaY = y;
    edited(QStringLiteral("safeArea"));
}

void TemplateEditor::setTransition(const QString &layer, const QVariantMap &change)
{
    if (!requireEditable())
        return;
    Transition *t = m_tmpl.transitions.layer(layer);
    if (!t) {
        qCWarning(lcTemplateEditor).noquote() << QStringLiteral("\"%1\" isn't a layer").arg(layer.left(40));
        return;
    }
    QStringList warnings;
    const Transition next = applyTransition(*t, QJsonObject::fromVariantMap(change), layer, &warnings);
    if (!warnings.isEmpty()) {
        setProblems(warnings, {});
        emit templateChanged();   // a control showing the refused value goes back
        return;
    }
    *t = next;
    edited(QStringLiteral("transition:%1:%2").arg(layer, change.keys().join(QLatin1Char(','))));
}

void TemplateEditor::setCreditSlides(const QString &slides)
{
    if (!requireEditable())
        return;
    if (m_tmpl.kind != TemplateKind::Lyrics) {
        setProblems({}, QStringLiteral("Only lyrics templates have a credit line."));
        emit templateChanged();   // a control showing the refused value goes back
        return;
    }
    const std::optional<CreditSlides> next = creditSlidesFromName(slides);
    if (!next) {
        setProblems({QStringLiteral("\"%1\" isn't a choice for the credit line.").arg(slides.left(40))}, {});
        emit templateChanged();   // a control showing the refused value goes back
        return;
    }
    m_tmpl.creditSlides = *next;
    if (*next != CreditSlides::None && !m_tmpl.region(kCreditRegionId)) {
        const TextRegion credit = creditRegion(m_tmpl);
        // The lyrics end where the strip starts, so a long verse doesn't run into the credit.
        // Lyrics already clear of it, or too small to give up the room, stay as they are. So does a turned
        // box (#401), whose frame's bottom isn't its bottom as drawn.
        const double top = credit.style.frame.top();
        if (TextRegion *main = m_tmpl.region(QStringLiteral("main"));
            main && main->style.rotation == 0 && main->style.frame.bottom() > top
            && top - main->style.frame.top() >= kMinFrameSize)
            main->style.frame.setBottom(top);
        m_tmpl.regions << credit;
    }
    edited();
}

void TemplateEditor::setLowerThirdRoute(const QString &route)
{
    if (!requireEditable())
        return;
    if (m_tmpl.kind != TemplateKind::LowerThird) {
        setProblems({}, QStringLiteral("Only lower-third templates choose which outputs they appear on."));
        emit templateChanged();   // the picker goes back
        return;
    }
    const std::optional<LowerThirdRoute> next = lowerThirdRouteFromName(route);
    if (!next) {
        setProblems({QStringLiteral("\"%1\" isn't an output choice for a lower third.").arg(route.left(40))}, {});
        emit templateChanged();   // the picker goes back
        return;
    }
    if (m_tmpl.lowerThirdRoute == *next)
        return;
    m_tmpl.lowerThirdRoute = *next;
    edited();
}

QString TemplateEditor::addRegion(const QString &source)
{
    if (!requireEditable())
        return {};
    const RegionSource src = regionSourceFromName(source);
    QString refused;
    if (src == RegionSource::Unknown)
        refused = notASource(source);
    else if (!canShowSource(m_tmpl.kind, src))
        refused = onlyOnStage(src);
    else
        refused = limitRefusal(m_tmpl);
    if (!refused.isEmpty()) {
        setProblems({refused}, {});
        return {};
    }
    TextRegion r = newRegion(m_tmpl, src);
    // "clock", then "clock2": an id no region has, and a name to match.
    const QString id = r.id;
    const QString name = r.name;
    for (int n = 2; m_tmpl.region(r.id); ++n) {
        r.id = id + QString::number(n);
        r.name = name + QLatin1Char(' ') + QString::number(n);
    }
    m_tmpl.regions << r;
    const QString regionBefore = std::exchange(m_regionId, r.id);
    edited({}, regionBefore);
    return m_regionId;
}

bool TemplateEditor::removeRegion()
{
    const qsizetype i = selectedIndex();
    if (i < 0 || !requireEditable())
        return false;
    if (const QString refusal = removeRefusal(m_regionId); !refusal.isEmpty()) {
        setProblems({refusal}, {});
        return false;
    }
    if (m_regionId == kCreditRegionId)
        m_tmpl.creditSlides = CreditSlides::None;
    m_tmpl.regions.removeAt(i);
    const QString regionBefore = std::exchange(m_regionId, m_tmpl.regions.value(std::min(i, m_tmpl.regions.size() - 1)).id);
    edited({}, regionBefore);
    return true;
}

QString TemplateEditor::duplicateRegion()
{
    const qsizetype i = selectedIndex();
    if (i < 0)
        return {};
    TextRegion copy = m_tmpl.regions[i];
    if (const QString refusal = addRefusal(copy, m_tmpl.kind); !refusal.isEmpty()) {
        setProblems({refusal}, {});
        return {};
    }
    copy.style.frame = nudgedFrame(copy.style.frame, copy.style.rotation);
    return insertCopy(copy, i + 1);
}

std::optional<TemplateEditor::CopiedBox> TemplateEditor::selectedBox() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r ? std::optional(CopiedBox{*r, m_tmpl.kind, m_tmpl.creditSlides}) : std::nullopt;
}

void TemplateEditor::setCopiedBox(std::optional<CopiedBox> box)
{
    m_copiedBox = std::move(box);
    emit pasteRefusalChanged();
}

void TemplateEditor::copyRegion()
{
    if (std::optional<CopiedBox> box = selectedBox())
        setCopiedBox(std::move(box));
}

bool TemplateEditor::cutRegion()
{
    std::optional<CopiedBox> cut = selectedBox();
    if (!removeRegion())
        return false;
    setCopiedBox(std::move(cut));
    return true;
}

QString TemplateEditor::pasteRefusal() const
{
    if (builtIn())
        return builtInRefusal();
    return m_copiedBox ? addRefusal(m_copiedBox->region, m_copiedBox->kind) : QStringLiteral("Copy a box first.");
}

QString TemplateEditor::pasteRegion()
{
    if (const QString refusal = pasteRefusal(); !refusal.isEmpty()) {
        setProblems({refusal}, {});
        return {};
    }
    TextRegion box = m_copiedBox->region;
    if (m_tmpl.kind != TemplateKind::Stage)
        box.hidden = false;   // nothing there could show it again
    // Without a credit box, the template's credit is off.
    if (m_tmpl.kind == TemplateKind::Lyrics && box.id == kCreditRegionId && !m_tmpl.region(kCreditRegionId))
        m_tmpl.creditSlides = m_copiedBox->creditSlides;
    return insertCopy(box, m_tmpl.regions.size());
}

QString TemplateEditor::insertCopy(TextRegion region, qsizetype at)
{
    const auto taken = [this](QString TextRegion::*field) {
        return [this, field](const QString &value) {
            return std::ranges::any_of(m_tmpl.regions, [&](const TextRegion &r) { return r.*field == value; });
        };
    };
    region.id = numberedUntilFree(region.id, {}, taken(&TextRegion::id));
    region.name = numberedUntilFree(region.name, QStringLiteral(" "), taken(&TextRegion::name));
    // A copy can land exactly on an earlier one. Each move changes the frame, and there are fewer boxes than tries.
    for (qsizetype tries = m_tmpl.regions.size(); tries > 0; --tries) {
        const auto covers = [&](const TextRegion &r) { return r.style.frame == region.style.frame; };
        if (std::ranges::none_of(m_tmpl.regions, covers))
            break;
        region.style.frame = nudgedFrame(region.style.frame, region.style.rotation);
    }
    m_tmpl.regions.insert(at, region);
    const QString regionBefore = std::exchange(m_regionId, region.id);
    edited({}, regionBefore);
    return m_regionId;
}

void TemplateEditor::renameRegion(const QString &name)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || !requireEditable())
        return;
    const QString trimmed = name.trimmed();
    if (trimmed.size() > templatelimits::kTextLength) {
        setProblems({QStringLiteral("A box's name can be at most %1 characters.").arg(templatelimits::kTextLength)}, {});
        emit regionNameChanged();   // the field goes back
        return;
    }
    if (trimmed.isEmpty() || trimmed == r->name) {
        emit regionNameChanged();   // the field shows the name kept
        return;
    }
    r->name = trimmed;
    edited();
}

void TemplateEditor::moveRegion(int by)
{
    const qsizetype from = selectedIndex();
    if (from < 0 || !requireEditable())
        return;
    const qsizetype to = from + by;
    if (to < 0 || to >= m_tmpl.regions.size()) {
        setProblems({QStringLiteral("The box can't move %1 places from place %2 of %3.")
                         .arg(by).arg(from + 1).arg(m_tmpl.regions.size())}, {});
        return;
    }
    if (to == from)
        return;
    m_tmpl.regions.move(from, to);
    edited();
}

void TemplateEditor::bringRegionToFront()
{
    moveRegion(int(m_tmpl.regions.size() - 1 - selectedIndex()));
}

void TemplateEditor::sendRegionToBack()
{
    moveRegion(-int(selectedIndex()));
}

void TemplateEditor::setRegionSource(const QString &source)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || !requireStage())
        return;
    const RegionSource src = regionSourceFromName(source);
    if (src == RegionSource::Unknown) {
        setProblems({notASource(source)}, {});
        emit templateChanged();   // the picker goes back
        return;
    }
    r->source = src;
    edited();
}

bool TemplateEditor::regionHidden() const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    return r && r->hidden;
}

void TemplateEditor::setRegionHidden(bool hidden)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || !requireStage(QStringLiteral("Only a stage template's boxes can be hidden.")))
        return;
    if (r->hidden == hidden)
        return;
    r->hidden = hidden;
    edited();
}

void TemplateEditor::setClockFormat(const QVariantMap &change)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || !requireStage())
        return;
    QStringList warnings;
    const ClockFormat next = applyClockFormat(r->clock, QJsonObject::fromVariantMap(change), QStringLiteral("clock"),
                                              &warnings);
    if (!warnings.isEmpty()) {
        setProblems(warnings, {});
        emit templateChanged();   // the controls go back
        return;
    }
    r->clock = next;
    edited();
}

void TemplateEditor::setFixedText(const QString &text)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || !requireEditable())
        return;
    if (r->source != RegionSource::FixedText) {
        setProblems({QStringLiteral("\"%1\" isn't a fixed-text box.").arg(r->name)}, {});
        emit templateChanged();   // the field goes back
        return;
    }
    if (text.size() > templatelimits::kTextLength) {
        setProblems({QStringLiteral("A box's text can be at most %1 characters.").arg(templatelimits::kTextLength)}, {});
        emit templateChanged();   // the field goes back
        return;
    }
    r->text = text;
    edited(QStringLiteral("text:") + m_regionId);
}

void TemplateEditor::setBackgroundColor(const QString &color)
{
    if (!requireStage(QStringLiteral("Only stage templates have a background color.")))
        return;
    if (!isOpaqueColor(color)) {
        setProblems({QStringLiteral("\"%1\" isn't a background color (#rrggbb).").arg(color.left(40))}, {});
        emit templateChanged();   // the swatch goes back
        return;
    }
    m_tmpl.backgroundColor = color.toLower();
    edited(QStringLiteral("backgroundColor"));
}

void TemplateEditor::setShape(const QString &shape)
{
    if (!requireNot(TemplateKind::LowerThird, QStringLiteral("A lower third always has the output's shape.")))
        return;
    const std::optional<TemplateShape> next = shape.isEmpty() ? TemplateShape{} : templateShapeFromName(shape);
    if (!next) {
        setProblems({QStringLiteral("\"%1\" isn't a size for a template.").arg(shape.left(40))}, {});
        emit templateChanged();   // the menu goes back
        return;
    }
    if (m_tmpl.shape == *next)
        return;
    m_tmpl.shape = *next;
    edited();
}

QVariantList TemplateEditor::shapes()
{
    QVariantList list{QVariantMap{{"shape", QString()}, {"stageName", QStringLiteral("Stage screen")},
                                  {"audienceName", QStringLiteral("Audience output")}}};
    for (const char *shape : {"16:9", "16:10", "4:3", "3:2", "5:4", "21:9", "32:9", "9:16"})
        list.append(QVariantMap{{"shape", shape}, {"stageName", shape}, {"audienceName", shape}});
    return list;
}

void TemplateEditor::setBackgroundId(const QString &id)
{
    if (!requireNot(TemplateKind::Stage, QStringLiteral("A stage template has a background color instead."))
        || !requireNot(TemplateKind::LowerThird,
                       QStringLiteral("A lower-third template draws over the live background and has no background of its own.")))
        return;
    const std::optional<BackgroundRef> background = parseBackground(id);
    if (!background) {
        setProblems({QStringLiteral("\"%1\" isn't a background.").arg(id.left(40))}, {});
        emit templateChanged();   // the control goes back
        return;
    }
    m_tmpl.background = *background;
    edited();   // each choice is its own undo step
}

void TemplateEditor::dragFrame(const QRectF &start, int edges, double dx, double dy,
                               bool snap, double snapThresholdX, double snapThresholdY, bool keepAspect)
{
    TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || !requireEditable())
        return;
    const auto res = canvasDraggedFrame(start, Qt::Edges(edges), {dx, dy}, snap, snapThresholdX, snapThresholdY,
                                        keepAspect, boxTurn(r->style.rotation, canvasAspect()));
    if (!res)
        return;
    r->style.frame = res->frame;
    edited(styleMergeKey({QStringLiteral("frame")}));   // as the size fields' setStyle keys it
}

QVariantMap TemplateEditor::previewDragFrame(const QRectF &start, int edges, double dx, double dy,
                                             bool snap, double snapThresholdX, double snapThresholdY,
                                             bool keepAspect) const
{
    const TextRegion *r = m_tmpl.region(m_regionId);
    if (!r || builtIn())
        return {};
    const auto res = canvasDraggedFrame(start, Qt::Edges(edges), {dx, dy}, snap, snapThresholdX, snapThresholdY,
                                        keepAspect, boxTurn(r->style.rotation, canvasAspect()));
    if (!res)
        return {};
    return {
        {QStringLiteral("frame"), res->frame},
        {QStringLiteral("snapX"), res->snapX},
        {QStringLiteral("snapY"), res->snapY},
    };
}

bool TemplateEditor::flush()
{
    return !m_pending || commit();
}

bool TemplateEditor::commit()
{
    discardPending();
    const TemplateStore::Result r = m_library ? m_library->save(m_tmpl)
                                              : TemplateStore::Result{false, QStringLiteral("The library isn't open.")};
    if (r.ok) {
        m_save.setInterval(kSaveDelayMs);
        setProblems({}, {});
        return true;
    }
    if (r.busy) {
        m_pending = true;
        m_save.setInterval(std::min(m_save.interval() * 2, kMaxRetryMs));
        m_save.start();
        setProblems({}, QStringLiteral("Not saved yet: %1. Trying again.").arg(r.error));
        return false;
    }
    // Show what the library has, so the editor never shows what didn't save.
    follow();
    setProblems({}, r.error);
    return false;
}

bool TemplateEditor::saveNew(Template &tmpl)
{
    tmpl.id = QUuid();
    tmpl.revision = 0;
    tmpl.created = tmpl.updated = {};
    const TemplateStore::Result r = m_library ? m_library->save(tmpl)
                                              : TemplateStore::Result{false, QStringLiteral("The library isn't open.")};
    if (!r.ok) {
        setProblems({}, r.error);
        return false;
    }
    setProblems({}, {});
    load(tmpl);
    return true;
}

QString TemplateEditor::create(const QString &name, const QString &kind)
{
    const std::optional<TemplateKind> k = templateKindFromName(kind);
    if (k != TemplateKind::Lyrics && k != TemplateKind::Scripture && k != TemplateKind::Title
        && k != TemplateKind::LowerThird && k != TemplateKind::Stage) {
        setProblems({}, QStringLiteral("\"%1\" templates can't be made here.").arg(kind.left(40)));
        return {};
    }
    if (!flush())
        return {};
    Template t = builtInTemplateFor(*k);
    t.name = name.trimmed().isEmpty() ? QStringLiteral("New template") : name.trimmed();
    return saveNew(t) ? idText(t.id) : QString();
}

QString TemplateEditor::duplicate()
{
    if (!flush())
        return {};
    const QString suffix = QStringLiteral(" copy");
    Template t = m_tmpl;
    t.name = m_tmpl.name.left(templatelimits::kTextLength - suffix.size()) + suffix;
    return saveNew(t) ? idText(t.id) : QString();
}

void TemplateEditor::rename(const QString &name)
{
    if (!requireEditable() || name.trimmed().isEmpty() || name.trimmed() == m_tmpl.name) {
        emit nameChanged();   // the field shows the name kept
        return;
    }
    // Style edits first, so a name that's refused doesn't take them with it.
    const bool saved = flush();
    if (!saved && !m_pending) {
        emit nameChanged();
        return;   // refused, and back to what's stored
    }
    m_tmpl.name = name.trimmed();
    if (m_history.commit(m_tmpl, m_regionId, {}))
        emit historyChanged();
    emit nameChanged();
    if (saved)
        commit();
    else
        emit templateChanged();   // the library is busy: saved with the edits on the retry
}

bool TemplateEditor::remove()
{
    if (!requireEditable())
        return false;
    const TemplateStore::Result r = m_library ? m_library->remove(m_tmpl.id)
                                              : TemplateStore::Result{false, QStringLiteral("The library isn't open.")};
    if (!r.ok) {
        setProblems({}, r.error);
        return false;
    }
    return true;   // follow() has gone back to the built-in
}

QString TemplateEditor::styleMergeKey(const QStringList &properties) const
{
    return QStringLiteral("style:%1:%2").arg(m_regionId, properties.join(QLatin1Char(',')));
}

void TemplateEditor::resetHistory()
{
    m_history.reset(m_tmpl);
    emit historyChanged();
}

void TemplateEditor::readLibraryAgain()
{
    flush();
    if (m_library)
        m_library->reload();
}

void TemplateEditor::undo()
{
    if (!canUndo())
        return;
    readLibraryAgain();
    if (canUndo())
        showStep(m_history.undo({m_tmpl, m_regionId}));
}

void TemplateEditor::redo()
{
    if (!canRedo())
        return;
    readLibraryAgain();
    if (canRedo())
        showStep(m_history.redo({m_tmpl, m_regionId}));
}

void TemplateEditor::showStep(std::optional<History::Step> step)
{
    if (!step)
        return;
    keepStoreFields(step->doc, m_tmpl);
    const bool renamed = step->doc.name != m_tmpl.name;
    m_tmpl = std::move(step->doc);
    m_regionId = m_tmpl.region(step->selection) ? step->selection : m_tmpl.regions.value(0).id;
    edited();   // the history's own state: nothing new to record
    emit historyChanged();
    if (renamed)
        emit nameChanged();
}
