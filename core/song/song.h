#pragma once

#include "media/backgroundref.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <array>
#include <utility>

namespace visualis {

// A labeled, colored block of slides: what ProPresenter calls a group (plan 5.2 "Groups").
struct Group {
    QUuid id;
    QString label;        // "Verse 1", "Chorus"; may be empty
    QString color;        // "#rrggbb", or empty for no color
    QStringList slides;   // one entry per slide; an empty string is a blank slide (Intro, Interlude)
    // Per-slide template overrides (template/overrides.h), parallel to `slides`; {} for none.
    // SongStore and songjson fit it to exactly as long as `slides`, and applyLyricsText remaps
    // it when the text changes. Why it isn't a slide struct: docs/adr/0002.
    QList<QJsonObject> slideOverrides;
    // The background when one of its slides goes live (#99), unless the service item sets
    // one. Null means the song's default applies. It is a media asset or a solid color (#399).
    BackgroundRef defaultBackground;
    // Text for the template's regions other than the slides' own (#205), by region id, as Qt
    // StyledText: a scripture slide's "reference" and "attribution", and its passage with
    // markup as "main" (the slides keep it plain, for the stage and the grids). Only
    // scripture's songs have it, made fresh each time; SongStore doesn't store it.
    QHash<QString, QString> regionText;
    // A presentation slide's image (#345), parallel to `slides`. Each entry is an absolute path
    // inside the media folder, or empty. Only songs from presentationSong have images, and
    // presentationSong builds them from the library each time. The journal saves them. SongStore
    // doesn't store them, so a song read from a file can't bring an image into the library.
    QStringList slideImages;

    // Overrides compare as fitted to the slides: a missing entry is the same as {}.
    bool operator==(const Group &other) const;

    QJsonObject slideOverride(qsizetype slide) const { return slideOverrides.value(slide); }
    // One override per slide: pads with {} or drops the extras.
    void fitSlideOverrides() { slideOverrides.resize(slides.size()); }
};

// An order to play a song's groups in. A group may appear more than once.
struct Arrangement {
    QUuid id;
    QString name;
    QList<QUuid> sequence;       // group ids
    QString pcoArrangementId;    // Planning Center link, if imported

    bool operator==(const Arrangement &) const = default;
};

// Optional. A church that doesn't use CCLI leaves these empty (plan 5.2).
struct Credits {
    QString ccliNumber;
    QString authors;
    QString copyright;
    // The other song details ProPresenter keeps (#403). Planning Center has none of them.
    QString artist;
    QString album;
    QString publisher;
    QString year;       // text, as typed: "1779", "c. 1779"

    bool operator==(const Credits &) const = default;
};

// Lists each credit field by the name that song files and the editor's QML use. Both loop
// over this list. SongStore names its own snake_case columns separately.
inline constexpr std::array<std::pair<const char *, QString Credits::*>, 7> kCreditFields{{
    {"ccliNumber", &Credits::ccliNumber},
    {"authors", &Credits::authors},
    {"copyright", &Credits::copyright},
    {"artist", &Credits::artist},
    {"album", &Credits::album},
    {"publisher", &Credits::publisher},
    {"year", &Credits::year},
}};

// The credit line that a lyrics template's credit region shows (#362, plan 7.1). It lists the
// title and authors, the copyright, then the CCLI song number with the church's CCLI license
// number. Each part appears only when the song has it, and each takes one line. The license
// appears only with a song number, since it covers CCLI's songs. The line is empty when the
// song has no authors, copyright or number.
QString creditLine(const QString &title, const Credits &credits, const QString &ccliLicense);

struct Song {
    QUuid id;                       // null until first saved
    QString title;
    Credits credits;
    QString pcoSongId;              // Planning Center link, if imported
    QList<Group> groups;            // in display order
    QList<Arrangement> arrangements;
    QUuid defaultArrangement;       // null: the first arrangement, or groups in order
    QUuid defaultTemplate;          // null: the built-in for the kind (plan 5.2)
    // The background its slides carry (#99), a media asset or a solid color (#399). When it is null,
    // the slides leave the live background unchanged.
    BackgroundRef defaultBackground;
    QUuid artwork;                  // media asset (an image) for the song's album art (#403); null: none
    QDateTime created;              // set by SongStore, UTC
    QDateTime updated;

    bool operator==(const Song &) const = default;

    const Group *group(const QUuid &id) const;
    Group *group(const QUuid &id);
    const Arrangement *arrangement(const QUuid &id) const;

    // Removes a group and every arrangement step that uses it.
    void removeGroup(const QUuid &id);

    // The group ids to play, in order: the given arrangement, else the default arrangement,
    // else the first one, else every group in display order (songs with no arrangement).
    QList<QUuid> playOrder(const QUuid &arrangement = {}) const;
};

// True if the songs match apart from the created and updated fields, which SongStore sets on
// save. An editor uses this to tell an edit from a save (#404).
bool sameContent(const Song &a, const Song &b);
// Copies the fields SongStore sets on save from `from` to `to`.
void keepStoreFields(Song &to, const Song &from);

} // namespace visualis
