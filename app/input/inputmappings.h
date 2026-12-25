#pragma once

#include "input/mappingprofile.h"
#include "library/guardedsetting.h"
#include "midi/midicuelog.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>

class CommandItems;
class Commands;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class Library;
}

// The mapping profiles (#381) that turn keys and MIDI messages into operator commands. The
// Mappings pane in Settings edits them. The library stores the profiles, and a library without
// them has the default profile with the keys Visualis always had. Each computer picks the profile
// it uses, as it picks its MIDI inputs. The model's rows are that profile's mappings.
class InputMappings : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QStringList profileNames READ profileNames NOTIFY profilesChanged)
    // The profile this computer uses, as an index into profileNames.
    Q_PROPERTY(int activeIndex READ activeIndex WRITE setActiveIndex NOTIFY profilesChanged)
    // [{key, command, argument, repeats}] for each key row of the active profile that has a key. The
    // operator window makes a shortcut from each entry. `repeats` says whether the command runs
    // repeatedly while the key is held (#579).
    Q_PROPERTY(QVariantList keyRows READ keyRows NOTIFY mappingsChanged)
    // [{name, title, argument, settable, step}] for every command. `argument` and `settable` are
    // ArgumentInfo's `name` and `settable`. `step` is the result of canBeStep.
    Q_PROPERTY(QVariantList commands READ commands CONSTANT)
    // Why the library's profiles couldn't be read (#610), or "" when they were read. Until they can be
    // read, the default profile is used and its keys work. Every edit is refused, so that none overwrites
    // the stored profiles.
    Q_PROPERTY(QString readProblem READ readProblem NOTIFY profilesChanged)
    // Whether the problem is damage. A backup can bring the profiles back, or startOver replaces them.
    Q_PROPERTY(bool damaged READ damaged NOTIFY profilesChanged)
    // Why the last edit failed, for Settings to show. Empty after a successful edit.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The MIDI row that the next MIDI message fills in (#382), or -1.
    Q_PROPERTY(int learningRow READ learningRow NOTIFY learningChanged)
    // Whether MIDI cues run (#384). The MIDI light in the toolbar turns MIDI off and on. MIDI stays
    // off on this computer until the operator turns it on. While MIDI is off, the cue log still records
    // cues, and learn mode still learns.
    Q_PROPERTY(bool midiEnabled READ midiEnabled WRITE setMidiEnabled NOTIFY midiEnabledChanged)

public:
    enum Role {
        SourceRole = Qt::UserRole + 1,  // "key", "note_on", "program_change" or "control_change"
        KeyRole,
        ChannelRole,
        NumberRole,
        PassRole,                       // "", "number" or "item_and_slide"
        CountFromRole,
        CommandRole,
        ArgumentRole,
        AnyNumberRole,                  // answersAnyNumber
        PassesRole,                     // the pass names allowedPasses gives the row
        // For a goto_song_slide row, the slide it takes live, such as "Song: Chorus, slide 2";
        // otherwise "".
        SlideTextRole,
    };

    explicit InputMappings(SongLibrary *songs, QObject *parent = nullptr);
    // Connects MIDI cues to the app's Commands, so they run the way keys and buttons do.
    static InputMappings *create(QQmlEngine *qml, QJSEngine *);
    // Reads the profiles from the open library. If another program has locked the library, it retries
    // until it can read them.
    void reload();

    const visualis::MappingProfiles &profiles() const { return m_profiles; }
    const visualis::MappingProfile &activeProfile() const { return m_profiles[m_active]; }
    QStringList profileNames() const;
    int activeIndex() const { return m_active; }
    void setActiveIndex(int index);
    QVariantList keyRows() const;
    QVariantList commands() const;
    QString readProblem() const { return m_setting.problem(); }
    bool damaged() const { return m_setting.damaged(); }
    QString report() const { return m_report; }
    int learningRow() const { return m_learningRow; }
    bool midiEnabled() const { return m_midiEnabled; }
    void setMidiEnabled(bool enabled);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Saves each edit at once, without waiting on another program's lock. An edit that can't be
    // made or saved changes nothing, returns false or -1, and puts the reason in `report`.
    // A new profile has the default keys. Each returns the new profile's index and makes it active.
    Q_INVOKABLE int addProfile();
    Q_INVOKABLE int duplicateProfile(int index);
    Q_INVOKABLE bool renameProfile(int index, const QString &name);
    // The last profile can't be removed.
    Q_INVOKABLE bool removeProfile(int index);

    // Replaces damaged profiles, all of them, with the default profile, which this computer then uses (#612).
    // The library keeps the damaged text under another key. If the stored text isn't the damaged text that
    // was shown, it changes nothing and reads the profiles again. Returns false, with the reason in
    // `report`, if it replaced nothing.
    Q_INVOKABLE bool startOver();

    // Adds a row to the active profile and returns its index. The row is a key row with no key
    // yet, or a Note On row for an unused note.
    Q_INVOKABLE int addKeyRow();
    Q_INVOKABLE int addMidiRow();
    Q_INVOKABLE bool removeRow(int row);
    // Changes the row's fields named in `fields`, whose keys are the role names. Changing the
    // command resets an argument the new command doesn't take and supplies one it needs.
    Q_INVOKABLE bool setRow(int row, const QVariantMap &fields);

    // Whether a row of any profile runs the command with the saved item or media asset that has this id.
    // Deleting a macro asks first if one does, and the media delete dialog says so (#607). A bool, or
    // undefined when the profiles couldn't be read. A dialog must tell that from an item no row runs (#610).
    Q_INVOKABLE QVariant runs(const QString &command, const QString &item) const;

    // A slide's hot key (#532) is a key row of the active profile that runs goto_song_slide for
    // the slide. slideHotKey returns the row's key, or "" for none. setSlideHotKey sets the row's
    // key to `key` and adds the row if there's none. When `key` is "", it removes the row. It
    // refuses any key that setRow would refuse, and the report names the command the key already
    // runs. It leaves a MIDI row for the slide alone.
    Q_INVOKABLE QString slideHotKey(const QString &songId, const QString &slideKey) const;
    Q_INVOKABLE bool setSlideHotKey(const QString &songId, const QString &slideKey, const QString &key);

    // Why the operator window can't use `key` for a mapping, because the key already means
    // something there, such as Return, a Cmd combination, Option+Up/Down, or Shift and
    // a letter. Returns "" when the window can use it.
    // Main.qml and AppMenuBar.qml fix these keys; tst_operator checks that the two agree.
    static QString reservedKeyProblem(const QString &key);
    // A key press as a mapping row's key, such as "PgDown" or "Alt+F1"; "" for a modifier alone.
    Q_INVOKABLE static QString keyText(int key, int modifiers);

    // Learn mode (#382). The next Note On, Program Change or Control Change from the MIDI inputs in
    // use sets the MIDI row's message, channel and number, as setRow would. It runs no command.
    // Learning on another row moves learn mode to that row. A message that another row already has
    // as its trigger is refused, as setRow refuses it, and learn mode ends; the report names the
    // message. Returns false for a key row or a missing row.
    Q_INVOKABLE bool learn(int row);
    Q_INVOKABLE void cancelLearn();
    // How long learn mode waits for a message before it ends and reports the timeout. The default is
    // one minute.
    void setLearnTimeout(int ms) { m_learnTimer.setInterval(ms); }

    // Runs the command the active profile maps the message to, through Commands::runCue. In learn
    // mode the message fills in the learning row instead. While MIDI is off (#384) it runs nothing,
    // but learn mode still learns. It then adds the message to the cue log (#383) with what it did.
    void handleMidi(const visualis::MidiMessage &message);

signals:
    void profilesChanged();
    void mappingsChanged();
    void reportChanged();
    void learningChanged();
    void midiEnabledChanged();

private:
    // What a MIDI message did, for the cue log.
    struct CueResult
    {
        MidiCueLog::Outcome outcome;
        QString text;
    };

    // Runs the message's command, or in learn mode fills in the learning row with it.
    CueResult respondTo(const visualis::MidiMessage &message);
    CueResult learnFrom(const visualis::MidiMessage &message);
    // Reads the profiles and shows them, unless the read fails for the same reason as before.
    void read();
    visualis::Library *library() const;
    void setReport(const QString &why);
    bool refuse(const QString &why);
    // Saves `profile` at the end with a new id, named `baseName` or, if that's taken, `baseName`
    // and a number, and makes it active. Returns its index, or -1.
    int appendProfile(visualis::MappingProfile profile, const QString &baseName);
    // Saves `next` to the library. The caller then shows it. If the stored profiles couldn't be read, it
    // reads them again and refuses to save, because `next` was made from the default profile.
    bool write(const visualis::MappingProfiles &next);
    // Why `mapping` can't be row `row` of the active profile; "" when it can.
    QString rowProblem(const visualis::Mapping &mapping, int row) const;
    // Saves `next` as the active profile's rows, then runs `announce`, which shows them in the model.
    bool editRows(const QList<visualis::Mapping> &next, const std::function<void()> &announce);
    void saveActive() const;
    // Takes out each key row that would break the operator window's keys, and warns for each. A
    // row whose key isn't a valid key or is reserved moves to the profile's kept rows. A row whose
    // key an earlier row has is dropped.
    static void dropUnusableKeys(visualis::MappingProfile &profile, QStringList *warnings);
    // Saves `mapping`, already fitted, as row `row`, or refuses it as setRow does.
    bool storeRow(int row, const visualis::Mapping &mapping);
    void setLearningRow(int row);
    // Adds `mapping` at the end of the active profile and returns its row, or -1.
    int appendRow(const visualis::Mapping &mapping);
    // The active profile's key row for the slide's hot key, or -1. A row with a key comes before
    // one with none.
    int slideHotKeyRow(const visualis::SongSlideRef &slide) const;
    // What SlideTextRole shows for a goto_song_slide row, such as "Song: Chorus, slide 2".
    QString songSlideText(const visualis::SongSlideRef &slide) const;
    // The command and argument as the operator reads them, for refusals and the cue log. It
    // matches commandText, except that it names a song slide and a saved item.
    QString describe(const QString &command, const QVariant &argument) const;
    // A row other than `except` with the same key or message as `mapping`, or -1.
    int conflictingRow(const visualis::Mapping &mapping, int except) const;

    QPointer<SongLibrary> m_songs;
    visualis::MappingProfiles m_profiles;
    QJsonArray m_skipped;   // the stored profiles that can't be used, written back with every edit
    GuardedSetting m_setting;
    int m_active = 0;
    QString m_report;
    int m_learningRow = -1;
    QTimer m_learnTimer;
    // Whether this learn skipped Bank Select, so the timeout report doesn't blame the inputs.
    bool m_skippedBankSelect = false;
    QPointer<Commands> m_commands;
    QPointer<CommandItems> m_items;
    QPointer<MidiCueLog> m_cueLog;
    bool m_midiEnabled = true;
};
