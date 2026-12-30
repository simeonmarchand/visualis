#include "live/preflight.h"
#include "media/mediafiles.h"
#include "template/overrides.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

// A two-group song: Verse 1 and Chorus, one slide each.
Song twoGroupSong()
{
    Song song;
    song.id = QUuid::createUuid();
    song.title = "Joy to the World";
    song.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {"Joy to the world"}},
                   Group{QUuid::createUuid(), "Chorus", {}, {"Let earth receive her King"}}};
    return song;
}

ServiceItem songItem(const Song &song)
{
    return ServiceItem{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = song.title, .ref = song.id};
}

ServiceItem mediaItem(const QUuid &asset, const QString &title)
{
    return ServiceItem{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Media, .title = title, .ref = asset};
}

LiveItem live(const ServiceItem &item, const std::optional<Song> &song = std::nullopt)
{
    return liveItem(item, song, templateSet({}), {});
}

} // namespace

// The missing-media preflight (#100): what a service will show, checked before the service.
class PreflightTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_assets.clear();
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_media = m_dir->filePath("media");
        QVERIFY(QDir().mkpath(m_media));
    }

    // The issue's first test: each kind of broken file is reported against the item using it.
    void aDeletedACorruptAndAChangedFileAreEachReportedWithTheItem()
    {
        const MediaAsset deleted = add("Deleted.mp4", "deleted bytes");
        const MediaAsset corrupt = add("Corrupt.jpg", "corrupt bytes");
        const MediaAsset changed = add("Changed.png", "changed bytes");
        const MediaAsset fine = add("Fine.jpg", "fine bytes");
        QVERIFY(QFile::remove(pathOf(deleted)));
        QVERIFY(writeFile(pathOf(changed), "other bytes"));
        const MediaDecode decode = [file = corrupt.file](const QString &path, MediaAsset::Kind) {
            return path.endsWith(file) ? QStringLiteral("the image is damaged") : QString();
        };

        const QList<LiveItem> items{live(mediaItem(deleted.id, "Deleted")), live(mediaItem(corrupt.id, "Corrupt")),
                                    live(mediaItem(changed.id, "Changed")), live(mediaItem(fine.id, "Fine"))};
        const MediaChecks checks = verifyAll(preflightAssets(items, {}), decode);

        const ItemPreflight d = itemPreflight(items[0], checks);
        QCOMPARE(d.problems.size(), 1);
        QVERIFY2(d.problems[0].contains("Deleted.mp4") && d.problems[0].contains("missing"), qPrintable(d.problems[0]));
        QVERIFY(d.canRelink);
        QCOMPARE(d.brokenAsset, deleted.id);
        QCOMPARE(d.brokenTarget, ItemPreflight::OwnMedia::Media);
        const ItemPreflight c = itemPreflight(items[1], checks);
        QCOMPARE(c.problems.size(), 1);
        QVERIFY2(c.problems[0].contains("Corrupt.jpg") && c.problems[0].contains("the image is damaged"),
                 qPrintable(c.problems[0]));
        const ItemPreflight h = itemPreflight(items[2], checks);
        QCOMPARE(h.problems.size(), 1);
        QVERIFY2(h.problems[0].contains("Changed.png") && h.problems[0].contains("changed"), qPrintable(h.problems[0]));
        QVERIFY(itemPreflight(items[3], checks).problems.isEmpty());
    }

    // A song's or group's background is the song's to fix, so the line says where it's set and
    // the service list doesn't offer to relink it; the item's own background it does.
    void aBackgroundSaysWhereItsSet()
    {
        const MediaAsset forSong = add("Song.jpg", "song bytes");
        const MediaAsset forChorus = add("Chorus.jpg", "chorus bytes");
        const MediaAsset forItem = add("Item.jpg", "item bytes");
        for (const MediaAsset &a : {forSong, forChorus, forItem})
            QVERIFY(QFile::remove(pathOf(a)));
        Song song = twoGroupSong();
        song.defaultBackground = BackgroundRef::media(forSong.id);
        song.groups[1].defaultBackground = BackgroundRef::media(forChorus.id);

        const LiveItem fromSong = live(songItem(song), song);
        QCOMPARE(mediaUses(fromSong), (QList<MediaUse>{{forSong.id, MediaUse::Owner::Song, {}},
                                                       {forChorus.id, MediaUse::Owner::Group, "Chorus"}}));
        const MediaChecks checks = verifyAll({forSong.id, forChorus.id, forItem.id});
        const ItemPreflight p = itemPreflight(fromSong, checks);
        QCOMPARE(p.problems.size(), 2);
        QVERIFY2(p.problems[0].contains("Song.jpg") && p.problems[0].contains("song editor"), qPrintable(p.problems[0]));
        QVERIFY2(p.problems[1].contains("Chorus.jpg") && p.problems[1].contains("\"Chorus\""), qPrintable(p.problems[1]));
        QVERIFY(!p.canRelink);
        QVERIFY(p.brokenAsset.isNull());
        QCOMPARE(p.brokenTarget, ItemPreflight::OwnMedia::None);

        ServiceItem withOwn = songItem(song);
        overrides::setBackground(withOwn.overrides, BackgroundRef::media(forItem.id));
        const LiveItem fromItem = live(withOwn, song);
        QCOMPARE(mediaUses(fromItem), (QList<MediaUse>{{forItem.id, MediaUse::Owner::Item, {}}}));
        const ItemPreflight own = itemPreflight(fromItem, checks);
        QVERIFY(own.canRelink);
        QCOMPARE(own.brokenAsset, forItem.id);
        QCOMPARE(own.brokenTarget, ItemPreflight::OwnMedia::Background);
    }

    // Preflight checks a template's background (#535) like any other. The user fixes it in Theme
    // mode, so the line names the template and the service list doesn't offer to relink it.
    void aTemplatesBackgroundIsCheckedAndSaysWhereItsSet()
    {
        const MediaAsset forTemplate = add("Theme.jpg", "theme bytes");
        const MediaAsset forChorus = add("Chorus.jpg", "chorus bytes");
        for (const MediaAsset &a : {forTemplate, forChorus})
            QVERIFY(QFile::remove(pathOf(a)));
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.name = "Christmas";
        t.background = BackgroundRef::media(forTemplate.id);
        Song song = twoGroupSong();
        song.defaultTemplate = t.id;
        song.groups[1].defaultBackground = BackgroundRef::media(forChorus.id);

        const LiveItem item = liveItem(songItem(song), song, templateSet({t}), {});
        QCOMPARE(mediaUses(item), (QList<MediaUse>{{forTemplate.id, MediaUse::Owner::Template, "Christmas"},
                                                   {forChorus.id, MediaUse::Owner::Group, "Chorus"}}));
        QCOMPARE(preflightAssets({item}, {}), (QList<QUuid>{forTemplate.id, forChorus.id}));
        const ItemPreflight p = itemPreflight(item, verifyAll({forTemplate.id, forChorus.id}));
        QCOMPARE(p.problems.size(), 2);
        QVERIFY2(p.problems[0].contains("Theme.jpg") && p.problems[0].contains("\"Christmas\"")
                     && p.problems[0].contains("Theme mode"), qPrintable(p.problems[0]));
        QVERIFY(!p.canRelink);
        QCOMPARE(p.brokenTarget, ItemPreflight::OwnMedia::None);
    }

    // A slide with its own template (#531) shows that template's background, and the line names it.
    void aSlidesOwnTemplatesBackgroundNamesItsTemplate()
    {
        const MediaAsset forSlide = add("Easter.jpg", "easter bytes");
        QVERIFY(QFile::remove(pathOf(forSlide)));
        Template plain = builtInLyricsTemplate();
        plain.id = QUuid::createUuid();
        plain.name = "Plain";
        Template easter = plain;
        easter.id = QUuid::createUuid();
        easter.name = "Easter";
        easter.background = BackgroundRef::media(forSlide.id);
        Song song = twoGroupSong();
        song.defaultTemplate = plain.id;
        song.groups[1].fitSlideOverrides();
        overrides::setTemplate(song.groups[1].slideOverrides[0], easter.id);

        const LiveItem item = liveItem(songItem(song), song, templateSet({plain, easter}), {});
        QCOMPARE(mediaUses(item), (QList<MediaUse>{{forSlide.id, MediaUse::Owner::Template, "Easter"}}));
        const ItemPreflight p = itemPreflight(item, verifyAll({forSlide.id}));
        QCOMPARE(p.problems.size(), 1);
        QVERIFY2(p.problems[0].contains("\"Easter\"") && p.problems[0].contains("Theme mode"), qPrintable(p.problems[0]));
    }

    // A slide's own background is the song's to fix, even when its template has one too.
    void aSlidesOwnBackgroundSaysItsTheSlides()
    {
        const MediaAsset forSlide = add("Slide.jpg", "slide bytes");
        QVERIFY(QFile::remove(pathOf(forSlide)));
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.name = "Christmas";
        t.background = BackgroundRef::solid("#112233");
        Song song = twoGroupSong();
        song.defaultTemplate = t.id;
        song.groups[1].fitSlideOverrides();
        overrides::setBackground(song.groups[1].slideOverrides[0], BackgroundRef::media(forSlide.id));

        const LiveItem item = liveItem(songItem(song), song, templateSet({t}), {});
        QCOMPARE(mediaUses(item), (QList<MediaUse>{{forSlide.id, MediaUse::Owner::Slide, "Chorus"}}));
        const ItemPreflight p = itemPreflight(item, verifyAll({forSlide.id}));
        QCOMPARE(p.problems.size(), 1);
        QVERIFY2(p.problems[0].contains("Slide.jpg") && p.problems[0].contains("\"Chorus\"")
                     && p.problems[0].contains("song editor") && !p.problems[0].contains("Theme mode"),
                 qPrintable(p.problems[0]));
        QVERIFY(!p.canRelink);
    }

    // A color (#399) has no file, so preflight never checks it or reports it: not as the service
    // default, an item's override, or a group's default. The checks here call everything broken,
    // even the null id a color has no asset for.
    void aColorBackgroundIsNeverAMediaProblem()
    {
        Song song = twoGroupSong();
        song.groups[1].defaultBackground = BackgroundRef::solid("#CC0000");
        ServiceItem item = songItem(song);
        overrides::setBackground(item.overrides, BackgroundRef::solid("#336699"));
        const QList<LiveItem> items{live(item, song), live(songItem(song), song)};
        const BackgroundRef serviceDefault = BackgroundRef::solid("#000000");
        QVERIFY(mediaUses(items[0]).isEmpty());
        QVERIFY(mediaUses(items[1]).isEmpty());
        QVERIFY(preflightAssets(items, serviceDefault).isEmpty());

        MediaCheck broken;
        broken.status = MediaStatus::Missing;
        broken.message = "gone";
        const MediaChecks checks{{QUuid(), broken}};
        for (const LiveItem &i : items)
            QCOMPARE(itemPreflight(i, checks), ItemPreflight{});
        QCOMPARE(defaultBackgroundProblem(serviceDefault, checks), QString());
        QCOMPARE(preflightReport(items, serviceDefault, checks).problems, QString());
    }

    void theSummaryCountsTheItemsAndNamesTheDefault()
    {
        const MediaAsset gone = add("Gone.jpg", "gone bytes");
        const MediaAsset other = add("Other.jpg", "other bytes");
        const MediaAsset defaultGone = add("Default.jpg", "default bytes");
        const MediaAsset fine = add("Fine.jpg", "fine bytes");
        for (const MediaAsset &a : {gone, other, defaultGone})
            QVERIFY(QFile::remove(pathOf(a)));
        ServiceItem lostTemplate = mediaItem(fine.id, "Fine");
        overrides::setTemplate(lostTemplate.overrides, QUuid::createUuid());   // not in the library
        const QList<LiveItem> items{live(mediaItem(gone.id, "Gone")), live(mediaItem(other.id, "Other")),
                                    live(mediaItem(gone.id, "Gone again")), live(lostTemplate),
                                    live(mediaItem(fine.id, "Fine"))};

        // Before the checks are in, only the template is known.
        QCOMPARE(preflightReport(items, BackgroundRef::media(defaultGone.id), {}).problems, QStringLiteral("1 item's template is missing."));

        const MediaChecks checks = verifyAll(preflightAssets(items, BackgroundRef::media(defaultGone.id)));
        const QString summary = preflightReport(items, BackgroundRef::media(defaultGone.id), checks).problems;
        QVERIFY2(summary.startsWith("3 items have missing or damaged media. 1 item's template is missing."),
                 qPrintable(summary));
        QVERIFY2(summary.contains("Default.jpg"), qPrintable(summary));
        QVERIFY2(defaultBackgroundProblem(BackgroundRef::media(defaultGone.id), checks).contains("Default.jpg"),
                 qPrintable(defaultBackgroundProblem(BackgroundRef::media(defaultGone.id), checks)));
        QCOMPARE(defaultBackgroundProblem(BackgroundRef::media(fine.id), checks), QString());

        const QString one = preflightReport({items[0], items[4]}, BackgroundRef::media(fine.id), checks).problems;
        QCOMPARE(one, QStringLiteral("1 item has missing or damaged media."));
        QCOMPARE(preflightReport({items[4]}, BackgroundRef::media(fine.id), checks).problems, QString());
    }

    // #631: a file that is only late isn't a problem, and one that couldn't be downloaded isn't missing.
    void aFileInICloudIsNeverCalledMissing()
    {
        const MediaAsset late = add("Late.mp4", "late bytes"), failed = add("Failed.mp4", "failed bytes"),
                         gone = add("Gone.jpg", "gone bytes"), fallback = add("Default.jpg", "default bytes");
        QVERIFY(QFile::remove(pathOf(gone)));
        MediaChecks checks = verifyAll({late.id, failed.id, gone.id, fallback.id});
        const auto setState = [&checks](const MediaAsset &a, MediaStatus status) {
            checks[a.id].status = status;
            checks[a.id].message = inCloudMessage(status, {a.originalName});
        };
        setState(late, MediaStatus::NotDownloaded);
        setState(failed, MediaStatus::DownloadFailed);
        setState(fallback, MediaStatus::NotDownloaded);
        const BackgroundRef serviceDefault = BackgroundRef::media(fallback.id);
        const LiveItem lateItem = live(mediaItem(late.id, "Late")), failedItem = live(mediaItem(failed.id, "Failed")),
                       goneItem = live(mediaItem(gone.id, "Gone"));

        QCOMPARE(itemPreflight(lateItem, checks), ItemPreflight{});
        const ItemPreflight p = itemPreflight(failedItem, checks);
        QCOMPARE(p.problems, QStringList{"\"Failed.mp4\" couldn't be downloaded from iCloud. Check the internet connection."});
        QVERIFY(!p.canRelink);
        // The tiles have their own mark for these files.
        QCOMPARE(mediaTrouble(checks, late.id), QString());
        QCOMPARE(mediaTrouble(checks, failed.id), QString());

        QCOMPARE(preflightReport({lateItem}, serviceDefault, checks).problems, QString());
        QCOMPARE(preflightReport({lateItem}, {}, checks).waiting,
                 QStringLiteral("\"Late.mp4\" is still in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it."));
        QCOMPARE(preflightReport({lateItem, failedItem, goneItem}, serviceDefault, checks).waiting,
                 QStringLiteral("2 files are still in iCloud: \"Default.jpg\" and \"Late.mp4\". Visualis downloads them before the date of a service that uses them, or when you pick them."));
        QCOMPARE(preflightReport({failedItem, goneItem}, {}, checks).waiting, QString());

        // The report counts the missing file and names the failed one.
        QCOMPARE(preflightReport({lateItem, failedItem, goneItem}, serviceDefault, checks).problems,
                 QStringLiteral("1 item has missing or damaged media. "
                                "\"Failed.mp4\" couldn't be downloaded from iCloud. Check the internet connection."));
        setState(late, MediaStatus::DownloadFailed);
        setState(fallback, MediaStatus::NoSpaceToDownload);
        QCOMPARE(preflightReport({lateItem, failedItem}, serviceDefault, checks).problems,
                 QStringLiteral("2 files couldn't be downloaded from iCloud: \"Late.mp4\" and \"Failed.mp4\". "
                                "Check the internet connection. "
                                "\"Default.jpg\" couldn't be downloaded from iCloud. "
                                "There isn't enough free space on this Mac."));
    }

    // The song editor can't fix a download.
    void aSongsBackgroundThatFailedToDownloadIsntAnEdit()
    {
        const MediaAsset failed = add("Failed.mp4", "failed bytes");
        Song song = twoGroupSong();
        song.defaultBackground = BackgroundRef::media(failed.id);
        MediaChecks checks = verifyAll({failed.id});
        checks[failed.id].status = MediaStatus::DownloadFailed;
        checks[failed.id].message = inCloudMessage(MediaStatus::DownloadFailed, {"Failed.mp4"});
        QCOMPARE(itemPreflight(live(songItem(song), song), checks).problems,
                 QStringList{"The song's background: \"Failed.mp4\" couldn't be downloaded from iCloud. "
                             "Check the internet connection."});
    }

    // #528: an item whose song or presentation was deleted shows nothing on Sunday, so the
    // preflight reports it separately from media problems. A placeholder from Planning Center,
    // such as a plan note or a song not linked yet, isn't a lost item.
    void anItemThatLostItsSongOrPresentationIsReported()
    {
        const ServiceItem lost{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Placeholder, .title = "Sermon"};
        ServiceItem fromPco{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Placeholder, .title = "Welcome"};
        fromPco.importSnapshot = QJsonObject{{"title", "Welcome"}, {"itemType", "item"}};
        const Song song = twoGroupSong();

        const ItemPreflight p = itemPreflight(live(lost), {});
        QVERIFY2(p.missing.contains("isn't in the library"), qPrintable(p.missing));
        QVERIFY(p.problems.isEmpty());   // the media count leaves it out
        QVERIFY(!p.canRelink);
        QCOMPARE(itemPreflight(live(fromPco), {}), ItemPreflight{});
        QCOMPARE(itemPreflight(live(songItem(song), song), {}), ItemPreflight{});

        // The song or presentation was deleted while its service was open. The item stays a song
        // or presentation item until the service loads again, and the library returned nothing
        // for it.
        QVERIFY(!itemPreflight(live(songItem(song)), {}).missing.isEmpty());
        const ServiceItem deck{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Presentation, .title = "Sermon",
                               .ref = QUuid::createUuid()};
        QVERIFY(!itemPreflight(live(deck), {}).missing.isEmpty());
        // A reading whose passage isn't expanded yet isn't a lost item.
        const ServiceItem reading{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Scripture, .title = "John 3:16"};
        QCOMPARE(itemPreflight(live(reading), {}), ItemPreflight{});

        QCOMPARE(preflightReport({live(lost), live(fromPco)}, {}, {}).problems,
                 QStringLiteral("1 item shows nothing: its song or presentation isn't in the library."));
        QCOMPARE(preflightReport({live(lost), live(lost)}, {}, {}).problems,
                 QStringLiteral("2 items show nothing: their songs or presentations aren't in the library."));
    }

    // A tile marks a background whose file is missing or damaged (#407), but only after a check has
    // found the problem.
    void aTileSaysWhetherItsMediaIsMissingOrDamaged()
    {
        const MediaAsset deleted = add("Deleted.mp4", "deleted bytes");
        const MediaAsset corrupt = add("Corrupt.jpg", "corrupt bytes");
        const MediaAsset changed = add("Changed.png", "changed bytes");
        const MediaAsset fine = add("Fine.jpg", "fine bytes");
        const MediaAsset unchecked = add("Unchecked.jpg", "unchecked bytes");
        QVERIFY(QFile::remove(pathOf(deleted)));
        QVERIFY(QFile::remove(pathOf(unchecked)));
        QVERIFY(writeFile(pathOf(changed), "other bytes"));
        const MediaDecode decode = [file = corrupt.file](const QString &path, MediaAsset::Kind) {
            return path.endsWith(file) ? QStringLiteral("the image is damaged") : QString();
        };
        MediaChecks checks = verifyAll({deleted.id, corrupt.id, changed.id, fine.id}, decode);

        QCOMPARE(mediaTrouble(checks, deleted.id), QStringLiteral("Missing"));
        QCOMPARE(mediaTrouble(checks, corrupt.id), QStringLiteral("Damaged"));
        QCOMPARE(mediaTrouble(checks, changed.id), QStringLiteral("Damaged"));
        QCOMPARE(mediaTrouble(checks, fine.id), QString());
        QCOMPARE(mediaTrouble(checks, unchecked.id), QString());
        QCOMPARE(mediaTrouble(checks, QUuid()), QString());
        checks.insert(unchecked.id, MediaCheck{.status = MediaStatus::Stopped});
        QCOMPARE(mediaTrouble(checks, unchecked.id), QString());
        checks.insert(unchecked.id, MediaCheck{.status = MediaStatus::UnknownId});
        QCOMPARE(mediaTrouble(checks, unchecked.id), QStringLiteral("Missing"));
    }

private:
    MediaAsset add(const QString &name, const QByteArray &bytes)
    {
        MediaAsset a;
        a.id = QUuid::createUuid();
        a.contentHash = sha256(bytes);
        const QString suffix = QFileInfo(name).suffix();
        a.file = a.contentHash.left(2) + '/' + a.contentHash + '.' + suffix;
        a.originalName = name;
        a.kind = suffix == "mp4" ? MediaAsset::Kind::Video : MediaAsset::Kind::Image;
        if (!writeFile(QDir(m_media).filePath(a.file), bytes))
            qFatal("couldn't write a test file");
        m_assets << a;
        return a;
    }

    QString pathOf(const MediaAsset &a) const { return QDir(m_media).filePath(a.file); }
    MediaSnapshot snapshot() const { return snapshotOf(m_media, m_assets); }

    // Every file decodes unless `decode` says otherwise.
    MediaChecks verifyAll(const QList<QUuid> &assets, MediaDecode decode = {}) const
    {
        if (!decode)
            decode = [](const QString &, MediaAsset::Kind) { return QString(); };
        MediaChecks out;
        for (const QUuid &id : assets)
            out.insert(id, verifyMedia(snapshot(), id, decode));
        return out;
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_media;
    QList<MediaAsset> m_assets;
};

QTEST_GUILESS_MAIN(PreflightTest)
#include "tst_preflight.moc"
