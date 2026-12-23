#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <utility>

// The song slides that ⌘A and ⌘-click select in Show mode (#567). The slide menu changes them
// together. The selection holds song slides, not tiles, so a slide that's listed twice is selected in
// both places. Nothing here takes a slide live or edits a song.
class ShowSelection : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int songCount READ songCount NOTIFY changed)
    // The songs' ids, in the order their slides are listed.
    Q_PROPERTY(QStringList songIds READ songIds NOTIFY changed)
    // How many slides the last selectAll left out because they aren't song slides.
    Q_PROPERTY(int skipped READ skipped NOTIFY changed)
    // Increases by one with each change. A binding that calls contains() reads it first, so that the
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    using QObject::QObject;

    int count() const { return int(m_slides.size()); }
    int songCount() const { return int(songIds().size()); }
    QStringList songIds() const;
    int skipped() const { return m_skipped; }
    int revision() const { return m_revision; }

    // binding runs again after a change.
    // Both lists hold slide maps from ServiceList::slidesFor or SongLibrary::selectedSlides. The first
    // call selects the slides of `current`. The second call selects the slides of `everything`. If
    // `current` has no song slides, the first call does that instead.
    Q_INVOKABLE void selectAll(const QVariantList &current, const QVariantList &everything);
    // Selects the slide, or deselects it if it's already selected.
    Q_INVOKABLE void toggle(const QString &songId, const QString &slideKey);
    Q_INVOKABLE void clear();
    // Handles a left click on a slide. With ⌘ it toggles the slide and returns true, and the caller must
    // not take the slide live. Any other click ends the selection. The key is "" for a slide that isn't a
    // song slide.
    Q_INVOKABLE bool clicked(const QString &songId, const QString &slideKey, int modifiers);
    // Deselects the slides that aren't in `listed`.
    Q_INVOKABLE void keepOnly(const QVariantList &listed);
    Q_INVOKABLE bool contains(const QString &songId, const QString &slideKey) const;
    // The song's selected slide keys, in the order they were listed.
    Q_INVOKABLE QStringList keysOf(const QString &songId) const;
    // Each song's keysOf, by song id.
    Q_INVOKABLE QVariantMap keysBySong() const;

signals:
    void changed();

private:
    using Slide = std::pair<QString, QString>;   // song id, slide key
    struct Listed {
        QList<Slide> slides;   // each once
        int skipped = 0;
    };
    static Listed read(const QVariantList &maps);
    void set(const QList<Slide> &slides, int skipped);

    QList<Slide> m_slides;
    QSet<Slide> m_lookup;   // m_slides, since every tile asks contains()
    int m_skipped = 0;
    int m_revision = 0;
};
