#include "ui/settingssearch.h"

#include <QRegularExpression>
#include <QVariantMap>

#include <algorithm>
#include <vector>

namespace {

struct Entry {
    QString title;
    QString tab;
    QString description;
    QString keywords;
};

const std::vector<Entry> &entries()
{
    static const std::vector<Entry> list = {
        {QStringLiteral("Planning Center sign-in"),
         QStringLiteral("Planning Center"),
         QStringLiteral("Connect with a Personal Access Token (Application ID and Secret) to import service plans."),
         QStringLiteral("pco services account login token secret organization test connection sign out")},

        {QStringLiteral("Translations"),
         QStringLiteral("Bibles"),
         QStringLiteral("Choose the default and offline fallback Bible translations."),
         QStringLiteral("bible scripture kjv bsb web lsv bundled verses reading")},
        {QStringLiteral("Install a translation"),
         QStringLiteral("Bibles"),
         QStringLiteral("Add a public domain or openly licensed Bible translation from a file, or remove one."),
         QStringLiteral("ebible usfx language spanish download license scripture")},
        {QStringLiteral("Bible API keys"),
         QStringLiteral("Bibles"),
         QStringLiteral("Save and test API keys for online Bible providers in the Keychain."),
         QStringLiteral("esv csb nlt nkjv api.bible choose translations copyright keychain provider scripture")},

        {QStringLiteral("Outputs & displays"),
         QStringLiteral("Displays"),
         QStringLiteral("Assign displays to Audience, Stage, and Livestream outputs and turn them on or off."),
         QStringLiteral("screens monitors projector mirror identical displays reconnect")},
        {QStringLiteral("Stage template"),
         QStringLiteral("Displays"),
         QStringLiteral("Choose the layout template shown on the stage display."),
         QStringLiteral("stage screen confidence monitor layout")},
        {QStringLiteral("Livestream output"),
         QStringLiteral("Displays"),
         QStringLiteral("Set livestream background (Black or Key Color) and slide text visibility."),
         QStringLiteral("stream broadcast chroma key green screen encoder lower thirds")},
        {QStringLiteral("Show in a Window"),
         QStringLiteral("Displays"),
         QStringLiteral("See what an output shows in a window on this screen."),
         QStringLiteral("preview windowed output rehearse audience stage livestream no display")},
        {QStringLiteral("Mask"),
         QStringLiteral("Displays"),
         QStringLiteral("Keep the edges of the audience or stage output black, for a screen that isn't a full rectangle."),
         QStringLiteral("masks shape rounded corners ellipse round circle projector spill crop edge blanking")},
        {QStringLiteral("Test pattern"),
         QStringLiteral("Displays"),
         QStringLiteral("Check a projector's focus, color and edges, or see which output is on which display."),
         QStringLiteral("identify focus grid color bars gray steps white aspect ratio calibrate")},

        {QStringLiteral("MIDI inputs"),
         QStringLiteral("MIDI"),
         QStringLiteral("Choose which MIDI inputs Visualis listens to from Playback, Ableton, or IAC Driver."),
         QStringLiteral("coremidi audio midi setup virtual destination automation cues")},
        {QStringLiteral("MIDI cue log"),
         QStringLiteral("MIDI"),
         QStringLiteral("Inspect incoming MIDI messages and the commands they ran since launch."),
         QStringLiteral("activity monitor diagnostics cues history")},

        {QStringLiteral("Key & MIDI mappings"),
         QStringLiteral("Mappings"),
         QStringLiteral("Edit mapping profiles, keyboard shortcuts, MIDI Note On / Program / Control Change cues, and Learn."),
         QStringLiteral("hot keys hotkeys bindings commands profile learn keyboard")},

        {QStringLiteral("Song groups & colors"),
         QStringLiteral("Groups"),
         QStringLiteral("Manage church-wide song group names, colors, and Shift hot keys."),
         QStringLiteral("labels verse chorus bridge tag colors hotkeys")},

        {QStringLiteral("Slide labels"),
         QStringLiteral("Labels"),
         QStringLiteral("Manage the labels that mark slides for the operator, each with a name and an optional color."),
         QStringLiteral("blank instrumental repeat spoken word tag colors")},

        {QStringLiteral("Library folder"),
         QStringLiteral("General"),
         QStringLiteral("View or change where songs, services, media, and templates are stored on this Mac."),
         QStringLiteral("library path location database storage directory")},
        {QStringLiteral("Backgrounds & still scaling"),
         QStringLiteral("General"),
         QStringLiteral("Choose whether still image backgrounds Fill (crop) or Fit (bars) the output."),
         QStringLiteral("aspect ratio scale image wallpaper")},
        {QStringLiteral("Church logo"),
         QStringLiteral("General"),
         QStringLiteral("Choose the image shown by Go to Logo (F12 or L)."),
         QStringLiteral("cover branding f12")},
        {QStringLiteral("Song credits & CCLI license"),
         QStringLiteral("General"),
         QStringLiteral("Set the church's CCLI license number shown on lyrics credit lines."),
         QStringLiteral("copyright attribution ccli number")},
        {QStringLiteral("Missing media folders"),
         QStringLiteral("General"),
         QStringLiteral("Add folders to search automatically for missing media files and run Search now."),
         QStringLiteral("locate relink media search preflight")},

        {QStringLiteral("Backup folder"),
         QStringLiteral("Backup"),
         QStringLiteral("Choose a drive or synced cloud folder for Visualis Backups."),
         QStringLiteral("cloud external drive directory location")},
        {QStringLiteral("Backup schedule"),
         QStringLiteral("Backup"),
         QStringLiteral("Set automatic Daily or Weekly backups and how many backups are kept."),
         QStringLiteral("retention automatic copies keep")},
        {QStringLiteral("Back up now"),
         QStringLiteral("Backup"),
         QStringLiteral("Run an immediate backup and see when the last backup completed."),
         QStringLiteral("manual backup snapshot")},
        {QStringLiteral("Restore from backup"),
         QStringLiteral("Backup"),
         QStringLiteral("Restore a previous backup or recover a library that couldn't be opened."),
         QStringLiteral("recover undo before a restore corrupt")},
    };
    return list;
}

} // namespace

QStringList SettingsSearch::tabNames()
{
    return {QStringLiteral("Planning Center"), QStringLiteral("Bibles"), QStringLiteral("Displays"),
            QStringLiteral("MIDI"), QStringLiteral("Mappings"), QStringLiteral("Groups"),
            QStringLiteral("Labels"), QStringLiteral("General"), QStringLiteral("Backup")};
}

QVariantList SettingsSearch::search(const QString &query) const
{
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty())
        return {};

    static const QRegularExpression kWhitespace(QStringLiteral("\\s+"));
    const QStringList words = trimmed.split(kWhitespace, Qt::SkipEmptyParts);
    if (words.isEmpty())
        return {};

    struct Match {
        int rank = 0;   // lower is better: 0 = all words in title/tab, 1 = all words across all fields
        const Entry *entry = nullptr;
    };
    std::vector<Match> matches;
    for (const Entry &e : entries()) {
        const QString heading = e.title + u' ' + e.tab;
        const QString haystack = heading + u' ' + e.description + u' ' + e.keywords;
        const bool allMatch = std::all_of(words.cbegin(), words.cend(),
                                          [&](const QString &w) { return haystack.contains(w, Qt::CaseInsensitive); });
        if (!allMatch)
            continue;
        const bool headingMatch = std::all_of(words.cbegin(), words.cend(),
                                              [&](const QString &w) { return heading.contains(w, Qt::CaseInsensitive); });
        matches.push_back({headingMatch ? 0 : 1, &e});
    }

    std::stable_sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) { return a.rank < b.rank; });

    QVariantList out;
    out.reserve(qsizetype(matches.size()));
    for (const Match &m : matches) {
        out.append(QVariantMap{{QStringLiteral("title"), m.entry->title},
                               {QStringLiteral("tab"), m.entry->tab},
                               {QStringLiteral("description"), m.entry->description}});
    }
    return out;
}
