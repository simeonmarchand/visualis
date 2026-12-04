#pragma once

#include "library/slidesession.h"
#include "live/liveitem.h"
#include "scripture/expansion.h"

#include <QPointer>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

class BibleLibrary;
class ServiceList;
class SongLibrary;

// A reading of the open service in the slide editor and Reflow mode (Phase 4 spec section 6,
// #206): what PassageDocumentPanel edits. Its slides come from the Bible, made again at every
// expansion, so they're read-only here: slidesEditable is false and the slide edits are
// refused. The reading's reference, translations, layout and moved slide breaks are edited
// through ServiceList, which saves each at once without waiting on another program's lock,
// and reports what it couldn't save.
class PassageEditor : public SlideSession
{
    Q_OBJECT
    QML_ELEMENT
    // The reading being edited: an item of ServiceList's open service, by id.
    Q_PROPERTY(QString itemId READ itemId WRITE setItemId NOTIFY changed)
    // Its reference as written; fieldsReset when another reading opens or it changes.
    Q_PROPERTY(QString reference READ reference NOTIFY fieldsReset)
    // {abbrev, name, chosen, shown, status} per translation the church can show, in the Bibles
    // page's order. `chosen`: the reading picks it, or picks none and it's the church's
    // default; `shown`: the slides are in it; `status` is for the operator.
    Q_PROPERTY(QVariantList translations READ translations NOTIFY changed)
    // Whether the reading picks its own translations (else it follows the church's default).
    Q_PROPERTY(bool ownTranslations READ ownTranslations NOTIFY changed)
    Q_PROPERTY(QString layout READ layout NOTIFY changed)   // itempassage.h's names
    // What the expansion warned about: an unknown verse, a fallback, a cut passage.
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    // {id, number, text, slide, startsSlide, moved} per verse, for Reflow mode. `moved`: the
    // operator's break, not the splitter's.
    Q_PROPERTY(QVariantList verses READ verses NOTIFY changed)
    Q_PROPERTY(bool breaksMoved READ breaksMoved NOTIFY changed)

public:
    explicit PassageEditor(QObject *parent = nullptr);
    // Without the QML engine (tests): where it reads and edits.
    PassageEditor(SongLibrary *songs, ServiceList *services, BibleLibrary *bibles, QObject *parent = nullptr);

    QString itemId() const;
    void setItemId(const QString &id);
    QString reference() const;
    QVariantList translations() const;
    bool ownTranslations() const;
    QString layout() const;
    QStringList warnings() const { return m_expansion.warnings; }
    QVariantList verses() const;
    bool breaksMoved() const;

    // Each saves at once (BibleLibrary::checkReference reads a reference as it's typed); false, with ServiceList's report saying why, when it didn't.
    Q_INVOKABLE bool setReference(const QString &text);
    // In the single layout choosing a translation replaces the one chosen; in the others it
    // adds it, or takes it out. Taking out the last goes back to the church's default.
    Q_INVOKABLE bool chooseTranslation(const QString &abbrev, bool chosen);
    Q_INVOKABLE bool setLayout(const QString &layout);
    Q_INVOKABLE bool setSlideStart(const QString &verseId, bool startsSlide);
    Q_INVOKABLE bool resetBreaks();

    // SlideSession.
    bool slidesEditable() const override { return false; }
    QString documentId() const override { return itemId(); }
    bool loaded() const override { return m_item.has_value(); }
    QString title() const override;
    QVariantList previewSlides() const override { return m_slides; }
    QStringList selectedKeys() const override { return m_selected; }
    QString activeSlideKey() const override;
    QVariantList regions() const override;
    double safeAreaX() const override { return m_preview.tmpl.safeAreaX; }
    double safeAreaY() const override { return m_preview.tmpl.safeAreaY; }
    bool hasCopiedStyle() const override { return false; }
    QString regionId() const override { return m_regionId; }
    void selectRegion(const QString &id) override;
    QVariantMap slideStyle() const override { return {}; }
    QStringList overriddenProperties() const override { return {}; }
    QStringList mixedProperties() const override { return {}; }
    QVariantMap slideTransition() const override { return {}; }
    bool slideTransitionOverridden() const override { return false; }
    bool slideTransitionMixed() const override { return false; }
    int maxTransitionMs() const override;
    bool slideEnabled() const override { return true; }
    bool slideEnabledMixed() const override { return false; }
    QString slideBackgroundId() const override { return {}; }
    bool slideBackgroundMixed() const override { return false; }
    QString slideNotes() const override { return {}; }
    bool slideNotesMixed() const override { return false; }
    int maxSlideNotesLength() const override;

    // The slides are the Bible's: each of these is refused.
    QString addSlide(const QString &, int) override { return {}; }
    QString addGroup(const QString &, const QString &) override { return {}; }
    QString duplicateSlide(const QString &) override { return {}; }
    bool removeSlide(const QString &) override { return false; }
    bool setSlideText(const QString &, const QString &) override { return false; }
    QString splitSlideText(const QString &, const QString &, int) override { return {}; }
    QVariantMap dragSlideFrame(const QRectF &start, int, double, double, bool, double, double) override;
    QVariantMap previewDragFrame(const QRectF &start, int, double, double, bool, double, double) const override;
    QVariantMap nudgeSlideFrame(double, double, bool) override { return {}; }
    void alignSelectedFrame(const QString &) override {}
    void resetSlideFrame() override {}
    bool copySlideStyle(const QString &) override { return false; }
    bool pasteSlideStyle() override { return false; }
    void setSlideTextSize(double, bool) override {}
    void setSlideFixedScaling(bool) override {}
    void setSlideProperty(const QString &, const QVariant &) override {}
    void resetSlideProperty(const QString &) override {}
    void resetSlides() override {}
    void setSlideTransition(const QVariantMap &) override {}
    void resetSlideTransition() override {}
    void setSlideEnabled(bool) override {}
    void setSlideBackground(const QString &) override {}
    void setSlideNotes(const QString &) override {}

    void selectSlide(const QString &key, bool extend) override;
    void clearSelection() override;
    bool flush() override { return true; }   // every edit saves as it's made

private:
    void connectSources();
    SongLibrary *songs() const;
    ServiceList *services() const;
    BibleLibrary *bibles() const;
    // Reads the reading again from the open service: its item, expansion and slides.
    void reload();

    QPointer<SongLibrary> m_songs;
    QPointer<ServiceList> m_services;
    QPointer<BibleLibrary> m_bibles;
    bool m_connected = false;
    QUuid m_itemId;
    std::optional<visualis::ServiceItem> m_item;   // as stored; none when it isn't a reading of the open service
    visualis::ScriptureExpansion m_expansion;
    visualis::LiveItem m_preview;
    QVariantList m_slides;
    QStringList m_selected;   // slide keys
    QString m_regionId;
};
