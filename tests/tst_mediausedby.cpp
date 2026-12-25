#include "library/library.h"
#include "live/macro.h"
#include "live/prop.h"
#include "media/backgroundref.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/template.h"
#include "template/templatestore.h"

#include <QCryptographicHash>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <optional>

using namespace visualis;

// Tests MediaStore::usedBy, which lists what the media delete dialog names before it deletes a file.
// tst_media covers the rest of the store.
class MediaUsedByTest : public QObject
{
    Q_OBJECT

    std::optional<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
    std::optional<MediaStore> m_media;
    QUuid m_file;   // a saved image that nothing uses yet

    QUuid saveImage(const QString &name)
    {
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex());
        MediaAsset a;
        a.contentHash = hash;
        a.file = mediaFileFor(hash, QStringLiteral("png"));
        a.originalName = name;
        a.kind = MediaAsset::Kind::Image;
        return m_media->save(a).ok ? a.id : QUuid();
    }

    static Group group(const QString &label, const QStringList &slides)
    {
        Group g{QUuid::createUuid(), label, "", slides};
        g.fitSlideOverrides();
        return g;
    }

    bool saveSong(const QString &title, const QList<Group> &groups)
    {
        Song s;
        s.title = title;
        s.groups = groups;
        return SongStore(*m_library).save(s).ok;
    }

private slots:
    void init()
    {
        m_dir.emplace();
        m_library = Library::open(m_dir->path()).library;
        QVERIFY(m_library);
        m_media.emplace(*m_library);
        m_file = saveImage("Sunrise.png");
        QVERIFY(!m_file.isNull());
    }
    void cleanup()
    {
        m_media.reset();
        m_library.reset();
        m_dir.reset();
    }

    // Deleting asks first when a service shows the asset.
    void namesTheServicesShowingIt()
    {
        Service s;
        s.title = "Sunday";
        s.date = QDate(2026, 12, 6);
        ServiceItem item;
        item.kind = ServiceItem::Kind::Media;
        item.title = "Sunrise";
        item.ref = m_file;
        s.items << item;
        QVERIFY(ServiceStore(*m_library).save(s).ok);
        const QUuid unused = saveImage("Cross.png");

        QCOMPARE(m_media->usedBy(m_file).value().services, QStringList{"Sunday"});
        QVERIFY(m_media->usedBy(unused).value().isEmpty());
    }

    // #99. A background set as a default or an override also counts as a use. Deleting it would leave
    // that song or service without its background.
    void countsDefaultsAndOverrides()
    {
        const BackgroundRef background = BackgroundRef::media(m_file);
        ServiceStore services(*m_library);
        Service byDefault;
        byDefault.title = "Easter";
        byDefault.date = QDate(2027, 3, 28);
        byDefault.defaultBackground = background;
        Service byOverride;
        byOverride.title = "Advent";
        byOverride.date = QDate(2026, 11, 29);
        ServiceItem item;
        item.kind = ServiceItem::Kind::Text;
        item.title = "Welcome";
        overrides::setBackground(item.overrides, background);
        byOverride.items << item;
        Service unrelated;
        unrelated.title = "Midweek";
        QVERIFY(services.save(byDefault).ok && services.save(byOverride).ok && services.save(unrelated).ok);

        Song own;
        own.title = "Amazing Grace";
        own.defaultBackground = background;
        QVERIFY(SongStore(*m_library).save(own).ok);
        Group verse = group("Verse 1", {"Be Thou my vision"});
        verse.defaultBackground = background;
        QVERIFY(saveSong("Be Thou My Vision", {verse}));
        QVERIFY(saveSong("Holy, Holy, Holy", {}));

        QCOMPARE(m_media->usedBy(m_file), std::optional(MediaStore::UsedBy{{"Easter", "Advent"}, {"Amazing Grace", "Be Thou My Vision"}}));
    }

    // #607. A slide's own background counts as a use, even when the song uses the file nowhere else.
    void countsASlidesOwnBackground()
    {
        Group verse = group("Verse 1", {"Amazing grace", "I once was lost"});
        overrides::setBackground(verse.slideOverrides[1], BackgroundRef::media(m_file));
        QVERIFY(saveSong("Amazing Grace", {verse}));
        Group other = group("Verse 1", {"Holy, holy, holy"});
        overrides::setBackground(other.slideOverrides[0], BackgroundRef::media(saveImage("Snow.png")));
        QVERIFY(saveSong("Holy, Holy, Holy", {other}));

        QCOMPARE(m_media->usedBy(m_file).value().songs, QStringList{"Amazing Grace"});
    }

    void listsASongOnceHoweverOftenItUsesTheFile()
    {
        const BackgroundRef background = BackgroundRef::media(m_file);
        Song s;
        s.title = "Amazing Grace";
        s.defaultBackground = background;
        s.artwork = m_file;
        for (const char *label : {"Verse 1", "Verse 2"}) {
            Group g = group(label, {"Amazing grace", "I once was lost"});
            g.defaultBackground = background;
            for (QJsonObject &o : g.slideOverrides)
                overrides::setBackground(o, background);
            s.groups << g;
        }
        QVERIFY(SongStore(*m_library).save(s).ok);

        QCOMPARE(m_media->usedBy(m_file).value().songs, QStringList{"Amazing Grace"});
    }

    // Slide overrides damaged by hand or by another tool don't hide the other songs, or the same
    // song's other uses.
    void readsPastDamagedSlideOverrides_data()
    {
        QTest::addColumn<QString>("stored");
        QTest::newRow("empty") << "";
        QTest::newRow("not JSON") << "[{\"background\":";
        QTest::newRow("an object") << "{\"background\":\"x\"}";
        QTest::newRow("elements that aren't objects") << "[1, null, \"x\", [\"y\"], {\"background\": {\"z\": 1}}]";
    }

    void readsPastDamagedSlideOverrides()
    {
        QFETCH(QString, stored);
        Group damaged = group("Verse 1", {"Words"});
        Group whole = group("Verse 2", {"Words"});
        overrides::setBackground(whole.slideOverrides[0], BackgroundRef::media(m_file));
        QVERIFY(saveSong("Amazing Grace", {damaged, whole}));
        whole.id = QUuid::createUuid();
        QVERIFY(saveSong("Be Thou My Vision", {whole}));
        QSqlQuery q(m_library->database());
        q.prepare("UPDATE song_group SET slide_overrides = ? WHERE id = ?");
        q.addBindValue(stored);
        q.addBindValue(damaged.id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec());
        QCOMPARE(q.numRowsAffected(), 1);

        QCOMPARE(m_media->usedBy(m_file).value().songs, (QStringList{"Amazing Grace", "Be Thou My Vision"}));
    }

    // #535. A template's background counts as a use, so deleting it asks first.
    void countsATemplatesBackground()
    {
        TemplateStore templates(*m_library);
        Template christmas = builtInLyricsTemplate();
        christmas.id = QUuid();
        christmas.name = "Christmas";
        christmas.background = BackgroundRef::media(m_file);
        Template colored = builtInLyricsTemplate();
        colored.id = QUuid();
        colored.name = "Navy";
        colored.background = BackgroundRef::solid("#000080");
        QVERIFY(templates.save(christmas).ok && templates.save(colored).ok);

        QCOMPARE(m_media->usedBy(m_file), std::optional(MediaStore::UsedBy{{}, {}, {"Christmas"}}));
    }

    void countsAMacrosBackground()
    {
        const QString id = m_file.toString(QUuid::WithoutBraces);
        const MacroList macros{{.id = QUuid::createUuid(), .name = "Sermon", .steps = {{"show_black"}, {"set_background", id}, {"set_background", id}}},
                               {.id = QUuid::createUuid(), .name = "Other", .steps = {{"set_background", "#112233"}, {"show_prop", id}}}};
        QVERIFY(m_library->setSetting(kMacrosSetting, savedListToJson(savedMacros(), macros)).ok());
        QCOMPARE(m_media->usedBy(m_file).value().macros, QStringList{"Sermon"});
        QVERIFY(!m_media->usedBy(m_file).value().isEmpty());
    }

    void countsAPropsPicture()
    {
        const PropList props{{.id = QUuid::createUuid(), .name = "Corner logo", .kind = PropKind::Picture, .media = m_file},
                             // Its picture is set, but it shows words.
                             {.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE", .media = m_file},
                             {.id = QUuid::createUuid(), .name = "Other", .kind = PropKind::Picture, .media = QUuid::createUuid()}};
        QVERIFY(m_library->setSetting(kPropsSetting, savedListToJson(savedProps(), props)).ok());
        QCOMPARE(m_media->usedBy(m_file).value().props, QStringList{"Corner logo"});
        QVERIFY(!m_media->usedBy(m_file).value().isEmpty());
    }

    // #403. A song's artwork counts as a use, so deleting the image asks first.
    void countsASongsArtwork()
    {
        Song s;
        s.title = "How Great Is Our God";
        s.artwork = m_file;
        QVERIFY(SongStore(*m_library).save(s).ok);

        QCOMPARE(m_media->usedBy(m_file).value().songs, QStringList{"How Great Is Our God"});
    }

    // #360. The church logo counts as a use, so deleting its image asks first.
    void countsTheChurchLogo()
    {
        const QUuid other = saveImage("Other.png");
        QVERIFY(m_library->setSetting(kChurchLogoSetting, m_file.toString(QUuid::WithoutBraces)).ok());

        QVERIFY(m_media->usedBy(m_file).value().churchLogo);
        QVERIFY(!m_media->usedBy(m_file).value().isEmpty());
        QVERIFY(!m_media->usedBy(other).value().churchLogo);
    }

    // PR #127 review. An override written by hand or by another tool may brace or capitalize the id.
    // liveItem still shows it, so usedBy must count it.
    void countsAnOverrideIdWrittenWithBraces()
    {
        QJsonObject byHand;
        byHand["background"] = m_file.toString(QUuid::WithBraces).toUpper();
        QCOMPARE(overrideBackground(byHand).mediaAsset(), m_file);   // what goes live
        Service s;
        s.title = "Advent";
        ServiceItem item;
        item.kind = ServiceItem::Kind::Text;
        item.title = "Welcome";
        item.overrides = byHand;
        s.items << item;
        QVERIFY(ServiceStore(*m_library).save(s).ok);
        Group verse = group("Verse 1", {"Amazing grace"});
        verse.slideOverrides = {byHand};
        QVERIFY(saveSong("Amazing Grace", {verse}));

        QCOMPARE(m_media->usedBy(m_file), std::optional(MediaStore::UsedBy{{"Advent"}, {"Amazing Grace"}}));
    }

    // A failed read doesn't mean that nothing uses the file.
    void aFailedReadIsntAnUnusedFile_data()
    {
        QTest::addColumn<QString>("table");
        for (const char *table : {"service", "service_item", "song", "song_group", "template", "setting"})
            QTest::newRow(table) << table;
    }

    void aFailedReadIsntAnUnusedFile()
    {
        QFETCH(QString, table);
        QCOMPARE(m_media->usedBy(m_file), std::optional(MediaStore::UsedBy{}));
        QVERIFY(QSqlQuery(m_library->database()).exec("DROP TABLE " + table));
        QCOMPARE(m_media->usedBy(m_file), std::nullopt);
    }

    void aDamagedPropOrMacroListIsntAnUnusedFile_data()
    {
        QTest::addColumn<QString>("setting");
        QTest::newRow("props") << kPropsSetting;
        QTest::newRow("macros") << kMacrosSetting;
    }

    void aDamagedPropOrMacroListIsntAnUnusedFile()
    {
        QFETCH(QString, setting);
        QVERIFY(m_library->setSetting(setting, "[{").ok());
        QCOMPARE(m_media->usedBy(m_file), std::nullopt);
    }
};

QTEST_GUILESS_MAIN(MediaUsedByTest)
#include "tst_mediausedby.moc"
