#pragma once

#include "library/slidesession.h"
#include "live/liveitem.h"
#include "template/boxgeometry.h"
#include "template/templatejson.h"

#include <functional>

namespace visualis {

// A document like a passage, with one group of two slides over a three-region template. It records the
// edits the shell sends so tests can check what reached the session.
class FakeSlideSession : public SlideSession
{
    Q_OBJECT

public:
    FakeSlideSession()
    {
        // Each region has its own place, so the canvas shows which one it's editing.
        const struct { const char *id, *name; QRectF frame; } regions[] = {
            {"main", "Main", {0.1, 0.1, 0.8, 0.5}},
            {"reference", "Reference", {0.1, 0.65, 0.8, 0.1}},
            {"attribution", "Attribution", {0.5, 0.8, 0.4, 0.1}},
            {"label", "Label", {0.05, 0.02, 0.3, 0.06}},   // a box added to the template (#504)
        };
        for (const auto &region : regions) {
            TextRegion r;
            r.id = QString::fromLatin1(region.id);
            r.name = QString::fromLatin1(region.name);
            r.style.frame = region.frame;
            if (r.id == QStringLiteral("label")) {
                r.source = RegionSource::FixedText;
                r.text = QStringLiteral("Sing along");
            }
            m_template.regions << r;
        }
        m_slides << QStringLiteral("In the beginning was the Word") << QStringLiteral("and the Word was with God");
    }

    QList<TemplateShape> shapes;   // each slide's template's (#603); a slide without one fills the output
    QStringList editedPaths;
    QString lastRegionEdited;
    QStringList framedRegions;   // the region each drag or nudge moved
    QList<int> draggedEdges;     // the edges each committed drag moved
    QList<bool> draggedKeepingAspect;   // whether each committed drag kept the aspect ratio (#400)
    QList<QVariantList> resizes;        // each size field edit: orientation, size, keepAspect (#400)
    QRectF draggedFrame;         // where the last committed drag put the frame
    QStringList textWrites;      // "<document>: <text>" per setSlideText
    QStringList splits;          // "<text> at <cursor>" per splitSlideText
    QStringList regionTextWrites;   // "<region>: <text>" per setSlideRegionText (#504)
    int regionTextResets = 0;       // resetSlideRegionText calls
    bool ownRegionText = false;     // what slideRegionTextOverridden says
    QString ownTemplate;            // what slideTemplateId says
    bool resettable = false;        // what slidesResettable says
    int slideResets = 0;            // resetSlides calls
    QStringList boxEdits;           // "<region>: <command>" for each align, copy, paste and reset of a box (#571)
    QStringList resetPaths;         // resetSlideProperty's paths
    QStringList overridden;         // what overriddenProperties says
    QVariantMap resets;             // what boxResets says
    bool shownResettable = false;   // what shownSlidesResettable says
    QString refused;                // the region or slide that can't be selected, as when the template or song lacks it

    // Opens another document the way SongEditor::setSongId does. It emits leavingDocument while the
    // old one is still open, and then changed.
    void openDocument(const QString &id)
    {
        emit leavingDocument();
        m_documentId = id;
        emit changed();
        emit selectionChanged();
    }

    void placeRegion(const QString &id, const QRectF &frame)
    {
        for (TextRegion &r : m_template.regions) {
            if (r.id == id)
                r.style.frame = frame;
        }
        emit changed();
        emit selectionChanged();
    }

    void turnRegion(const QString &id, double rotation)
    {
        for (TextRegion &r : m_template.regions) {
            if (r.id == id)
                r.style.rotation = rotation;
        }
        emit changed();
        emit selectionChanged();
    }

    void restyleRegion(const QString &id, const std::function<void(RegionStyle &)> &edit)
    {
        for (TextRegion &r : m_template.regions) {
            if (r.id == id)
                edit(r.style);
        }
        emit changed();
        emit selectionChanged();
    }

    QString documentId() const override { return m_documentId; }
    bool loaded() const override { return true; }
    QString title() const override { return QStringLiteral("John 1:1"); }
    QVariantList previewSlides() const override
    {
        QList<LiveSlide> live;
        for (int i = 0; i < m_slides.size(); ++i) {
            Content content;
            content.shape = shapes.value(i);
            for (const TextRegion &r : m_template.regions)
                content.regions.insert(r.id, {r.id == QStringLiteral("main") ? m_slides[i]
                                              : r.source == RegionSource::FixedText ? r.text
                                                                                    : r.name,
                                              r.style, false, int(content.regions.size())});
            live << LiveSlide{SongSlide{m_slides[i], m_group, QStringLiteral("Passage"), {}, 0, i, int(m_slides.size())}, content};
        }
        QVariantList list = slideMaps(live, /*songGroups=*/false);
        for (int i = 0; i < list.size(); ++i) {
            QVariantMap map = list[i].toMap();
            map.insert("key", key(i));
            map.insert("groupId", m_group.toString(QUuid::WithoutBraces));
            map.insert("indexInGroup", i);
            map.insert("overrides", 0);
            map.insert("enabled", true);
            map.insert("backgroundId", QString());
            map.insert("hasBackground", false);
            map.insert("notes", QString());
            map.insert("hasNotes", false);
            list[i] = map;
        }
        return list;
    }
    QStringList selectedKeys() const override { return m_selected; }
    QString activeSlideKey() const override { return m_selected.isEmpty() ? key(0) : m_selected.first(); }
    QVariantList regions() const override
    {
        QVariantList list;
        for (const TextRegion &r : m_template.regions)
            list.append(QVariantMap{{"id", r.id}, {"name", r.name}, {"takesSlideText", r.source == RegionSource::FixedText}});
        return list;
    }
    double safeAreaX() const override { return m_template.safeAreaX; }
    double safeAreaY() const override { return m_template.safeAreaY; }
    bool hasCopiedStyle() const override { return true; }
    QString regionId() const override { return m_regionId; }
    void selectRegion(const QString &id) override
    {
        if (id == refused)
            return;
        m_regionId = id;
        emit selectionChanged();
    }
    QVariantMap slideStyle() const override
    {
        if (m_selected.isEmpty())
            return {};
        for (const TextRegion &r : m_template.regions) {
            if (r.id == m_regionId)
                return regionStyleToJson(r.style).toVariantMap();
        }
        return {};
    }
    QString slideScaling() const override { return QStringLiteral("shrink"); }
    QStringList overriddenProperties() const override { return overridden; }
    QStringList mixedProperties() const override { return {}; }
    bool slidesResettable() const override { return resettable; }
    QVariantMap slideTransition() const override { return transitionToJson(Transition{}).toVariantMap(); }
    bool slideTransitionOverridden() const override { return false; }
    bool slideTransitionMixed() const override { return false; }
    QString slideTemplateId() const override { return ownTemplate; }
    int maxTransitionMs() const override { return 10000; }
    bool slideEnabled() const override { return true; }
    bool slideEnabledMixed() const override { return false; }
    QString slideBackgroundId() const override { return {}; }
    bool slideBackgroundMixed() const override { return false; }
    QString slideNotes() const override { return {}; }
    bool slideNotesMixed() const override { return false; }
    int maxSlideNotesLength() const override { return 4000; }
    bool regionTakesSlideText() const override { return m_regionId == QStringLiteral("label"); }
    bool slideRegionTextOverridden() const override { return ownRegionText; }

    QString addSlide(const QString &, int) override { return {}; }
    QString addGroup(const QString &, const QString &) override { return {}; }
    QString duplicateSlide(const QString &) override { return {}; }
    bool copySlide(const QString &) override { return false; }
    bool cutSlide(const QString &) override { return false; }
    QString pasteSlide(const QString &) override { return {}; }
    bool removeSlide(const QString &) override { return false; }
    bool setSlideText(const QString &, const QString &text) override
    {
        textWrites << m_documentId + ": " + text;
        return true;
    }
    QString splitSlideText(const QString &, const QString &text, int cursorPosition) override
    {
        splits << QStringLiteral("%1 at %2").arg(text).arg(cursorPosition);
        return {};
    }
    bool setSlideRegionText(const QString &, const QString &regionId, const QString &text) override
    {
        regionTextWrites << regionId + ": " + text;
        return true;
    }
    void resetSlideRegionText() override { ++regionTextResets; }
    QVariantMap dragSlideFrame(const QRectF &start, int edges, double dx, double dy, bool snap,
                               double thresholdX, double thresholdY, bool keepAspect) override
    {
        framedRegions << m_regionId;
        draggedEdges << edges;
        draggedKeepingAspect << keepAspect;
        const QVariantMap preview = previewDragFrame(start, edges, dx, dy, snap, thresholdX, thresholdY, keepAspect);
        draggedFrame = preview.value("frame").toRectF();
        return preview;
    }
    QVariantMap previewDragFrame(const QRectF &start, int edges, double dx, double dy, bool snap,
                                 double thresholdX, double thresholdY, bool) const override
    {
        const SnappedFrame res = snappedDraggedFrame(start, Qt::Edges(edges), {dx, dy},
                                                     snap ? thresholdX : 0, snap ? thresholdY : 0);
        return {{"frame", res.frame}, {"snapX", res.snapX}, {"snapY", res.snapY}};
    }
    void resizeSelectedFrame(Qt::Orientation orientation, double size, bool keepAspect) override
    {
        resizes << QVariantList{int(orientation), size, keepAspect};
    }
    QVariantMap nudgeSlideFrame(double, double, bool) override
    {
        framedRegions << m_regionId;
        return {};
    }
    void alignSelectedFrame(const QString &edge) override { boxEdits << m_regionId + ": align " + edge; }
    void resetSlideFrame() override { boxEdits << m_regionId + ": reset"; }
    bool copySlideStyle(const QString &) override
    {
        boxEdits << m_regionId + ": copy";
        return true;
    }
    bool pasteSlideStyle() override
    {
        boxEdits << m_regionId + ": paste";
        return true;
    }
    void setSlideTextSize(double, bool) override {}
    void setSlideScaling(const QString &) override {}
    void resetSlideScaling() override {}
    void selectSlide(const QString &k, bool extend) override
    {
        if (k == refused)
            return;
        if (!extend)
            m_selected.clear();
        if (!m_selected.contains(k))
            m_selected << k;
        emit selectionChanged();
    }
    void clearSelection() override
    {
        m_selected.clear();
        emit selectionChanged();
    }
    void setSlideProperty(const QString &path, const QVariant &) override
    {
        editedPaths << path;
        lastRegionEdited = m_regionId;
    }
    void resetSlideProperty(const QString &path) override { resetPaths << path; }
    void resetSlides() override { ++slideResets; }
    QVariantMap boxResets(const QString &) const override { return resets; }
    bool shownSlidesResettable() const override { return shownResettable; }
    void setSlideTransition(const QVariantMap &) override {}
    void resetSlideTransition() override {}
    void setSlideEnabled(bool) override {}
    void setSlideBackground(const QString &) override {}
    void setSlideNotes(const QString &) override {}
    bool flush() override { return true; }

private:
    QString key(int i) const { return m_group.toString(QUuid::WithoutBraces) + ":" + QString::number(i); }

    Template m_template;
    QStringList m_slides;
    QUuid m_group = QUuid::createUuid();
    QStringList m_selected;
    QString m_regionId = QStringLiteral("main");
    QString m_documentId = QStringLiteral("passage-1");
};

} // namespace visualis
