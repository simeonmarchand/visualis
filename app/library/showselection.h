#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <optional>
#include <utility>

// The song slides that ⌘A, ⌘-click (#567) and Shift-click (#579) select in Show mode. The slide menu
// changes all of them at once. The selection holds song slides, not tiles, so a slide that is listed
// twice is selected in both places. Nothing here takes a slide live or edits a song.
class ShowSelection : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int songCount READ songCount NOTIFY changed)
    // The songs' ids, in the order their slides are listed.
    Q_PROPERTY(QStringList songIds READ songIds NOTIFY changed)
    // How many slides the last selectAll or selectTo left out because they aren't song slides.
    Q_PROPERTY(int skipped READ skipped NOTIFY changed)
    // Increases by one with each change. A binding that calls contains() reads it first, so that the
    // binding runs again after a change.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    using QObject::QObject;

    int count() const { return int(m_slides.size()); }
    int songCount() const { return int(songIds().size()); }
    QStringList songIds() const;
    int skipped() const { return m_skipped; }
    int revision() const { return m_revision; }

    // Both lists hold slide maps from ServiceList::slidesFor or SongLibrary::selectedSlides. The first
    // call selects the slides of `current`. The second call selects the slides of `everything`. If
    // `current` has no song slides, the first call does that instead.
    Q_INVOKABLE void selectAll(const QVariantList &current, const QVariantList &everything);
    // Selects the slide, or deselects it if it's already selected.
    Q_INVOKABLE void toggle(const QString &songId, const QString &slideKey);
    Q_INVOKABLE void clear();
    // Also forgets the last click, so the next range doesn't start there.
    Q_INVOKABLE void reset();
    // Handles a left click on slide `index` of the item `itemId`, which is "" for a library song. `index`
    // counts in listed order. A ⌘-click toggles the slide. A Shift-click emits rangeRequested. Both return
    // true, and then the caller must not take the slide live. Any other click ends the selection. The key
    // is "" for a slide that isn't a song slide.
    Q_INVOKABLE bool clicked(const QString &songId, const QString &slideKey, const QString &itemId, int index, int modifiers);
    // Selects the song slides from the last plain click or ⌘-click to this place. If there was no such
    // click, it selects only this slide, and the next range starts here. `items` has one list of slide
    // maps for each of `itemIds`.
    Q_INVOKABLE void selectTo(const QStringList &itemIds, const QVariantList &items, const QString &itemId, int index);
    // Deselects the slides that aren't in `listed`.
    Q_INVOKABLE void keepOnly(const QVariantList &listed);
    Q_INVOKABLE bool contains(const QString &songId, const QString &slideKey) const;
    // The song's selected slide keys, in the order they were listed.
    Q_INVOKABLE QStringList keysOf(const QString &songId) const;
    // Each song's keysOf, by song id.
    Q_INVOKABLE QVariantMap keysBySong() const;

signals:
    void changed();
    // Emitted for a Shift-click on this place. The view that has the list responds by calling selectTo.
    void rangeRequested(const QString &itemId, int index);

private:
    using Slide = std::pair<QString, QString>;   // song id, slide key
    struct Listed {
        QList<Slide> slides;   // each once
        int skipped = 0;
    };
    // Where a slide was clicked. A slide can be listed twice, so the slide alone doesn't identify the
    // place.
    struct Click {
        Slide slide;
        QString itemId;
        int index = 0;
    };
    static Slide slideOf(const QVariant &map);
    // The slides of one item in a list of every item's slides.
    struct Span {
        qsizetype first = 0;
        qsizetype count = 0;
    };
    // Returns where in `listed` the next range starts, or nothing if no clicked slide is still listed. If
    // the slide has moved, this finds its new place, the one closest to the click. It looks only in the
    // clicked item, because the same song can be listed again. If that item is gone, it takes the slide's
    // first place in the whole list.
    std::optional<qsizetype> rangeStart(const QVariantList &listed, const QHash<QString, Span> &spans) const;
    static Listed read(const QVariantList &maps);
    void set(const QList<Slide> &slides, int skipped);

    QList<Slide> m_slides;
    QSet<Slide> m_lookup;   // m_slides, since every tile asks contains()
    std::optional<Click> m_lastClick;   // where a range starts
    int m_skipped = 0;
    int m_revision = 0;
};
