#include "library/songeditor.h"
#include "library/cclilicense.h"
#include "library/grouplibrary.h"
#include "library/medialibrary.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "song/songlimits.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "library/library.h"
#include "live/airguard.h"
#include "live/livestate.h"
#include "live/slidelabel.h"
#include "song/slidelist.h"
#include "song/songtext.h"
#include "template/overrides.h"

#include <QCryptographicHash>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <functional>

#include "otherprogram.h"
#include "menuhelpers.h"
#include "quickitems.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

// Changes the title of song `id` in the closed library in `folder`, as restoring a backup with an
// older version of the song would.
bool retitle(const QString &folder, const QUuid &id, const QString &title)
{
    OtherProgram program(folder);
    QSqlQuery q(program.database());
    q.prepare(QStringLiteral("UPDATE song SET title = ? WHERE id = ?"));
    q.addBindValue(title);
    q.addBindValue(id.toString(QUuid::WithoutBraces));
    return q.exec() && q.numRowsAffected() == 1;
}

const char *kLyrics =
    "Intro\n\nVerse 1\nAmazing grace how sweet the sound\nThat saved a wretch like me\n\n"
    "Chorus\nMy chains are gone\nI've been set free\n\nVerse 1\n\nChorus\n";   // V1 C V1 C

QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

QStringList strings(const QVariantList &list, const char *key)
{
    QStringList out;
    for (const QVariant &v : list)
        out << v.toMap().value(key).toString();
    return out;
}

} // namespace

class SongEditorTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        m_templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        m_editor.reset(qobject_cast<SongEditor *>(component.create()));
        QVERIFY2(m_editor, qPrintable(component.errorString()));
        m_editor->setSongId(m_songs->selectedId());
    }

    void cleanup()
    {
        m_editor.reset();
        m_engine.reset();
    }

    void loadsTheSong()
    {
        QVERIFY(m_editor->loaded());
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QCOMPARE(strings(m_editor->groups(), "label"), (QStringList{"Intro", "Verse 1", "Chorus"}));
        QVERIFY(m_editor->lyrics().startsWith("[Intro]\n\n[Verse 1]\nAmazing grace"));
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Intro", "Verse 1", "Chorus", "Verse 1", "Chorus"}));
        QCOMPARE(m_editor->previewSlides().size(), 5);
    }

    // For #266, opening a library moves groups still in an old default color to the new palette.
    void openingALibraryRemapsOldGroupColors()
    {
        const QString folder = m_dir.filePath(QStringLiteral("old-palette"));
        Song s;
        s.title = QStringLiteral("Old Palette");
        s.groups = {Group{QUuid::createUuid(), QStringLiteral("Chorus"), QStringLiteral("#cc004f"), {"a"}}};
        {
            auto lib = Library::open(folder).library;
            QVERIFY(lib);
            QVERIFY(SongStore(*lib).saveAlone(s, Library::Transaction::Lock::Wait).ok);
        }
        m_editor.reset();
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(SongStore(*m_songs->library()).load(s.id)->groups[0].color, QStringLiteral("#E05263"));
    }

    // The title field and the slide strip follow the song that opens (#256).
    void anotherSongsTitleIsSignalled()
    {
        QSignalSpy retitled(m_editor.get(), &SlideSession::titleChanged);
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        m_editor->setSongId(m_songs->selectedId());
        QCOMPARE(m_editor->title(), QStringLiteral("Be Thou My Vision"));
        QCOMPARE(retitled.count(), 1);
    }

    void lyricEditsSaveAtOnceAndKeepTheArrangement()
    {
        QString text = m_editor->lyrics();
        text.replace("set free", "set free, my God my Savior");
        m_editor->applyLyrics(text);
        QVERIFY(m_editor->error().isEmpty());
        const Song saved = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QCOMPARE(saved.groups[2].slides[0], QStringLiteral("My chains are gone\nI've been set free, my God my Savior"));
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Intro", "Verse 1", "Chorus", "Verse 1", "Chorus"}));
        // The operator window's grid shows the edit too.
        QVERIFY(strings(m_songs->selectedSlides(), "text").contains("My chains are gone\nI've been set free, my God my Savior"));
    }

    // #185: Reflow shows each group once, in the song's group order, whatever the arrangement
    // repeats; a group's slides share their keys with the arrangement's preview.
    void groupSlidesShowEachGroupOnce()
    {
        const QVariantList once = m_editor->groupSlides();
        QCOMPARE(strings(once, "groupLabel"), (QStringList{"Intro", "Verse 1", "Chorus"}));
        QCOMPARE(strings(once, "text")[2], QStringLiteral("My chains are gone\nI've been set free"));
        QCOMPARE(strings(once, "key")[2], strings(m_editor->previewSlides(), "key")[2]);

        // The arrangement shown in Edit doesn't change it.
        m_editor->selectArrangement(m_editor->addArrangement("Chorus twice"));
        const QString chorusId = strings(m_editor->groups(), "id")[2];
        m_editor->addStep(chorusId);
        m_editor->addStep(chorusId);
        QCOMPARE(strings(m_editor->groupSlides(), "groupLabel"), (QStringList{"Intro", "Verse 1", "Chorus"}));
    }

    // Editing the Chorus once in Reflow's text changes every place the arrangement plays it.
    void editingAGroupOnceChangesEveryRepeat()
    {
        m_editor->applyLyrics(m_editor->lyrics().replace("set free", "set free!"));
        QCOMPARE(strings(m_editor->groupSlides(), "text")[2], QStringLiteral("My chains are gone\nI've been set free!"));
        const QStringList played = strings(m_editor->previewSlides(), "text");
        QCOMPARE(played.size(), 5);
        QCOMPARE(played[2], QStringLiteral("My chains are gone\nI've been set free!"));
        QCOMPARE(played[4], QStringLiteral("My chains are gone\nI've been set free!"));
    }

    // The text cursor names a slide by the same key, for the preview to follow.
    void slideKeyAtFollowsTheCursor()
    {
        const QString text = m_editor->lyrics();
        const QStringList keys = strings(m_editor->groupSlides(), "key");
        QCOMPARE(m_editor->slideKeyAt(text, int(text.indexOf("[Intro]"))), keys[0]);
        QCOMPARE(m_editor->slideKeyAt(text, int(text.indexOf("That saved"))), keys[1]);
        QCOMPARE(m_editor->slideKeyAt(text, int(text.size())), keys[2]);
        // A group typed but not yet applied has no slide to show.
        const QString typed = text + "\n\n[Bridge]\nnew";
        QCOMPARE(m_editor->slideKeyAt(typed, int(typed.size())), QString());
        // Nor one typed in the middle: it isn't the group that's there now (the Chorus).
        const QString inserted = QString(text).replace("[Chorus]", "[Bridge]\nnew\n\n[Chorus]");
        QCOMPARE(m_editor->slideKeyAt(inserted, int(inserted.indexOf("new"))), QString());
    }

    // Reflow puts the live mark where the slide's block starts (#578). A group's first slide starts at its header.
    void slideStartFindsTheSlidesBlock()
    {
        const QString text = m_editor->lyrics();
        const QStringList keys = strings(m_editor->groupSlides(), "key");
        QCOMPARE(m_editor->slideStart(text, keys[0]), int(text.indexOf("[Intro]")));
        QCOMPARE(m_editor->slideStart(text, keys[2]), int(text.indexOf("[Chorus]")));
        for (const QString &key : keys)
            QCOMPARE(m_editor->slideKeyAt(text, m_editor->slideStart(text, key)), key);
        QCOMPARE(m_editor->slideStart(text, QString()), -1);
        QCOMPARE(m_editor->slideStart(text, QUuid::createUuid().toString(QUuid::WithoutBraces) + "/0"), -1);
        QCOMPARE(m_editor->slideStart(QString(), keys[0]), -1);
        // Lines typed above the block move its start down, even before they are applied.
        const QString typed = QString(text).replace("[Intro]", "[Intro]\nnew line");
        QCOMPARE(m_editor->slideStart(typed, keys[2]), int(typed.indexOf("[Chorus]")));
        // Until a slide typed in the same group is applied, the group's keys can name different slides.
        const QString split = QString(text).replace("That saved", "new slide\n\nThat saved");
        QCOMPARE(m_editor->slideStart(split, keys[1]), -1);
        QCOMPARE(m_editor->slideStart(split, keys[2]), int(split.indexOf("[Chorus]")));
        // Nor can a group be told from one typed above it with the same label, until that is applied.
        const QString twice = QString(text).replace("[Chorus]", "[Chorus]\nnew\n\n[Chorus]");
        QCOMPARE(m_editor->slideStart(twice, keys[2]), -1);
    }

    void titleAndCreditsSave()
    {
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        m_editor->setCredits({{"ccliNumber", "4768151"}, {"authors", "Chris Tomlin, Louie Giglio, John Newton"},
                              {"copyright", "Public Domain"}, {"artist", " Chris Tomlin "}, {"album", "See the Morning"},
                              {"publisher", "worshiptogether.com songs"}, {"year", "2006"}});
        QCOMPARE(strings(m_songs->songs(), "title"), QStringList{"Amazing Grace (My Chains Are Gone)"});
        const Song saved = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QCOMPARE(saved.credits.ccliNumber, QStringLiteral("4768151"));
        QCOMPARE(saved.credits.artist, QStringLiteral("Chris Tomlin"));   // trimmed
        QCOMPARE(saved.credits.album, QStringLiteral("See the Morning"));
        QCOMPARE(saved.credits.publisher, QStringLiteral("worshiptogether.com songs"));
        QCOMPARE(saved.credits.year, QStringLiteral("2006"));
        QCOMPARE(m_editor->credits().value("artist").toString(), QStringLiteral("Chris Tomlin"));
        QCOMPARE(m_editor->credits().value("year").toString(), QStringLiteral("2006"));
        QCOMPARE(m_editor->credits().size(), 7);   // every field, so QML reads the map it writes
        m_editor->setTitle("   ");   // a title can't be emptied
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace (My Chains Are Gone)"));
    }

    // #403: a field left out of the map keeps its value. A field given as "" is cleared.
    void setCreditsChangesOnlyTheFieldsGiven()
    {
        m_editor->setCredits({{"artist", "Chris Tomlin"}, {"year", "2006"}});
        QSignalSpy reset(m_editor.get(), &SongEditor::fieldsReset);
        m_editor->setCredits({{"year", ""}});
        QCOMPARE(reset.count(), 1);
        const Song saved = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QCOMPARE(saved.credits.artist, QStringLiteral("Chris Tomlin"));
        QCOMPARE(saved.credits.year, QString());
        m_editor->setCredits({{"artist", "Chris Tomlin"}});   // no change, no reset
        QCOMPARE(reset.count(), 1);
    }

    // #403 thermo: a misspelled key from QML would discard what the user typed, so setCredits
    // logs the key.
    void setCreditsWarnsOfAnUnknownField()
    {
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("unknown song detail \"artst\""));
        m_editor->setCredits({{"artst", "Chris Tomlin"}, {"year", "2006"}});
        const Song saved = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QCOMPARE(saved.credits.year, QStringLiteral("2006"));   // the known fields still save
    }

    // #403: the artwork is a media asset id and saves immediately. Setting "" clears it.
    void artworkIsSetAndCleared()
    {
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QUuid songId = QUuid::fromString(m_editor->songId());
        m_editor->setArtworkId(asset);
        QCOMPARE(m_editor->artworkId(), asset);
        QCOMPARE(m_songs->loadSong(songId)->artwork, QUuid::fromString(asset));
        m_editor->setArtworkId("");
        QCOMPARE(m_editor->artworkId(), QString());
        QVERIFY(m_songs->loadSong(songId)->artwork.isNull());
    }

    void renamingAGroupUpdatesTheTextAndKeepsItsPlaces()
    {
        QSignalSpy reset(m_editor.get(), &SongEditor::lyricsReset);
        const QString chorusId = strings(m_editor->groups(), "id")[2];
        m_editor->renameGroup(chorusId, "Refrain");
        QCOMPARE(reset.count(), 1);
        QVERIFY(m_editor->lyrics().contains("[Refrain]"));
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Intro", "Verse 1", "Refrain", "Verse 1", "Refrain"}));
        m_editor->setGroupColor(chorusId, "#123456");
        QCOMPARE(m_songs->loadSong(QUuid::fromString(m_editor->songId()))->group(QUuid::fromString(chorusId))->color,
                 QStringLiteral("#123456"));
    }

    // #403: the Song tab's artwork button offers only images, saves the choice, and shows its
    // thumbnail until the image is deleted.
    void artworkIsPickedFromImagesInTheSongTab()
    {
        // A video saved as a row, then an image imported, which loads both into the library.
        const QString hash = QCryptographicHash::hash("Sunrise.mp4", QCryptographicHash::Sha256).toHex();
        MediaAsset video{{}, hash, mediaFileFor(hash, "mp4"), "Sunrise.mp4", MediaAsset::Kind::Video, 8, 8, 0, 0, {}, {}};
        QVERIFY(MediaStore(*m_songs->library()).save(video).ok);
        QTemporaryDir in;
        QImage cover(64, 48, QImage::Format_RGB32);
        cover.fill(Qt::blue);
        QVERIFY(cover.save(in.filePath("Cover.png")));
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QSignalSpy imported(media, &MediaLibrary::importFinished);
        QVERIFY(media->importFiles({QUrl::fromLocalFile(in.filePath("Cover.png"))}));
        QTRY_COMPARE_WITH_TIMEOUT(imported.count(), 1, 30'000);
        QCOMPARE(media->assets().size(), 2);
        const QString imageId = media->assets()[0].toMap().value("id").toString();   // by name: Cover first

        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        SongEditor *windowEditor = session(main);
        QQuickItem *button = findItem(editView, "songArtwork");
        QQuickItem *thumb = findItem(editView, "songArtworkThumbnail");
        auto *picker = main->findChild<QObject *>("songArtworkPicker");
        auto *backgroundPicker = main->findChild<QObject *>("slideEditorBackgroundPicker");
        QVERIFY(windowEditor && button && thumb && picker && backgroundPicker);
        QCOMPARE(button->property("text").toString(), QStringLiteral("Choose artwork…"));
        QVERIFY(!thumb->isVisible());

        // The artwork picker lists the image only; the background picker lists both.
        const auto choices = [](QObject *popup) {
            QQuickItem *grid = findItem(popup->property("contentItem").value<QQuickItem *>(), "backgroundChoices");
            return grid ? grid->property("count").toInt() : -1;
        };
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(picker->property("opened").toBool());
        QCOMPARE(choices(picker), 1);
        QCOMPARE(choices(backgroundPicker), 2);

        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, imageId)));
        QCOMPARE(windowEditor->artworkId(), imageId);
        QCOMPARE(m_songs->loadSong(QUuid::fromString(windowEditor->songId()))->artwork, QUuid::fromString(imageId));
        QCOMPARE(button->property("text").toString(), QStringLiteral("Change artwork…"));
        QTRY_VERIFY(thumb->isVisible());

        // Deleting the image is seen at once, through MediaLibrary.revision.
        QVERIFY(media->removeAsset(imageId));
        QTRY_COMPARE(button->property("text").toString(), QStringLiteral("Artwork missing: choose…"));
        QVERIFY(!thumb->isVisible());
    }

    // #403 review: what was typed in a detail is saved when the artwork picker opens: the
    // picker takes focus, which finishes the edit.
    void typedDetailsAreSavedBeforePickingArtwork()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        SongEditor *windowEditor = session(main);
        auto *artist = findItem(editView, "songArtist");
        QQuickItem *button = findItem(editView, "songArtwork");
        QVERIFY(windowEditor && artist && button);
        artist->forceActiveFocus();
        QVERIFY(artist->hasActiveFocus());
        for (const char key : {'T', 'y', 'p', 'e', 'd'})
            QTest::keyClick(main, key);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(m_songs->loadSong(QUuid::fromString(windowEditor->songId()))->credits.artist, QStringLiteral("Typed"));
    }

    // #99: the song's and a group's default backgrounds save at once; "" clears them.
    void backgroundsAreSetOnTheSongAndItsGroups()
    {
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString chorusId = strings(m_editor->groups(), "id")[2];
        const QUuid songId = QUuid::fromString(m_editor->songId());
        m_editor->setBackgroundId(asset);
        m_editor->setGroupBackground(chorusId, asset);
        QCOMPARE(m_editor->backgroundId(), asset);
        QCOMPARE(strings(m_editor->groups(), "backgroundId")[2], asset);
        QCOMPARE(strings(m_editor->groups(), "backgroundId")[0], QString());
        QCOMPARE(m_songs->loadSong(songId)->defaultBackground.mediaAsset(), QUuid::fromString(asset));
        QCOMPARE(m_songs->loadSong(songId)->group(QUuid::fromString(chorusId))->defaultBackground.mediaAsset(), QUuid::fromString(asset));

        m_editor->setBackgroundId("");
        m_editor->setGroupBackground(chorusId, "");
        QVERIFY(m_songs->loadSong(songId)->defaultBackground.isNull());
        QVERIFY(m_songs->loadSong(songId)->group(QUuid::fromString(chorusId))->defaultBackground.isNull());
    }

    // A solid color (#399) is set on the song, a group and a slide the same way as an asset,
    // using the "#RRGGBB" string the picker returns.
    void aSolidColorIsSetOnTheSongItsGroupsAndASlide()
    {
        const QString chorusId = strings(m_editor->groups(), "id")[2];
        const QUuid songId = QUuid::fromString(m_editor->songId());
        m_editor->setBackgroundId("#336699");
        m_editor->setGroupBackground(chorusId, "#cc0000");
        QCOMPARE(m_editor->backgroundId(), QStringLiteral("#336699"));
        QCOMPARE(strings(m_editor->groups(), "backgroundId")[2], QStringLiteral("#CC0000"));
        QCOMPARE(m_songs->loadSong(songId)->defaultBackground, BackgroundRef::solid("#336699"));
        QCOMPARE(m_songs->loadSong(songId)->group(QUuid::fromString(chorusId))->defaultBackground,
                 BackgroundRef::solid("#CC0000"));

        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideBackground("#FFFFFF");
        QCOMPARE(m_editor->slideBackgroundId(), QStringLiteral("#FFFFFF"));
        QCOMPARE(previewSlide(1)["backgroundId"].toString(), QStringLiteral("#FFFFFF"));

        // Something that isn't a background changes nothing, so it never clears a saved background.
        m_editor->setBackgroundId("#bad");
        m_editor->setGroupBackground(chorusId, "#bad");
        m_editor->setSlideBackground("#bad");
        QCOMPARE(m_editor->backgroundId(), QStringLiteral("#336699"));
        QCOMPARE(strings(m_editor->groups(), "backgroundId")[2], QStringLiteral("#CC0000"));
        QCOMPARE(m_editor->slideBackgroundId(), QStringLiteral("#FFFFFF"));
        QVERIFY(m_editor->flush());
    }

    // PR #127 review: picking a background mid-service never waits on another program's lock.
    // The pick stays in the editor and saves when the library is free.
    void aBusyLibraryKeepsTheBackgroundsAndSavesThemLater()
    {
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString chorusId = strings(m_editor->groups(), "id")[2];
        const QUuid songId = QUuid::fromString(m_editor->songId());
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            m_editor->setBackgroundId(asset);
            m_editor->setGroupBackground(chorusId, asset);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QCOMPARE(m_editor->backgroundId(), asset);
            QCOMPARE(strings(m_editor->groups(), "backgroundId")[2], asset);
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(m_songs->loadSong(songId)->defaultBackground, BackgroundRef::media(QUuid::fromString(asset)));
        QCOMPARE(m_songs->loadSong(songId)->group(QUuid::fromString(chorusId))->defaultBackground.mediaAsset(), QUuid::fromString(asset));
        QVERIFY(m_editor->error().isEmpty());
    }

    // Leaving Reflow applies lyrics still waiting for the typing pause, then flushes (#158). When
    // another program holds the library, neither step waits. The lyrics stay and save once the
    // library is free.
    void aBusyLibraryKeepsTypedLyricsAndSavesThemLater()
    {
        const QUuid songId = QUuid::fromString(m_editor->songId());
        const QString typed = m_editor->lyrics().replace("My chains are gone", "Typed");
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            m_editor->applyLyrics(typed);
            QVERIFY(!m_editor->flush());
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QCOMPARE(m_editor->lyrics(), typed);
            QVERIFY(!lyricsText(*m_songs->loadSong(songId)).contains("Typed"));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY(lyricsText(*m_songs->loadSong(songId)).contains("Typed"));
        QVERIFY(m_editor->error().isEmpty());
    }

    // Thermo: a song picked while a busy save is pending opens once that save lands.
    void aSongPickedDuringABusySaveOpensWhenItLands()
    {
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QUuid first = QUuid::fromString(m_editor->songId());
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        const QString other = m_songs->selectedId();
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(asset);
            m_editor->setSongId(other);
            QCOMPARE(m_editor->songId(), first.toString(QUuid::WithoutBraces));   // stays until it saves
            QVERIFY(program.releaseLock());
        }
        QTRY_COMPARE(m_editor->songId(), other);
        QCOMPARE(m_songs->loadSong(first)->defaultBackground.mediaAsset(), QUuid::fromString(asset));
        QVERIFY(m_editor->error().isEmpty());
    }

    // Thermo: a save refused while a pick waits keeps the editor on the song, with the reason.
    void aSaveRefusedWhileAPickWaitsKeepsTheSongAndItsError()
    {
        const QUuid first = QUuid::fromString(m_editor->songId());
        const QString tooLong = m_editor->lyrics().replace("My chains are gone", QString(songlimits::kCharactersPerSlide + 1, 'a'));
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            m_editor->setSongId(m_songs->selectedId());
            m_editor->applyLyrics(tooLong);   // still busy; refused once the library is free
            QVERIFY(program.releaseLock());
        }
        QTRY_VERIFY2(m_editor->error().contains("characters"), qPrintable(m_editor->error()));
        QTest::qWait(4 * SongEditor::kSaveDelayMs);
        QCOMPARE(m_editor->songId(), first.toString(QUuid::WithoutBraces));
        QVERIFY2(m_editor->error().contains("characters"), qPrintable(m_editor->error()));
    }

    // Thermo, Codex: typing not yet applied while a pick waits survives the busy save's retries
    // and is saved before the picked song opens on its own. The views hold typed text until
    // fieldsReset, titleChanged or lyricsReset, and apply it on leavingDocument.
    void typingWhileAPickWaitsIsSavedFirst()
    {
        const QString first = m_editor->songId();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        const QString other = m_songs->selectedId();
        QString typed;   // what a view holds and applies on leavingDocument
        QObject view;
        const auto clearTyped = [&] { typed.clear(); };   // a view's text follows a reset
        connect(m_editor.get(), &SongEditor::fieldsReset, &view, clearTyped);
        connect(m_editor.get(), &SongEditor::titleChanged, &view, clearTyped);
        connect(m_editor.get(), &SongEditor::lyricsReset, &view, clearTyped);
        connect(m_editor.get(), &SongEditor::leavingDocument, &view, [&] {
            const QString t = std::exchange(typed, QString());   // applying signals a reset too
            if (t.isEmpty())
                return;
            m_editor->setTitle(t);
            m_editor->setCredits({{"artist", t}});
            m_editor->applyLyrics(m_editor->lyrics().replace("My chains are gone", t));
        });
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            m_editor->setSongId(other);
            QCOMPARE(m_editor->songId(), first);
            // Lyrics a typing pause applies while the pick waits, then typing not yet applied.
            m_editor->applyLyrics(m_editor->lyrics().replace("That saved a wretch like me", "Paused"));
            typed = QStringLiteral("Typed");
            QSignalSpy retries(m_editor.get(), &SongEditor::changed);
            QTRY_VERIFY(retries.count() >= 1);   // past a backed-off retry
            QCOMPARE(m_editor->songId(), first);
            QVERIFY(program.releaseLock());
        }
        QTRY_COMPARE(m_editor->songId(), other);   // a retry saves, then the pick opens
        const Song saved = *m_songs->loadSong(QUuid::fromString(first));
        QCOMPARE(saved.title, QStringLiteral("Typed"));
        QCOMPARE(saved.credits.artist, QStringLiteral("Typed"));
        QVERIFY2(lyricsText(saved).contains("Typed") && lyricsText(saved).contains("Paused"), qPrintable(lyricsText(saved)));
    }

    // Leaving a song applies the typed text that each field hasn't applied yet: the Song tab's
    // details in Edit and the lyrics in Reflow. Until then, a changed signal, such as a busy
    // save's retry, leaves the typed text in place. The test must leave the lyrics before the
    // 600 ms typing pause ends. Otherwise the pause applies them first, and leavingDocument
    // isn't what saved them.
    void leavingASongAppliesEveryFieldTypedInIt()
    {
        const QString first = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        const QString other = m_songs->selectedId();
        QQuickWindow *main = editInMain(first);
        SongEditor *windowEditor = session(main);
        QQuickItem *editView = view(main, "editView");
        QVERIFY(windowEditor && editView);
        const QStringList details{"songTitle", "songAuthors", "songArtist", "songAlbum", "songPublisher", "songYear"};
        for (const QString &name : details) {
            QQuickItem *field = findItem(editView, name);
            QVERIFY2(field, qPrintable(name));
            field->setProperty("text", QStringLiteral("Typed %1").arg(name));   // no editingFinished
        }
        emit windowEditor->changed();
        for (const QString &name : details)
            QCOMPARE(findItem(editView, name)->property("text").toString(), QStringLiteral("Typed %1").arg(name));
        windowEditor->setSongId(other);
        QCOMPARE(windowEditor->songId(), other);
        Song saved = *m_songs->loadSong(QUuid::fromString(first));
        const QStringList kept{saved.title, saved.credits.authors, saved.credits.artist, saved.credits.album,
                               saved.credits.publisher, saved.credits.year};
        for (qsizetype i = 0; i < details.size(); ++i)
            QCOMPARE(kept[i], QStringLiteral("Typed %1").arg(details[i]));

        QVERIFY(QMetaObject::invokeMethod(main, "setMode", Q_ARG(QString, "reflow")));
        QCOMPARE(windowEditor->songId(), first);   // Reflow opens the song picked in the sidebar
        QQuickItem *lyrics = findItem(view(main, "reflowView"), "lyricsText");
        QVERIFY(lyrics);
        lyrics->forceActiveFocus();
        QVERIFY(lyrics->hasActiveFocus());
        lyrics->setProperty("cursorPosition", lyrics->property("length"));
        for (const char key : {'T', 'y', 'p', 'e', 'd'})
            QTest::keyClick(main, key);
        emit windowEditor->changed();
        QVERIFY(lyrics->property("text").toString().endsWith("Typed"));
        windowEditor->setSongId(other);
        saved = *m_songs->loadSong(QUuid::fromString(first));
        QVERIFY2(lyricsText(saved).contains("Typed"), qPrintable(lyricsText(saved)));
    }

    // Thermo: deleting the song opens the one picked while its save was waiting.
    void deletingASongOpensTheOnePickedMeanwhile()
    {
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        const QString other = m_songs->selectedId();
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            m_editor->setSongId(other);
            QVERIFY(program.releaseLock());
        }
        QSignalSpy emptied(m_editor.get(), &SongEditor::emptied);
        QVERIFY(m_editor->deleteSong());
        QTRY_COMPARE(m_editor->songId(), other);
        QCOMPARE(emptied.count(), 0);
    }

    // Codex: reopening the song while its save waits, then deleting it, must not leave a
    // queued reopen of a song that's gone.
    void deletingTheSongPickedAgainMeanwhileEmptiesTheEditor()
    {
        const QString deleted = m_editor->songId();
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            m_editor->setSongId(deleted);
            QVERIFY(program.releaseLock());
        }
        QSignalSpy emptied(m_editor.get(), &SongEditor::emptied);
        QVERIFY(m_editor->deleteSong());
        QCOMPARE(emptied.count(), 1);
        QTRY_VERIFY(!m_editor->loaded());
        QVERIFY(m_editor->songId().isEmpty());
    }

    // Thermo: with no song picked meanwhile, deleting empties the editor; with nothing left to
    // edit, the operator window goes back to Show (#158).
    void deletingTheOnlySongGoesBackToShow()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QVERIFY(windowEditor);
        QSignalSpy emptied(windowEditor, &SongEditor::emptied);
        QVERIFY(windowEditor->deleteSong());
        QCOMPARE(emptied.count(), 1);
        QCOMPARE(main->property("mode").toString(), QStringLiteral("show"));
    }

    // Thermo: a whole save the busy library hasn't taken holds any style edit too, so flush
    // can't report it saved.
    void flushingWhileAWholeSaveWaitsReportsItUnsaved()
    {
        OtherProgram program(m_dir.filePath(QString::number(m_n)));
        QVERIFY(program.holdWriteLock());
        m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QVERIFY(!m_editor->flush());
        QVERIFY(program.releaseLock());
    }

    // Thermo: deleting the song drops its pending save, so nothing retries an empty song.
    void deletingASongDropsItsPendingSave()
    {
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            QVERIFY(program.releaseLock());
        }
        QSignalSpy emptied(m_editor.get(), &SongEditor::emptied);
        QVERIFY(m_editor->deleteSong());
        QCOMPARE(emptied.count(), 1);
        QTest::qWait(4 * SongEditor::kSaveDelayMs);   // the retry would have run
        QVERIFY2(m_editor->error().isEmpty(), qPrintable(m_editor->error()));
        QVERIFY(m_songs->songs().isEmpty());
    }

    // #351. A restore closes the library and reopens it with another version of the open song.
    // The editor shows that version, and an edit doesn't write the old one back over it.
    void aRestoredSongShowsAsRestored()
    {
        const QString folder = m_songs->library()->folder();
        const QUuid songId = QUuid::fromString(m_editor->songId());
        m_songs->closeLibrary();
        QVERIFY(retitle(folder, songId, "Amazing Grace (last week)"));
        QVERIFY(m_songs->openLibrary(folder));

        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace (last week)"));
        m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QCOMPARE(m_songs->loadSong(songId)->title, QStringLiteral("Amazing Grace (last week)"));
    }

    // A style edit made while a restore has the library closed is refused, but the editor keeps
    // the song, so it shows again, as stored, when the library reopens.
    void aStyleEditWhileTheLibraryIsClosedKeepsTheSong()
    {
        const QString folder = m_songs->library()->folder();
        const QString id = m_editor->songId();
        m_songs->closeLibrary();
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(!m_editor->flush());
        QCOMPARE(m_editor->songId(), id);
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_editor->songId(), id);
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
    }

    // An edit the busy library hadn't taken when the library closed isn't retried into the
    // library that opens after.
    void anEditHeldWhenTheLibraryClosesIsntSavedIntoTheNextOne()
    {
        const QString folder = m_songs->library()->folder();
        const QUuid songId = QUuid::fromString(m_editor->songId());
        {
            OtherProgram program(folder);
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QVERIFY(program.releaseLock());
        }
        m_songs->closeLibrary();
        QVERIFY(retitle(folder, songId, "Amazing Grace (last week)"));
        QVERIFY(m_songs->openLibrary(folder));

        QTest::qWait(1000);   // past the retries' back-off
        const std::optional<Song> stored = m_songs->loadSong(songId);
        QCOMPARE(stored->title, QStringLiteral("Amazing Grace (last week)"));
        QVERIFY(stored->defaultBackground.isNull());
    }

    // Before a restore closes the library, the editor saves what it holds, or says it can't
    // while the library is busy.
    void heldEditsAreSavedBeforeTheLibraryCloses()
    {
        const QString folder = m_songs->library()->folder();
        const QUuid songId = QUuid::fromString(m_editor->songId());
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            OtherProgram program(folder);
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(asset);
            QCOMPARE(m_songs->saveHeldEdits(), QStringList{"Amazing Grace"});
            QVERIFY(program.releaseLock());
        }
        QCOMPARE(m_songs->saveHeldEdits(), QStringList());
        QCOMPARE(m_songs->loadSong(songId)->defaultBackground, BackgroundRef::media(QUuid::fromString(asset)));
    }

    // The rule's one exception: at quit, a save the busy library hasn't taken waits it out.
    void aBackgroundTheBusyLibraryHasntTakenSavesAtQuit()
    {
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QUuid songId = QUuid::fromString(m_editor->songId());
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            m_editor->setBackgroundId(asset);
            QVERIFY(other.releaseLock());
        }
        m_editor.reset();   // before the retry runs
        QCOMPARE(m_songs->loadSong(songId)->defaultBackground.mediaAsset(), QUuid::fromString(asset));
    }

    void removingAGroupRemovesItsSteps()
    {
        m_editor->removeGroup(strings(m_editor->groups(), "id")[0]);
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Verse 1", "Chorus", "Verse 1", "Chorus"}));
        QVERIFY(!m_editor->lyrics().contains("[Intro]"));
    }

    // #83: the editor's save is refused past a limit, and the operator sees why.
    void aStepPastTheLimitIsRefusedWithTheReason()
    {
        Song song = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QVERIFY(!song.arrangements.isEmpty());
        song.arrangements[0].sequence = QList<QUuid>(songlimits::kSteps, song.groups[1].id);
        const QUuid arrangement = song.arrangements[0].id;
        const QString name = song.arrangements[0].name;
        const SongStore::Result saved = m_songs->saveSong(song);
        QVERIFY2(saved.ok, qPrintable(saved.error));
        m_editor->setSongId(idText(song.id));
        m_editor->selectArrangement(idText(arrangement));
        QCOMPARE(m_editor->sequence().size(), songlimits::kSteps);

        m_editor->addStep(strings(m_editor->groups(), "id")[2]);
        QVERIFY2(m_editor->error().contains(QStringLiteral("too many steps in arrangement \"%1\": 1,001; the limit is 1,000")
                                                .arg(name)),
                 qPrintable(m_editor->error()));
        QCOMPARE(m_songs->loadSong(song.id)->arrangement(arrangement)->sequence.size(), songlimits::kSteps);
        m_editor->removeStep(songlimits::kSteps);   // back within the limit: saves again
        QVERIFY2(m_editor->error().isEmpty(), qPrintable(m_editor->error()));
    }

    void stepsMoveAddAndRemove()
    {
        m_editor->moveStep(4, -1);   // ... V1 C V1 C -> ... V1 C C V1
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Intro", "Verse 1", "Chorus", "Chorus", "Verse 1"}));
        m_editor->removeStep(0);
        m_editor->addStep(strings(m_editor->groups(), "id")[2]);   // just the chorus
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Verse 1", "Chorus", "Chorus", "Verse 1", "Chorus"}));
        m_editor->moveStep(0, -1);   // out of range: nothing
        m_editor->removeStep(99);
        QCOMPARE(m_editor->sequence().size(), 5);
        QCOMPARE(m_editor->previewSlides().size(), 5);
    }

    void arrangementsCanBeAddedRenamedMadeDefaultAndDeleted()
    {
        const QString original = m_editor->arrangementId();
        const QString added = m_editor->addArrangement("Short");
        QCOMPARE(m_editor->arrangementId(), added);
        while (!m_editor->sequence().isEmpty())
            m_editor->removeStep(0);
        m_editor->addStep(strings(m_editor->groups(), "id")[2]);
        m_editor->renameArrangement(added, "Chorus only");
        m_editor->makeDefaultArrangement(added);
        QCOMPARE(strings(m_editor->arrangements(), "name").last(), QStringLiteral("Chorus only"));
        // The grid and going live use the default arrangement.
        QCOMPARE(m_songs->selectedSlides().size(), 1);

        m_editor->removeArrangement(added);
        QCOMPARE(m_editor->arrangementId(), original);
        QCOMPARE(m_songs->selectedSlides().size(), 5);
    }

    // The editor asks before it removes the live group's only step. It has to check its own list of arrangements,
    // because the live copy of the song doesn't have the new default yet (#590).
    void theQuestionAboutTheLiveGroupSeesANewDefault()
    {
        const QString added = m_editor->addArrangement("Short");
        QVERIFY(m_songs->goLive(0));   // the Intro, which plays once
        const AirGuard guard(m_live);
        const QString intro = strings(m_editor->groups(), "id")[0];
        m_editor->makeDefaultArrangement(added);
        QCOMPARE(m_editor->arrangementId(), added);
        QVERIFY(guard.onAir().removingStep(m_editor->songId(), added, intro, m_editor->sequence(), m_editor->arrangements()));
    }

    // Edit's list of arrangements has the groups that each one plays. The question before Default needs them (#591).
    void theQuestionBeforeAnotherDefaultSeesEachArrangementsGroups()
    {
        const QString full = m_editor->arrangementId(), brief = m_editor->addArrangement("Short");
        m_editor->removeStep(0);   // no Intro
        const AirGuard guard(m_live);
        const auto asks = [&] {
            return guard.onAir().changingDefault(m_editor->songId(), brief, m_editor->arrangements());
        };
        QVERIFY(m_songs->goLive(1));   // Verse 1
        QVERIFY(!asks());
        QVERIFY(m_songs->goLive(0));   // the Intro
        QVERIFY(asks());
        m_editor->makeDefaultArrangement(brief);
        QVERIFY(!asks());   // it's the default already
        QVERIFY(!guard.onAir().changingDefault(m_editor->songId(), full, m_editor->arrangements()));
    }

    // Undo and Redo ask before a step that makes the live item play without the live slide (#594). A service item
    // changes at once. A song taken live from the library changes later.
    void undoAndRedoAskBeforeTheLiveSlideLeaves_data()
    {
        QTest::addColumn<bool>("inService");
        QTest::newRow("service item") << true;
        QTest::newRow("library song") << false;
    }

    void undoAndRedoAskBeforeTheLiveSlideLeaves()
    {
        QFETCH(bool, inService);
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        if (inService)
            QVERIFY(services->createService("Sunday") && services->addSong(m_editor->songId()));
        const AirGuard guard(m_live);
        const auto goLive = [&](int slide) { return inService ? services->goLive(0, slide) : m_songs->goLive(slide); };
        const auto undoAsks = [&] { return m_editor->undoChangesAir(guard.onAir()); };
        const auto redoAsks = [&] { return m_editor->redoChangesAir(guard.onAir()); };
        const auto defaultName = [&] {
            for (const QVariant &a : m_editor->arrangements()) {
                if (a.toMap().value("isDefault").toBool())
                    return a.toMap().value("name").toString();
            }
            return QString();
        };
        const QString verse = strings(m_editor->groups(), "id")[1], chorus = strings(m_editor->groups(), "id")[2];
        const QString full = m_editor->arrangementId(), fullName = defaultName(), brief = m_editor->addArrangement("Short");
        m_editor->removeStep(0);   // no Intro
        m_editor->makeDefaultArrangement(brief);
        m_editor->makeDefaultArrangement(full);

        QVERIFY(goLive(0));   // the Intro
        QVERIFY(undoAsks());
        QVERIFY(undoAsks());   // asking takes no step
        QCOMPARE(defaultName(), fullName);
        QVERIFY(m_editor->canUndo() && !m_editor->canRedo());
        m_editor->undo();
        QCOMPARE(defaultName(), QStringLiteral("Short"));
        QCOMPARE(m_live->groupLabel(), inService ? QStringLiteral("Verse 1") : QStringLiteral("Intro"));
        QVERIFY(goLive(0));   // Verse 1, which both have
        QVERIFY(!redoAsks());
        m_editor->redo();
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Verse 1"));

        // The words and the look of the live slide.
        QVERIFY(goLive(1));
        QVERIFY(m_editor->setSlideText(verse + "/0", "Amazing grace"));
        QVERIFY(!undoAsks());
        m_editor->undo();
        QVERIFY(!redoAsks());
        m_editor->selectSlide(verse + "/0", false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(!undoAsks());
        m_editor->undo();
        QVERIFY(!redoAsks());

        // The group is deleted, restored, and deleted again.
        m_editor->removeGroup(chorus);
        QVERIFY(!undoAsks());
        m_editor->undo();
        QVERIFY(!redoAsks());
        QVERIFY(goLive(2));   // the Chorus
        QVERIFY(redoAsks());
    }

    // The first undo after a refused edit drops only that edit, so only that edit counts (#594).
    void theUndoOfARefusedEditDoesntAskAboutTheStepBefore()
    {
        const QString full = m_editor->arrangementId(), brief = m_editor->addArrangement("Short");
        m_editor->removeStep(0);   // no Intro
        m_editor->makeDefaultArrangement(brief);
        m_editor->makeDefaultArrangement(full);
        QVERIFY(m_songs->goLive(0));   // the Intro
        const AirGuard guard(m_live);
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(!m_editor->error().isEmpty());
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        QVERIFY(!m_editor->undoChangesAir(guard.onAir()));
        m_editor->undo();
        QVERIFY(m_editor->undoChangesAir(guard.onAir()));
    }

    // The library was busy and then refused an edit, so the live copy of a service item is older than the last step.
    // Undoing a refused edit after that saves the last step, which replaces the live copy (#594).
    void theUndoOfARefusedEditAsksIfItsSaveReplacesAnOlderLiveCopy()
    {
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(services->createService("Sunday") && services->addSong(m_editor->songId()));
        QVERIFY(services->goLive(0, 2));   // the Chorus
        const AirGuard guard(m_live);
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            m_editor->removeGroup(strings(m_editor->groups(), "id")[2]);
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY2(m_editor->error().startsWith("Couldn't save"), qPrintable(m_editor->error()));
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Chorus"));
        QVERIFY(m_editor->undoChangesAir(guard.onAir()));
        m_editor->undo();
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QVERIFY(m_live->groupLabel() != QStringLiteral("Chorus"));
    }

    // Redo drops a refused edit before it takes its step, so the refused edit can't hide what the step does (#594).
    void redoAfterARefusedEditStillAsks()
    {
        const QString chorus = strings(m_editor->groups(), "id")[2];
        m_editor->removeGroup(chorus);
        m_editor->undo();
        QVERIFY(m_songs->goLive(2));   // the Chorus
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        m_editor->removeGroup(chorus);
        QVERIFY(!m_editor->error().isEmpty());
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        const AirGuard guard(m_live);
        QVERIFY(m_editor->canRedo());
        QVERIFY(m_editor->redoChangesAir(guard.onAir()));
        QVERIFY(!m_editor->undoChangesAir(guard.onAir()));   // brings the Chorus back
    }

    void aSongWithoutAnArrangementGetsOneOnTheFirstStepChange()
    {
        QVERIFY(m_songs->createFromPaste("Simple", "Verse 1\nOne\n\nChorus\nTwo\n"));   // played in order: no arrangement
        m_editor->setSongId(m_songs->selectedId());
        QVERIFY(m_editor->arrangements().isEmpty());
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Verse 1", "Chorus"}));
        m_editor->addStep(strings(m_editor->groups(), "id")[1]);
        QCOMPARE(strings(m_editor->arrangements(), "name"), QStringList{"Default"});
        QCOMPARE(strings(m_editor->sequence(), "label"), (QStringList{"Verse 1", "Chorus", "Chorus"}));
    }

    // Undoing the first step change removes its new arrangement, and Redo restores it. The next step change must go
    // to that arrangement, because the song plays it (#593).
    void aStepChangeAfterUndoAndRedoGoesToTheArrangementThatPlays()
    {
        QVERIFY(m_songs->createFromPaste("Simple", "Verse 1\nOne\n\nChorus\nTwo\n\nBridge\nThree\n"));
        m_editor->setSongId(m_songs->selectedId());
        m_editor->removeStep(0);
        m_editor->undo();
        QVERIFY(m_editor->arrangements().isEmpty());
        QCOMPARE(m_editor->arrangementId(), QString());
        m_editor->redo();
        QCOMPARE(m_editor->arrangementId(), strings(m_editor->arrangements(), "id").value(0));
        m_editor->removeStep(0);
        QCOMPARE(strings(m_editor->arrangements(), "name"), QStringList{"Default"});
        QCOMPARE(strings(m_editor->sequence(), "label"), QStringList{"Bridge"});
    }

    // Decided for #44: an edit doesn't move what's on screen; the next go-live shows it.
    void editsDontChangeWhatsLive()
    {
        QVERIFY(m_songs->goLive(2));
        const QString shown = m_live->currentText();
        QString text = m_editor->lyrics();
        text.replace("My chains are gone", "My chains are GONE");
        m_editor->applyLyrics(text);
        QCOMPARE(m_live->currentText(), shown);
        QVERIFY(m_songs->goLive(2));
        QVERIFY(m_live->currentText().contains("GONE"));
    }

    void deletingASongRemovesItButNotWhatsLive()
    {
        QVERIFY(m_songs->goLive(1));
        QVERIFY(m_editor->deleteSong());
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY(!m_editor->loaded());
        QVERIFY(m_songs->selectedId().isEmpty());
        QVERIFY(m_live->hasSlide());
    }

    // Deleting a song never waits on a busy library, and says why the song is still there: in the
    // sidebar's report, and in Edit, which hides the sidebar (#557).
    void aBusyLibraryKeepsTheSongAndSaysWhy()
    {
        const QString id = m_editor->songId();
        OtherProgram program(m_dir.filePath(QString::number(m_n)));
        QVERIFY(program.holdWriteLock());
        QElapsedTimer took;
        took.start();
        QVERIFY(!m_editor->deleteSong());
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QCOMPARE(m_editor->songId(), id);
        QVERIFY2(m_editor->error().contains("in use by another program"), qPrintable(m_editor->error()));
        QCOMPARE(m_songs->report(), QStringLiteral("The song wasn't deleted: the library is in use by another program. Try again."));
        QVERIFY(program.releaseLock());

        QVERIFY(m_editor->deleteSong());
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY(!m_songs->removeSong(id));   // already gone
        QCOMPARE(m_songs->report(), QStringLiteral("That song is no longer in the library."));
    }

    // A restore closes the library while Edit still shows the song. A report left from before mustn't
    // pass for the reason (#557).
    void aClosedLibraryIsWhyTheSongWasntDeleted()
    {
        QVERIFY(m_songs->report().contains("Created"));
        m_songs->closeLibrary();
        QVERIFY(m_editor->loaded());
        QVERIFY(!m_editor->deleteSong());
        QCOMPARE(m_songs->report(), QStringLiteral("The song library isn't open."));
        QCOMPARE(m_editor->error(), QStringLiteral("The song library isn't open."));
    }

    // When a service item's song was deleted, Edit shows this reason instead of "No song selected".
    void aSongThatsGoneIsReported()
    {
        const QString id = m_editor->songId();
        QVERIFY(m_songs->removeSong(id));
        m_editor->setSongId(id);
        QVERIFY(!m_editor->loaded());
        QCOMPARE(m_editor->error(), QStringLiteral("That song is no longer in the library."));
        m_editor->setSongId(QString());   // no song picked isn't an error
        QVERIFY(!m_editor->loaded());
        QCOMPARE(m_editor->error(), QString());
    }

    // While editing, operator keys don't fire: Esc in the editor must never clear the screen.
    void operatorKeysAreOffWhileEditing()
    {
        QVERIFY(m_songs->goLive(0));
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QTest::keyClick(main, Qt::Key_Escape);
        QTest::keyClick(main, Qt::Key_Right);
        QVERIFY(!m_live->textCleared());
        QCOMPARE(m_live->slideIndex(), 0);

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            QTest::qWait(300);
            main->grabWindow().save(dir + "/song-editor.png");
            QVERIFY(QMetaObject::invokeMethod(main, "setMode", Q_ARG(QString, "reflow")));
            QTest::qWait(300);
            main->grabWindow().save(dir + "/song-reflow.png");
        }
        QVERIFY(QMetaObject::invokeMethod(main, "setMode", Q_ARG(QString, "show")));
        QTest::keyClick(main, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #93 review: an open editor's preview follows a template saved or removed meanwhile.
    void thePreviewFollowsATemplateChange()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Ours";
        t.regions[0].style.fontFamily = "Avenir";
        QVERIFY(templates->save(t).ok);
        Song song = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        song.defaultTemplate = t.id;
        QVERIFY(m_songs->saveSong(song).ok);
        m_editor->setSongId(m_editor->songId());
        auto previewFont = [this] {
            return m_editor->previewSlides().value(1).toMap()["content"].value<Content>().regions.value("main").style.fontFamily;
        };
        QCOMPARE(previewFont(), QStringLiteral("Avenir"));

        QSignalSpy changed(m_editor.get(), &SongEditor::changed);
        t.regions[0].style.fontFamily = "Georgia";
        QVERIFY(templates->save(t).ok);
        QVERIFY(changed.count() >= 1);
        QCOMPARE(previewFont(), QStringLiteral("Georgia"));
        QVERIFY(templates->remove(t.id).ok);
        QCOMPARE(previewFont(), builtInLyricsTemplate().regions[0].style.fontFamily);
        QVERIFY(changed.count() >= 2);
    }

    // #362: the preview puts the credit line on the slides where it will show live, with the
    // current license.
    void thePreviewShowsTheCreditWithTheLicense()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Credited";
        t.creditSlides = CreditSlides::First;
        t.regions << creditRegion(t);
        QVERIFY(templates->save(t).ok);
        Song song = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        song.defaultTemplate = t.id;
        song.credits.ccliNumber = "1234567";
        QVERIFY(m_songs->saveSong(song).ok);
        m_editor->setSongId(m_editor->songId());
        auto credit = [this](int slide) {
            return m_editor->previewSlides().value(slide).toMap()["content"].value<Content>().regions.value("credit").text;
        };
        const QString title = song.title;
        QCOMPARE(credit(0), title + "\nCCLI Song # 1234567");
        QCOMPARE(credit(1), QString());

        QSignalSpy changed(m_editor.get(), &SongEditor::changed);
        QVERIFY(m_songs->ccliLicenseSetting()->setNumber("7654321"));
        QVERIFY(changed.count() >= 1);
        QCOMPARE(credit(0), title + "\nCCLI Song # 1234567 · CCLI License # 7654321");
    }

    // #94: a template made in the template editor gets onto the screen through the song.
    void pickingATemplateSavesItAndThePreviewUsesIt()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));   // by default
        QCOMPARE(strings(templates->entries(), "name"), QStringList{"Lyrics"});
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Christmas";
        t.regions[0].style.color = "#ff0000";
        QVERIFY(templates->save(t).ok);
        QCOMPARE(strings(templates->entries(), "name"),
                 (QStringList{"Lyrics", "Christmas"}));

        m_editor->setTemplateId(idText(t.id));
        QCOMPARE(m_editor->templateId(), idText(t.id));
        QCOMPARE(m_songs->loadSong(QUuid::fromString(m_editor->songId()))->defaultTemplate, t.id);
        QCOMPARE(m_editor->previewSlides().value(1).toMap()["content"].value<Content>().regions.value("main").style.color,
                 QStringLiteral("#ff0000"));
        QVERIFY(m_songs->goLive(1));
        QCOMPARE(m_live->content().regions.value("main").style.color, QStringLiteral("#ff0000"));

        m_editor->setTemplateId(idText(builtInLyricsTemplateId()));   // back to the built-in
        QVERIFY(m_songs->loadSong(QUuid::fromString(m_editor->songId()))->defaultTemplate.isNull());
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));
    }

    // #122 review (4): the picker keeps showing the song's template as the list changes around it.
    void thePickerFollowsTheListChanging()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        auto add = [&](const char *name) {
            Template t = builtInLyricsTemplate();
            t.id = QUuid();
            t.name = name;
            return templates->save(t).ok ? t : Template{};
        };
        add("B");
        Template d = add("D");
        QQuickWindow *main = editInMain(m_songs->selectedId());
        auto *picker = main->findChild<QQuickItem *>("songTemplate");
        QVERIFY(picker);
        SongEditor *windowEditor = session(main);
        windowEditor->setTemplateId(idText(d.id));
        QTRY_COMPARE(picker->property("displayText").toString(), QStringLiteral("D"));

        add("C");   // lands between B and D
        QTRY_COMPARE(picker->property("displayText").toString(), QStringLiteral("D"));
        d.name = "A";   // moves to the top
        QVERIFY(templates->save(d).ok);
        QTRY_COMPARE(picker->property("displayText").toString(), QStringLiteral("A"));
        QTest::qWait(50);
        QCOMPARE(picker->property("displayText").toString(), QStringLiteral("A"));
        windowEditor->setTemplateId(idText(builtInLyricsTemplateId()));   // still follows the song
        QTRY_COMPARE(picker->property("displayText").toString(), QStringLiteral("Lyrics"));
    }

    // While an Edit combo box's popup is open, Main's app-wide keys are blocked. Cmd+1 doesn't
    // leave Edit, and Esc closes the popup (#457). The test checks the Song tab, then a slide's
    // inspector.
    void everyEditComboBoxHoldsTheAppKeys()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        QVERIFY(editView);
        const auto check = [main](const QList<QQuickItem *> &combos) {
            for (QQuickItem *combo : combos) {
                const QString failure = popupHoldsModeKeys(main, combo->property("popup").value<QObject *>(), "edit");
                QVERIFY2(failure.isEmpty(), qPrintable(itemName(combo) + ": " + failure));
            }
        };
        const QList<QQuickItem *> songTab = visibleComboBoxes(editView);
        QVERIFY(songTab.contains(findItem(editView, "songTemplate")));
        QVERIFY(songTab.contains(findItem(editView, "arrangementChoice")));
        check(songTab);
        if (QTest::currentTestFailed())
            return;

        QQuickItem *strip = findItem(editView, "slideStrip");
        QVERIFY(strip);
        QQuickItem *tile = nullptr;
        QTRY_VERIFY((tile = slideTile(strip, 1)));
        QTest::mouseClick(main, Qt::LeftButton, {}, tile->mapToScene(QPointF(tile->width() / 2, tile->height() / 2)).toPoint());
        QQuickItem *slideTab = findItem(editView, "slideStyle");
        QVERIFY(slideTab);
        QTRY_VERIFY(slideTab->isVisible());
        const QList<QQuickItem *> slideCombos = visibleComboBoxes(slideTab);
        QVERIFY(slideCombos.contains(findItem(slideTab, "transitionKind")));
        QVERIFY(slideCombos.contains(findItem(slideTab, "fontFamily")));
        check(slideCombos);
        if (QTest::currentTestFailed())
            return;

        QTest::keyClick(main, Qt::Key_1, Qt::ControlModifier);   // works again once they close
        QCOMPARE(main->property("mode").toString(), QStringLiteral("show"));
    }

    // #95 acceptance: changing the template updates every slide except what a slide overrides.
    void aSlideStyleSticksThroughATemplateChange()
    {
        Template t = saveTemplate("Ours");
        m_editor->setTemplateId(idText(t.id));
        m_editor->selectSlide(slideKey(1), false);   // Verse 1's first slide, played twice
        QCOMPARE(m_editor->selectedKeys(), QStringList{slideKey(1)});
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1), (QJsonObject{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}}));

        t.regions[0].style.color = "#00ff00";
        t.regions[0].style.fontFamily = "Georgia";
        QVERIFY(m_templates->save(t).ok);
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));       // sticks
        QCOMPARE(previewStyle(1).fontFamily, QStringLiteral("Georgia"));  // follows
        QCOMPARE(previewStyle(3).color, QStringLiteral("#ffcc00"));       // the same slide, played again
        QCOMPARE(previewStyle(2).color, QStringLiteral("#00ff00"));
        QCOMPARE(previewSlide(1)["overrides"].toInt(), 1);
        QCOMPARE(previewSlide(2)["overrides"].toInt(), 0);
        // And on screen.
        QVERIFY(m_songs->goLive(1));
        QCOMPARE(m_live->content().regions.value("main").style.color, QStringLiteral("#ffcc00"));
        QCOMPARE(m_live->content().regions.value("main").style.fontFamily, QStringLiteral("Georgia"));
    }

    void resetBringsBackTheTemplatesValue()
    {
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->setSlideProperty("shadow.opacity", 0.2);
        QCOMPARE(m_editor->slideStyle()["color"].toString(), QStringLiteral("#ffcc00"));
        QCOMPARE(m_editor->overriddenProperties(), (QStringList{"color", "shadow.opacity"}));
        m_editor->resetSlideProperty("color");
        QCOMPARE(previewStyle(2).color, builtInLyricsTemplate().regions[0].style.color);
        QCOMPARE(m_editor->overriddenProperties(), QStringList{"shadow.opacity"});
        m_editor->resetSlides();
        QVERIFY(m_editor->overriddenProperties().isEmpty());
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(2), QJsonObject());
    }

    // #414: the inspector labels the template's transition of any kind as transitionText does.
    void theTemplatesTransitionIsNamed()
    {
        Template t = saveTemplate("Ours");
        t.transitions.content = {TransitionKind::Dip, 450};
        QVERIFY(m_templates->save(t).ok);
        m_editor->setTemplateId(idText(t.id));
        QCOMPARE(m_editor->templateTransitionText(), QStringLiteral("Dip · 450 ms"));
    }

    // #531: a slide picks its own template, and the preview shows it. "" goes back to the song's
    // template.
    void aSlidePicksItsOwnTemplate()
    {
        Template t = saveTemplate("Ours");
        t.regions[0].style.fontFamily = "Futura";
        QVERIFY(m_templates->save(t).ok);
        const QString id = idText(t.id);
        const auto font = [this](int i) {
            return previewSlide(i)["content"].value<Content>().regions.value("main").style.fontFamily;
        };
        const QString songFont = font(1);
        m_editor->selectSlide(slideKey(1), false);
        QVERIFY(m_editor->slideTemplateId().isEmpty());
        m_editor->setSlideTemplate(id);
        QCOMPARE(m_editor->slideTemplateId(), id);
        QCOMPARE(font(1), QStringLiteral("Futura"));
        QCOMPARE(font(0), songFont);
        QVERIFY(m_editor->flush());
        const std::optional<Song> saved = m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        const Group *g = saved->group(QUuid::fromString(previewSlide(1)["groupId"].toString()));
        QCOMPARE(overrideTemplateId(g->slideOverride(previewSlide(1)["indexInGroup"].toInt())), t.id);

        // A template the library doesn't have changes nothing.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("isn't in the library; not set"));
        m_editor->setSlideTemplate(idText(QUuid::createUuid()));
        QCOMPARE(m_editor->slideTemplateId(), id);

        m_editor->undo();
        QVERIFY(m_editor->slideTemplateId().isEmpty());
        m_editor->redo();
        QCOMPARE(m_editor->slideTemplateId(), id);
        m_editor->setSlideTemplate("");
        QVERIFY(m_editor->slideTemplateId().isEmpty());
        QCOMPARE(font(1), songFont);
    }

    // #544. The inspector reads the template that the first selected slide renders with. That is
    // the slide's own template (#531), else the song's. regions and safeArea* notify only when that
    // template changes.
    void theInspectorFollowsTheFirstSelectedSlidesTemplate()
    {
        Template own;
        useOwnTemplateOnSlide1(own);
        if (QTest::currentTestFailed())
            return;
        QSignalSpy spy(m_editor.get(), &SlideSession::inspectedTemplateChanged);

        m_editor->selectSlide(slideKey(2), false);   // the song's template, as with none selected
        QCOMPARE(spy.count(), 0);
        QVERIFY(regionOf(m_editor->regions(), "text").isEmpty());
        QCOMPARE(m_editor->safeAreaX(), builtInLyricsTemplate().safeAreaX);
        QCOMPARE(m_editor->slideStyle()["fontFamily"].toString(), builtInLyricsTemplate().regions[0].style.fontFamily);

        m_editor->selectSlide(slideKey(1), false);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(regionOf(m_editor->regions(), "text").value("takesSlideText").toBool(), true);
        QCOMPARE(m_editor->safeAreaX(), own.safeAreaX);
        QCOMPARE(m_editor->safeAreaY(), own.safeAreaY);
        QCOMPARE(m_editor->slideStyle()["fontFamily"].toString(), QStringLiteral("Futura"));
        QCOMPARE(m_editor->slideTransition()["kind"].toString(), QStringLiteral("dip"));

        m_editor->selectSlide(slideKey(2), true);   // slide 1 is still the first selected
        m_editor->selectSlide(slideKey(3), false);   // slide 1 played again: the same template
        QCOMPARE(spy.count(), 1);
        QCOMPARE(m_editor->slideStyle()["fontFamily"].toString(), QStringLiteral("Futura"));
        m_editor->selectSlide(slideKey(2), true);
        QVERIFY(m_editor->mixedProperties().contains("fontFamily"));
        QVERIFY(m_editor->slideTransitionMixed());
        m_editor->selectSlide(slideKey(2), false);
        QCOMPARE(spy.count(), 2);
    }

    // #504 with #531. A box that only the slide's own template has takes that slide's text.
    // Selecting a slide whose template has no such box moves the inspector back to its first
    // region.
    void aBoxOnlyTheSlidesTemplateHasTakesItsText()
    {
        Template own;
        useOwnTemplateOnSlide1(own);
        if (QTest::currentTestFailed())
            return;
        m_editor->selectSlide(slideKey(1), false);
        m_editor->selectRegion("text");
        QCOMPARE(m_editor->regionId(), QStringLiteral("text"));
        QVERIFY(m_editor->regionTakesSlideText());
        QVERIFY(m_editor->setSlideRegionText(slideKey(1), "text", "Communion"));
        QCOMPARE(boxText(1), QStringLiteral("Communion"));

        m_editor->selectSlide(slideKey(2), false);
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
        QVERIFY(!m_editor->setSlideRegionText(slideKey(2), "text", "Not here"));
    }

    // #544. A region edit on slides with different templates skips a slide whose template has no
    // such region and adds a warning about it. It doesn't save an override that can't show.
    void aRegionEditSkipsASlideWhoseTemplateLacksTheRegion()
    {
        Template own;
        useOwnTemplateOnSlide1(own);
        if (QTest::currentTestFailed())
            return;
        m_editor->selectSlide(slideKey(1), false);
        m_editor->selectRegion("text");
        m_editor->selectSlide(slideKey(2), true);
        QCOMPARE(m_editor->regionId(), QStringLiteral("text"));
        m_editor->setSlideProperty("color", "#ffcc00");
        QCOMPARE(m_editor->warnings().size(), 1);
        QVERIFY(m_editor->warnings().first().contains("1 selected slide"));
        m_editor->alignSelectedFrame("right");
        QVERIFY(m_editor->flush());
        const QJsonObject text = storedOverride(1).value("regions").toObject().value("text").toObject();
        QCOMPARE(text.value("color").toString(), QStringLiteral("#ffcc00"));
        QVERIFY(text.contains("frame"));
        QCOMPARE(storedOverride(2), QJsonObject());

        m_editor->selectSlide(slideKey(0), true);
        m_editor->setSlideProperty("color", "#00ff00");
        QVERIFY(m_editor->warnings().value(0).contains("2 selected slides"));
    }

    // A slide's stale values for a region its template no longer has don't count as overrides
    // there: a reset skips that slide, so its buttons would show and do nothing. A reset that
    // changes nothing else still says it skipped it, and the slide keeps its values. Reset all
    // still changes that slide, so it stays on.
    void aSkippedSlidesStaleValuesDontShowAsOverrides()
    {
        useTemplateWithBox();
        m_editor->selectSlide(slideKey(2), false);
        m_editor->selectRegion("text");
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->setSlideRegionText(slideKey(2), "text", "Stale"));
        const Template plain = saveTemplate("Plain");
        m_editor->setSlideTemplate(idText(plain.id));
        QCOMPARE(m_editor->slideTemplateId(), idText(plain.id));
        QVERIFY(m_editor->flush());
        const auto storedText = [this] { return storedOverride(2).value("regions").toObject().value("text").toObject(); };
        QCOMPARE(storedText().value("color").toString(), QStringLiteral("#ffcc00"));
        QCOMPARE(storedText().value("text").toString(), QStringLiteral("Stale"));

        m_editor->selectSlide(slideKey(1), false);
        QVERIFY(!m_editor->slidesResettable());
        m_editor->selectRegion("text");
        m_editor->selectSlide(slideKey(2), true);
        QCOMPARE(m_editor->regionId(), QStringLiteral("text"));
        QVERIFY(!m_editor->slideRegionTextOverridden());
        QVERIFY(m_editor->overriddenProperties().isEmpty());
        QVERIFY(m_editor->slidesResettable());
        m_editor->resetSlideRegionText();
        QCOMPARE(m_editor->warnings().size(), 1);
        QVERIFY(m_editor->warnings().first().contains("1 selected slide"));
        QVERIFY(m_editor->flush());
        QCOMPARE(storedText().value("text").toString(), QStringLiteral("Stale"));

        m_editor->resetSlides();
        QVERIFY(!m_editor->slidesResettable());
        QVERIFY(m_editor->flush());
        QVERIFY(!storedOverride(2).contains("template"));
        QVERIFY(!storedText().contains("color"));
    }

    // #544. inspectedTemplateChanged fires once when the inspected template is edited or the pick
    // is undone, and not for another template's edit.
    void anEditOrUndoOfTheInspectedTemplateIsAnnounced()
    {
        Template own;
        useOwnTemplateOnSlide1(own);
        if (QTest::currentTestFailed())
            return;
        m_editor->selectSlide(slideKey(1), false);
        QSignalSpy spy(m_editor.get(), &SlideSession::inspectedTemplateChanged);

        own.safeAreaX = 0.12;
        QVERIFY(m_templates->save(own).ok);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(m_editor->safeAreaX(), 0.12);

        QVERIFY(!saveTemplate("Other").id.isNull());
        QCOMPARE(spy.count(), 1);

        m_editor->undo();   // the pick
        QVERIFY(m_editor->slideTemplateId().isEmpty());
        QCOMPARE(spy.count(), 2);
        QCOMPARE(m_editor->safeAreaX(), builtInLyricsTemplate().safeAreaX);
    }

    // #544. Edits check and apply each slide's values against that slide's own template.
    void editsUseEachSlidesOwnTemplate()
    {
        Template own;
        useOwnTemplateOnSlide1(own);
        if (QTest::currentTestFailed())
            return;
        // minSize 0.07 is under the song's maxSize but over the slide's own.
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideProperty("minSize", 0.07);
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("minSize", 0.07);
        QVERIFY(!m_editor->warnings().isEmpty());

        // Each slide aligns to its own template's safe area.
        m_editor->selectSlide(slideKey(2), true);
        m_editor->alignSelectedFrame("right");
        QVERIFY(qAbs(previewStyle(1).frame.right() - (1.0 - own.safeAreaX)) < 1e-4);
        QVERIFY(qAbs(previewStyle(2).frame.right() - (1.0 - builtInLyricsTemplate().safeAreaX)) < 1e-4);

        // Slide 2's minSize is over the slide template's maxSize. The pick adds no problem that the
        // slide's style didn't already have there, so the editor doesn't refuse it.
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideTemplate(idText(own.id));
        QCOMPARE(m_editor->slideTemplateId(), idText(own.id));
    }

    // #96: a slide overrides its text transition; the rest follow the template's.
    void aSlideOverridesItsTransition()
    {
        Template t = saveTemplate("Ours");
        t.transitions.content = {TransitionKind::Fade, 400};
        QVERIFY(m_templates->save(t).ok);
        m_editor->setTemplateId(idText(t.id));
        m_editor->selectSlide(slideKey(2), false);
        QCOMPARE(m_editor->slideTransition(), (QVariantMap{{"kind", "fade"}, {"ms", 400}}));
        QVERIFY(!m_editor->slideTransitionOverridden());
        m_editor->setSlideTransition({{"kind", "cut"}});
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->slideTransition()["kind"].toString(), QStringLiteral("cut"));
        QVERIFY(m_editor->slideTransitionOverridden());
        QCOMPARE(previewSlide(2)["content"].value<Content>().transition.kind, TransitionKind::Cut);
        QCOMPARE(previewSlide(1)["content"].value<Content>().transition.kind, TransitionKind::Fade);
        QCOMPARE(previewSlide(2)["overrides"].toInt(), 1);
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(2), (QJsonObject{{"transition", QJsonObject{{"kind", "cut"}}}}));

        m_editor->selectSlide(slideKey(1), true);
        QVERIFY(m_editor->slideTransitionMixed());
        // A new length across a mixed selection changes only the length: each keeps its kind.
        m_editor->setSlideTransition({{"ms", 800}});
        QCOMPARE(previewSlide(2)["content"].value<Content>().transition, (Transition{TransitionKind::Cut, 800}));
        QCOMPARE(previewSlide(1)["content"].value<Content>().transition, (Transition{TransitionKind::Fade, 800}));
        m_editor->setSlideTransition({{"ms", 60'000}});   // too long: refused for both
        QVERIFY(!m_editor->warnings().isEmpty());
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->resetSlideTransition();
        QVERIFY(!m_editor->slideTransitionOverridden());
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(2), QJsonObject());
        QCOMPARE(storedOverride(1), QJsonObject());
    }

    void severalSlidesAreStyledTogetherAndMixedValuesShow()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->selectSlide(slideKey(2), true);
        QCOMPARE(m_editor->selectedKeys().size(), 2);
        QCOMPARE(m_editor->mixedProperties(), QStringList{"color"});
        QCOMPARE(m_editor->overriddenProperties(), QStringList{"color"});   // by any of them
        m_editor->setSlideProperty("weight", 800);
        QCOMPARE(previewStyle(1).weight, 800);
        QCOMPARE(previewStyle(2).weight, 800);
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        m_editor->selectSlide(slideKey(1), true);   // toggled off again
        QCOMPARE(m_editor->selectedKeys(), QStringList{slideKey(2)});
        QVERIFY(m_editor->mixedProperties().isEmpty());
    }

    void anInvalidStyleIsRefusedWithTheReason()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->selectSlide(slideKey(2), true);
        m_editor->setSlideProperty("color", "gold");
        QVERIFY(!m_editor->warnings().isEmpty());
        // Valid alone, but not with the template: larger than the largest size.
        m_editor->setSlideProperty("minSize", 0.2);
        QVERIFY2(m_editor->warnings().join(' ').contains("minSize"), qPrintable(m_editor->warnings().join(' ')));
        QVERIFY(m_editor->overriddenProperties().isEmpty());
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1), QJsonObject());
    }

    // Thermo review: a reset is checked like a set.
    void aResetThatBreaksARuleIsRefused()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("maxSize", 0.2);
        m_editor->setSlideProperty("minSize", 0.15);
        QCOMPARE(m_editor->overriddenProperties(), (QStringList{"maxSize", "minSize"}));
        m_editor->resetSlideProperty("maxSize");   // the template's largest is smaller
        QVERIFY(m_editor->warnings().join(' ').contains("minSize"));
        QCOMPARE(m_editor->overriddenProperties(), (QStringList{"maxSize", "minSize"}));
        m_editor->resetSlides();   // both together is fine
        QVERIFY(m_editor->overriddenProperties().isEmpty());
    }

    // Thermo review: a save that failed for good doesn't keep the editor on that song.
    void anotherSongOpensAfterAStyleSaveFails()
    {
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        const QString other = m_songs->selectedId();
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_songs->removeSong(m_editor->songId()));
        QVERIFY(!m_editor->flush());
        m_editor->setSongId(other);
        QCOMPARE(m_editor->songId(), other);
    }

    // #124: leaving a song never drops an edit it couldn't save without saying so.
    void leavingASongLogsAnEditItCouldntSave()
    {
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        const QString other = m_songs->selectedId();
        m_editor->applyLyrics(m_editor->lyrics().replace("My chains are gone", QString(songlimits::kCharactersPerSlide + 1, 'a')));
        QVERIFY(!m_editor->error().isEmpty());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("the last edits to \"Amazing Grace\" were not saved: .*characters"));
        m_editor->setSongId(other);

        m_editor->selectSlide(slideKey(0), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_songs->removeSong(other));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("the style edit to \"Other\" was not saved: "));
        m_editor->setSongId(m_songs->selectedId());
    }

    // Thermo review: the region edited is one the song's template has.
    void theRegionFollowsTheTemplate()
    {
        Template two = saveTemplate("Two regions");
        two.regions << TextRegion{"title", "Title", two.regions[0].style, {}};
        QVERIFY(m_templates->save(two).ok);
        m_editor->setTemplateId(idText(two.id));
        m_editor->selectRegion("title");
        QCOMPARE(m_editor->regionId(), QStringLiteral("title"));
        m_editor->setTemplateId(idText(builtInLyricsTemplateId()));
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
    }

    // #504: a slide sets its own text for a box added to its template. It saves the way a style
    // edit does and undoes as one step. Other slides keep the template's text.
    void aSlideSetsItsOwnTextForAnAddedBox()
    {
        useTemplateWithBox();
        QCOMPARE(regionOf(m_editor->regions(), "text").value("takesSlideText").toBool(), true);
        QCOMPARE(regionOf(m_editor->regions(), "main").value("takesSlideText").toBool(), false);
        QVERIFY(!m_editor->regionTakesSlideText());   // "main" is selected
        m_editor->selectRegion("text");
        QVERIFY(m_editor->regionTakesSlideText());

        QVERIFY(m_editor->setSlideRegionText(slideKey(1), "text", "Communion\r\nTake and eat"));
        QCOMPARE(boxText(1), QStringLiteral("Communion\nTake and eat"));
        QCOMPARE(boxText(2), QStringLiteral("Sing along"));
        QVERIFY(m_editor->flush());
        QCOMPARE(overrides::regionText(storedOverride(1), "text"), QStringLiteral("Communion\nTake and eat"));
        QCOMPARE(previewSlide(1)["text"].toString(), QStringLiteral("Amazing grace how sweet the sound\nThat saved a wretch like me"));

        m_editor->undo();
        QCOMPARE(boxText(1), QStringLiteral("Sing along"));
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1), QJsonObject());
        m_editor->redo();
        QCOMPARE(boxText(1), QStringLiteral("Communion\nTake and eat"));
    }

    // Text typed into the box on two slides, however quickly, undoes one slide at a time.
    void eachSlidesBoxTextIsItsOwnUndoStep()
    {
        useTemplateWithBox();
        QVERIFY(m_editor->setSlideRegionText(slideKey(1), "text", "One"));
        QVERIFY(m_editor->setSlideRegionText(slideKey(2), "text", "Two"));
        m_editor->undo();
        QCOMPARE(boxText(1), QStringLiteral("One"));
        QCOMPARE(boxText(2), QStringLiteral("Sing along"));
    }

    // Committing the text the box already shows changes nothing, so opening the box and leaving
    // it doesn't copy the template's current text onto the slide.
    void theTextTheBoxShowsAlreadyIsNoEdit()
    {
        useTemplateWithBox();
        QVERIFY(m_editor->setSlideRegionText(slideKey(1), "text", "Sing along"));
        QCOMPARE(storedOverride(1), QJsonObject());
        m_editor->undo();   // the template choice: the commit added no step
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));
    }

    // Only a fixed-text box takes a slide's own text, because "main" holds the lyric. The text
    // must also fit. A refusal reports the reason and changes nothing.
    void aSlidesBoxTextIsRefusedWhereItCantShow()
    {
        useTemplateWithBox();
        QVERIFY(!m_editor->setSlideRegionText(slideKey(1), "main", "x"));
        QVERIFY(!m_editor->warnings().isEmpty());
        QVERIFY(!m_editor->setSlideRegionText(slideKey(1), "nowhere", "x"));
        QVERIFY(!m_editor->setSlideRegionText(slideKey(1), "text", QString(overrides::kMaxRegionTextLength + 1, 'x')));
        QVERIFY2(m_editor->warnings().value(0).contains("at most"), qPrintable(m_editor->warnings().value(0)));
        QCOMPARE(storedOverride(1), QJsonObject());
        m_editor->undo();
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));
    }

    // "Use template's text" puts the selected slides back on the template's text for the box.
    // Resetting their style keeps their text.
    void theTemplatesTextComesBackOnTheSelectedSlides()
    {
        useTemplateWithBox();
        QVERIFY(m_editor->setSlideRegionText(slideKey(1), "text", "One"));
        QVERIFY(m_editor->setSlideRegionText(slideKey(2), "text", "Two"));
        m_editor->selectSlide(slideKey(1), false);
        m_editor->selectRegion("text");
        QVERIFY(m_editor->slideRegionTextOverridden());
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->resetSlides();
        QCOMPARE(boxText(1), QStringLiteral("One"));

        m_editor->resetSlideRegionText();
        QVERIFY(!m_editor->slideRegionTextOverridden());
        QCOMPARE(boxText(1), QStringLiteral("Sing along"));
        QCOMPARE(boxText(2), QStringLiteral("Two"));
        m_editor->undo();
        QCOMPARE(boxText(1), QStringLiteral("One"));
    }

    // GUI-thread writes never wait on another program's lock: the edit stays and saves later.
    void aBusyLibraryKeepsTheStyleAndSavesItLater()
    {
        m_editor->selectSlide(slideKey(1), false);
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            m_editor->setSlideProperty("color", "#ffcc00");
            QVERIFY(!m_editor->flush());
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));   // still shown
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(storedColor(1), QStringLiteral("#ffcc00"));
        QVERIFY(m_editor->error().isEmpty());
    }

    // PR #123 review (2): a lyrics edit that didn't save isn't lost to a style save, and its
    // error stays until a save fixes it.
    void aFailedLyricsSaveKeepsTheEditAndItsError()
    {
        m_editor->selectSlide(slideKey(1), false);
        QSignalSpy reset(m_editor.get(), &SongEditor::lyricsReset);
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            m_editor->setSlideProperty("color", "#ffcc00");
            QVERIFY(!m_editor->flush());   // busy: waits to retry
            QVERIFY(other.releaseLock());
        }
        const QString tooLong = m_editor->lyrics().replace("My chains are gone", QString(songlimits::kCharactersPerSlide + 1, 'a'));
        m_editor->applyLyrics(tooLong);
        QVERIFY2(m_editor->error().contains("characters"), qPrintable(m_editor->error()));
        QTest::qWait(3 * SongEditor::kSaveDelayMs);   // the style retry would have run
        m_editor->setSlideProperty("weight", 800);    // and another style edit
        QTest::qWait(3 * SongEditor::kSaveDelayMs);
        QVERIFY2(m_editor->error().contains("characters"), qPrintable(m_editor->error()));
        QCOMPARE(reset.count(), 0);
        QCOMPARE(m_editor->lyrics(), lyricsText(applyLyricsText(*m_songs->loadSong(QUuid::fromString(m_editor->songId())), tooLong, builtInGroups()).song));
        QCOMPARE(m_editor->slideStyle()["color"].toString(), QStringLiteral("#ffcc00"));

        // A save that works takes everything, and the error goes.
        m_editor->applyLyrics(m_editor->lyrics().replace(QString(songlimits::kCharactersPerSlide + 1, 'a'), "My chains are GONE"));
        QVERIFY2(m_editor->error().isEmpty(), qPrintable(m_editor->error()));
        const Song saved = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QCOMPARE(saved.groups[2].slides[0].left(18), QStringLiteral("My chains are GONE"));
        QCOMPARE(storedColor(1), QStringLiteral("#ffcc00"));
    }

    // PR #123 review: a style the library can't show is pointed out, and kept.
    void anOversizedStoredStyleIsReportedAndKept()
    {
        const Song song = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QSqlQuery q(m_songs->library()->database());
        q.prepare("UPDATE song_group SET slide_overrides = ? WHERE id = ?");
        q.addBindValue(QStringLiteral("[{\"later\":\"%1\"}]").arg(QString(20 * 1024, 'x')));
        q.addBindValue(song.groups[1].id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec());
        m_editor->setSongId(m_editor->songId());
        QVERIFY2(m_editor->warnings().join(' ').contains("too much style"), qPrintable(m_editor->warnings().join(' ')));

        m_editor->selectSlide(slideKey(2), false);   // the chorus
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->flush());
        m_editor->setTitle("Renamed");
        QVERIFY(m_editor->error().isEmpty());
        QCOMPARE(m_songs->loadSong(song.id)->groups[1].slideOverride(0)["later"].toString().size(), 20 * 1024);
    }

    // #124: a slide whose stored style is too large shows and edits as the output has it: the
    // template's, and an edit starts from there instead of growing what can't be saved.
    void anOversizedSlideStyleEditsFromTheTemplates()
    {
        const QJsonObject green{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#00ff00"}}}}},
                                {"later", QString(20 * 1024, 'x')}};
        storeRawGroup(1, {"Amazing grace"}, {green});
        m_editor->setSongId(m_editor->songId());
        m_editor->selectSlide(slideKey(1), false);
        QCOMPARE(m_editor->slideStyle()["color"].toString(), previewStyle(1).color);
        QCOMPARE(m_editor->overriddenProperties(), QStringList());
        QCOMPARE(previewSlide(1)["overrides"].toInt(), 0);

        // A reset beside a styled slide changes nothing it shows, so what's stored stays.
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->selectSlide(slideKey(1), true);
        m_editor->resetSlideProperty("color");
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1), green);

        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("weight", 800);
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join(' ')));
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1), (QJsonObject{{"regions", QJsonObject{{"main", QJsonObject{{"weight", 800}}}}}}));
    }

    // #124: a song stored over the total but with every slide within its limit shows them all,
    // and the editor doesn't say otherwise.
    void aStoredTotalOverTheLimitShowsEverySlidesStyle()
    {
        const QJsonObject gold{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}},
                               {"later", QString(songlimits::kSlideOverrideBytes / 2, 'x')}};
        QJsonArray slides, overrides;
        for (int i = 0; i * songlimits::kSlideOverrideBytes / 2 <= songlimits::kOverrideBytes; ++i) {
            slides << QString::number(i);
            overrides << gold;
        }
        storeRawGroup(1, slides, overrides);
        m_editor->setSongId(m_editor->songId());
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join(' ')));
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
    }

    // PR #123 review: a failed save on one song doesn't stop another's style edits saving.
    void aFailedSaveOnOneSongDoesntBlockTheNext()
    {
        const QString tooLong = m_editor->lyrics().replace("My chains are gone", QString(songlimits::kCharactersPerSlide + 1, 'a'));
        m_editor->applyLyrics(tooLong);
        QVERIFY(!m_editor->error().isEmpty());
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOne\n"));
        m_editor->setSongId(m_songs->selectedId());
        QVERIFY(m_editor->error().isEmpty());
        m_editor->selectSlide(slideKey(0), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->flush());
        QCOMPARE(storedColor(0), QStringLiteral("#ffcc00"));
    }

    void lyricEditsKeepSlideStyles()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QString text = m_editor->lyrics();
        text.replace("Amazing grace how sweet", "Amazing grace, how sweet");
        m_editor->applyLyrics(text);
        QCOMPARE(m_editor->selectedKeys(), QStringList{slideKey(1)});
        QCOMPARE(storedColor(1), QStringLiteral("#ffcc00"));
        QVERIFY(m_songs->loadSong(QUuid::fromString(m_editor->songId()))->groups[1].slides[0].startsWith("Amazing grace, how"));
    }

    // #124: the selection follows its slide through a lyrics edit that moves it, and leaves
    // one that's gone.
    void theSelectionFollowsItsSlideThroughALyricsEdit()
    {
        m_editor->applyLyrics(m_editor->lyrics().replace("Amazing grace how sweet the sound\nThat saved a wretch like me", "one\n\ntwo\n\nthree"));
        const QString verse = strings(m_editor->groups(), "id")[1];
        m_editor->selectSlide(verse + "/1", false);   // "two"
        m_editor->selectSlide(verse + "/2", true);    // "three"
        m_editor->applyLyrics(m_editor->lyrics().replace("one\n\ntwo\n\nthree", "two\n\nthree, changed\n\none\n\nnew"));
        QCOMPARE(m_editor->selectedKeys(), QStringList{verse + "/0"});
    }

    // Edit > Undo reverts a style edit and saves the song, and Redo reapplies it (#404).
    void aStyleEditIsUndoneAndRedone()
    {
        QVERIFY(!m_editor->canUndo());
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->canUndo());
        QVERIFY(!m_editor->canRedo());
        m_editor->undo();
        QCOMPARE(previewStyle(1).color, builtInLyricsTemplate().regions[0].style.color);
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1), QJsonObject());
        QVERIFY(!m_editor->canUndo());
        QVERIFY(m_editor->canRedo());
        m_editor->redo();
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        QVERIFY(m_editor->flush());
        QCOMPARE(storedColor(1), QStringLiteral("#ffcc00"));
        QVERIFY(m_editor->canUndo());
        QVERIFY(!m_editor->canRedo());
    }

    // Dragging a slider, or nudging a box key by key, undoes in one step. An edit to another
    // property is a separate step.
    void editsThatKeepComingAreOneStep()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        for (double opacity : {0.2, 0.3, 0.4})
            m_editor->setSlideProperty("shadow.opacity", opacity);
        for (int i = 0; i < 3; ++i)
            m_editor->nudgeSlideFrame(0.01, 0);
        const double x = previewStyle(1).frame.x();
        m_editor->undo();
        QCOMPARE(previewStyle(1).frame.x(), builtInLyricsTemplate().regions[0].style.frame.x());
        QCOMPARE(previewStyle(1).shadow.opacity, 0.4);
        m_editor->undo();
        QCOMPARE(previewStyle(1).shadow.opacity, builtInLyricsTemplate().regions[0].style.shadow.opacity);
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        m_editor->redo();
        m_editor->redo();
        QCOMPARE(previewStyle(1).frame.x(), x);
    }

    // Setting the same property on another slide is a separate step, however soon it follows.
    void styleEditsOnAnotherSlideAreTheirOwnStep()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->undo();
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        QCOMPARE(previewStyle(2).color, builtInLyricsTemplate().regions[0].style.color);
        QCOMPARE(m_editor->selectedKeys(), QStringList{slideKey(2)});
        m_editor->undo();
        QCOMPARE(previewStyle(1).color, builtInLyricsTemplate().regions[0].style.color);
        QCOMPARE(m_editor->selectedKeys(), QStringList{slideKey(1)});
    }

    // A title the library refused is undone alone; the edit saved before it stays.
    void anUndoAfterARefusedSaveDropsOnlyThatEdit()
    {
        const QString verse = strings(m_editor->groups(), "id")[1];
        QVERIFY(!m_editor->splitSlideAt(verse + "/0", 10).isEmpty());
        const QString split = m_editor->lyrics();
        QSqlQuery q(m_songs->library()->database());
        QVERIFY2(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"),
                 qPrintable(q.lastError().text()));
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(!m_editor->error().isEmpty());
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        m_editor->undo();
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QCOMPARE(m_editor->lyrics(), split);
        QVERIFY(m_editor->error().isEmpty());
        QCOMPARE(lyricsText(*m_songs->loadSong(QUuid::fromString(m_editor->songId()))), split);
        QVERIFY(m_editor->canUndo());   // the split is still a step
    }

    // An edit made after a refused one joins it: one undo drops both, and the edit saved
    // before them stays.
    void anEditAfterARefusedSaveIsUndoneWithIt()
    {
        const QString verse = strings(m_editor->groups(), "id")[1];
        QVERIFY(!m_editor->splitSlideAt(verse + "/0", 10).isEmpty());
        const QString split = m_editor->lyrics();
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        m_editor->undo();
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QCOMPARE(previewStyle(1).color, builtInLyricsTemplate().regions[0].style.color);
        QCOMPARE(m_editor->lyrics(), split);
        QVERIFY(m_editor->canUndo());
        const Song stored = *m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QCOMPARE(stored.title, QStringLiteral("Amazing Grace"));
        QCOMPARE(lyricsText(stored), split);
    }

    // A slide edit refused after a refused title keeps the title waiting to save, so undo drops
    // the title; it doesn't take the song for one changed outside the editor.
    void aRefusedSlideEditAfterARefusedSaveKeepsTheHistory()
    {
        const QString verse = strings(m_editor->groups(), "id")[1];
        QVERIFY(!m_editor->splitSlideAt(verse + "/0", 10).isEmpty());
        const QString split = m_editor->lyrics();
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(m_editor->splitSlideAt(verse + "/1", 3).isEmpty());
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace (My Chains Are Gone)"));
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        m_editor->undo();
        QVERIFY2(!m_editor->error().contains("outside"), qPrintable(m_editor->error()));
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QCOMPARE(m_editor->lyrics(), split);
        QVERIFY(m_editor->canUndo());
    }

    // Reflow ends a typing step when the cursor leaves the slide or the text loses focus.
    void endTypingStepStartsANewStep()
    {
        const QString original = m_editor->lyrics();
        const QString first = QString(original).replace("set free", "set free!");
        m_editor->applyLyrics(first);
        m_editor->endTypingStep();
        m_editor->applyLyrics(QString(first).replace("Amazing grace", "Amazing grace!"));
        m_editor->undo();
        QCOMPARE(m_editor->lyrics(), first);
        m_editor->undo();
        QCOMPARE(m_editor->lyrics(), original);
    }

    // An edit recorded while the library was busy, then refused on the retry: undo goes back past
    // it to what the library has, instead of showing the refused title again.
    void aBusyEditRefusedLaterIsUndone()
    {
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY2(m_editor->error().startsWith("Couldn't save"), qPrintable(m_editor->error()));
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        QVERIFY(m_editor->canUndo());
        m_editor->undo();
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QVERIFY(m_editor->error().isEmpty());
        QCOMPARE(m_songs->loadSong(QUuid::fromString(m_editor->songId()))->title, QStringLiteral("Amazing Grace"));
    }

    // With nothing left to undo and the library refusing even the song as it was, a new edit
    // turns Undo on, so it can be dropped.
    void anEditJoiningARefusedStateTurnsUndoOn()
    {
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            m_editor->setTitle("Amazing Grace (My Chains Are Gone)");   // busy: recorded
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY2(m_editor->error().startsWith("Couldn't save"), qPrintable(m_editor->error()));
        m_editor->undo();   // back to the song as opened, whose save is refused too
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QVERIFY(!m_editor->canUndo());
        QSignalSpy history(m_editor.get(), &SongEditor::historyChanged);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(history.count() > 0);
        QVERIFY(m_editor->canUndo());
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        m_editor->undo();
        QCOMPARE(previewStyle(1).color, builtInLyricsTemplate().regions[0].style.color);
    }

    // The first edit after opening, refused, can be undone too: Undo is on while it shows.
    void aRefusedFirstEditCanBeUndone()
    {
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        QSignalSpy history(m_editor.get(), &SongEditor::historyChanged);
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(m_editor->canUndo());
        QVERIFY(history.count() > 0);   // the menu item follows
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        m_editor->undo();
        QCOMPARE(m_editor->title(), QStringLiteral("Amazing Grace"));
        QVERIFY(!m_editor->canUndo());
    }

    // Another library, even a copy holding this song, starts the history again: undo mustn't
    // write this library's edits into it.
    void anotherLibraryStartsTheHistoryAgain()
    {
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(m_editor->canUndo());
        const QString copy = m_dir.filePath("copy");
        QVERIFY(QDir().mkpath(copy));
        QSqlQuery vacuum(m_songs->library()->database());
        QVERIFY2(vacuum.exec(QStringLiteral("VACUUM INTO '%1'").arg(copy + "/library.sqlite")),
                 qPrintable(vacuum.lastError().text()));
        QVERIFY(m_songs->openLibrary(copy));
        QVERIFY(!m_editor->canUndo());
    }

    // A slide edit the library refuses doesn't record a step, and the redo steps stay.
    void aRefusedSlideEditLeavesTheHistory()
    {
        const QString verse = strings(m_editor->groups(), "id")[1];
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        m_editor->undo();
        QVERIFY(m_editor->canRedo());
        QSqlQuery q(m_songs->library()->database());
        QVERIFY2(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"),
                 qPrintable(q.lastError().text()));
        const QString lyrics = m_editor->lyrics();
        QVERIFY(m_editor->splitSlideAt(verse + "/0", 10).isEmpty());
        QCOMPARE(m_editor->lyrics(), lyrics);
        QVERIFY(!m_editor->canUndo());
        QVERIFY(m_editor->canRedo());
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        m_editor->redo();
        QCOMPARE(m_songs->loadSong(QUuid::fromString(m_editor->songId()))->title, QStringLiteral("Amazing Grace (My Chains Are Gone)"));
    }

    // Undo doesn't wait for a busy library. The editor shows the undone state at once and saves
    // it when the library is free.
    void anUndoWhileTheLibraryIsBusySavesLater()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->flush());
        {
            OtherProgram other(m_dir.filePath(QString::number(m_n)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            m_editor->undo();
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(previewStyle(1).color, builtInLyricsTemplate().regions[0].style.color);
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(storedOverride(1), QJsonObject());
        QVERIFY(m_editor->canRedo());
    }

    // Neither undo nor a later edit restores a song deleted outside the editor.
    void aSongDeletedOutsideIsntWrittenBack()
    {
        const QUuid id = QUuid::fromString(m_editor->songId());
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(SongStore(*m_songs->library()).remove(id).ok);
        m_editor->undo();
        QVERIFY(!m_editor->loaded());
        QVERIFY(!m_editor->canUndo());
        QCOMPARE(m_editor->error(), QStringLiteral("That song is no longer in the library."));
        m_editor->setTitle("Back again");
        QVERIFY(!m_songs->loadSong(id));
    }

    // Undo reverts and saves each of these edits: splitting, removing and moving slides, retyping
    // a slide, and changing the arrangement.
    void slideAndArrangementEditsAreUndone()
    {
        const QUuid id = QUuid::fromString(m_editor->songId());
        const Song original = *m_songs->loadSong(id);
        const QString verse = strings(m_editor->groups(), "id")[1];
        const QString chorus = strings(m_editor->groups(), "id")[2];
        m_editor->selectSlide(verse + "/0", false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->flush());
        const Song styled = *m_songs->loadSong(id);

        QVERIFY(!m_editor->splitSlideAt(verse + "/0", 10).isEmpty());
        QVERIFY(m_editor->moveSlide(verse + "/1", chorus, 0));
        QVERIFY(m_editor->removeSlide(chorus + "/0"));
        QVERIFY(m_editor->setSlideText(verse + "/0", "Amazing"));
        m_editor->removeStep(0);
        for (int i = 0; i < 5; ++i)
            m_editor->undo();
        const Song back = *m_songs->loadSong(id);
        QCOMPARE(back.groups, styled.groups);
        QCOMPARE(back.arrangements, styled.arrangements);
        QCOMPARE(m_editor->lyrics(), lyricsText(original));
        m_editor->undo();
        QVERIFY(m_editor->flush());
        QCOMPARE(m_songs->loadSong(id)->groups, original.groups);
        QVERIFY(!m_editor->canUndo());
    }

    // Edit mode's Add Group menu adds groups through the editor, so each add is one undo step (#508).
    void anAddedGroupIsUndone()
    {
        const QUuid id = QUuid::fromString(m_editor->songId());
        const Song original = *m_songs->loadSong(id);
        QVERIFY(!m_editor->addGroup("Bridge").isEmpty());
        QVERIFY(strings(m_editor->groups(), "label").contains("Bridge"));
        m_editor->undo();
        QVERIFY(m_editor->flush());
        QCOMPARE(m_songs->loadSong(id)->groups, original.groups);
        QCOMPARE(m_songs->loadSong(id)->arrangements, original.arrangements);
        QVERIFY(!m_editor->canUndo());
    }

    // The Add Group menu offers bare names like "Verse". A second group of a kind gets the next
    // number, so Planning Center sequences can still tell the groups apart (#508). Sequence
    // matching counts an unnumbered group as 1.
    void anAddedGroupIsNumberedAfterItsKind()
    {
        auto *groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QVERIFY(groups->setColor(int(groups->names().indexOf("Verse")), "#0A0B0C"));
        const auto label = [&](const QString &id) {
            for (const QVariant &g : m_editor->groups()) {
                if (g.toMap().value("id").toString() == id)
                    return g.toMap();
            }
            return QVariantMap();
        };

        const QVariantMap verse = label(m_editor->addGroup("Verse"));   // the song has Verse 1
        QCOMPARE(verse.value("label").toString(), "Verse 2");
        QCOMPARE(verse.value("color").toString(), "#0A0B0C");
        QCOMPARE(label(m_editor->addGroup("verse")).value("label").toString(), "verse 3");
        QCOMPARE(label(m_editor->addGroup("Bridge")).value("label").toString(), "Bridge");
        QCOMPARE(label(m_editor->addGroup("Bridge")).value("label").toString(), "Bridge 2");
        QCOMPARE(label(m_editor->addGroup("Spanish - Bridge")).value("label").toString(), "Spanish - Bridge");
        QCOMPARE(label(m_editor->addGroup("Spanish - Bridge")).value("label").toString(), "Spanish - Bridge 2");
        // A language after the name stays last, where parseLabel looks for it.
        QCOMPARE(label(m_editor->addGroup("Bridge Tamil")).value("label").toString(), "Bridge Tamil");
        QCOMPARE(label(m_editor->addGroup("Bridge Tamil")).value("label").toString(), "Bridge 2 Tamil");
        QCOMPARE(label(m_editor->addGroup("Bridge Tamil")).value("label").toString(), "Bridge 3 Tamil");
        QCOMPARE(label(m_editor->addGroup("Chorus 5")).value("label").toString(), "Chorus 5");   // a number is kept
    }

    // Reflow applies typing at each pause, and one undo reverts all the pauses of one burst.
    void lyricsTypedInOneGoAreOneStep()
    {
        const QString original = m_editor->lyrics();
        m_editor->applyLyrics(QString(original).replace("set free", "set free!"));
        m_editor->applyLyrics(QString(original).replace("set free", "set free!!"));
        QSignalSpy reset(m_editor.get(), &SongEditor::lyricsReset);
        m_editor->undo();
        QCOMPARE(reset.count(), 1);   // Reflow's text shows it
        QCOMPARE(m_editor->lyrics(), original);
        QCOMPARE(lyricsText(*m_songs->loadSong(QUuid::fromString(m_editor->songId()))), original);
    }

    void anotherSongStartsItsOwnHistory()
    {
        const QString first = m_editor->songId();
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        QVERIFY(m_editor->canUndo());
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        QSignalSpy history(m_editor.get(), &SongEditor::historyChanged);
        m_editor->setSongId(m_songs->selectedId());
        QVERIFY(history.count() > 0);
        QVERIFY(!m_editor->canUndo());
        m_editor->setSongId(first);
        QVERIFY(!m_editor->canUndo());
    }

    // Another program or a re-import changed the song. Undo would overwrite that change, so the
    // editor resets its history and shows the library's copy.
    void aChangeFromOutsideClearsTheHistory()
    {
        const QUuid id = QUuid::fromString(m_editor->songId());
        m_editor->setTitle("Amazing Grace (My Chains Are Gone)");
        Song outside = *m_songs->loadSong(id);
        outside.credits.copyright = "Public Domain";
        QVERIFY(SongStore(*m_songs->library()).updatePcoLink(outside).ok);   // as a re-import: the song's times stay
        m_editor->undo();
        QVERIFY(!m_editor->canUndo());
        QVERIFY2(m_editor->error().contains("changed outside"), qPrintable(m_editor->error()));
        QCOMPARE(m_editor->credits().value("copyright").toString(), QStringLiteral("Public Domain"));
        const Song stored = *m_songs->loadSong(id);
        QCOMPARE(stored.title, QStringLiteral("Amazing Grace (My Chains Are Gone)"));
        QCOMPARE(stored.credits.copyright, QStringLiteral("Public Domain"));
    }

    // The controls in Edit mode: select a tile, see its marker and the highlighted field, reset it.
    void editModeStylesASlide()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        SongEditor *windowEditor = session(main);
        auto *controls = findItem(editView, "slideStyle");
        QVERIFY(controls);
        QVERIFY(!controls->isVisible());   // nothing selected

        // Looked up each time: the grid makes new tiles whenever the slides change.
        auto item = [&](QQuickItem *in, const char *name) { return in ? findItem(in, name) : nullptr; };
        QQuickItem *strip = findItem(editView, "slideStrip");
        QVERIFY(strip);
        auto tile = [&] { return slideTile(strip, 1); };
        auto centre = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
        QTRY_VERIFY(tile());
        QTest::mouseClick(main, Qt::LeftButton, {}, centre(tile()));
        QCOMPARE(windowEditor->selectedKeys().size(), 1);
        QTRY_VERIFY(controls->isVisible());

        windowEditor->setSlideProperty("color", "#ffcc00");
        QTRY_VERIFY(item(tile(), "overrideMarker") && item(tile(), "overrideMarker")->isVisible());
        QTRY_VERIFY(item(controls, "reset_color") && item(controls, "reset_color")->isVisible());
        QTest::mouseClick(main, Qt::LeftButton, {}, centre(item(controls, "reset_color")));
        QTRY_VERIFY(windowEditor->overriddenProperties().isEmpty());
        QTRY_VERIFY(item(tile(), "overrideMarker") && !item(tile(), "overrideMarker")->isVisible());

        // The transition control edits the slide's override, and its reset puts it back.
        QQuickItem *transition = item(controls, "slideTransition");
        QVERIFY(transition);
        const QVariant fadeKind = QVariantMap{{"kind", "fade"}};
        QMetaObject::invokeMethod(transition, "edited", Q_ARG(QVariant, fadeKind));
        QCOMPARE(windowEditor->slideTransition()["kind"].toString(), QStringLiteral("fade"));
        QTRY_VERIFY(item(transition, "resetTransition") && item(transition, "resetTransition")->isVisible());
        QTest::mouseClick(main, Qt::LeftButton, {}, centre(item(transition, "resetTransition")));
        QTRY_VERIFY(!windowEditor->slideTransitionOverridden());

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            windowEditor->setSlideProperty("weight", 800);
            QTest::qWait(300);
            main->grabWindow().save(dir + "/song-editor-slide-style.png");
        }
    }

    // #158: Edit opens the song in the operator window's Edit mode, not in a window of its own.
    void editingASongOpensEditMode()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QCOMPARE(main->property("mode").toString(), QStringLiteral("edit"));
        QCOMPARE(session(main)->songId(), m_songs->selectedId());
        QQuickItem *title = findItem(view(main, "editView"), "songTitle");
        QVERIFY(title && title->isVisible());
        QCOMPARE(title->property("text").toString(), QStringLiteral("Amazing Grace"));
    }

    // In Edit mode, Edit > Undo and Redo act on the song when the user isn't typing in a field
    // (#404). A field being typed in keeps its own undo and redo.
    void theEditMenusUndoReachesTheSongEditor()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *song = session(main);
        QObject *undo = main->findChild<QObject *>("undoAction");
        QObject *redo = main->findChild<QObject *>("redoAction");
        QVERIFY(undo && redo);
        QVERIFY(!undo->property("enabled").toBool());
        song->selectSlide(song->previewSlides().value(1).toMap().value("key").toString(), false);
        song->setSlideProperty("color", "#ffcc00");
        main->contentItem()->forceActiveFocus();
        QTRY_VERIFY(undo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(undo, "trigger"));
        QVERIFY(!song->canUndo());
        QVERIFY(redo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(redo, "trigger"));
        QVERIFY(song->canUndo());

        // While the user types in the title field, the field's own undo comes first.
        auto *title = qobject_cast<QQuickItem *>(findItem(view(main, "editView"), "songTitle"));
        QVERIFY(title);
        title->forceActiveFocus();
        QTRY_VERIFY(title->hasActiveFocus());
        QTest::keyClick(main, Qt::Key_X);
        QVERIFY(title->property("canUndo").toBool());
        QVERIFY(QMetaObject::invokeMethod(undo, "trigger"));
        QCOMPARE(title->property("text").toString(), QStringLiteral("Amazing Grace"));
        QVERIFY(song->canUndo());   // the song's edit is still there
    }

    // #177: direct per-slide CRUD on SongEditor keeps Group::slides and Group::slideOverrides
    // in lockstep (ADR 0002), preserves overrides on in-place text edits, and syncs lyrics().
    void directSlideCrudKeepsOverridesInStep()
    {
        // kLyrics has Intro (0), Verse 1 (1), Chorus (2), Verse 1 (3), Chorus (4).
        QVERIFY(!m_editor->previewSlides().isEmpty());
        const QString firstKey = slideKey(0);
        QCOMPARE(m_editor->activeSlideKey(), firstKey);
        QVERIFY(!previewSlide(0)["groupId"].toString().isEmpty());
        QCOMPARE(previewSlide(0)["indexInGroup"].toInt(), 0);

        const QString verseId = previewSlide(1)["groupId"].toString();
        const QString chorusId = previewSlide(2)["groupId"].toString();
        QVERIFY(verseId != chorusId);

        // Invalid or nonexistent groupId is rejected without creating a group.
        const int groupCountBefore = m_editor->groups().size();
        QVERIFY(m_editor->addSlide("not-a-uuid").isEmpty());
        QVERIFY(m_editor->addSlide(QUuid::createUuid().toString(QUuid::WithoutBraces)).isEmpty());
        QCOMPARE(m_editor->groups().size(), groupCountBefore);

        // Give Verse 1's slide 0 an override, then edit its text in place (normalizing CRLF).
        m_editor->selectSlide(verseId + "/0", false);
        QCOMPARE(m_editor->activeSlideKey(), verseId + "/0");
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->flush());

        QSignalSpy lyricsReset(m_editor.get(), &SongEditor::lyricsReset);
        QVERIFY(m_editor->setSlideText(verseId + "/0", "Edited line one\r\nEdited line two"));
        QCOMPARE(lyricsReset.count(), 1);
        QCOMPARE(previewSlide(1)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        QVERIFY(m_editor->lyrics().contains("Edited line one"));

        // Over-limit text edit is refused without blanking previewSlides().
        QVERIFY(!m_editor->setSlideText(verseId + "/0", QString(songlimits::kCharactersPerSlide + 1, 'x')));
        QVERIFY(m_editor->error().contains("characters"));
        QVERIFY(!m_editor->previewSlides().isEmpty());
        QCOMPARE(previewSlide(1)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));

        // Insert a blank slide after Verse 1's slide 0 (becomes verseId/1).
        const QString inserted = m_editor->addSlide(verseId, 0);
        QCOMPARE(inserted, verseId + "/1");
        QCOMPARE(m_editor->selectedKeys(), QStringList{inserted});
        QCOMPARE(previewSlide(1)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        QCOMPARE(previewSlide(2)["text"].toString(), QString());

        // Within-group moveSlide reorders slides and parallel overrides together.
        QVERIFY(m_editor->moveSlide(verseId + "/1", verseId, 0));
        QCOMPARE(m_editor->selectedKeys(), QStringList{verseId + "/0"});
        QCOMPARE(previewSlide(1)["text"].toString(), QString());
        QCOMPARE(previewSlide(2)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));
        QCOMPARE(previewStyle(2).color, QStringLiteral("#ffcc00"));
        QVERIFY(m_editor->moveSlide(verseId + "/0", verseId, 99));   // clamped to end
        QCOMPARE(m_editor->selectedKeys(), QStringList{verseId + "/1"});
        QCOMPARE(previewSlide(1)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));

        // Duplicate the overridden slide (verseId/0 -> verseId/1; blank shifts to verseId/2).
        const QString dup = m_editor->duplicateSlide(verseId + "/0");
        QCOMPARE(dup, verseId + "/1");
        QCOMPARE(m_editor->selectedKeys(), QStringList{dup});
        QCOMPARE(previewSlide(2)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));
        QCOMPARE(previewStyle(2).color, QStringLiteral("#ffcc00"));

        // Move the duplicated slide across into Chorus at index 0.
        QVERIFY(m_editor->moveSlide(dup, chorusId, 0));
        QCOMPARE(m_editor->selectedKeys(), QStringList{chorusId + "/0"});
        const int chorusStart = 3;   // Intro (0), Verse 1 slides 0 & 1 (1, 2), Chorus starts at 3
        QCOMPARE(previewSlide(chorusStart)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));
        QCOMPARE(previewStyle(chorusStart).color, QStringLiteral("#ffcc00"));

        // Remove the blank slide (verseId/1): Verse 1's edited slide 0 keeps its override.
        QVERIFY(m_editor->removeSlide(verseId + "/1"));
        QCOMPARE(previewSlide(1)["text"].toString(), QStringLiteral("Edited line one\nEdited line two"));
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));

        // Add a new Tag group (with default color) and then delete its only slide -> group is removed too.
        const QString arrId = m_editor->addArrangement("Sunday");
        m_editor->selectArrangement(arrId);
        const QString tagId = m_editor->addGroup("Tag");
        QVERIFY(!tagId.isEmpty());
        QCOMPARE(m_editor->selectedKeys(), QStringList{tagId + "/0"});
        bool foundTag = false;
        for (const QVariant &g : m_editor->groups()) {
            const QVariantMap m = g.toMap();
            if (m["id"].toString() == tagId) {
                foundTag = true;
                QCOMPARE(m["color"].toString(), QStringLiteral("#27AE60"));
                QCOMPARE(m["slideCount"].toInt(), 1);
            }
        }
        QVERIFY(foundTag);
        QVERIFY(m_editor->removeSlide(tagId + "/0"));
        for (const QVariant &g : m_editor->groups())
            QVERIFY(g.toMap()["id"].toString() != tagId);

        // Moving the only slide out of a group removes the emptied source group.
        const QString bridgeId = m_editor->addGroup("Bridge");
        QVERIFY(!bridgeId.isEmpty());
        QVERIFY(m_editor->moveSlide(bridgeId + "/0", chorusId, 0));
        for (const QVariant &g : m_editor->groups())
            QVERIFY(g.toMap()["id"].toString() != bridgeId);

        // #124: duplicating a slide with an oversized stored override copies only what shows ({}).
        const QJsonObject oversized{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#00ff00"}}}}},
                                    {"later", QString(20 * 1024, 'x')}};
        storeRawGroup(0, {"Intro slide"}, {oversized});
        m_editor->setSongId(m_editor->songId());
        const QString dupIntro = m_editor->duplicateSlide(slideKey(0));
        QVERIFY(!dupIntro.isEmpty());
        QVERIFY(m_editor->error().isEmpty());
        QCOMPARE(storedOverride(1), QJsonObject());

        // Reload from SQLite and verify ADR 0002 invariant (slides.size() == slideOverrides.size()).
        const std::optional<Song> stored = m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QVERIFY(stored);
        for (const Group &g : stored->groups)
            QCOMPARE(g.slideOverrides.size(), g.slides.size());
    }

    // The size fields resize the box on every selected slide, each from that slide's frame (#400).
    // With the aspect ratio locked, each box keeps its own aspect ratio.
    void theSizeFieldsResizeEachSelectedSlide()
    {
        const QString a = slideKey(1), b = slideKey(2);
        m_editor->selectSlide(a, false);
        m_editor->setSlideProperty("frame.w", 0.4);
        m_editor->setSlideProperty("frame.h", 0.2);
        m_editor->selectSlide(b, false);
        m_editor->setSlideProperty("frame.w", 0.3);
        m_editor->setSlideProperty("frame.h", 0.3);
        m_editor->selectSlide(a, true);

        QSignalSpy changedSpy(m_editor.get(), &SongEditor::changed);
        m_editor->resizeSelectedFrame(Qt::Horizontal, 0.6, true);
        QCOMPARE(changedSpy.count(), 1);
        QCOMPARE(previewStyle(1).frame.size(), QSizeF(0.6, 0.3));
        QCOMPARE(previewStyle(2).frame.size(), QSizeF(0.6, 0.6));

        m_editor->resizeSelectedFrame(Qt::Vertical, 0.4, false);
        QCOMPARE(previewStyle(1).frame.size(), QSizeF(0.6, 0.4));
        QCOMPARE(previewStyle(2).frame.size(), QSizeF(0.6, 0.4));
        QCOMPARE(m_editor->overriddenProperties(), (QStringList{"frame.h", "frame.w"}));
    }

    // Turning a box and mirroring it are ordinary edits, and each is one undo step (#401).
    void aBoxIsTurnedAndUndone()
    {
        m_editor->selectSlide(slideKey(1), false);
        const RegionStyle before = previewStyle(1);
        m_editor->setSlideProperty("rotation", 30);
        m_editor->setSlideProperty("flipH", true);
        QCOMPARE(previewStyle(1).rotation, 30.0);
        QVERIFY(previewStyle(1).flipH);
        QCOMPARE(previewStyle(1).frame, before.frame);
        m_editor->undo();
        QVERIFY(!previewStyle(1).flipH);
        QCOMPARE(previewStyle(1).rotation, 30.0);
        m_editor->undo();
        QCOMPARE(previewStyle(1), before);
        m_editor->redo();
        QCOMPARE(previewStyle(1).rotation, 30.0);
    }

    // The Scaling control's choices on one slide (#402). Each choice is one undo step.
    void aSlideChoosesHowItsTextScales()
    {
        const RegionStyle base = previewStyle(1);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideScaling("fill");
        QVERIFY(previewStyle(1).growToFit);
        QCOMPARE(previewStyle(1).minSize, base.minSize);
        QCOMPARE(m_editor->overriddenProperties(), QStringList{"growToFit"});
        QCOMPARE(m_editor->slideScaling(), QStringLiteral("fill"));

        m_editor->setSlideScaling("fixed");
        QCOMPARE(m_editor->slideScaling(), QStringLiteral("fixed"));
        QVERIFY(!previewStyle(1).growToFit);
        QCOMPARE(previewStyle(1).minSize, base.maxSize);
        QCOMPARE(m_editor->overriddenProperties(), QStringList{"minSize"});

        // When a fixed size changes to Fill the Box, the text can shrink again.
        m_editor->setSlideScaling("fill");
        QCOMPARE(previewStyle(1).minSize, base.minSize);
        QCOMPARE(m_editor->overriddenProperties(), QStringList{"growToFit"});

        m_editor->setSlideScaling("shrink");
        QCOMPARE(previewStyle(1), base);
        QVERIFY(m_editor->overriddenProperties().isEmpty());

        m_editor->undo();
        QVERIFY(previewStyle(1).growToFit);
        m_editor->undo();
        QCOMPARE(previewStyle(1).minSize, base.maxSize);
        m_editor->undo();
        QVERIFY(previewStyle(1).growToFit);
        m_editor->undo();
        QCOMPARE(previewStyle(1), base);

        m_editor->setSlideScaling("stretch");   // no such choice
        QCOMPARE(previewStyle(1), base);
    }

    // The selected slides get the same choice in one undo step, and each keeps its own text size (#402).
    void selectedSlidesScaleTogether()
    {
        const RegionStyle base = previewStyle(1);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideTextSize(0.06, true);
        const RegionStyle fixed = previewStyle(1);
        m_editor->selectSlide(slideKey(2), true);
        QVERIFY(m_editor->mixedProperties().contains("minSize"));
        m_editor->setSlideScaling("fill");
        for (int i : {1, 2}) {
            QVERIFY(previewStyle(i).growToFit);
            QCOMPARE(previewStyle(i).minSize, base.minSize);
        }
        QCOMPARE(previewStyle(1).maxSize, 0.06);
        QVERIFY(!m_editor->mixedProperties().contains("growToFit"));

        m_editor->undo();
        QCOMPARE(previewStyle(1), fixed);
        QCOMPARE(previewStyle(2), base);
        QVERIFY(!m_editor->mixedProperties().contains("growToFit"));
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideScaling("fill");
        m_editor->selectSlide(slideKey(2), true);
        QVERIFY(m_editor->mixedProperties().contains("growToFit"));
    }

    // The Scaling row's reset undoes both properties that a choice can set, in one undo step (#402).
    void resettingTheScalingFollowsTheTemplateAgain()
    {
        const RegionStyle base = previewStyle(1);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("minSize", 0.05);
        m_editor->setSlideScaling("fill");
        QCOMPARE(m_editor->overriddenProperties(), (QStringList{"growToFit", "minSize"}));
        const RegionStyle filled = previewStyle(1);
        m_editor->resetSlideScaling();
        QCOMPARE(previewStyle(1), base);
        QVERIFY(m_editor->overriddenProperties().isEmpty());
        m_editor->undo();
        QCOMPARE(previewStyle(1), filled);
    }

    // A slide whose text is smaller than the template's smallest size keeps a smallest size of its own, so
    // its growth can be reset, alone or with other slides (#402).
    void resettingTheScalingOfSmallText()
    {
        const RegionStyle base = previewStyle(1);
        QVERIFY(base.minSize > 0.03);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideTextSize(0.03, false);
        m_editor->setSlideScaling("fill");
        const RegionStyle small = previewStyle(1);
        m_editor->selectSlide(slideKey(2), true);
        m_editor->setSlideScaling("fill");
        m_editor->resetSlideScaling();
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        QCOMPARE(previewStyle(1).maxSize, 0.03);
        QCOMPARE(previewStyle(1).minSize, 0.025);
        QVERIFY(!previewStyle(1).growToFit);
        QCOMPARE(previewStyle(2), base);
        m_editor->undo();
        QCOMPARE(previewStyle(1), small);
        QVERIFY(previewStyle(2).growToFit);
    }

    // Paste Style copies the Scaling choice and the fill behind the lines (#402).
    void pasteStyleCopiesGrowthAndTheLineFill()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideScaling("fill");
        m_editor->setSlideProperty("fill.enabled", true);
        m_editor->setSlideProperty("fill.lines", true);
        QVERIFY(m_editor->copySlideStyle());
        m_editor->selectSlide(slideKey(2), false);
        QVERIFY(m_editor->pasteSlideStyle());
        QCOMPARE(previewStyle(2), previewStyle(1));
        QVERIFY(previewStyle(2).growToFit && previewStyle(2).fill.lines);
    }

    // Only a turned box can stick out past the edge. Turning it upright with the field or the reset
    // moves it back onto the output in the same undo step (#401).
    void turningABoxUprightBringsItBackOntoTheOutput_data()
    {
        QTest::addColumn<bool>("byReset");
        QTest::newRow("the field") << false;
        QTest::newRow("the reset") << true;
    }
    void turningABoxUprightBringsItBackOntoTheOutput()
    {
        QFETCH(bool, byReset);
        m_editor->setOutputAspect(16.0 / 9.0);
        constexpr int kAll = int(Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->dragSlideFrame(QRectF(0.2, 0.4, 0.5, 0.1), kAll, 0, 0, false);
        m_editor->setSlideProperty("rotation", 90);
        m_editor->dragSlideFrame(previewStyle(1).frame, kAll, -0.4, 0, false);
        const QRectF strip = previewStyle(1).frame;
        QCOMPARE(strip, QRectF(-0.2, 0.4, 0.5, 0.1));

        if (byReset)
            m_editor->resetSlideProperty("rotation");
        else
            m_editor->setSlideProperty("rotation", 0);
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        QCOMPARE(previewStyle(1).rotation, 0.0);
        QCOMPARE(previewStyle(1).frame, QRectF(0, 0.4, 0.5, 0.1));
        m_editor->undo();
        QCOMPARE(previewStyle(1).rotation, 90.0);
        QCOMPARE(previewStyle(1).frame, strip);

        // An upright box still can't be put past the edge.
        m_editor->selectSlide(slideKey(2), false);
        const RegionStyle upright = previewStyle(2);
        m_editor->setSlideProperty("frame.x", -0.1);
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(previewStyle(2), upright);
    }

    // Slides can have templates of different shapes (#603). A turned box is aligned for the shape of its own
    // template, or for the output's shape if the template has none.
    void eachSelectedSlideIsAlignedForItsTemplatesShape()
    {
        Template four = saveTemplate("Four");
        four.shape = {4, 3};
        QVERIFY(m_templates->save(four).ok);
        m_editor->setOutputAspect(16.0 / 9.0);
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideTemplate(idText(four.id));
        m_editor->selectSlide(slideKey(1), true);
        m_editor->resizeSelectedFrame(Qt::Horizontal, 0.4, false);
        m_editor->resizeSelectedFrame(Qt::Vertical, 0.2, false);
        m_editor->setSlideProperty("rotation", 90);
        m_editor->alignSelectedFrame("left");
        // At 90 degrees the drawn box is 0.2 of the height, which is 0.1125 of the width at 16:9 and 0.15 at 4:3.
        QVERIFY(qAbs(previewStyle(1).frame.center().x() - 0.1125 / 2 - m_editor->safeAreaX()) < 1e-4);
        QVERIFY(qAbs(previewStyle(2).frame.center().x() - 0.15 / 2 - m_editor->safeAreaX()) < 1e-4);
    }

    // A template with its own shape places a turned box without the output's shape, so nothing is logged (review of
    // #603).
    void aTurnedBoxInAShapedTemplateNeedsNoOutput()
    {
        QTest::failOnWarning(QRegularExpression("can't be placed"));
        Template four = saveTemplate("Four");
        four.shape = {4, 3};
        QVERIFY(m_templates->save(four).ok);
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideTemplate(idText(four.id));
        m_editor->setSlideProperty("rotation", 90);
        m_editor->resizeSelectedFrame(Qt::Horizontal, 0.4, false);
        m_editor->resizeSelectedFrame(Qt::Vertical, 0.2, false);
        QCOMPARE(m_editor->outputAspect(), 0.0);
        m_editor->alignSelectedFrame("left");
        QVERIFY(qAbs(previewStyle(2).frame.center().x() - 0.15 / 2 - m_editor->safeAreaX()) < 1e-4);
    }

    // With several slides selected, each uses its own rotation (#401). When a size field changes a turned
    // box, the box keeps its center. An upright box keeps its x and y.
    void eachSelectedSlideUsesItsOwnRotation()
    {
        constexpr int kAll = int(Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge);
        const QRectF box(0.2, 0.4, 0.4, 0.2);
        m_editor->setOutputAspect(16.0 / 9.0);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->selectSlide(slideKey(2), true);
        m_editor->dragSlideFrame(box, kAll, 0, 0, false);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("rotation", 90);
        m_editor->selectSlide(slideKey(2), true);

        m_editor->resizeSelectedFrame(Qt::Horizontal, 0.5, false);
        QCOMPARE(previewStyle(1).frame, QRectF(0.15, 0.4, 0.5, 0.2));
        QCOMPARE(previewStyle(2).frame, QRectF(0.2, 0.4, 0.5, 0.2));

        // At 90 degrees the drawn box is 0.2 / (16 / 9) = 0.1125 of the width.
        m_editor->alignSelectedFrame("left");
        QVERIFY(qAbs(previewStyle(1).frame.center().x() - 0.1125 / 2 - m_editor->safeAreaX()) < 1e-4);
        QVERIFY(qAbs(previewStyle(2).frame.x() - m_editor->safeAreaX()) < 1e-4);

        // A drag puts both boxes in the same place, but the upright one stays on the output.
        m_editor->dragSlideFrame(QRectF(0.15, 0.4, 0.5, 0.2), kAll, -0.35, 0, false);
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        QCOMPARE(previewStyle(1).frame, QRectF(-0.2, 0.4, 0.5, 0.2));
        QCOMPARE(previewStyle(2).frame, QRectF(0, 0.4, 0.5, 0.2));
    }

    // The view sets the output's aspect ratio, and the rotation comes from the slide (#401).
    void aTurnedBoxResizesAlongItsOwnSides()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("rotation", 90);
        m_editor->setOutputAspect(4.0 / 3.0);
        const QRectF start(0.3, 0.4, 0.4, 0.2);
        // On a 4:3 output, 0.09 of the width is 0.12 of the height.
        const QVariantMap preview = m_editor->previewDragFrame(start, int(Qt::TopEdge), 0.09, 0);
        QCOMPARE(preview["frame"].toRectF().size(), QSizeF(0.4, 0.32));
        m_editor->dragSlideFrame(start, int(Qt::TopEdge), 0.09, 0);
        QCOMPARE(previewStyle(1).frame, preview["frame"].toRectF());
    }

    // A pasted style can turn a box upright on a slide whose template has it turned and past the edge.
    // The paste succeeds and moves the box onto the output (#401).
    void pastingARotationOfZeroKeepsTheBoxOnTheOutput()
    {
        Template own;
        useOwnTemplateOnSlide1(own);
        if (QTest::currentTestFailed())
            return;
        own.region("main")->style.rotation = 90;
        own.region("main")->style.frame = QRectF(-0.2, 0.4, 0.5, 0.1);
        QVERIFY(m_templates->save(own).ok);
        QTRY_COMPARE(previewStyle(1).frame, QRectF(-0.2, 0.4, 0.5, 0.1));

        m_editor->selectSlide(slideKey(2), false);
        m_editor->selectRegion("main");
        m_editor->setSlideProperty("rotation", 0);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->copySlideStyle());
        m_editor->selectSlide(slideKey(1), false);
        QVERIFY(m_editor->pasteSlideStyle());
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        QCOMPARE(previewStyle(1).rotation, 0.0);
        QCOMPARE(previewStyle(1).frame, QRectF(0, 0.4, 0.5, 0.1));
        m_editor->undo();
        QCOMPARE(previewStyle(1).frame, QRectF(-0.2, 0.4, 0.5, 0.1));
    }

    // A slide can get its rotation from its template and set only the box's position, past the edge. Pasted
    // onto an upright box, that position moves onto the output and the rest of the style is pasted (#401).
    void pastingAPositionPastTheEdgeKeepsTheBoxOnTheOutput()
    {
        Template own;
        useOwnTemplateOnSlide1(own);
        if (QTest::currentTestFailed())
            return;
        own.region("main")->style.rotation = 90;
        own.region("main")->style.frame = QRectF(0.2, 0.4, 0.5, 0.1);
        QVERIFY(m_templates->save(own).ok);
        QTRY_COMPARE(previewStyle(1).rotation, 90.0);

        m_editor->selectSlide(slideKey(1), false);
        m_editor->selectRegion("main");
        m_editor->setSlideProperty("frame.x", -0.2);
        m_editor->setSlideProperty("color", "#ffcc00");
        QCOMPARE(previewStyle(1).frame.x(), -0.2);
        QVERIFY(m_editor->copySlideStyle());
        m_editor->selectSlide(slideKey(2), false);
        QVERIFY(m_editor->pasteSlideStyle());
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        QCOMPARE(previewStyle(2).color, QStringLiteral("#ffcc00"));
        QCOMPARE(previewStyle(2).rotation, 0.0);
        QCOMPARE(previewStyle(2).frame.x(), 0.0);

        // A position the upright box can have is stored as it was copied, and nothing else is set.
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("frame.x", 0.05);
        QVERIFY(m_editor->copySlideStyle());
        m_editor->selectSlide(slideKey(2), false);
        QVERIFY(m_editor->pasteSlideStyle());
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(2).value("regions").toObject().value("main").toObject(),
                 (QJsonObject{{"color", "#ffcc00"}, {"frame", QJsonObject{{"x", 0.05}}}}));
    }

    // Reset box also resets the box's rotation and flips, and keeps the text's style (#401).
    void resetBoxClearsTheRotationAndFlips()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->setSlideProperty("rotation", 45);
        m_editor->setSlideProperty("flipH", true);
        m_editor->setSlideProperty("flipV", true);
        m_editor->resetSlideFrame();
        QCOMPARE(m_editor->overriddenProperties(), QStringList{"color"});
    }

    // A box's menu dims its reset items according to that box, which needn't be the selected one (#571).
    void aBoxThatIsntSelectedSaysWhatItCanReset()
    {
        useTemplateWithBox();
        const QVariantMap nothing{{"box", false}, {"text", false}};
        QCOMPARE(m_editor->boxResets("text"), nothing);
        QVERIFY(!m_editor->shownSlidesResettable());
        m_editor->selectSlide(slideKey(0), false);
        m_editor->selectRegion("text");
        m_editor->setSlideProperty("rotation", 45);
        QVERIFY(m_editor->setSlideRegionText(slideKey(0), "text", "One"));
        m_editor->selectRegion("main");
        QCOMPARE(m_editor->boxResets("text"), (QVariantMap{{"box", true}, {"text", true}}));
        QVERIFY(m_editor->shownSlidesResettable());
        QCOMPARE(m_editor->boxResets("main"), (QVariantMap{{"box", false}, {"text", false}}));

        // With no slide selected, the menu acts on the slide on the canvas, which is the first.
        m_editor->clearSelection();
        QCOMPARE(m_editor->boxResets("text"), (QVariantMap{{"box", true}, {"text", true}}));
        QVERIFY(m_editor->shownSlidesResettable());
        m_editor->selectSlide(slideKey(1), false);
        QCOMPARE(m_editor->boxResets("text"), nothing);
        QVERIFY(!m_editor->shownSlidesResettable());

        // A box's own color doesn't count as a change to its placement.
        m_editor->setSlideProperty("color", "#ffcc00");
        QCOMPARE(m_editor->boxResets("main"), (QVariantMap{{"box", false}, {"text", false}}));
        QVERIFY(m_editor->shownSlidesResettable());
    }

    void aLockedCanvasResizeKeepsTheShape()
    {
        const QString key = slideKey(1);
        m_editor->selectSlide(key, false);
        const QRectF start(0.1, 0.2, 0.4, 0.2);
        const int corner = int(Qt::RightEdge | Qt::BottomEdge);
        QCOMPARE(m_editor->previewDragFrame(start, corner, 0.1, 0.0, true, -1, -1, true)["frame"].toRectF(),
                 QRectF(0.1, 0.2, 0.5, 0.25));
        m_editor->dragSlideFrame(start, corner, 0.1, 0.0, true, -1, -1, true);
        QCOMPARE(previewStyle(1).frame, QRectF(0.1, 0.2, 0.5, 0.25));
    }

    // #178: dragging/nudging a slide frame writes frame overrides atomically with magnetic
    // center snapping, and splitting a slide at a cursor preserves overrides in lockstep.
    void dragNudgeAndSplitSlideFrame()
    {
        constexpr int kAll = int(Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge);
        const QString key = slideKey(1);   // Verse 1 slide 0
        m_editor->selectSlide(key, false);
        m_editor->setSlideProperty("color", "#ffcc00");

        // previewDragFrame computes the soft-snapped frame with zero changed() signals
        // (keeping canvas drags smooth without rebuilding SlideStrip thumbnails).
        const QRectF start(0.1, 0.2, 0.4, 0.2);
        QSignalSpy changedSpy(m_editor.get(), &SongEditor::changed);
        const QVariantMap preview = m_editor->previewDragFrame(start, kAll, 0.195, 0.205, true);
        QCOMPARE(changedSpy.count(), 0);
        QVERIFY(preview["snapX"].toBool());
        QVERIFY(preview["snapY"].toBool());
        // Independent X/Y thresholds and NaN/unselected guards behave identically to dragSlideFrame.
        const QVariantMap asym = m_editor->previewDragFrame(start, kAll, 0.19, 0.21, true, 0.005, 0.012);
        QVERIFY(!asym["snapX"].toBool());
        QVERIFY(asym["snapY"].toBool());
        QVERIFY(m_editor->previewDragFrame(start, kAll, std::numeric_limits<double>::quiet_NaN(), 0.0).isEmpty());
        m_editor->clearSelection();
        QVERIFY(m_editor->previewDragFrame(start, kAll, 0.1, 0.1).isEmpty());
        m_editor->selectSlide(key, false);
        QCOMPARE(changedSpy.count(), 0);

        // Dragging an off-center box close to the center snaps it to the exact center (0.5, 0.5).
        // The commit on release emits the signal once.
        const QVariantMap snapped = m_editor->dragSlideFrame(start, kAll, 0.195, 0.205, true);
        QCOMPARE(changedSpy.count(), 1);
        QVERIFY(snapped["snapX"].toBool());
        QVERIFY(snapped["snapY"].toBool());
        const QRectF snappedFrame = snapped["frame"].toRectF();
        QVERIFY(qAbs(snappedFrame.center().x() - 0.5) < 1e-4);
        QVERIFY(qAbs(snappedFrame.center().y() - 0.5) < 1e-4);
        QCOMPARE(previewStyle(1).frame, snappedFrame);

        // Nudge right by 0.05 without snap -> moves off-center cleanly.
        const QVariantMap nudged = m_editor->nudgeSlideFrame(0.05, -0.02, false);
        QVERIFY(!nudged["snapX"].toBool());
        QVERIFY(qAbs(previewStyle(1).frame.x() - (snappedFrame.x() + 0.05)) < 1e-4);
        QVERIFY(qAbs(previewStyle(1).frame.y() - (snappedFrame.y() - 0.02)) < 1e-4);
        QVERIFY(m_editor->flush());

        // Split Verse 1 slide 0 at the newline: both slides keep the color override and stay in lockstep.
        const QString text = previewSlide(1)["text"].toString();
        const int nl = text.indexOf('\n');
        QVERIFY(nl > 0);
        const QString secondKey = m_editor->splitSlideAt(key, nl);
        QVERIFY(!secondKey.isEmpty());
        QCOMPARE(m_editor->selectedKeys(), QStringList{secondKey});
        QCOMPARE(previewSlide(1)["text"].toString(), text.left(nl).trimmed());
        QCOMPARE(previewSlide(2)["text"].toString(), text.mid(nl).trimmed());
        QCOMPARE(previewStyle(1).color, QStringLiteral("#ffcc00"));
        QCOMPARE(previewStyle(2).color, QStringLiteral("#ffcc00"));

        const std::optional<Song> stored = m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QVERIFY(stored);
        for (const Group &g : stored->groups)
            QCOMPARE(g.slideOverrides.size(), g.slides.size());
    }

    // #179: Copy/Paste Style transfers region overrides cleanly across slides (and songs),
    // alignSelectedFrame aligns within safe area / center, and resetSlideFrame clears only frame.*.
    void copyPasteStyleAndAlignSelectedFrame()
    {
        QVERIFY(!m_editor->hasCopiedStyle());
        QVERIFY(!m_editor->pasteSlideStyle());

        // Style slide 1 (Verse 1) with color, weight, and a smaller custom box.
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->setSlideProperty("weight", 800);
        m_editor->dragSlideFrame(QRectF(0.2, 0.25, 0.4, 0.3),
                                 int(Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge), 0, 0, false);

        // Quick-align left, centerH, right, top, centerV, bottom.
        m_editor->alignSelectedFrame("left");
        QVERIFY(qAbs(previewStyle(1).frame.x() - m_editor->safeAreaX()) < 1e-4);
        m_editor->alignSelectedFrame("centerH");
        QVERIFY(qAbs(previewStyle(1).frame.center().x() - 0.5) < 1e-4);
        m_editor->alignSelectedFrame("right");
        QVERIFY(qAbs(previewStyle(1).frame.right() - (1.0 - m_editor->safeAreaX())) < 1e-4);
        m_editor->alignSelectedFrame("top");
        QVERIFY(qAbs(previewStyle(1).frame.y() - m_editor->safeAreaY()) < 1e-4);
        m_editor->alignSelectedFrame("centerV");
        QVERIFY(qAbs(previewStyle(1).frame.center().y() - 0.5) < 1e-4);
        m_editor->alignSelectedFrame("bottom");
        QVERIFY(qAbs(previewStyle(1).frame.bottom() - (1.0 - m_editor->safeAreaY())) < 1e-4);
        m_editor->alignSelectedFrame("centerH");

        // Copy style from slide 1 and paste onto slide 2 (Chorus, which had align = left).
        QVERIFY(m_editor->copySlideStyle());
        QVERIFY(m_editor->hasCopiedStyle());
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideProperty("align", "left");
        QVERIFY(m_editor->pasteSlideStyle());
        QCOMPARE(previewStyle(2).color, QStringLiteral("#ffcc00"));
        QCOMPARE(previewStyle(2).weight, 800);
        QCOMPARE(previewStyle(2).hAlign, HAlign::Center);   // replaced by slide 1's template default
        QVERIFY(qAbs(previewStyle(2).frame.center().x() - 0.5) < 1e-4);

        // resetSlideFrame clears frame.* while keeping color & weight intact.
        m_editor->resetSlideFrame();
        QCOMPARE(previewStyle(2).color, QStringLiteral("#ffcc00"));
        QCOMPARE(previewStyle(2).weight, 800);
        QCOMPARE(previewStyle(2).frame, builtInLyricsTemplate().regions[0].style.frame);
        QVERIFY(m_editor->flush());

        // Copying from an unstyled slide (slide 0) and pasting onto slide 2 clears slide 2's style.
        m_editor->selectSlide(slideKey(0), false);
        QVERIFY(m_editor->copySlideStyle());
        m_editor->selectSlide(slideKey(2), false);
        QVERIFY(m_editor->pasteSlideStyle());
        QVERIFY(m_editor->overriddenProperties().isEmpty());
        QVERIFY(m_editor->flush());

        // Atomic Fixed scaling & raising/lowering text size never produces warnings or flips mode.
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideScaling("fixed");
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(previewStyle(1).minSize, previewStyle(1).maxSize);
        m_editor->setSlideTextSize(0.10, true);
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(previewStyle(1).maxSize, 0.10);
        QCOMPARE(previewStyle(1).minSize, 0.10);
        m_editor->setSlideTextSize(0.06, true);
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(previewStyle(1).maxSize, 0.06);
        QCOMPARE(previewStyle(1).minSize, 0.06);
        m_editor->setSlideScaling("shrink");
        QVERIFY(previewStyle(1).minSize < previewStyle(1).maxSize);

        // Explicit key copySlideStyle(key) copies from that key even during multi-select,
        // and no-op pasteSlideStyle() returns true even if an earlier warning was present.
        m_editor->selectSlide(slideKey(0), false);
        m_editor->selectSlide(slideKey(1), true);
        QVERIFY(m_editor->copySlideStyle(slideKey(1)));
        m_editor->setSlideProperty("color", "invalid-color");   // sets m_warnings
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->selectSlide(slideKey(1), false);
        QVERIFY(m_editor->pasteSlideStyle());   // no-op paste succeeds despite prior m_warnings
        QVERIFY(m_editor->flush());
    }

    // #293: in Edit mode a group with no color (Blank) is grey, and an Intro keeps the ochre Misc color.
    void aGroupWithNoColorIsGreyInEditMode()
    {
        QVERIFY(m_songs->createFromPaste("Uncolored", "Blank\n\nIntro\n\nVerse 1\nOne\n"));
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        QVERIFY(editView);
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const QColor none = theme->property("groupNone").value<QColor>();
        const QColor misc = theme->property("groupMisc").value<QColor>();
        // The strip's header band is the group color at 34%; compare the color, not the alpha.
        const auto rgb = [&](const char *name) {
            QQuickItem *i = findItem(editView, name);
            QColor c = i ? i->property("color").value<QColor>() : QColor();
            c.setAlpha(255);
            return c;
        };
        QTRY_VERIFY(findItem(editView, "slideGroupHeader_1"));
        QCOMPARE(rgb("slideGroupHeader_0"), none);
        QCOMPARE(rgb("slideGroupHeader_1"), misc);
        QTRY_VERIFY(findItem(editView, "groupColorSwatch_1"));
        QCOMPARE(rgb("groupColorSwatch_0"), none);
        QCOMPARE(rgb("groupColorSwatch_1"), misc);
        QTRY_VERIFY(findItem(editView, "sequenceStep_1"));
        QCOMPARE(rgb("sequenceStep_0"), none);
        QCOMPARE(rgb("sequenceStep_1"), misc);
    }

    // #177: Edit mode takes the full window width (hiding Show's sidebar and right rail) for
    // its 3-pane workspace: grouped slide strip + objects panel, center stage preview, and
    // right inspector with a quick Show button.
    void editModeShowsFullWidthThreePaneLayoutAndObjects()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        main->resize(1280, 800);
        QTRY_COMPARE(main->width(), 1280);
        QQuickItem *sidebar = view(main, "sidebar");
        QQuickItem *rightRail = view(main, "rightRail");
        QQuickItem *editView = view(main, "editView");
        QVERIFY(sidebar && rightRail && editView);
        QVERIFY(!sidebar->isVisible());
        QVERIFY(!rightRail->isVisible());
        QTRY_VERIFY(editView->width() >= main->width() - 1);

        QQuickItem *strip = findItem(editView, "slideStrip");
        QQuickItem *addBtn = findItem(editView, "addSlideButton");
        QQuickItem *objects = findItem(editView, "slideObjects");
        QQuickItem *stage = findItem(editView, "editStagePreview");
        QQuickItem *inspector = findItem(editView, "editInspector");
        QQuickItem *backToShow = findItem(editView, "editBackToShow");
        QVERIFY(strip && addBtn && objects && stage && inspector && backToShow);
        QVERIFY(strip->isVisible() && objects->isVisible() && stage->isVisible() && inspector->isVisible());

        QQuickItem *toggleRightRail = view(main, "toggleRightRail");
        QVERIFY(toggleRightRail && !toggleRightRail->isVisible());

        const auto rect = [](QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
        for (const int width : {900, 1150, 1280}) {
            main->resize(width, 800);
            QTRY_COMPARE(main->width(), width);
            QTRY_VERIFY(editView->width() >= width - 1);
            QTRY_VERIFY2(rect(inspector).right() <= width + 0.5,
                         qPrintable(QString("strip=%1..%2 stage=%3..%4 insp=%5..%6 editW=%7 winW=%8")
                                        .arg(rect(strip).left()).arg(rect(strip).right())
                                        .arg(rect(stage).left()).arg(rect(stage).right())
                                        .arg(rect(inspector).left()).arg(rect(inspector).right())
                                        .arg(editView->width()).arg(width)));
            const QRectF rStrip = rect(strip);
            const QRectF rStage = rect(stage);
            const QRectF rInsp = rect(inspector);
            QVERIFY(rStrip.left() >= -0.5);
            QVERIFY(rStrip.right() <= rStage.left() + 2);
            QVERIFY(rStage.right() <= rInsp.left() + 2);
            QVERIFY(rInsp.right() <= width + 0.5);
            QVERIFY2(rStage.width() >= 380, qPrintable(QString::number(rStage.width())));
        }

        // Collapsing and re-expanding a group header hides and restores its thumbnail. Each check looks
        // the tile up again, because a held pointer would dangle if collapsing rebuilt the strip's rows (#317).
        QQuickItem *row0 = slideRow(strip, 0);
        QQuickItem *groupHeader0 = row0 ? findItem(row0, "slideGroupHeader_0") : nullptr;
        QVERIFY(groupHeader0 && groupHeader0->isVisible());
        QVERIFY(slideTileShown(strip, 0));
        // A hidden tile alone would also pass if the click scrolled row 0 away, so ask the strip too.
        const QString section0 = "0:" + session(main)->previewSlides().value(0).toMap()["groupId"].toString();
        const auto section0Collapsed = [&] {
            bool collapsed = false;
            if (!QMetaObject::invokeMethod(strip, "isSectionCollapsed", Q_RETURN_ARG(bool, collapsed), Q_ARG(QString, section0)))
                qFatal("the slide strip has no isSectionCollapsed");
            return collapsed;
        };
        QVERIFY(!section0Collapsed());
        const QPoint headerPt = groupHeader0->mapToScene(QPointF(groupHeader0->width() / 2, groupHeader0->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, headerPt);
        QTRY_VERIFY(!slideTileShown(strip, 0));
        QVERIFY(section0Collapsed());
        QTest::mouseClick(main, Qt::LeftButton, {}, headerPt);
        QTRY_VERIFY(slideTileShown(strip, 0));
        QVERIFY(!section0Collapsed());

        // Clicking '+' adds a slide and selects it.
        SongEditor *windowEditor = session(main);
        const int before = windowEditor->previewSlides().size();
        const QPoint addCenter = addBtn->mapToScene(QPointF(addBtn->width() / 2, addBtn->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, addCenter);
        QTRY_VERIFY(windowEditor->previewSlides().size() > before);
        QCOMPARE(windowEditor->selectedKeys().size(), 1);

        // Objects panel lists the template's text regions; clicking one selects it, clicking empty
        // space in the Objects list clears object highlight, clicking the artboard keeps slide
        // selection, and clicking the stage surround clears slide selection.
        QQuickItem *mainObj = findItem(objects, "slideObject_main");
        QQuickItem *objectsList = findItem(objects, "slideObjectsList");
        QQuickItem *artboard = findItem(stage, "editSlideArtboard");
        QVERIFY(mainObj && mainObj->isVisible() && objectsList && artboard);
        const QPoint objCenter = mainObj->mapToScene(QPointF(mainObj->width() / 2, mainObj->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, objCenter);
        QCOMPARE(windowEditor->regionId(), QStringLiteral("main"));
        QVERIFY(editView->property("objectSelected").toBool());

        const QPoint objectsBlank = objectsList->mapToScene(QPointF(objectsList->width() / 2, objectsList->height() - 10)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, objectsBlank);
        QTRY_VERIFY(!editView->property("objectSelected").toBool());
        QCOMPARE(windowEditor->selectedKeys().size(), 1);

        const QPoint artboardCenter = artboard->mapToScene(QPointF(artboard->width() / 2, artboard->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, artboardCenter);
        QCOMPARE(windowEditor->selectedKeys().size(), 1);

        QQuickItem *viewport = findItem(stage, "canvasViewport");   // without the rulers
        QVERIFY(viewport);
        const QPoint surroundPt = viewport->mapToScene(QPointF(10, 10)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, surroundPt);
        QTRY_VERIFY(windowEditor->selectedKeys().isEmpty());
        QVERIFY(!editView->property("objectSelected").toBool());

        // Clicking the bottom-right Show button returns to Show mode and restores Sidebar/RightRail.
        const QPoint showCenter = backToShow->mapToScene(QPointF(backToShow->width() / 2, backToShow->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, showCenter);
        QCOMPARE(main->property("mode").toString(), QStringLiteral("show"));
        QTRY_VERIFY(sidebar->isVisible());
        QTRY_VERIFY(rightRail->isVisible());
        QTRY_VERIFY(toggleRightRail->isVisible());
    }

    // #178: the WYSIWYG canvas selects the region box and shows 8 handles, the arrow keys nudge
    // the box, and a double-click edits slide text inline. slideOverrides stays intact.
    // tst_slideeditorshell covers the shell's snapping, handle drags and Escape.
    void editModeCanvasSelectsNudgesDragsAndEditsInline()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        SongEditor *windowEditor = session(main);
        QVERIFY(editView && windowEditor);

        // Select Verse 1 slide 0 (index 1) and give it a color override.
        const QString verseKey = windowEditor->previewSlides()[1].toMap()["key"].toString();
        windowEditor->selectSlide(verseKey, false);
        windowEditor->setSlideProperty("color", "#ffcc00");
        QVERIFY(windowEditor->flush());

        QQuickItem *stage = findItem(editView, "editStagePreview");
        QQuickItem *regionBox = findItem(stage, "canvasRegionBox");
        QQuickItem *readout = findItem(stage, "canvasGeometryReadout");
        QQuickItem *centeredBadge = findItem(stage, "canvasCenteredBadge");
        QQuickItem *handleSE = findItem(regionBox, "handle_se");
        QQuickItem *inlineEd = findItem(regionBox, "inlineSlideEditor");
        QVERIFY(stage && regionBox && readout && centeredBadge && handleSE && inlineEd);

        // Single-clicking the region box selects the object, reveals handles & X/Y/W/H readout.
        const QPoint boxCenter = regionBox->mapToScene(QPointF(regionBox->width() / 2, regionBox->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, boxCenter);
        QTRY_VERIFY(editView->property("objectSelected").toBool());
        QTRY_VERIFY(handleSE->isVisible());
        QVERIFY(readout->property("text").toString().startsWith("X:"));
        QVERIFY(centeredBadge->isVisible());

        QQuickItem *artboard = findItem(stage, "editSlideArtboard");
        QVERIFY(artboard);

        // Arrow-key nudges move the box off center. From the center, Shift+Right drops the badge to
        // "Centered V". Shift+Down then moves the box off the vertical center and hides the badge.
        windowEditor->alignSelectedFrame("centerH");
        windowEditor->alignSelectedFrame("centerV");
        const double xBeforeNudge = windowEditor->slideStyle()["frame"].toMap()["x"].toDouble();
        QTest::keyClick(main, Qt::Key_Right, Qt::ShiftModifier);
        QTRY_VERIFY(windowEditor->slideStyle()["frame"].toMap()["x"].toDouble() > xBeforeNudge);
        QVERIFY(centeredBadge->isVisible());
        QTest::keyClick(main, Qt::Key_Down, Qt::ShiftModifier);
        QTRY_VERIFY(!centeredBadge->isVisible());

        // At 50% zoom (960px wide > 714px viewport, so stageViewport.interactive is true),
        // dragging regionBox moves the frame instead of Flickable stealing the grab.
        stage->setProperty("zoomScale", 0.5);
        QTRY_VERIFY(artboard->width() >= 900);
        const double xZoomBefore = windowEditor->slideStyle()["frame"].toMap()["x"].toDouble();
        const QPoint dragZoomFrom = regionBox->mapToScene(QPointF(regionBox->width() / 2, regionBox->height() / 2)).toPoint();
        QVERIFY(stage->mapRectToScene(QRectF(0, 0, stage->width(), stage->height())).contains(dragZoomFrom));
        const QPoint dragZoomTo(dragZoomFrom.x() + 30, dragZoomFrom.y());
        QTest::mousePress(main, Qt::LeftButton, {}, dragZoomFrom);
        QTest::mouseMove(main, dragZoomTo);
        QTest::mouseRelease(main, Qt::LeftButton, {}, dragZoomTo);
        QTRY_VERIFY(windowEditor->slideStyle()["frame"].toMap()["x"].toDouble() > xZoomBefore);
        stage->setProperty("zoomScale", 0.0);

        // Double-clicking the region box enters inline WYSIWYG text edit; typing + Esc commits
        // text directly to that slide while preserving the color override.
        const QPoint editPt = regionBox->mapToScene(QPointF(regionBox->width() / 2, regionBox->height() / 2)).toPoint();
        QTest::mouseDClick(main, Qt::LeftButton, {}, editPt);
        QTRY_VERIFY(inlineEd->isVisible());
        QTRY_VERIFY(inlineEd->hasActiveFocus());
        inlineEd->setProperty("text", QStringLiteral("Inline edited line"));
        QTest::keyClick(main, Qt::Key_Escape);
        QTRY_VERIFY(!inlineEd->isVisible());
        QCOMPARE(windowEditor->previewSlides()[1].toMap()["text"].toString(), QStringLiteral("Inline edited line"));
        QCOMPARE(windowEditor->slideStyle()["color"].toString(), QStringLiteral("#ffcc00"));

        // Return enters inline edit again, and Cmd+Return splits the slide at cursor atomically.
        // (Verse 1 appears twice in kLyrics's arrangement, so splitting it adds 2 preview slides.)
        const int slidesBeforeSplit = windowEditor->previewSlides().size();
        QTest::keyClick(main, Qt::Key_Return);
        QTRY_VERIFY(inlineEd->isVisible());
        inlineEd->setProperty("text", QStringLiteral("First half\nSecond half"));
        inlineEd->setProperty("cursorPosition", 10);
        QTest::keyClick(main, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(!inlineEd->isVisible());
        QCOMPARE(windowEditor->previewSlides().size(), slidesBeforeSplit + 2);
        QCOMPARE(windowEditor->previewSlides()[1].toMap()["text"].toString(), QStringLiteral("First half"));
        QCOMPARE(windowEditor->previewSlides()[2].toMap()["text"].toString(), QStringLiteral("Second half"));

        // Overlay toggles (checkerboard, guides, grid) toggle cleanly.
        QQuickItem *gridToggle = findItem(stage, "canvasToggleGrid");
        QQuickItem *gridOverlay = findItem(stage, "canvasGridOverlay");
        QVERIFY(gridToggle && gridOverlay && !gridOverlay->isVisible());
        const QPoint gridPt = gridToggle->mapToScene(QPointF(gridToggle->width() / 2, gridToggle->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, gridPt);
        QTRY_VERIFY(gridOverlay->isVisible());
    }

    // #179: Right Inspector switches tabs automatically between [Song | Slide] and [Box | Text],
    // aligns boxes in reference pixels, and transfers overrides via Copy/Paste Style.
    void editModeInspectorTabsBoxAlignAndCopyPasteStyle()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        SongEditor *windowEditor = session(main);
        QVERIFY(editView && windowEditor);

        QQuickItem *inspector = findItem(editView, "editInspector");
        QQuickItem *tabs = findItem(inspector, "inspectorTabs");
        QQuickItem *songTab = findItem(inspector, "songInspectorTab");
        QQuickItem *slideTab = findItem(inspector, "slideStyle");
        QQuickItem *boxTab = findItem(inspector, "boxInspectorTab");
        QQuickItem *textTab = findItem(inspector, "textInspectorTab");
        QVERIFY(inspector && tabs && songTab && slideTab && boxTab && textTab);

        // Initial state (no slide selected): Context A shows Song tab.
        QVERIFY(songTab->isVisible());
        QVERIFY(!slideTab->isVisible() && !boxTab->isVisible() && !textTab->isVisible());

        // Selecting a slide in SlideStrip switches Context A to the Slide tab.
        QQuickItem *strip = findItem(editView, "slideStrip");
        QVERIFY(strip);
        QQuickItem *tile1 = nullptr;
        QTRY_VERIFY((tile1 = slideTile(strip, 1)));
        const QPoint tile1Pt = tile1->mapToScene(QPointF(tile1->width() / 2, tile1->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, tile1Pt);
        QTRY_VERIFY(slideTab->isVisible());
        QVERIFY(!songTab->isVisible());

        // Clicking the text box on the canvas switches to Context B ([Box | Text], Text active).
        QQuickItem *regionBox = findItem(editView, "canvasRegionBox");
        QVERIFY(regionBox);
        const QPoint boxPt = regionBox->mapToScene(QPointF(regionBox->width() / 2, regionBox->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, boxPt);
        QTRY_VERIFY(textTab->isVisible());
        QVERIFY(!slideTab->isVisible() && !boxTab->isVisible());

        // Switch to Box tab (segment 0 of inspectorTabs) and use Quick Align + Reset Box.
        QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 0));
        QTRY_VERIFY(boxTab->isVisible());
        windowEditor->dragSlideFrame(QRectF(0.25, 0.25, 0.4, 0.3),
                                     int(Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge), 0, 0, false);
        QQuickItem *alignLeft = findItem(boxTab, "alignBox_left");
        QQuickItem *alignCenterH = findItem(boxTab, "alignBox_centerH");
        QVERIFY(alignLeft && alignCenterH);
        const QPoint leftPt = alignLeft->mapToScene(QPointF(alignLeft->width() / 2, alignLeft->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, leftPt);
        QTRY_VERIFY(qAbs(windowEditor->slideStyle()["frame"].toMap()["x"].toDouble() - windowEditor->safeAreaX()) < 1e-4);
        const QPoint centerPt = alignCenterH->mapToScene(QPointF(alignCenterH->width() / 2, alignCenterH->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, centerPt);
        QTRY_VERIFY(qAbs(windowEditor->slideStyle()["frame"].toMap()["x"].toDouble() - 0.3) < 1e-4);

        // Stepping box width to its exact upper bound (`to`) stays within [0, 1] with zero warnings.
        QQuickItem *widthStepper = findItem(boxTab, "boxStepper_w");
        QVERIFY(widthStepper);
        const double maxW = widthStepper->property("to").toDouble();
        QMetaObject::invokeMethod(widthStepper, "valueEdited", Q_ARG(double, maxW));
        QVERIFY2(windowEditor->warnings().isEmpty(), qPrintable(windowEditor->warnings().join(' ')));

        // Switch back to Text tab, override color, click Copy Style, pick slide 2, click Paste Style.
        QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 1));
        QTRY_VERIFY(textTab->isVisible());
        windowEditor->setSlideProperty("color", "#ffcc00");
        QQuickItem *copyBtn = findItem(textTab, "copyStyleButton");
        QQuickItem *pasteBtn = findItem(textTab, "pasteStyleButton");
        QVERIFY(copyBtn && pasteBtn && !pasteBtn->isEnabled());
        const QPoint copyPt = copyBtn->mapToScene(QPointF(copyBtn->width() / 2, copyBtn->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, copyPt);
        QTRY_VERIFY(windowEditor->hasCopiedStyle());
        QTRY_VERIFY(pasteBtn->isEnabled());

        const QString slide2Key = windowEditor->previewSlides()[2].toMap()["key"].toString();
        windowEditor->selectSlide(slide2Key, false);
        const QPoint pastePt = pasteBtn->mapToScene(QPointF(pasteBtn->width() / 2, pasteBtn->height() / 2)).toPoint();
        QTest::mouseClick(main, Qt::LeftButton, {}, pastePt);
        QTRY_COMPARE(windowEditor->slideStyle()["color"].toString(), QStringLiteral("#ffcc00"));
    }

    // #180: Per-slide enabled, background, and notes metadata in SongEditor (including multi-select
    // mixed states, persistence, resetSlides preservation, and previewSlides including disabled slides).
    void slideMetadataEnabledBackgroundAndNotes()
    {
        const int totalSlides = m_editor->previewSlides().size();
        const QString key0 = slideKey(0);
        const QString key1 = slideKey(1);

        m_editor->selectSlide(key1, false);
        QVERIFY(m_editor->slideEnabled());
        QVERIFY(!m_editor->slideEnabledMixed());
        QCOMPARE(m_editor->slideBackgroundId(), QString());
        QVERIFY(!m_editor->slideBackgroundMixed());
        QCOMPARE(m_editor->slideNotes(), QString());
        QVERIFY(!m_editor->slideNotesMixed());

        // Disable slide 1: still appears in previewSlides() with enabled=false, skipped by liveSong().
        m_editor->setSlideEnabled(false);
        QVERIFY(!m_editor->slideEnabled());
        QCOMPARE(m_editor->previewSlides().size(), totalSlides);
        QCOMPARE(previewSlide(1)["enabled"].toBool(), false);

        // Set per-slide background and notes (normalizing CRLF).
        const QString bgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_editor->setSlideBackground(bgId);
        QCOMPARE(m_editor->slideBackgroundId(), bgId);
        QCOMPARE(previewSlide(1)["backgroundId"].toString(), bgId);
        QCOMPARE(previewSlide(1)["hasBackground"].toBool(), true);

        m_editor->setSlideNotes("Cue strings\r\nsoftly");
        QCOMPARE(m_editor->slideNotes(), QStringLiteral("Cue strings\nsoftly"));
        QCOMPARE(previewSlide(1)["notes"].toString(), QStringLiteral("Cue strings\nsoftly"));
        QCOMPARE(previewSlide(1)["hasNotes"].toBool(), true);

        // Over-limit notes are refused with a warning without losing existing notes.
        m_editor->setSlideNotes(QString(overrides::kMaxNotesLength + 5, 'x'));
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->slideNotes(), QStringLiteral("Cue strings\nsoftly"));

        // Multi-select slide 0 (default) + slide 1 (customized) -> mixed flags are true.
        m_editor->selectSlide(key0, false);
        m_editor->selectSlide(key1, true);
        QVERIFY(m_editor->slideEnabledMixed());
        QVERIFY(m_editor->slideBackgroundMixed());
        QVERIFY(m_editor->slideNotesMixed());

        // Flush and verify SQLite persistence + liveSong skips disabled slides (Verse 1 appears twice).
        QVERIFY(m_editor->flush());
        const std::optional<Song> stored = m_songs->loadSong(QUuid::fromString(m_editor->songId()));
        QVERIFY(stored);
        const LiveItem live = liveSong(*stored, QUuid::fromString(m_editor->arrangementId()), templateSet({}), {});
        QVERIFY(live.slides.size() < totalSlides);

        // Resetting slide style keeps enabled, background, and notes intact.
        m_editor->selectSlide(key1, false);
        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->resetSlides();
        QVERIFY(m_editor->overriddenProperties().isEmpty());
        QVERIFY(!m_editor->slideEnabled());
        QCOMPARE(m_editor->slideBackgroundId(), bgId);
        QCOMPARE(m_editor->slideNotes(), QStringLiteral("Cue strings\nsoftly"));
        QVERIFY(m_editor->flush());

        // Clearing metadata returns the slide's stored override to {}.
        m_editor->setSlideEnabled(true);
        m_editor->setSlideBackground(QString());
        m_editor->setSlideNotes(QString());
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1), QJsonObject());
    }

    // Setting a slide's label (#405) is one undo step. A style reset or a template change keeps the label.
    void aSlidesLabelIsSetUndoneAndKeptThroughAStyleReset()
    {
        const QString key0 = slideKey(0), key1 = slideKey(1);
        const QVariantMap repeat{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"name", "Repeat"}};
        m_editor->selectSlide(key1, false);
        QCOMPARE(m_editor->slideSettings()["label"].toMap(), QVariantMap());
        m_editor->changeSlides({{"label", repeat}});
        QCOMPARE(m_editor->slideSettings()["label"].toMap(), repeat);
        QCOMPARE(previewSlide(1)["label"].toMap(), repeat);
        QCOMPARE(previewSlide(1)["overrides"].toInt(), 0);
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(1)["label"].toObject().toVariantMap(), repeat);
        m_editor->undo();
        QCOMPARE(m_editor->slideSettings()["label"].toMap(), QVariantMap());
        m_editor->redo();
        QCOMPARE(m_editor->slideSettings()["label"].toMap(), repeat);

        m_editor->setSlideProperty("color", "#ffcc00");
        m_editor->resetSlides();
        QCOMPARE(m_editor->slideSettings()["label"].toMap(), repeat);
        m_editor->setSlideTemplate(idText(builtInLyricsTemplateId()));
        QCOMPARE(m_editor->slideSettings()["label"].toMap(), repeat);
        m_editor->setSlideTemplate({});

        // With several slides, labels count as mixed only when their ids differ, so a rename in between
        // doesn't count.
        m_editor->selectSlide(key0, true);
        QVERIFY(m_editor->slideSettings()["labelMixed"].toBool());
        QVariantMap renamed = repeat;
        renamed["name"] = "Again";
        m_editor->selectSlide(key0, false);
        m_editor->changeSlides({{"label", renamed}});
        m_editor->selectSlide(key1, true);
        QVERIFY(!m_editor->slideSettings()["labelMixed"].toBool());
        m_editor->changeSlides({{"label", QVariantMap()}});
        QVERIFY(m_editor->flush());
        QCOMPARE(storedOverride(0), QJsonObject());
        QCOMPARE(storedOverride(1), QJsonObject());

        // A label that can't be stored is refused with a warning.
        m_editor->changeSlides({{"label", QVariantMap{{"id", "not-an-id"}, {"name", "Repeat"}}}});
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->slideSettings()["label"].toMap(), QVariantMap());
    }

    // The label stays with its slide through every edit that moves or copies the slide, as its notes do (#405).
    void aSlidesLabelFollowsItsSlide()
    {
        QVERIFY(m_songs->createFromPaste("Short", "Verse 1\nOne\n\nTwo two\n\nChorus\nThree\n"));
        m_editor->setSongId(m_songs->selectedId());
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->changeSlides({{"label", QVariantMap{{"id", id}, {"name", "Solo"}}}});
        m_editor->setSlideNotes("Softly");
        // Each slide's text, with "*" if it has the label. The notes must be on the same slides.
        const auto slides = [this] {
            QStringList out;
            for (const QVariant &s : m_editor->previewSlides()) {
                const QVariantMap slide = s.toMap();
                const bool labelled = slide["label"].toMap()["name"] == "Solo";
                if (labelled != (slide["notes"] == "Softly"))
                    return QStringList{"the label and the notes differ on " + slide["text"].toString()};
                out << slide["text"].toString() + (labelled ? "*" : "");
            }
            return out;
        };
        const QStringList start{"One", "Two two*", "Three"};
        QCOMPARE(slides(), start);

        // The lyrics edits are a typo fix, a slide added before the labelled one, and a reorder.
        m_editor->applyLyrics("[Verse 1]\nOne\n\nTwo too\n\n[Chorus]\nThree");
        QCOMPARE(slides(), (QStringList{"One", "Two too*", "Three"}));
        m_editor->applyLyrics("[Verse 1]\nZero\n\nOne\n\nTwo too\n\n[Chorus]\nThree");
        QCOMPARE(slides(), (QStringList{"Zero", "One", "Two too*", "Three"}));
        m_editor->applyLyrics("[Verse 1]\nTwo too\n\nOne\n\n[Chorus]\nThree");
        QCOMPARE(slides(), (QStringList{"Two too*", "One", "Three"}));
        while (slides() != start && m_editor->canUndo())
            m_editor->undo();
        QCOMPARE(slides(), start);

        const QString chorus = strings(m_editor->previewSlides(), "groupId")[2];
        QVERIFY(!m_editor->splitSlideAt(slideKey(1), 3).isEmpty());
        QCOMPARE(slides(), (QStringList{"One", "Two*", "two*", "Three"}));
        m_editor->undo();
        QVERIFY(m_editor->moveSlide(slideKey(1), chorus, 1));
        QCOMPARE(slides(), (QStringList{"One", "Three", "Two two*"}));
        m_editor->undo();
        QVERIFY(!m_editor->duplicateSlide(slideKey(1)).isEmpty());
        QCOMPARE(slides(), (QStringList{"One", "Two two*", "Two two*", "Three"}));
        m_editor->undo();
        QVERIFY(m_editor->cutSlide(slideKey(1)));
        QCOMPARE(slides(), (QStringList{"One", "Three"}));
        QVERIFY(!m_editor->pasteSlide(slideKey(1)).isEmpty());
        QCOMPARE(slides(), (QStringList{"One", "Three", "Two two*"}));

        // A paste into another song keeps the label too.
        QVERIFY(m_editor->copySlide(slideKey(2)));
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nA\n"));
        m_editor->setSongId(m_songs->selectedId());
        QVERIFY(!m_editor->pasteSlide(slideKey(0)).isEmpty());
        QCOMPARE(slides(), (QStringList{"A", "Two two*"}));
    }

    // Media dropped on a Show mode tile sets the background on that slide, in whichever song holds
    // the slide, as setting a background in Edit does (#513). The drop is one undo step.
    void aBackgroundDroppedOnASlideIsItsOwn()
    {
        const QString first = m_editor->songId();
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        const QString other = m_songs->selectedId();
        const Song song = *m_songs->loadSong(QUuid::fromString(other));
        const QString key = visualis::slideKey(song.groups[0].id, 0);
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);

        QVERIFY(dropBackground(other, key, asset));
        QCOMPARE(m_editor->songId(), other);
        QCOMPARE(m_editor->selectedKeys(), QStringList{key});
        QVERIFY(m_editor->flush());
        QCOMPARE(overrideBackground(storedOverride(0)).mediaAsset(), QUuid::fromString(asset));
        QVERIFY(m_editor->canUndo());
        m_editor->undo();
        QVERIFY(m_editor->flush());
        QCOMPARE(overrideBackground(storedOverride(0)).mediaAsset(), QUuid());

        // A drop on a slide the song doesn't have, in this song or another, or on a song the library
        // doesn't have, changes nothing and is logged. Edit keeps its song and its history.
        const QRegularExpression refused("slide .* of .* wasn't selected");
        const QUuid firstGroup = m_songs->loadSong(QUuid::fromString(first))->groups[0].id;
        QTest::ignoreMessage(QtWarningMsg, refused);
        QVERIFY(!dropBackground(other, visualis::slideKey(song.groups[0].id, 9), asset));
        QTest::ignoreMessage(QtWarningMsg, refused);
        QVERIFY(!dropBackground(first, visualis::slideKey(firstGroup, 9), asset));
        QTest::ignoreMessage(QtWarningMsg, refused);
        QVERIFY(!dropBackground(first, visualis::slideKey(song.groups[0].id, 0), asset));
        QTest::ignoreMessage(QtWarningMsg, refused);
        QVERIFY(!dropBackground(QUuid::createUuid().toString(QUuid::WithoutBraces), key, asset));
        // A payload that isn't an asset id (#399) selects the slide, since that happens first, and
        // sets nothing: it never sets or clears the slide's background, and keeps the redo step.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("ignored a background that isn't one"));
        QVERIFY(dropBackground(other, key, "not an asset"));
        QVERIFY(m_editor->flush());
        QCOMPARE(overrideBackground(storedOverride(0)).mediaAsset(), QUuid());
        QCOMPARE(m_editor->songId(), other);
        QVERIFY(m_editor->canRedo());

        // While a busy library holds an edit to this song, no other song opens. The editor refuses
        // and logs the drop. A song that Edit was already waiting to open still opens afterwards.
        QVERIFY(m_songs->createFromPaste("Third", kLyrics));
        const QString third = m_songs->selectedId();
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(asset);
            m_editor->setSongId(third);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("slide .* of .* wasn't selected"));
            const QString firstKey = visualis::slideKey(m_songs->loadSong(QUuid::fromString(first))->groups[0].id, 0);
            QVERIFY(!dropBackground(first, firstKey, asset));
            QCOMPARE(m_editor->songId(), other);
            QVERIFY(program.releaseLock());
        }
        QTRY_COMPARE(m_editor->songId(), third);
        QCOMPARE(m_songs->loadSong(QUuid::fromString(other))->defaultBackground.mediaAsset(), QUuid::fromString(asset));
    }

    // Right-clicking a Show mode tile selects its slide in Edit's session, in whichever song holds
    // it, so the slide menu's items act on it (#514). Selecting changes nothing in the song. A slide
    // that can't be selected leaves Edit as it was and is logged, under the same rules as a drop.
    void aSlideOfAnySongIsSelectedForShowsMenu()
    {
        const QString first = m_editor->songId();
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        const QString other = m_songs->selectedId();
        const Song stored = *m_songs->loadSong(QUuid::fromString(other));
        const QString key = visualis::slideKey(stored.groups[1].id, 0);

        QVERIFY(m_editor->selectSlidesOf(other, {key}));
        QCOMPARE(m_editor->songId(), other);
        QCOMPARE(m_editor->selectedKeys(), QStringList{key});
        QVERIFY(!m_editor->canUndo());
        QCOMPARE(*m_songs->loadSong(QUuid::fromString(other)), stored);

        const QRegularExpression refused("slide .* of .* wasn't selected");
        QTest::ignoreMessage(QtWarningMsg, refused);
        QVERIFY(!m_editor->selectSlidesOf(first, {key}));
        QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The song's slides have changed. Select the slide again."));
        QTest::ignoreMessage(QtWarningMsg, refused);
        QVERIFY(!m_editor->selectSlidesOf(QUuid::createUuid().toString(QUuid::WithoutBraces), {key}));
        QCOMPARE(m_editor->slideRefusal(), QStringLiteral("This song is no longer in the library."));
        QCOMPARE(m_editor->songId(), other);
        QCOMPARE(m_editor->selectedKeys(), QStringList{key});
    }

    // Show mode shows a slide's main text, so its Copy and Paste Text Style act on the "main" region,
    // whichever box Edit last selected (#514).
    void aSlideSelectedForShowsMenuHasItsMainTextSelected()
    {
        useTemplateWithBox();
        m_editor->selectRegion("text");
        QVERIFY(m_editor->selectSlidesOf(m_editor->songId(), {slideKey(1)}));
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
    }

    // Each item of the slide menu is an Edit action on the slide that selectSlidesOf selected, in
    // whichever song holds it (#514). A text style copied in one song pastes onto another song's slide.
    void theSlideMenuEditsTheSlideItSelected()
    {
        m_editor->selectSlide(slideKey(0), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->copySlideStyle(slideKey(0)));
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        const QString other = m_songs->selectedId();
        const auto stored = [&] { return *m_songs->loadSong(QUuid::fromString(other)); };
        const QUuid verse = stored().groups[1].id;
        const QUuid chorus = stored().groups[2].id;
        const QString verseKey = visualis::slideKey(verse, 0);

        // Paste Text Style, Disable and Transitions.
        QVERIFY(m_editor->selectSlidesOf(other, {verseKey}));
        QVERIFY(m_editor->pasteSlideStyle());
        m_editor->setSlideEnabled(false);
        m_editor->setSlideTransition({{"kind", "fade"}, {"ms", 500}});
        QVERIFY(m_editor->flush());
        const QJsonObject edited = stored().group(verse)->slideOverride(0);
        QCOMPARE(overrides::overriddenProperties(edited, "main"), QStringList{"color"});
        QVERIFY(!overrides::slideEnabled(edited));
        QCOMPARE(edited["transition"].toObject()["kind"].toString(), QStringLiteral("fade"));

        // Group: the slide goes to the end of the other group, with its overrides.
        QVERIFY(m_editor->moveSlide(verseKey, idText(chorus), 1));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().group(chorus)->slides.size(), 2);
        QCOMPARE(stored().group(chorus)->slideOverride(1), edited);

        // Delete, which Undo in Edit reverts.
        const QString movedKey = visualis::slideKey(chorus, 1);
        QVERIFY(m_editor->selectSlidesOf(other, {movedKey}));
        QVERIFY(m_editor->removeSlide(movedKey));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().group(chorus)->slides.size(), 1);
        m_editor->undo();
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().group(chorus)->slides.size(), 2);
    }

    // Show's ⌘A selects several slides of a song for the menu (#567). A change to them is one undo step.
    void theSlideMenuEditsSeveralSlidesInOneStep()
    {
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        const QString other = m_songs->selectedId();
        const auto stored = [&] { return *m_songs->loadSong(QUuid::fromString(other)); };
        const QUuid verse = stored().groups[1].id;
        const QUuid chorus = stored().groups[2].id;
        const QStringList keys{visualis::slideKey(chorus, 0), visualis::slideKey(verse, 0)};
        const QString tmpl = idText(saveTemplate("Bold").id);

        QSignalSpy selected(m_editor.get(), &SlideSession::selectionChanged);
        QVERIFY(m_editor->selectSlidesOf(other, keys));
        QCOMPARE(m_editor->selectedKeys(), keys);
        QCOMPARE(m_editor->activeSlideKey(), keys.first());
        selected.clear();
        QVERIFY(m_editor->selectSlidesOf(other, {keys[1], keys[0]}));   // the song is open now
        QCOMPARE(selected.count(), 1);

        m_editor->setSlideTemplate(tmpl);
        QVERIFY(m_editor->flush());
        QCOMPARE(overrideTemplateId(stored().group(verse)->slideOverride(0)), QUuid::fromString(tmpl));
        QCOMPARE(overrideTemplateId(stored().group(chorus)->slideOverride(0)), QUuid::fromString(tmpl));
        m_editor->undo();
        QVERIFY(m_editor->flush());
        QVERIFY(!m_editor->canUndo());
        QVERIFY(overrideTemplateId(stored().group(verse)->slideOverride(0)).isNull());
        QVERIFY(overrideTemplateId(stored().group(chorus)->slideOverride(0)).isNull());
    }

    // If one of the slides no longer exists, none is selected and Edit stays as it was (#567).
    void severalSlidesAreSelectedTogetherOrNotAtAll()
    {
        const QString first = m_editor->songId();
        m_editor->selectSlide(slideKey(0), false);
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        const QString other = m_songs->selectedId();
        const QUuid verse = m_songs->loadSong(QUuid::fromString(other))->groups[1].id;
        const QRegularExpression refused("2 slides of .* weren't selected: the song has no such slide");

        QTest::ignoreMessage(QtWarningMsg, refused);
        QVERIFY(!m_editor->selectSlidesOf(other, {visualis::slideKey(verse, 0), visualis::slideKey(verse, 9)}));
        QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The song's slides have changed. Select the slides again."));
        QCOMPARE(m_editor->songId(), first);
        QCOMPARE(m_editor->selectedKeys(), QStringList{slideKey(0)});

        QTest::ignoreMessage(QtWarningMsg, refused);   // in the open song too
        QVERIFY(!m_editor->selectSlidesOf(first, {slideKey(1), slideKey(1).section('/', 0, 0) + "/9"}));
        QCOMPARE(m_editor->selectedKeys(), QStringList{slideKey(0)});
    }

    // The busy library rule and the #560 rule apply to each slide's group.
    void severalSlidesAreRefusedWhileAnEditIsHeld()
    {
        QVERIFY(m_songs->createFromPaste("Short", "Verse 1\nOne\n\nVerse 2\nTwo\n\nThree\n"));
        const QString id = m_songs->selectedId();
        m_editor->setSongId(id);
        const Song stored = *m_songs->loadSong(QUuid::fromString(id));
        const QStringList keys{visualis::slideKey(stored.groups[0].id, 0), visualis::slideKey(stored.groups[1].id, 0)};
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            QVERIFY(!m_editor->duplicateSlide(keys[1]).isEmpty());   // only the second group changes
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("weren't selected: the library is busy"));
            QVERIFY(!m_editor->selectSlidesOf(id, keys));
            QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The library is in use by another program. Try again soon."));
            QVERIFY(program.releaseLock());
        }
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("weren't selected: an edit saved just now changed"));
        QVERIFY(!m_editor->selectSlidesOf(id, keys));
        QVERIFY(m_editor->selectSlidesOf(id, keys));
    }

    // Show's ⌘A can select slides of several songs (#567). A theme for them is saved on every song, and
    // the live slide stays on screen in the new theme. The background layer doesn't change, so the player
    // doesn't load it again. A new background for the live slide shows only after the next move.
    void aThemeForSeveralSongsKeepsTheLiveSlideOn()
    {
        const QStringList ids = twoSongs();
        const QVariantMap slides = firstSlides(ids);
        m_songs->select(ids[1]);
        QVERIFY(m_songs->goLive(1));   // Verse 1
        QCOMPARE(m_live->slideKey(), slides.value(ids[1]).toStringList().first());
        QVERIFY(m_live->setBackground(BackgroundRef::solid("#112233"), Transition{TransitionKind::Fade, 700}));
        const BackgroundLayer background = m_live->storedBackground();
        Template bold = saveTemplate("Bold");
        bold.region("main")->style.color = "#ffcc00";
        QVERIFY(m_templates->save(bold).ok);
        QSignalSpy saved(m_songs, &SongLibrary::slideOverridesSaved);
        QSignalSpy live(m_live, &LiveState::changed);

        QCOMPARE(changeNow(slides, {{"template", idText(bold.id)}}), QString());
        for (const QString &id : ids) {
            const Song stored = *m_songs->loadSong(QUuid::fromString(id));
            QCOMPARE(overrideTemplateId(stored.groups[1].slideOverride(0)), bold.id);
            QVERIFY(overrideTemplateId(stored.groups[2].slideOverride(0)).isNull());   // not selected
        }
        QCOMPARE(saved.count(), 1);   // the service is listed again once, not once per song
        QVERIFY(m_live->hasSlide());
        QCOMPARE(m_live->slideKey(), slides.value(ids[1]).toStringList().first());
        QCOMPARE(m_live->content().regions.value("main").style.color, QStringLiteral("#ffcc00"));
        QVERIFY(live.count() > 0);
        QCOMPARE(changeNow(slides, {{"background", "#445566"}}), QString());
        QVERIFY(m_live->storedBackground() == background);

        const QVariantMap choices = m_songs->slideSettings(slides);
        QCOMPARE(choices.value("templateId").toString(), idText(bold.id));
        QVERIFY(!choices.value("templateMixed").toBool());
    }

    // The song that Edit has open gets the change too, so its next style edit doesn't overwrite the change
    // with its old overrides (#567).
    void theOpenSongKeepsAChangeToSeveralSongs()
    {
        const QStringList ids = twoSongs();
        const Template bold = saveTemplate("Bold");
        m_editor->selectSlide(slideKey(2), false);
        m_editor->setSlideProperty("color", "#ffcc00");   // not saved yet
        QCOMPARE(changeNow(firstSlides(ids), {{"template", idText(bold.id)}}), QString());
        QVERIFY(!m_editor->canUndo());   // the change isn't a step, so nothing may step back past it

        m_editor->setSlideProperty("weight", 700);
        QVERIFY(m_editor->flush());
        const Song stored = *m_songs->loadSong(QUuid::fromString(ids[0]));
        QCOMPARE(overrideTemplateId(stored.groups[1].slideOverride(0)), bold.id);
        QCOMPARE(overrides::overriddenProperties(stored.groups[2].slideOverride(0), "main"), (QStringList{"color", "weight"}));
        QVERIFY(m_editor->canUndo());   // its own save leaves its history alone

        // A change to other songs doesn't affect this session.
        QCOMPARE(changeNow({{ids[1], firstSlides(ids).value(ids[1])}}, {{"enabled", false}}), QString());
        QVERIFY(m_editor->canUndo());
    }

    // If a change can't be saved for one of the songs, none of them changes (#567).
    void aRefusedChangeToSeveralSongsChangesNone()
    {
        const QStringList ids = twoSongs();
        const QVariantMap slides = firstSlides(ids);
        const auto stored = [&] {
            return QList<Song>{*m_songs->loadSong(QUuid::fromString(ids[0])), *m_songs->loadSong(QUuid::fromString(ids[1]))};
        };
        const QList<Song> before = stored();
        for (const char *refused : {"slide template .* isn't in the library", "ignored a background that isn't one", "no such slide change"})
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(refused));
        QSignalSpy saved(m_songs, &SongLibrary::slideOverridesSaved);

        QVariantMap gone = slides;
        gone[ids[1]] = QStringList{visualis::slideKey(before[1].groups[1].id, 9)};
        QCOMPARE(changeNow(gone, {{"enabled", false}}), QStringLiteral("The slides of \"Be Thou My Vision\" have changed. Select the slides again."));
        QVERIFY(changeNow(slides, {{"template", idText(QUuid::createUuid())}}).contains("no longer in the library"));
        QVERIFY(!changeNow(slides, {{"transition", QVariantMap{{"ms", -1}}}}).isEmpty());
        QVERIFY(!changeNow(slides, {{"background", "not a background"}}).isEmpty());
        QVERIFY(!changeNow(slides, {{"notes", "x"}}).isEmpty());
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("weren't changed"));
            QCOMPARE(changeNow(slides, {{"enabled", false}}), QStringLiteral("The library is in use by another program. Try again soon."));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        }
        QCOMPARE(stored(), before);
        QCOMPARE(saved.count(), 0);

        // The open song has an edit the library refused. The change would discard it, so the change is refused too.
        m_editor->applyLyrics("Verse 1\n" + QString(songlimits::kCharactersPerSlide + 1, 'a'));
        const QString refused = changeNow(slides, {{"enabled", false}});
        QVERIFY2(refused.contains("Undo it in Edit"), qPrintable(refused));
        QCOMPARE(stored(), before);
    }

    // The menu's other changes to several songs, and what the menu shows for them (#567).
    void severalSongsTakeEachOfTheMenusChanges()
    {
        const QStringList ids = twoSongs();
        const QVariantMap slides = firstSlides(ids);
        const auto override = [&](int song) {
            return m_songs->loadSong(QUuid::fromString(ids[song]))->groups[1].slideOverride(0);
        };
        QCOMPARE(changeNow({{ids[0], slides.value(ids[0])}}, {{"enabled", false}}), QString());
        QVERIFY(m_songs->slideSettings(slides).value("enabledMixed").toBool());   // the other still is
        QCOMPARE(changeNow(slides, {{"enabled", false}}), QString());
        QVERIFY(!overrides::slideEnabled(override(0)) && !overrides::slideEnabled(override(1)));
        QVERIFY(!m_songs->slideSettings(slides).value("enabled").toBool());
        QVERIFY(!m_songs->slideSettings(slides).value("enabledMixed").toBool());

        QCOMPARE(changeNow({{ids[1], slides.value(ids[1])}}, {{"transition", QVariantMap{{"kind", "push"}, {"ms", 700}}}}), QString());
        QVERIFY(m_songs->slideSettings(slides).value("transitionMixed").toBool());
        QCOMPARE(changeNow(slides, {{"transition", QVariantMap{{"kind", "fade"}, {"ms", 400}}}}), QString());
        const QVariantMap same = m_songs->slideSettings(slides);
        QVERIFY(!same.value("transitionMixed").toBool());
        QVERIFY(same.value("transitionOverridden").toBool());
        QCOMPARE(same.value("transition").toMap().value("kind").toString(), QStringLiteral("fade"));
        QCOMPARE(changeNow(slides, {{"resetTransition", true}}), QString());
        QVERIFY(!overrides::overridesTransition(override(0)) && !overrides::overridesTransition(override(1)));

        QCOMPARE(changeNow(slides, {{"background", "#112233"}}), QString());
        QCOMPARE(overrideBackground(override(1)).color(), QStringLiteral("#112233"));
        QCOMPARE(m_songs->slideSettings(slides).value("backgroundId").toString(), QStringLiteral("#112233"));
        QCOMPARE(changeNow({{ids[0], slides.value(ids[0])}}, {{"background", ""}}), QString());
        QVERIFY(m_songs->slideSettings(slides).value("backgroundMixed").toBool());
    }

    // The operator reads the menu and the question while Edit's held edit saves (#567). A key can then name
    // another slide, so the change is refused for every song. A style edit doesn't move slides.
    void aChangeToSeveralSongsIsRefusedOnceAHeldEditMovedTheSlides()
    {
        const QStringList ids = twoSongs();
        const QVariantMap slides = firstSlides(ids);
        const auto disabled = [&](const QString &id) {
            const Song song = *m_songs->loadSong(QUuid::fromString(id));
            return std::any_of(song.groups.cbegin(), song.groups.cend(), [](const Group &g) {
                return std::any_of(g.slideOverrides.cbegin(), g.slideOverrides.cend(),
                                   [](const QJsonObject &o) { return !overrides::slideEnabled(o); });
            });
        };
        QVariantMap seen;
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            // Splits Verse 1's slide, so its key names only the first line.
            QVERIFY(!m_editor->splitSlideAt(slides.value(ids[0]).toStringList().first(), 5).isEmpty());
            seen = m_songs->slidesAsSeen(slides);   // the menu opens
        }
        QSignalSpy saved(m_editor.get(), &SongEditor::heldEditSaved);
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 10'000);   // the retry, while the question is open
        QCOMPARE(m_songs->changeSlides(slides, {{"enabled", false}}, seen),
                 QStringLiteral("The slides of \"Amazing Grace\" have changed. Select the slides again."));
        QVERIFY(!disabled(ids[0]) && !disabled(ids[1]));

        seen = m_songs->slidesAsSeen(slides);   // the operator selects them again
        m_editor->selectSlide(slides.value(ids[0]).toStringList().first(), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(m_editor->flush());
        QCOMPARE(m_songs->changeSlides(slides, {{"enabled", false}}, seen), QString());
        QVERIFY(disabled(ids[0]) && disabled(ids[1]));
    }

    // Slides of one song go through the session, which changes the slides it selected and not whatever has
    // their keys now (#567). If another program moved them meanwhile, the save is refused.
    void aChangeToOneSongIsRefusedOnceItsSlidesMoved()
    {
        const QString id = m_editor->songId();
        const Song before = *m_songs->loadSong(QUuid::fromString(id));
        QVERIFY(m_editor->selectSlidesOf(id, {slideKey(1), slideKey(2)}));   // the menu opens
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QSqlQuery q(program.database());
            q.prepare("UPDATE song_group SET slides = ? WHERE id = ?");
            q.addBindValue(QStringLiteral("[\"New first slide\",\"The old one\"]"));
            q.addBindValue(idText(before.groups[1].id));
            QVERIFY(q.exec() && q.numRowsAffected() == 1);
        }
        m_editor->changeSlides({{"enabled", false}});
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("was not saved: .*changed in the library"));
        QVERIFY(!m_editor->flush());
        const Song after = *m_songs->loadSong(QUuid::fromString(id));
        QCOMPARE(after.groups[1].slides.first(), QStringLiteral("New first slide"));
        for (const Group &g : after.groups) {
            for (int i = 0; i < g.slides.size(); ++i)
                QVERIFY(overrides::slideEnabled(g.slideOverride(i)));
        }
    }

    // Select All in Edit selects each slide that Edit lists, once (#558). The slide on the canvas stays
    // active.
    void selectAllSelectsTheSlidesEditLists()
    {
        m_editor->selectSlide(slideKey(2), false);
        QSignalSpy selected(m_editor.get(), &SlideSession::selectionChanged);
        m_editor->selectAllSlides();
        QCOMPARE(selected.count(), 1);
        // The arrangement plays Verse 1 and Chorus twice.
        QCOMPARE(m_editor->selectedKeys(), (QStringList{slideKey(2), slideKey(0), slideKey(1)}));
        QCOMPARE(m_editor->activeSlideKey(), slideKey(2));

        // The arrangement no longer has the chorus, so its slide isn't listed or selected.
        const QString verse = slideKey(1);
        const QString chorus = slideKey(2);
        const QString arrangement = m_editor->addArrangement("Short");
        QVERIFY(!arrangement.isEmpty());
        for (qsizetype i = m_editor->sequence().size() - 1; i >= 0; --i)
            m_editor->removeStep(int(i));
        m_editor->addStep(verse.section('/', 0, 0));
        m_editor->selectSlide(verse, false);
        m_editor->selectAllSlides();
        QVERIFY(m_editor->selectedKeys().contains(verse));
        QVERIFY(!m_editor->selectedKeys().contains(chorus));
    }

    // The slide menu's Copy keeps a slide's text and its overrides (#530). Paste inserts them after
    // another slide, in this song or another one. Paste selects the pasted slide, and Undo removes it.
    void aCopiedSlidePastesIntoAnotherSongWithItsOverrides()
    {
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(!m_editor->hasCopiedSlide());
        QSignalSpy copied(m_editor.get(), &SongEditor::slideClipboardChanged);
        QVERIFY(m_editor->copySlide(slideKey(1)));
        QVERIFY(m_editor->hasCopiedSlide());
        QCOMPARE(copied.count(), 1);
        const QString text = previewSlide(1)["text"].toString();
        QVERIFY(!text.isEmpty());

        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        const QString other = m_songs->selectedId();
        const auto stored = [&] { return *m_songs->loadSong(QUuid::fromString(other)); };
        const QUuid verse = stored().groups[1].id;
        const qsizetype verseSlides = stored().group(verse)->slides.size();
        QVERIFY(m_editor->selectSlidesOf(other, {visualis::slideKey(verse, 0)}));

        const QString pasted = m_editor->pasteSlide(visualis::slideKey(verse, 0));
        QCOMPARE(pasted, visualis::slideKey(verse, 1));
        QCOMPARE(m_editor->selectedKeys(), QStringList{pasted});
        QVERIFY(m_editor->flush());
        const Group pastedInto = *stored().group(verse);
        QCOMPARE(pastedInto.slides.size(), verseSlides + 1);
        QCOMPARE(pastedInto.slides[1], text);
        QCOMPARE(overrides::overriddenProperties(pastedInto.slideOverride(1), "main"), QStringList{"color"});
        QVERIFY(m_editor->hasCopiedSlide());   // pastes again

        m_editor->undo();
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().group(verse)->slides.size(), verseSlides);
    }

    // Cut copies the slide, then deletes it (#530). The slide is removed from the song, and Paste
    // inserts it after the slide it's pasted on. Undo in Edit reverts the paste and the cut.
    void aCutSlideLeavesTheSongAndPastes()
    {
        const QString verse = slideKey(1).section('/', 0, 0);
        QVERIFY(m_editor->setSlideText(m_editor->addSlide(verse, 0), "Second slide"));
        const QString cutText = previewSlide(1)["text"].toString();
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideProperty("color", "#ffcc00");

        QVERIFY(m_editor->cutSlide(verse + "/0"));
        QVERIFY(m_editor->hasCopiedSlide());
        QCOMPARE(previewSlide(1)["text"].toString(), QStringLiteral("Second slide"));

        QCOMPARE(m_editor->pasteSlide(verse + "/0"), verse + "/1");
        QCOMPARE(previewSlide(2)["text"].toString(), cutText);
        QCOMPARE(previewStyle(2).color, QStringLiteral("#ffcc00"));

        m_editor->undo();   // the paste
        m_editor->undo();   // the cut
        QCOMPARE(previewSlide(1)["text"].toString(), cutText);
        QCOMPARE(previewSlide(2)["text"].toString(), QStringLiteral("Second slide"));
    }

    // A Cut the library refuses keeps the slide in the song and the clipboard as it was (#530): the
    // slide is copied only once it's removed.
    void aRefusedCutKeepsTheEarlierCopy()
    {
        const QString copiedText = previewSlide(1)["text"].toString();
        QVERIFY(m_editor->copySlide(slideKey(1)));
        QVERIFY(m_editor->setSlideText(slideKey(2), "Cut me"));
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        QVERIFY(!m_editor->cutSlide(slideKey(2)));
        QVERIFY(m_editor->error().startsWith("Couldn't save"));
        QCOMPARE(previewSlide(2)["text"].toString(), QStringLiteral("Cut me"));
        QVERIFY(q.exec("DROP TRIGGER refuse"));

        const QString pasted = m_editor->pasteSlide(slideKey(0));
        QVERIFY(!pasted.isEmpty());
        QCOMPARE(m_editor->slideText(pasted), copiedText);
    }

    // Quick Edit starts from the slide's text (#530). The slide may be in a group that the
    // arrangement shown in Edit leaves out.
    void aSlidesTextIsReadByItsKey()
    {
        const QString verse = slideKey(1);
        QCOMPARE(m_editor->slideText(verse),
                 QStringLiteral("Amazing grace how sweet the sound\nThat saved a wretch like me"));
        const QString arrangement = m_editor->addArrangement("Intro only");
        m_editor->selectArrangement(arrangement);
        while (!m_editor->sequence().isEmpty())
            m_editor->removeStep(0);
        QVERIFY(m_editor->previewSlides().isEmpty());
        QCOMPARE(m_editor->slideText(verse),
                 QStringLiteral("Amazing grace how sweet the sound\nThat saved a wretch like me"));
        QCOMPARE(m_editor->slideText(QUuid::createUuid().toString(QUuid::WithoutBraces) + "/0"), QString());
    }

    // Copy, Cut and Paste refuse a slide the song doesn't have (#530). Paste also refuses when
    // nothing is copied. A refused Cut leaves the clipboard unchanged.
    void theSlideClipboardRefusesWhatItCantDo()
    {
        QCOMPARE(m_editor->pasteSlide(slideKey(0)), QString());
        const QString gone = QUuid::createUuid().toString(QUuid::WithoutBraces) + "/0";
        QVERIFY(!m_editor->copySlide(gone));
        QVERIFY(!m_editor->cutSlide(gone));
        QVERIFY(!m_editor->hasCopiedSlide());

        const QString text = previewSlide(0)["text"].toString();
        QVERIFY(m_editor->copySlide(slideKey(0)));
        QVERIFY(!m_editor->cutSlide(gone));
        QCOMPARE(m_editor->pasteSlide(gone), QString());
        const QString pasted = m_editor->pasteSlide(slideKey(0));
        QCOMPARE(previewSlide(1)["key"].toString(), pasted);
        QCOMPARE(previewSlide(1)["text"].toString(), text);
    }

    // A drop that works is the operator's latest choice: a song Edit was waiting to open behind a
    // busy save doesn't replace the dropped one, which keeps its undo step (#513).
    void aDropOpensItsSongOverOneEditWasWaitingFor()
    {
        QVERIFY(m_songs->createFromPaste("Be Thou My Vision", kLyrics));
        const QString waiting = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Third", kLyrics));
        const QString dropped = m_songs->selectedId();
        const QString key = visualis::slideKey(m_songs->loadSong(QUuid::fromString(dropped))->groups[0].id, 0);
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            m_editor->setSongId(waiting);
            QVERIFY(program.releaseLock());
        }
        // Before the busy save's retry: the drop saves it on the way.
        QVERIFY(dropBackground(dropped, key, QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QVERIFY(m_editor->flush());
        QTest::qWait(300);   // a queued open of the waiting song would have run
        QCOMPARE(m_editor->songId(), dropped);
        QVERIFY(m_editor->canUndo());

        // The same for a drop on the song already open. While the busy library holds its edit, the
        // drop is refused, as for another song.
        const QString droppedKey = visualis::slideKey(m_songs->loadSong(QUuid::fromString(dropped))->groups[0].id, 0);
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
            m_editor->setSongId(waiting);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("slide .* of .* wasn't selected: the library is busy"));
            QVERIFY(!dropBackground(dropped, droppedKey, QUuid::createUuid().toString(QUuid::WithoutBraces)));
            QVERIFY(program.releaseLock());
        }
        QVERIFY(dropBackground(dropped, droppedKey, QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QVERIFY(m_editor->flush());
        QTest::qWait(300);
        QCOMPARE(m_editor->songId(), dropped);
        QCOMPARE(m_editor->selectedKeys(), QStringList{droppedKey});
    }

    // A drop on the song already open saves a style edit still waiting on its timer first, so both
    // land (#513). After a whole-song edit the library refused, Edit's copy isn't the stored song the
    // tile showed, so the drop is refused and logged.
    void aDropOnTheOpenSongSavesOrRefusesItsWaitingEdit()
    {
        const QString song = m_editor->songId();
        const QString key = slideKey(0);
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_editor->selectSlide(key, false);
        m_editor->setSlideProperty("color", "#ffcc00");
        QVERIFY(dropBackground(song, key, asset));
        QVERIFY(m_editor->flush());
        QCOMPARE(overrideBackground(storedOverride(0)).mediaAsset(), QUuid::fromString(asset));
        QVERIFY(storedOverride(0).contains("regions"));

        const QString tooLong = m_editor->lyrics().replace("My chains are gone", QString(songlimits::kCharactersPerSlide + 1, 'a'));
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->applyLyrics(tooLong);   // busy now; refused once the library is free
            QVERIFY(program.releaseLock());
        }
        QTRY_VERIFY2(m_editor->error().contains("characters"), qPrintable(m_editor->error()));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the open song has edits that weren't saved"));
        QVERIFY(!dropBackground(song, key, QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The last edit wasn't saved. Undo it in Edit, then try again."));
        QCOMPARE(overrideBackground(storedOverride(0)).mediaAsset(), QUuid::fromString(asset));
    }

    // While the library holds an edit that moves slides, Show lists the stored song. A tile's key can then
    // name another slide in the edited song. If selecting a slide saves the held edit, the operator chose
    // from the old tiles, so the session refuses the slide (#560). The next try works.
    void aSlideIsRefusedWhenSelectingItSavesAnEditThatMovedIt()
    {
        QVERIFY(m_songs->createFromPaste("Short", "Verse 1\nOne\n\nTwo\n"));
        const QString id = m_songs->selectedId();
        m_editor->setSongId(id);
        const auto stored = [&] { return m_songs->loadSong(QUuid::fromString(id))->groups[0]; };
        const QString first = visualis::slideKey(stored().id, 0);
        const QString second = visualis::slideKey(stored().id, 1);
        QSignalSpy saved(m_editor.get(), &SongEditor::heldEditSaved);
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            QCOMPARE(m_editor->duplicateSlide(first), second);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
            QVERIFY(!m_editor->selectSlidesOf(id, {second}));
            QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The library is in use by another program. Try again soon."));
            QVERIFY(program.releaseLock());
        }
        QCOMPARE(stored().slides, (QStringList{"One", "Two"}));
        QCOMPARE(saved.count(), 0);

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("slide .* of .* wasn't selected: an edit saved just now changed"));
        QVERIFY(!m_editor->selectSlidesOf(id, {second}));
        QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The song's slides have changed. Select the slide again."));
        QCOMPARE(stored().slides, (QStringList{"One", "One", "Two"}));   // the held edit is saved
        QCOMPARE(saved.count(), 1);   // Show drops its pick on this

        const QString third = visualis::slideKey(stored().id, 2);
        QVERIFY(m_editor->selectSlidesOf(id, {third}));
        QCOMPARE(m_editor->slideRefusal(), QString());
        QCOMPARE(m_editor->selectedKeys(), QStringList{third});
    }

    // Show still lists a slide that an unsaved edit removed. The session says why the edit isn't saved,
    // and selecting the slide retries a held save, as for the song's other slides (#560).
    void aSlideAnUnsavedEditRemovedIsRefusedForThatEdit()
    {
        QVERIFY(m_songs->createFromPaste("Short", "Verse 1\nOne\n\nTwo\n"));
        const QString id = m_songs->selectedId();
        m_editor->setSongId(id);
        const auto stored = [&] { return m_songs->loadSong(QUuid::fromString(id))->groups[0]; };
        const QString removed = visualis::slideKey(stored().id, 1);
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            QVERIFY(m_editor->removeSlide(removed));
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
            QVERIFY(!m_editor->selectSlidesOf(id, {removed}));
            QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The library is in use by another program. Try again soon."));
            QVERIFY(program.releaseLock());
        }
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: an edit saved just now changed"));
        QVERIFY(!m_editor->selectSlidesOf(id, {removed}));
        QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The song's slides have changed. Select the slide again."));
        QCOMPARE(stored().slides, QStringList{"One"});   // the held edit is saved

        // With nothing left to save, the song just has no such slide.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the song has no such slide"));
        QVERIFY(!m_editor->selectSlidesOf(id, {removed}));

        // The library refuses an edit that removes the last slide and makes another one too long.
        m_editor->undo();
        QCOMPARE(stored().slides, (QStringList{"One", "Two"}));
        m_editor->applyLyrics("Verse 1\n" + QString(songlimits::kCharactersPerSlide + 1, 'a'));
        QCOMPARE(stored().slides, (QStringList{"One", "Two"}));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the open song has edits that weren't saved"));
        QVERIFY(!m_editor->selectSlidesOf(id, {removed}));
        QCOMPARE(m_editor->slideRefusal(), QStringLiteral("The last edit wasn't saved. Undo it in Edit, then try again."));
    }

    // Show also drops its pick when the retry saves the held edit (#560). There is no signal for an edit
    // that saves at once, or for a style edit, which moves no slide.
    void aHeldSongEditIsSignalledOnceItSaves()
    {
        QSignalSpy saved(m_editor.get(), &SongEditor::heldEditSaved);
        m_editor->setTitle("Saved at once");
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            m_editor->selectSlide(slideKey(0), false);
            m_editor->setSlideProperty("color", "#ffcc00");
            QVERIFY(!m_editor->flush());
        }
        QVERIFY(m_editor->flush());
        QCOMPARE(saved.count(), 0);
        {
            OtherProgram program(m_dir.filePath(QString::number(m_n)));
            QVERIFY(program.holdWriteLock());
            QVERIFY(!m_editor->duplicateSlide(slideKey(0)).isEmpty());
        }
        QTRY_COMPARE(saved.count(), 1);
    }

    // #493: the slide strip's '+' menu, its Add Group submenu, a slide's context menu and the
    // canvas zoom menu are VMenus. A click on their items still reaches the editor.
    void theSlideStripAddMenuReachesTheEditor()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *strip = findItem(view(main, "editView"), "slideStrip");
        QVERIFY(windowEditor && strip);
        auto *menu = strip->findChild<QObject *>("slideStripAddMenu");
        auto *groupMenu = strip->findChild<QObject *>("slideStripAddGroupMenu");
        QVERIFY(menu && groupMenu);
        const auto openMenu = [&] {
            return clickCentre(main, findItem(strip, "slideStripMenuButton"))
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
        };

        const qsizetype slides = windowEditor->previewSlides().size();
        QVERIFY(openMenu());
        QVERIFY(clickCentre(main, popupItem(menu, "addSlideMenuItem")));
        QTRY_VERIFY(windowEditor->previewSlides().size() > slides);

        // The Add Group menu lists the groups from Settings and updates when the user edits them (#508).
        auto *groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QVERIFY(groups->setName(int(groups->names().indexOf("Bridge")), "Spontaneous"));
        QVERIFY(openMenu());
        QVERIFY(clickCentre(main, submenuItem(menu, groupMenu)));
        QTRY_VERIFY(groupMenu->property("opened").toBool());
        QVERIFY(clickCentre(main, popupItem(groupMenu, "addGroup_Spontaneous")));
        QTRY_VERIFY(strings(windowEditor->groups(), "label").contains("Spontaneous"));
    }

    void aSlidesContextMenuReachesTheEditor()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *strip = findItem(view(main, "editView"), "slideStrip");
        QVERIFY(windowEditor && strip);
        auto *menu = strip->findChild<QObject *>("slideContextMenu");
        QVERIFY(menu);
        QQuickItem *tile = nullptr;
        QTRY_VERIFY((tile = slideTile(strip, 1)));

        QTest::mouseClick(main, Qt::RightButton, {}, centreOf(*tile));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(windowEditor->slideEnabled());
        QVERIFY(clickCentre(main, popupItem(menu, "toggleSlideEnabledItem")));
        QTRY_VERIFY(!windowEditor->slideEnabled());
    }

    // The strip's menu and the Slide tab's checkbox ask before they take the live slide off the screen (#580),
    // as Delete does. Undo reverts a change the operator accepted.
    void disablingTheLiveSlideAsksFirst()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *edit = view(main, "editView");
        QQuickItem *strip = findItem(edit, "slideStrip");
        auto *menu = strip->findChild<QObject *>("slideContextMenu");
        auto *question = edit->findChild<QObject *>("disableLiveSlideDialog");
        QVERIFY(windowEditor && menu && question);
        QVERIFY(m_songs->goLive(1));
        QTRY_VERIFY(slideTile(strip, 1));

        QTest::mouseClick(main, Qt::RightButton, {}, centreOf(*slideTile(strip, 1)));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(main, popupItem(menu, "toggleSlideEnabledItem")));
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Disable this slide?"));
        const QString message = question->property("message").toString();
        QVERIFY2(message.startsWith("This changes the slide that's live now, \"Amazing grace"), qPrintable(message));
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            main->grabWindow().save(dir + "/edit-disable.png");
        QTest::keyClick(main, Qt::Key_Return);   // Cancel is the default
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(windowEditor->slideEnabled());

        QQuickItem *check = findItem(edit, "slideEnabledCheck");
        QTRY_VERIFY(check && check->isVisible());
        QVERIFY(clickCentre(main, check));
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(windowEditor->slideEnabled() && check->property("checked").toBool());
        // Nothing is live any more, so the question closes and nothing changes.
        m_live->clearAll();
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(windowEditor->slideEnabled());

        QVERIFY(m_songs->goLive(1));
        QVERIFY(clickCentre(main, check));
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QVERIFY(!windowEditor->slideEnabled() && !check->property("checked").toBool());
        QTRY_VERIFY(!question->property("visible").toBool());
        windowEditor->undo();
        QVERIFY(windowEditor->slideEnabled());
    }

    // Default in the Song tab asks before it takes the live slide off the screen (#591).
    void makingAnotherArrangementTheDefaultAsksFirst()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *panel = nullptr;
        QTRY_VERIFY((panel = findItem(view(main, "editView"), "songDocumentPanel")));
        auto *question = panel->findChild<QObject *>("editArrangementDefaultDialog");
        QVERIFY(windowEditor && question);
        windowEditor->addArrangement("Short");
        windowEditor->removeStep(0);   // no Intro
        QVERIFY(m_songs->goLive(0));   // the Intro
        const auto shortIsDefault = [&] { return windowEditor->arrangements().last().toMap().value("isDefault").toBool(); };
        QQuickItem *button = findItem(panel, "defaultArrangementInEdit");
        QTRY_VERIFY(button && button->isEnabled());

        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Make \"Short\" the default?"));
        QTest::keyClick(main, Qt::Key_Return);   // Cancel is the default
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(!shortIsDefault());

        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QVERIFY(shortIsDefault());
    }

    // Edit > Undo and Edit > Redo ask before they take the live slide off the screen (#594). This covers the menu
    // and the key.
    void theMenusUndoAndRedoAskBeforeTheLiveSlideLeaves()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        auto *question = main->findChild<QObject *>("undoDialog");
        QVERIFY(windowEditor && question);
        const QString full = windowEditor->arrangementId(), brief = windowEditor->addArrangement("Short");
        windowEditor->removeStep(0);   // no Intro
        windowEditor->makeDefaultArrangement(brief);
        windowEditor->makeDefaultArrangement(full);
        QVERIFY(m_songs->goLive(0));   // the Intro, which has no words, so the question names the song
        const auto shortIsDefault = [&] { return windowEditor->arrangements().last().toMap().value("isDefault").toBool(); };
        const auto choose = [&](const char *action) {
            auto *item = main->findChild<QObject *>(action);
            return item && QTest::qWaitFor([&] { return item->property("enabled").toBool(); })
                   && QMetaObject::invokeMethod(item, "trigger");
        };
        const auto cancelled = [&] {
            QTest::keyClick(main, Qt::Key_Return);   // Cancel is the default
            return QTest::qWaitFor([&] { return !question->property("visible").toBool(); });
        };
        main->contentItem()->forceActiveFocus();

        QTest::keySequence(main, QKeySequence(QKeySequence::Undo));
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Undo the last change?"));
        QCOMPARE(question->property("message").toString(),
                 QStringLiteral("The live slide, \"Amazing Grace\", will leave the screen."));
        QCOMPARE(question->property("acceptText").toString(), QStringLiteral("Undo"));
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            main->grabWindow().save(dir + "/edit-undo.png");
        QVERIFY(cancelled());
        QVERIFY(!shortIsDefault());
        QVERIFY(choose("undoAction"));   // the same step again
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QVERIFY(shortIsDefault());
        QTRY_VERIFY(!question->property("visible").toBool());

        QVERIFY(choose("undoAction"));   // the Intro plays again, so nothing asks
        QVERIFY(!shortIsDefault());
        QVERIFY(!question->property("visible").toBool());
        QVERIFY(choose("redoAction"));
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Redo the change?"));
        QCOMPARE(question->property("acceptText").toString(), QStringLiteral("Redo"));
        QVERIFY(cancelled());
        QVERIFY(!shortIsDefault());
        QTest::keySequence(main, QKeySequence(QKeySequence::Redo));   // another key offscreen than on macOS
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QVERIFY(shortIsDefault());
    }

    // The menu of a group's heading in the strip does the same as the group's row in the Song tab (#571).
    void aGroupHeadingsMenuReachesTheSongTab()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *edit = view(main, "editView");
        QQuickItem *strip = findItem(edit, "slideStrip");
        const auto labels = [&] { return strings(windowEditor->groups(), "label"); };
        const QStringList groups = labels();
        QVERIFY(m_songs->goLive(0));   // the Intro
        auto *menu = strip->findChild<QObject *>("stripGroupMenu");
        QVERIFY(menu);
        const auto open = [&] {
            main->grabWindow();   // lays the strip out
            return rightClickOpens(main, centreOf(*findItem(strip, "slideGroupHeader_0")), strip, "stripGroupMenu",
                                   [&] { return QVariantList{windowEditor->selectedKeys()}; });
        };
        const auto choose = [&](const QString &entry) { return chooseFromMenu(main, menu, entry); };
        QTRY_VERIFY(findItem(strip, "slideGroupHeader_0"));
        // The Intro's slide is blank. Its lyrics box still has a menu, because a left click can pick the box.
        QVERIFY(findItem(edit, "boxMenuTarget_main"));

        // Rename goes to the group's field, even from the Slide tab.
        windowEditor->selectSlide(windowEditor->activeSlideKey(), false);
        QCOMPARE(open(), QString());
        QVERIFY(choose("renameGroupItem"));
        QQuickItem *field = findItem(edit, "groupLabel0");
        QTRY_VERIFY(field->isVisible() && field->hasActiveFocus());
        QCOMPARE(field->property("selectedText").toString(), groups[0]);

        // The live slide is in this group, so removing the group asks first.
        QCOMPARE(open(), QString());
        QVERIFY(choose("removeGroupItem"));
        auto *question = edit->findChild<QObject *>("removeLiveGroupDialog");
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(labels(), groups);
        QVERIFY(QMetaObject::invokeMethod(question, "reject"));
        QTRY_VERIFY(!question->property("visible").toBool());

        const qsizetype slides = windowEditor->previewSlides().size();
        QCOMPARE(open(), QString());
        QVERIFY(choose("addSlideToGroupItem"));
        QCOMPARE(windowEditor->previewSlides().size(), slides + 1);
        QCOMPARE(open(), QString());
        QVERIFY(choose("backgroundGroupItem"));
        QTRY_VERIFY(edit->findChild<QObject *>("slideEditorBackgroundPicker")->property("opened").toBool());
    }

    // A right-click picks the slide's tile for the Delete key, and the text stays open. Once the edit ends, Backspace
    // must not delete the slide (#571). Changed lyrics clear the pick too, so here the text ends as it began.
    void theDeleteKeyForgetsTheSlideOnceItsTextIsEdited()
    {
        QVERIFY(m_songs->createFromPaste("Typed", "Verse 1\nOne\n\nTwo\n"));
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *edit = view(main, "editView");
        QQuickItem *strip = findItem(edit, "slideStrip");
        QQuickItem *stage = findItem(edit, "editStagePreview");
        const auto slides = [&] { return strings(windowEditor->previewSlides(), "text"); };
        QVERIFY(QMetaObject::invokeMethod(stage, "startInlineEdit"));
        QTRY_VERIFY(findItem(edit, "inlineSlideEditor")->hasActiveFocus());
        main->grabWindow();   // lays the strip out

        QCOMPARE(rightClickOpens(main, centreOf(*slideTile(strip, 0)), strip, "slideContextMenu"), QString());
        QTest::keyClick(main, Qt::Key_Escape);
        auto *menu = strip->findChild<QObject *>("slideContextMenu");
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTest::keyClick(main, Qt::Key_X);
        QTest::keyClick(main, Qt::Key_Backspace);
        QTest::keyClick(main, Qt::Key_Escape);
        QVERIFY(!stage->property("editingText").toBool());
        QTest::keyClick(main, Qt::Key_Backspace);
        QCOMPARE(slides(), (QStringList{"One", "Two"}));
    }

    // Duplicate copies the slide with the text typed so far, which the right-click left open (#571).
    void duplicatingTheSlideBeingTypedCopiesTheNewText()
    {
        QVERIFY(m_songs->createFromPaste("Typed", "Verse 1\nOne\n\nTwo\n"));
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *edit = view(main, "editView");
        QQuickItem *strip = findItem(edit, "slideStrip");
        const auto slides = [&] { return strings(windowEditor->previewSlides(), "text"); };
        QVERIFY(QMetaObject::invokeMethod(findItem(edit, "editStagePreview"), "startInlineEdit"));
        QTRY_VERIFY(findItem(edit, "inlineSlideEditor")->hasActiveFocus());
        QTest::keyClick(main, Qt::Key_X);
        main->grabWindow();   // lays the strip out

        QCOMPARE(rightClickOpens(main, centreOf(*slideTile(strip, 0)), strip, "slideContextMenu",
                                 [&] { return QVariantList{slides()}; }), QString());
        QCOMPARE(slides(), (QStringList{"One", "Two"}));
        QVERIFY(chooseFromMenu(main, strip->findChild<QObject *>("slideContextMenu"), "duplicateSlideItem"));
        QCOMPARE(slides(), (QStringList{"Onex", "Onex", "Two"}));
    }

    // The strip's menu can delete the live slide while its text is being typed (#571). The question is about the slide
    // with the typed text, so the answer deletes it.
    void deletingTheSlideBeingTypedAsksAndDeletesIt()
    {
        QVERIFY(m_songs->createFromPaste("Typed", "Verse 1\nOne\n\nTwo\n\nThree\n"));
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *edit = view(main, "editView");
        QQuickItem *strip = findItem(edit, "slideStrip");
        const auto slides = [&] { return strings(windowEditor->previewSlides(), "text"); };
        QCOMPARE(slides(), (QStringList{"One", "Two", "Three"}));
        QVERIFY(m_songs->goLive(0));
        QVERIFY(QMetaObject::invokeMethod(findItem(edit, "editStagePreview"), "startInlineEdit"));
        QTRY_VERIFY(findItem(edit, "inlineSlideEditor")->hasActiveFocus());
        QTest::keyClick(main, Qt::Key_X);
        main->grabWindow();   // lays the strip out

        // The right-click leaves the text open, and the Delete key still goes to it. The slide isn't deleted.
        auto *menu = strip->findChild<QObject *>("slideContextMenu");
        const auto open = [&] {
            return rightClickOpens(main, centreOf(*slideTile(strip, 0)), strip, "slideContextMenu",
                                   [&] { return QVariantList{slides(), m_live->currentText()}; });
        };
        QCOMPARE(open(), QString());
        QTest::keyClick(main, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTest::keyClick(main, Qt::Key_Backspace);
        QCOMPARE(findItem(edit, "inlineSlideEditor")->property("text").toString(), QStringLiteral("One"));
        QCOMPARE(slides(), (QStringList{"One", "Two", "Three"}));
        QTest::keyClick(main, Qt::Key_X);

        QCOMPARE(open(), QString());
        QVERIFY(chooseFromMenu(main, menu, "deleteSlideItem"));
        auto *dialog = strip->findChild<QObject *>("deleteLiveSlideDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(slides(), (QStringList{"Two", "Three"}));
    }

    // The Song tab asks before it removes the live slide's group from the song or the order. It also asks
    // before it deletes an arrangement (#580).
    void takingTheLiveGroupOffAsksFirst()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *edit = view(main, "editView");
        QQuickItem *panel = nullptr;
        QTRY_VERIFY((panel = findItem(edit, "songDocumentPanel")));
        auto *question = panel->findChild<QObject *>("removeLiveGroupDialog");
        auto *deletion = panel->findChild<QObject *>("editArrangementDeleteDialog");
        QVERIFY(windowEditor && question && deletion);
        const auto labels = [&] { return strings(windowEditor->groups(), "label"); };
        const auto order = [&] { return strings(windowEditor->sequence(), "label"); };
        const auto press = [&](const char *button) { return QMetaObject::invokeMethod(findItem(panel, button), "clicked"); };
        const auto opened = [](QObject *dialog) { return QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); }); };
        const auto cancelled = [&](QObject *dialog) {
            QTest::keyClick(main, Qt::Key_Return);   // Cancel is the default
            return QTest::qWaitFor([dialog] { return !dialog->property("visible").toBool(); });
        };
        const QStringList allGroups = labels(), wholeOrder = order();
        QCOMPARE(allGroups, (QStringList{"Intro", "Verse 1", "Chorus"}));
        QVERIFY(m_songs->goLive(0));   // the Intro, which plays once

        QTRY_VERIFY(findItem(panel, "removeStep_0"));
        QVERIFY(press("removeStep_0"));
        QVERIFY(opened(question));
        QVERIFY(cancelled(question));
        QCOMPARE(order(), wholeOrder);

        QVERIFY(press("removeGroup_0"));
        QVERIFY(opened(question));
        QCOMPARE(question->property("title").toString(), QStringLiteral("Remove the group \"Intro\"?"));
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            main->grabWindow().save(dir + "/edit-remove-group.png");
        QVERIFY(cancelled(question));
        QCOMPARE(labels(), allGroups);

        QVERIFY(findItem(panel, "deleteArrangementInEdit")->isEnabled());
        QVERIFY(press("deleteArrangementInEdit"));
        QVERIFY(opened(deletion));
        QVERIFY(cancelled(deletion));
        QCOMPARE(windowEditor->arrangements().size(), 1);

        QVERIFY(press("removeGroup_2"));   // not on the air
        QVERIFY(!question->property("visible").toBool());
        QCOMPARE(labels(), (QStringList{"Intro", "Verse 1"}));
        QVERIFY(press("removeGroup_0"));
        QVERIFY(opened(question));
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(labels(), QStringList{"Verse 1"});
    }

    // The strip's Label submenu and the inspector's Label button each set the slide's label (#405). The
    // slide's tile in the strip shows the label. Edit labels… in each opens Settings.
    void editsLabelMenusReachTheEditor()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *strip = findItem(view(main, "editView"), "slideStrip");
        QQuickItem *inspector = findItem(view(main, "editView"), "editInspector");
        QVERIFY(windowEditor && strip && inspector);
        auto *menu = strip->findChild<QObject *>("slideContextMenu");
        auto *stripLabels = strip->findChild<QObject *>("slideStripLabelMenu");
        auto *inspectorLabels = inspector->findChild<QObject *>("slideInspectorLabelMenu");
        auto *settings = main->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(menu && stripLabels && inspectorLabels && settings);
        const QList<SlideLabel> labels = builtInSlideLabels();
        const auto opened = [](QObject *popup) { return QTest::qWaitFor([popup] { return popup->property("opened").toBool(); }); };
        // On the offscreen platform, clicking a submenu's item doesn't trigger it.
        const auto pick = [](QObject *popup, const QString &entry) {
            QQuickItem *item = popupItem(popup, entry);
            return item && QMetaObject::invokeMethod(item, "triggered") && QMetaObject::invokeMethod(popup, "close");
        };

        QTRY_VERIFY(slideTile(strip, 1));
        QTest::mouseClick(main, Qt::RightButton, {}, centreOf(*slideTile(strip, 1)));
        QVERIFY(opened(menu));
        QVERIFY(clickCentre(main, submenuItem(menu, stripLabels)));
        QVERIFY(opened(stripLabels));
        QVERIFY(popupItem(stripLabels, "slideLabelNone")->property("chosen").toBool());
        QVERIFY(pick(stripLabels, "slideLabel_" + idText(labels[2].id)));
        QCOMPARE(windowEditor->slideSettings()["label"].toMap()["name"].toString(), labels[2].name);
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QQuickItem *chip = nullptr;
        QTRY_VERIFY((chip = findItem(slideTile(strip, 1), "stripSlideLabel")) && chip->isVisible());
        QCOMPARE(chip->property("name").toString(), labels[2].name);
        // The whole name shows, inside the slide's own tile.
        QTRY_VERIFY2(chip->width() >= chip->implicitWidth(), qPrintable(QString::number(chip->width())));
        QTRY_VERIFY(chip->mapToItem(slideTile(strip, 1), QPointF(0, chip->height())).y() <= slideTile(strip, 1)->height());

        QQuickItem *button = findItem(inspector, "slideLabelButton");
        QTRY_VERIFY(button && button->isVisible());
        QCOMPARE(button->property("text").toString(), labels[2].name);
        QVERIFY(clickCentre(main, button));
        QVERIFY(opened(inspectorLabels));
        QVERIFY(popupItem(inspectorLabels, "slideLabel_" + idText(labels[2].id))->property("chosen").toBool());
        QVERIFY(pick(inspectorLabels, "slideLabel_" + idText(labels[1].id)));
        QCOMPARE(windowEditor->slideSettings()["label"].toMap()["name"].toString(), labels[1].name);
        QVERIFY(QMetaObject::invokeMethod(findItem(inspector, "reset_slideLabel"), "clicked"));
        QCOMPARE(windowEditor->slideSettings()["label"].toMap(), QVariantMap());

        for (QObject *labelMenu : {stripLabels, inspectorLabels}) {
            QVERIFY(!settings->isVisible());
            QVERIFY(QMetaObject::invokeMethod(popupItem(labelMenu, "slideLabelEdit"), "triggered"));
            QTRY_VERIFY(settings->isVisible());
            QTRY_VERIFY(findItem(settings->contentItem(), "slideLabelsPane")->isVisible());
            settings->close();
            QTRY_VERIFY(!settings->isVisible());
        }
    }

    // Delete deletes the slide clicked in the strip, and no other (#557). The key and the slide's menu
    // both ask first only when the deletion would change what's on air.
    void theDeleteKeyDeletesTheSlideClicked()
    {
        QVERIFY(m_songs->createFromPaste("Short", "Verse 1\nOne\n\nTwo\n\nThree\n"));
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *strip = findItem(view(main, "editView"), "slideStrip");
        QVERIFY(windowEditor && strip);
        const auto slides = [&] { return strings(windowEditor->previewSlides(), "text"); };
        const auto clickSlide = [&](int index) {
            return QTest::qWaitFor([&] { return slideTileShown(strip, index); })
                   && clickCentre(main, slideTile(strip, index));
        };
        const QStringList all{"One", "Two", "Three"};
        QCOMPARE(slides(), all);
        QTest::keyClick(main, Qt::Key_Delete);   // the slide open in the editor wasn't clicked
        QCOMPARE(slides(), all);

        QVERIFY(clickSlide(1));
        QTest::keyClick(main, Qt::Key_Delete);
        QCOMPARE(slides(), (QStringList{"One", "Three"}));
        QTest::keyClick(main, Qt::Key_Delete);   // nor was the slide selected next
        QCOMPARE(slides(), (QStringList{"One", "Three"}));

        // Undo puts another slide in the place of the clicked one.
        QVERIFY(clickSlide(1));
        windowEditor->undo();
        QCOMPARE(slides(), all);
        QTest::keyClick(main, Qt::Key_Delete);
        QCOMPARE(slides(), all);

        // Typing in Reflow can put another slide there too, with both slides still selected.
        QVERIFY(clickSlide(1));
        QTest::mouseClick(main, Qt::LeftButton, Qt::ShiftModifier, centreOf(*slideTile(strip, 2)));
        QCOMPARE(windowEditor->selectedKeys().size(), 2);
        QVERIFY(QMetaObject::invokeMethod(main, "setMode", Q_ARG(QString, "reflow")));
        windowEditor->applyLyrics("Verse 1\nZero\n\nOne\n\nTwo\n\nThree\n");
        QVERIFY(QMetaObject::invokeMethod(main, "setMode", Q_ARG(QString, "edit")));
        QTRY_VERIFY(slideTileShown(strip, 2));
        QTest::keyClick(main, Qt::Key_Delete);
        QCOMPARE(slides(), (QStringList{"Zero", "One", "Two", "Three"}));
        windowEditor->undo();
        QCOMPARE(slides(), all);

        auto *dialog = strip->findChild<QObject *>("deleteLiveSlideDialog");
        QVERIFY(dialog);
        QVERIFY(windowEditor->flush());
        QVERIFY(m_songs->goLive(1));
        auto *menu = strip->findChild<QObject *>("slideContextMenu");
        const auto deleteWithMenu = [&](int index) {
            return QTest::qWaitFor([&] { return slideTileShown(strip, index); })
                   && clickCentre(main, slideTile(strip, index), Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); })
                   && clickCentre(main, popupItem(menu, "deleteSlideItem"))
                   && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
        };
        QVERIFY(clickSlide(1));   // the menu's Delete is off while several slides are selected (#570)
        QVERIFY(deleteWithMenu(1));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(slides(), all);
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());

        QVERIFY(clickSlide(0));   // before the live slide, so deleting it renumbers that one
        QTest::keyClick(main, Qt::Key_Delete);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(slides(), all);
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(slides(), (QStringList{"Two", "Three"}));
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // A restore from Settings can change the slide while the dialog asks about it.
        windowEditor->undo();
        QCOMPARE(slides(), all);
        QVERIFY(m_songs->goLive(1));
        QVERIFY(clickSlide(0));
        QTest::keyClick(main, Qt::Key_Delete);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(windowEditor->setSlideText(windowEditor->selectedKeys().value(0), "Another"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(slides(), (QStringList{"Another", "Two", "Three"}));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(deleteWithMenu(0));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(slides(), (QStringList{"Two", "Three"}));
        QTRY_VERIFY(!dialog->property("visible").toBool());

        m_live->clearAll();
        QVERIFY(m_songs->goLive(0));
        QVERIFY(deleteWithMenu(1));   // after the live slide: nothing on air changes
        QCOMPARE(slides(), QStringList{"Two"});
        QVERIFY(!dialog->property("visible").toBool());
    }

    // The zoom menu is a VMenu, so it also counts as an open menu. Main's app-wide keys don't act
    // while the zoom menu is open (#283).
    void theCanvasZoomMenuSetsTheZoomAndHoldsTheKeys()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *stage = findItem(view(main, "editView"), "editStagePreview");
        QVERIFY(stage);
        auto *menu = stage->findChild<QObject *>("canvasZoomMenu");
        QVERIFY(menu);

        QVERIFY(clickCentre(main, findItem(stage, "canvasZoomButton")));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(main, popupItem(menu, "canvasZoom50")));
        QTRY_COMPARE(stage->property("zoomScale").toDouble(), 0.5);

        const QString failure = popupHoldsModeKeys(main, menu, "edit");
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // Selected slides with different backgrounds keep None on in Edit's picker, also when the first one has
    // no background of its own (#567).
    void thePickerOffersNoneWhenTheSelectedSlidesBackgroundsDiffer()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        SongEditor *windowEditor = session(main);
        QQuickItem *button = findItem(view(main, "editView"), "slideBackgroundButton");
        auto *picker = main->findChild<QObject *>("slideEditorBackgroundPicker");
        QVERIFY(windowEditor && button && picker);
        const auto key = [&](int i) { return windowEditor->previewSlides()[i].toMap().value("key").toString(); };
        windowEditor->selectSlide(key(1), false);
        windowEditor->setSlideBackground("#112233");
        windowEditor->selectSlide(key(0), false);
        windowEditor->selectSlide(key(1), true);
        QVERIFY(windowEditor->slideBackgroundMixed());

        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(picker->property("opened").toBool());
        QVERIFY(picker->property("mixed").toBool());
        QVERIFY(picker->findChild<QQuickItem *>("noBackground")->isEnabled());
    }

    // A right-click alone doesn't save text that is being typed in the inspector (#573). If it did, a half-typed note
    // would show on the stage.
    void aRightClickKeepsWhatsBeingTypedUnsaved()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        SongEditor *windowEditor = session(main);
        QQuickItem *strip = findItem(editView, "slideStrip");
        QTRY_VERIFY(slideTile(strip, 1));
        QVERIFY(clickCentre(main, slideTile(strip, 1)));
        QTRY_COMPARE(windowEditor->selectedKeys().size(), 1);
        QVERIFY(clickCentre(main, findItem(editView, "slideNotesToggle")));
        QQuickItem *notes = findItem(editView, "slideNotesField");
        QTRY_VERIFY(notes->isVisible());
        notes->forceActiveFocus();
        for (const char key : {'w', 'a', 'i', 't'})
            QTest::keyClick(main, key);
        main->grabWindow();
        const auto state = [&] { return QVariantList{windowEditor->slideNotes(), notes->property("text")}; };
        const QVariantList typed{QString(), QStringLiteral("wait")};
        QCOMPARE(state(), typed);
        for (QQuickItem *at : {slideTile(strip, 1), findItem(main->contentItem(), "audienceOutputToggle")}) {
            QVERIFY(clickCentre(main, at, Qt::RightButton));
            QVERIFY(openMenu(main));
            QCOMPARE(state(), typed);
            QTest::keyClick(main, Qt::Key_Escape);
            QTRY_VERIFY(!openMenu(main));
            QCOMPARE(state(), typed);
            QVERIFY(notes->hasActiveFocus());
        }
        QVERIFY(clickCentre(main, slideTile(strip, 1)));   // a left click saves it, as before
        notes->setProperty("focus", false);
        QTRY_COMPARE(windowEditor->slideNotes(), QStringLiteral("wait"));
    }

    // #180: Edit mode UI controls for B/I/U/S, Capitalization, Justify, Letter Spacing, Box Opacity
    // & Fill, inline editor typography, Slide Enabled, Slide Background, and Slide Notes drawer.
    void editModeTypographyBoxFillAndSlideMetadataUi()
    {
        QQuickWindow *main = editInMain(m_songs->selectedId());
        QQuickItem *editView = view(main, "editView");
        SongEditor *windowEditor = session(main);
        QVERIFY(editView && windowEditor);

        QQuickItem *inspector = findItem(editView, "editInspector");
        QQuickItem *tabs = findItem(inspector, "inspectorTabs");
        QQuickItem *slideTab = findItem(inspector, "slideStyle");
        QQuickItem *boxTab = findItem(inspector, "boxInspectorTab");
        QQuickItem *textTab = findItem(inspector, "textInspectorTab");
        QQuickItem *strip = findItem(editView, "slideStrip");
        QVERIFY(inspector && tabs && slideTab && boxTab && textTab && strip);

        // Select slide 1 in SlideStrip -> Slide tab opens with Enabled checkbox & Background picker.
        const auto tile1 = [&]() { return slideTile(strip, 1); };
        QTRY_VERIFY(tile1());
        const auto clickItem = [&](QQuickItem *target) {
            const QPoint pt = target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
            QTest::mouseClick(main, Qt::LeftButton, {}, pt);
        };
        clickItem(tile1());
        QTRY_VERIFY(slideTab->isVisible());

        QQuickItem *enabledCheck = findItem(slideTab, "slideEnabledCheck");
        QQuickItem *bgButton = findItem(slideTab, "slideBackgroundButton");
        QVERIFY(enabledCheck && enabledCheck->isVisible() && bgButton && bgButton->isVisible());
        clickItem(enabledCheck);
        QTRY_VERIFY(!windowEditor->slideEnabled());
        QTRY_VERIFY(tile1() && findItem(tile1(), "disabledBadge") && findItem(tile1(), "disabledBadge")->isVisible());
        clickItem(enabledCheck);
        QTRY_VERIFY(windowEditor->slideEnabled());
        QTRY_VERIFY(tile1() && findItem(tile1(), "disabledBadge") && !findItem(tile1(), "disabledBadge")->isVisible());

        // Slide Notes drawer opens from footer toggle, saves on commitPending, and shows notesMarker.
        QQuickItem *notesToggle = findItem(inspector, "slideNotesToggle");
        QQuickItem *notesDrawer = findItem(inspector, "slideNotesDrawer");
        QQuickItem *notesField = findItem(inspector, "slideNotesField");
        QVERIFY(notesToggle && notesDrawer && notesField && !notesDrawer->isVisible());
        clickItem(notesToggle);
        QTRY_VERIFY(notesDrawer->isVisible());
        notesField->forceActiveFocus();
        QTRY_VERIFY(notesField->hasActiveFocus());
        notesField->setProperty("text", QStringLiteral("Watch conductor"));
        QMetaObject::invokeMethod(editView, "commitPending");
        QTRY_COMPARE(windowEditor->slideNotes(), QStringLiteral("Watch conductor"));
        QTRY_VERIFY(tile1() && findItem(tile1(), "notesMarker") && findItem(tile1(), "notesMarker")->isVisible());
        clickItem(notesToggle);
        QTRY_VERIFY(!notesDrawer->isVisible());

        // Select the text object on the canvas -> Text tab exposes B/I/U/S, Caps, Justify, and settings popover.
        QQuickItem *regionBox = findItem(editView, "canvasRegionBox");
        QVERIFY(regionBox);
        clickItem(regionBox);
        QTRY_VERIFY(textTab->isVisible());

        QQuickItem *boldBtn = findItem(textTab, "formatBoldButton");
        QQuickItem *italicBtn = findItem(textTab, "formatItalicButton");
        QQuickItem *underlineBtn = findItem(textTab, "formatUnderlineButton");
        QQuickItem *strikeBtn = findItem(textTab, "formatStrikeoutButton");
        QQuickItem *capsChoice = findItem(textTab, "capitalizationChoice");
        QQuickItem *hAlign = findItem(textTab, "textHAlignControl");
        QQuickItem *typoSettingsBtn = findItem(textTab, "typographySettingsButton");
        QVERIFY(boldBtn && italicBtn && underlineBtn && strikeBtn && capsChoice && hAlign && typoSettingsBtn);

        clickItem(boldBtn);
        QTRY_COMPARE(windowEditor->slideStyle()["weight"].toInt(), 700);
        clickItem(italicBtn);
        QTRY_COMPARE(windowEditor->slideStyle()["italic"].toBool(), true);
        clickItem(underlineBtn);
        QTRY_COMPARE(windowEditor->slideStyle()["underline"].toBool(), true);
        clickItem(strikeBtn);
        QTRY_COMPARE(windowEditor->slideStyle()["strikeout"].toBool(), true);

        // Capitalization -> All Caps and Horizontal Alignment -> Justify (index 3).
        capsChoice->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(capsChoice, "activated", Q_ARG(int, 1));
        QTRY_COMPARE(windowEditor->slideStyle()["capitalization"].toString(), QStringLiteral("all_caps"));

        // Setting the list (#600) is one undo step. Resetting it restores the template's list setting.
        QQuickItem *listChoice = findItem(textTab, "listChoice");
        QVERIFY(listChoice && listChoice->isVisible());
        listChoice->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(listChoice, "activated", Q_ARG(int, 1));
        QTRY_COMPARE(windowEditor->slideStyle()["list"].toString(), QStringLiteral("bullet"));
        windowEditor->undo();
        QTRY_COMPARE(windowEditor->slideStyle()["list"].toString(), QStringLiteral("none"));
        QCOMPARE(windowEditor->slideStyle()["capitalization"].toString(), QStringLiteral("all_caps"));

        // The same is true of scrolling (#599) and of dragging its speed. One reset restores the template's direction and
        // speed.
        const auto scroll = [&](const char *key) { return windowEditor->slideStyle()["scroll"].toMap().value(key); };
        QQuickItem *scrollChoice = findItem(textTab, "scrollChoice");
        QVERIFY(scrollChoice && scrollChoice->isVisible());
        scrollChoice->setProperty("currentIndex", 2);
        QMetaObject::invokeMethod(scrollChoice, "activated", Q_ARG(int, 2));
        QTRY_COMPARE(scroll("direction").toString(), QStringLiteral("right"));
        QQuickItem *speed = findItem(textTab, "scrollSpeedSlider");
        QTRY_VERIFY(speed && speed->isVisible());
        for (const double value : {0.2, 0.3, 0.4}) {
            speed->setProperty("value", value);
            QMetaObject::invokeMethod(speed, "moved");
        }
        QTRY_COMPARE(scroll("speed").toDouble(), 0.4);
        windowEditor->undo();
        QTRY_COMPARE(scroll("speed").toDouble(), 0.1);
        QCOMPARE(scroll("direction").toString(), QStringLiteral("right"));
        windowEditor->redo();
        QTRY_COMPARE(scroll("speed").toDouble(), 0.4);
        clickItem(findItem(textTab, "reset_scroll"));
        QTRY_COMPARE(scroll("direction").toString(), QStringLiteral("none"));
        QCOMPARE(scroll("speed").toDouble(), 0.1);

        QMetaObject::invokeMethod(hAlign, "activated", Q_ARG(int, 3));
        QTRY_COMPARE(windowEditor->slideStyle()["align"].toString(), QStringLiteral("justify"));

        // Letter spacing via popover stepper.
        clickItem(typoSettingsBtn);
        QQuickItem *letterStepper = findItem(main->contentItem(), "letterSpacingStepper");
        QTRY_VERIFY(letterStepper && letterStepper->isVisible());
        QMetaObject::invokeMethod(letterStepper, "valueEdited", Q_ARG(double, 0.12));
        QTRY_VERIFY(qAbs(windowEditor->slideStyle()["letterSpacing"].toDouble() - 0.12) < 1e-4);
        // Close popover via Escape before switching tabs.
        QTest::keyClick(main, Qt::Key_Escape);

        // Switch to Box tab -> Opacity slider & collapsible Fill section.
        QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 0));
        QTRY_VERIFY(boxTab->isVisible());
        QQuickItem *opacitySlider = findItem(boxTab, "boxOpacitySlider");
        QQuickItem *fillHeader = findItem(boxTab, "fillSectionHeader");
        QVERIFY(opacitySlider && fillHeader);
        opacitySlider->setProperty("value", 0.75);
        QMetaObject::invokeMethod(opacitySlider, "moved");
        QTRY_VERIFY(qAbs(windowEditor->slideStyle()["opacity"].toDouble() - 0.75) < 1e-4);

        clickItem(fillHeader);
        QQuickItem *fillEnabled = findItem(boxTab, "fillEnabledCheck");
        QTRY_VERIFY(fillEnabled && fillEnabled->isVisible());
        clickItem(fillEnabled);
        QTRY_COMPARE(windowEditor->slideStyle()["fill"].toMap()["enabled"].toBool(), true);

        // The fill goes behind the lines instead, and the text grows (#402).
        QQuickItem *fillLines = findItem(boxTab, "fillLinesControl");
        QVERIFY(fillLines && fillLines->isVisible());
        QMetaObject::invokeMethod(fillLines, "activated", Q_ARG(int, 1));
        QTRY_COMPARE(windowEditor->slideStyle()["fill"].toMap()["lines"].toBool(), true);
        QMetaObject::invokeMethod(fillLines, "activated", Q_ARG(int, 0));
        QTRY_COMPARE(windowEditor->slideStyle()["fill"].toMap()["lines"].toBool(), false);
        QQuickItem *scaling = findItem(textTab, "textScalingChoice");
        QVERIFY(scaling);
        QMetaObject::invokeMethod(scaling, "activated", Q_ARG(int, 2));
        QTRY_COMPARE(windowEditor->slideStyle()["growToFit"].toBool(), true);
        QTRY_COMPARE(scaling->property("currentIndex").toInt(), 2);
        QQuickItem *resetScaling = findItem(textTab, "reset_minSize");
        QVERIFY(resetScaling);
        QMetaObject::invokeMethod(resetScaling, "clicked");
        QTRY_COMPARE(windowEditor->slideStyle()["growToFit"].toBool(), false);
        QTRY_COMPARE(scaling->property("currentIndex").toInt(), 0);

        // Inline WYSIWYG editor reflects italic, underline, strikeout, capitalization, and letterSpacing.
        QQuickItem *inlineEd = findItem(regionBox, "inlineSlideEditor");
        QVERIFY(inlineEd);
        const QPoint boxCenter = regionBox->mapToScene(QPointF(regionBox->width() / 2, regionBox->height() / 2)).toPoint();
        QTest::mouseDClick(main, Qt::LeftButton, {}, boxCenter);
        QTRY_VERIFY(inlineEd->isVisible());
        // The box draws behind the text being edited, in the same place, and its shadow is clipped
        // only at the slide's edge, as on the outputs (#400).
        QQuickItem *inlineBox = findItem(editView, "inlineBoxShape");
        QVERIFY(inlineBox && inlineBox->isVisible());
        QCOMPARE(inlineBox->mapRectToScene(QRectF(0, 0, inlineBox->width(), inlineBox->height())),
                 regionBox->mapRectToScene(QRectF(0, 0, regionBox->width(), regionBox->height())));
        QQuickItem *clipper = inlineBox;
        while (clipper && !clipper->clip())
            clipper = clipper->parentItem();
        QVERIFY(clipper);
        QCOMPARE(clipper->objectName(), QStringLiteral("canvasArtboardContent"));
        const QFont inlineFont = inlineEd->property("font").value<QFont>();
        QVERIFY(inlineFont.italic());
        QVERIFY(inlineFont.underline());
        QVERIFY(inlineFont.strikeOut());
        QCOMPARE(inlineFont.capitalization(), QFont::AllUppercase);
        QVERIFY(inlineFont.letterSpacing() > 0.0);
        QTest::keyClick(main, Qt::Key_Escape);
        QTRY_VERIFY(!inlineEd->isVisible());
    }

private:
    // The operator window, active, with `songId` open in Edit mode.
    QQuickWindow *editInMain(const QString &songId)
    {
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *main = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        if (!main)
            qFatal("operator window didn't load");
        main->requestActivate();
        if (!QTest::qWaitForWindowActive(main))
            qFatal("operator window didn't activate");
        QMetaObject::invokeMethod(main, "editSong", Q_ARG(QString, songId));
        if (QQuickItem *edit = view(main, "editView")) {
            if (!QTest::qWaitFor([&] {
                    return edit->mapToScene(QPointF(0, 0)).x() <= 1 && edit->width() >= main->width() - 1;
                }))
                qFatal("edit view didn't settle to full width");
        }
        return main;
    }

    static QQuickItem *view(QQuickWindow *main, const char *name) { return findItem(main->contentItem(), name); }

    // The song editing session Main's Edit and Reflow views share.
    static SongEditor *session(QQuickWindow *main)
    {
        QQuickItem *edit = view(main, "editView");
        return edit ? edit->property("session").value<SongEditor *>() : nullptr;
    }

    // In the visual tree: a view's delegates have no QObject parent to find them by.
    // The slide strip's row `index` once its list has placed it, else nullptr. See placedItem.
    static QQuickItem *slideRow(QQuickItem *strip, int index)
    {
        QQuickItem *list = findItem(strip, "editSlideList");
        if (!list)
            qFatal("the slide strip has no editSlideList");
        return placedItem(list, index);
    }

    // Slide `index`'s thumbnail tile, which today sits in row `index`, once its row is placed, else nullptr.
    static QQuickItem *slideTile(QQuickItem *strip, int index)
    {
        QQuickItem *row = slideRow(strip, index);
        return row ? findItem(row, QStringLiteral("previewTile%1").arg(index)) : nullptr;
    }

    // True when slide `index`'s thumbnail tile is placed and visible.
    static bool slideTileShown(QQuickItem *strip, int index)
    {
        QQuickItem *tile = slideTile(strip, index);
        return tile && tile->isVisible();
    }

    Template saveTemplate(const char *name)
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = name;
        return m_templates->save(t).ok ? t : Template{};
    }
    // Changes slides that are still as the operator saw them.
    QString changeNow(const QVariantMap &slides, const QVariantMap &change)
    {
        return m_songs->changeSlides(slides, change, m_songs->slidesAsSeen(slides));
    }
    // The editor's song and another one.
    QStringList twoSongs()
    {
        const QString first = m_editor->songId();
        return m_songs->createFromPaste("Be Thou My Vision", kLyrics) ? QStringList{first, m_songs->selectedId()} : QStringList();
    }
    // Verse 1's first slide in each song, as ShowSelection::keysBySong gives them.
    QVariantMap firstSlides(const QStringList &ids)
    {
        QVariantMap slides;
        for (const QString &id : ids)
            slides.insert(id, QStringList{visualis::slideKey(m_songs->loadSong(QUuid::fromString(id))->groups[1].id, 0)});
        return slides;
    }
    // The song uses a template with a fixed-text box "text" that reads "Sing along" (#504).
    void useTemplateWithBox()
    {
        Template t = saveTemplate("With a box");
        TextRegion box = newRegion(t, RegionSource::FixedText);
        box.text = QStringLiteral("Sing along");
        t.regions << box;
        QVERIFY(m_templates->save(t).ok);
        m_editor->setTemplateId(idText(t.id));
        QCOMPARE(m_editor->templateId(), idText(t.id));
    }
    // Slide 1 gets its own template (#531): font Futura, a wider safe area with a narrower main box
    // inside it, a smaller maxSize, and a fixed-text box "text". The song keeps the built-in
    // template.
    void useOwnTemplateOnSlide1(Template &t)
    {
        t = saveTemplate("Own");
        t.safeAreaX = 0.1;
        t.safeAreaY = 0.09;
        t.regions[0].style.frame = QRectF(0.2, 0.2, 0.6, 0.6);
        t.transitions.content = {TransitionKind::Dip, 450};
        t.regions[0].style.fontFamily = "Futura";
        t.regions[0].style.maxSize = 0.05;
        t.regions[0].style.minSize = 0.03;
        TextRegion box = newRegion(t, RegionSource::FixedText);
        box.text = QStringLiteral("Sing along");
        t.regions << box;
        QVERIFY(m_templates->save(t).ok);
        m_editor->selectSlide(slideKey(1), false);
        m_editor->setSlideTemplate(idText(t.id));
        QCOMPARE(m_editor->slideTemplateId(), idText(t.id));
        m_editor->clearSelection();
    }
    static QVariantMap regionOf(const QVariantList &regions, const QString &id)
    {
        for (const QVariant &r : regions) {
            if (r.toMap().value("id") == id)
                return r.toMap();
        }
        return {};
    }
    QString boxText(int i) const { return previewSlide(i)["content"].value<Content>().regions.value("text").text; }
    QVariantMap previewSlide(int i) const { return m_editor->previewSlides().value(i).toMap(); }
    QString slideKey(int i) const { return previewSlide(i)["key"].toString(); }
    // Media dropped on slide `key` of song `songId` in Show mode, as Main handles it (#513).
    bool dropBackground(const QString &songId, const QString &key, const QString &assetId)
    {
        if (!m_editor->selectSlidesOf(songId, {key}))
            return false;
        m_editor->setSlideBackground(assetId);
        return true;
    }
    RegionStyle previewStyle(int i) const { return previewSlide(i)["content"].value<Content>().regions.value("main").style; }
    // The stored override of preview slide `i`.
    QJsonObject storedOverride(int i) const
    {
        const SongSlide slide = songSlides(*m_songs->loadSong(QUuid::fromString(m_editor->songId())),
                                           QUuid::fromString(m_editor->arrangementId()))[i];
        return m_songs->loadSong(QUuid::fromString(m_editor->songId()))->group(slide.groupId)->slideOverride(slide.indexInGroup);
    }

    // Group `group`'s slides and overrides as a hand-edited file or an older library has them.
    void storeRawGroup(int group, const QJsonArray &slides, const QJsonArray &overrides)
    {
        QSqlQuery q(m_songs->library()->database());
        q.prepare("UPDATE song_group SET slides = ?, slide_overrides = ? WHERE id = ?");
        q.addBindValue(QString::fromUtf8(QJsonDocument(slides).toJson(QJsonDocument::Compact)));
        q.addBindValue(QString::fromUtf8(QJsonDocument(overrides).toJson(QJsonDocument::Compact)));
        q.addBindValue(m_songs->loadSong(QUuid::fromString(m_editor->songId()))->groups[group].id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec());
    }

    QString storedColor(int i) const
    {
        return overrides::propertyValue(storedOverride(i).value("regions").toObject().value("main").toObject(), "color").toString();
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<SongEditor> m_editor;
    SongLibrary *m_songs = nullptr;
    LiveState *m_live = nullptr;
    TemplateLibrary *m_templates = nullptr;
};

QTEST_MAIN(SongEditorTest)
#include "tst_songeditor.moc"
