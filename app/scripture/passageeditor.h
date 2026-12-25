#pragma once

#include "library/servicelist.h"
#include "library/slidesession.h"

#include <QPointer>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

class BibleLibrary;
class SongLibrary;

// A reading of the open service in the slide editor and Reflow mode (Phase 4 spec section 6,
// #206): what PassageDocumentPanel edits. Its slides come from the Bible, made again at every
// expansion, so they're read-only here (ReadOnlySlideSession). The reading's reference,
// translations, layout and moved slide breaks are edited through ServiceList, which saves
// each at once without waiting on another program's lock, and reports what it couldn't save.
class PassageEditor : public ReadOnlySlideSession
{
    Q_OBJECT
    QML_ELEMENT
    // The reading being edited: an item of ServiceList's open service, by id.
    Q_PROPERTY(QString itemId READ itemId WRITE setItemId NOTIFY changed)
    // The reference it shows (readingReference: its body, else its title); fieldsReset when
    // another reading opens or that changes.
    Q_PROPERTY(QString reference READ reference NOTIFY fieldsReset)
    // {abbrev, name, chosen, shown, pastable, pasted, status} per translation the church can
    // show, in the Bibles page's order. `chosen`: the reading picks it, or picks none and it's
    // the church's default; `shown`: the slides are in it; `pastable`: its text is pasted
    // (#207), and `pasted`: the reading has some; `status` is for the operator.
    Q_PROPERTY(QVariantList translations READ translations NOTIFY changed)
    // Whether the reading picks its own translations (else it follows the church's default).
    Q_PROPERTY(bool ownTranslations READ ownTranslations NOTIFY changed)
    Q_PROPERTY(QString layout READ layout NOTIFY changed)   // itempassage.h's names
    // What the expansion warned about: an unknown verse, a fallback, a cut passage.
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    // {id, number, text, slide, startsSlide, continued, moved} per verse part, for Reflow mode:
    // a verse cut across slides is listed on each, its later parts `continued`. `moved`: the
    // operator's break, not the splitter's.
    Q_PROPERTY(QVariantList verses READ verses NOTIFY changed)
    Q_PROPERTY(bool breaksMoved READ breaksMoved NOTIFY changed)
    // Whether a view shows it. While it doesn't, a change to the service isn't expanded again
    // (that would add work to the frame the next item goes live in); it reloads on turning on.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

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
    QStringList warnings() const;
    QVariantList verses() const;
    bool breaksMoved() const;
    bool active() const { return m_active; }
    void setActive(bool active);

    // Each saves at once (BibleLibrary::checkReference reads a reference as it's typed);
    // false, with ServiceList's report saying why, when it didn't.
    Q_INVOKABLE bool setReference(const QString &text);
    // As itempassage::chooseTranslation.
    Q_INVOKABLE bool chooseTranslation(const QString &abbrev, bool chosen);
    Q_INVOKABLE bool setLayout(const QString &layout);
    Q_INVOKABLE bool setSlideStart(const QString &verseId, bool startsSlide);
    Q_INVOKABLE bool resetBreaks();
    // The text pasted for `abbrev` (#207), as pasted, for the reading's reference as it is
    // now; empty takes it out.
    Q_INVOKABLE bool setPastedText(const QString &abbrev, const QString &text);
    // What the paste dialog opens with: empty when the text was pasted for other verses, so
    // saving it unchanged can't make it show as these (#210).
    Q_INVOKABLE QString pastedText(const QString &abbrev) const;
    // The reference that text was pasted for, which the paste dialog parses it against while
    // the text is unchanged (#444). Empty when the editor offers no text, or for text from
    // before #210, which the dialog parses against the reading's reference as it changes.
    Q_INVOKABLE QString pastedFor(const QString &abbrev) const;

    // SlideSession: what's shown.
    QString documentId() const override { return itemId(); }
    bool loaded() const override { return m_reading.has_value(); }
    QString title() const override;
    QVariantList previewSlides() const override { return m_slides; }
    QStringList selectedKeys() const override { return m_selected; }
    QString activeSlideKey() const override;
    QVariantList regions() const override;
    double safeAreaX() const override;
    double safeAreaY() const override;
    QString regionId() const override { return m_regionId; }
    void selectRegion(const QString &id) override;
    void selectSlide(const QString &key, bool extend) override;
    void clearSelection() override;

signals:
    void activeChanged();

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
    bool m_active = true;
    bool m_stale = false;   // a reload was skipped while inactive
    QUuid m_itemId;
    // As stored, expanded and rendered; none when it isn't a reading of the open service.
    std::optional<visualis::RenderedItem> m_reading;
    QVariantList m_slides;
    QStringList m_selected;   // slide keys
    QString m_regionId;
};
