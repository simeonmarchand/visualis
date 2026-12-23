#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <optional>
#include <utility>

// The song slides that ⌘A, ⌘-click (#567) and Shift-click (#579) select in Show mode. The slide menu
// changes them together. The selection holds song slides, not tiles, so a slide that's listed twice is
// selected in both places. Nothing here takes a slide live or edits a song.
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
    // Handles a left click on slide `index` of item `item`, counted as they're listed. With ⌘ it toggles
    // the slide, and with Shift it emits rangeRequested. For both it returns true, and the caller must not
    // take the slide live. Any other click ends the selection. The key is "" for a slide that isn't a song
    // slide.
    Q_INVOKABLE bool clicked(const QString &songId, const QString &slideKey, int item, int index, int modifiers);
    // Selects the song slides from the last plain or ⌘-click to this place. Without such a click, it
    // selects just this slide, and the next range starts here. `items` has one list of slide maps per item.
    Q_INVOKABLE void selectTo(const QVariantList &items, int item, int index);
    // Deselects the slides that aren't in `listed`.
    Q_INVOKABLE void keepOnly(const QVariantList &listed);
    Q_INVOKABLE bool contains(const QString &songId, const QString &slideKey) const;
    // The song's selected slide keys, in the order they were listed.
    Q_INVOKABLE QStringList keysOf(const QString &songId) const;
    // Each song's keysOf, by song id.
    Q_INVOKABLE QVariantMap keysBySong() const;

signals:
    void changed();
    // A Shift-click on this place. The view that has the list answers with selectTo.
    void rangeRequested(int item, int index);

private:
    using Slide = std::pair<QString, QString>;   // song id, slide key
    struct Listed {
        QList<Slide> slides;   // each once
        int skipped = 0;
    };
    // Where a slide was clicked. A slide can be listed twice, so the slide alone doesn't say where.
    struct Click {
        Slide slide;
        int item = 0;
        int index = 0;
    };
    static Slide slideOf(const QVariant &map);
    // Where in `listed` the next range starts, or nothing without a click that's still listed. `clicked`
    // is the clicked place, if the list still has it. If the slide has moved, it's found again.
    std::optional<qsizetype> rangeStart(const QVariantList &listed, std::optional<qsizetype> clicked) const;
    static Listed read(const QVariantList &maps);
    void set(const QList<Slide> &slides, int skipped);

    QList<Slide> m_slides;
    QSet<Slide> m_lookup;   // m_slides, since every tile asks contains()
    std::optional<Click> m_lastClick;   // where a range starts
    int m_skipped = 0;
    int m_revision = 0;
};
