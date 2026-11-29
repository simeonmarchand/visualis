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
    return liveItem(item, song, templateSet({}));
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
        const ItemPreflight c = itemPreflight(items[1], checks);
        QCOMPARE(c.problems.size(), 1);
        QVERIFY2(c.problems[0].contains("Corrupt.jpg") && c.problems[0].contains("the image is damaged"),
                 qPrintable(c.problems[0]));
        const ItemPreflight h = itemPreflight(items[2], checks);
        QCOMPARE(h.problems.size(), 1);
        QVERIFY2(h.problems[0].contains("Changed.png") && h.problems[0].contains("changed"), qPrintable(h.problems[0]));
        QVERIFY(itemPreflight(items[3], checks).problems.isEmpty());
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

    MediaChecks verifyAll(const QList<QUuid> &assets, const MediaDecode &decode) const
    {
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
