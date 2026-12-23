#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace visualis;

namespace {

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

MediaAsset asset(const QString &name, MediaAsset::Kind kind = MediaAsset::Kind::Image)
{
    const QString hash = sha256(name.toUtf8());
    return MediaAsset{{}, hash, mediaFileFor(hash, QFileInfo(name).suffix().toLower()), name, kind, 0, 0, 0, 0, {}, {}};
}

} // namespace

// What the operator sets on a media file for when it's shown. A video has an end action (#495), and
// every file has a scaling (#420).
class MediaBehaviorTest : public QObject
{
    Q_OBJECT

private slots:
    // #495: the end action belongs to the asset. A video loops unless the operator sets it to play
    // once.
    void aVideoLoopsUntilSetToHoldAtItsEnd()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset a = asset("Countdown.mp4", MediaAsset::Kind::Video);
        QVERIFY(store.save(a).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Loop);

        QVERIFY(store.setAtEnd(a.id, MediaAsset::AtEnd::Hold).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(store.list().first().atEnd, MediaAsset::AtEnd::Hold);
        // A later save of the asset keeps its end action.
        a = *store.load(a.id);
        a.originalName = "Countdown 5 min.mp4";
        QVERIFY(store.save(a).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Hold);

        QVERIFY(store.setAtEnd(a.id, MediaAsset::AtEnd::Loop).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Loop);

        const MediaStore::Result gone = store.setAtEnd(QUuid::createUuid(), MediaAsset::AtEnd::Hold);
        QVERIFY(!gone.ok);
        QVERIFY2(gone.error.contains("no longer in the library"), qPrintable(gone.error));

        // A still image has no end action.
        MediaAsset still = asset("Cross.png");
        QVERIFY(store.save(still).ok);
        const MediaStore::Result refused = store.setAtEnd(still.id, MediaAsset::AtEnd::Hold);
        QVERIFY(!refused.ok);
        QVERIFY2(refused.error.contains("Only a video"), qPrintable(refused.error));
        QCOMPARE(store.load(still.id)->atEnd, MediaAsset::AtEnd::Loop);
    }

    // The column stores names, so a new end action such as "next" from #574 needs no new column.
    void endActionsAreStoredByName()
    {
        QCOMPARE(atEndName(MediaAsset::AtEnd::Loop), QStringLiteral("loop"));
        QCOMPARE(atEndName(MediaAsset::AtEnd::Hold), QStringLiteral("hold"));
        QCOMPARE(atEndFromName("loop"), std::optional(MediaAsset::AtEnd::Loop));
        QCOMPARE(atEndFromName("hold"), std::optional(MediaAsset::AtEnd::Hold));
        QVERIFY(!atEndFromName("next"));
        QVERIFY(!atEndFromName(""));

        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset a = asset("Countdown.mp4", MediaAsset::Kind::Video);
        QVERIFY(store.save(a).ok);
        QVERIFY(store.setAtEnd(a.id, MediaAsset::AtEnd::Hold).ok);
        QSqlQuery q(library->database());
        QVERIFY(q.exec(QStringLiteral("SELECT end_action FROM media_asset")) && q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("hold"));

        // A value that only a newer build knows loads as "loop" instead of failing.
        QVERIFY(q.exec(QStringLiteral("UPDATE media_asset SET end_action = 'next'")));
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Loop);
    }

    // #420: tests every choice with every kind. Default does what files did before they had a choice.
    // An image follows the Still scaling setting, and a video fills.
    void aFilesScalingDecidesWhetherItFits_data()
    {
        QTest::addColumn<MediaAsset::Scaling>("scaling");
        QTest::addColumn<MediaAsset::Kind>("kind");
        QTest::addColumn<bool>("stillsFit");
        QTest::addColumn<bool>("expected");
        using Kind = MediaAsset::Kind;
        using Scaling = MediaAsset::Scaling;
        QTest::newRow("default image, stills fill") << Scaling::Default << Kind::Image << false << false;
        QTest::newRow("default image, stills fit") << Scaling::Default << Kind::Image << true << true;
        QTest::newRow("default video, stills fill") << Scaling::Default << Kind::Video << false << false;
        QTest::newRow("default video, stills fit") << Scaling::Default << Kind::Video << true << false;
        QTest::newRow("fill image, stills fill") << Scaling::Fill << Kind::Image << false << false;
        QTest::newRow("fill image, stills fit") << Scaling::Fill << Kind::Image << true << false;
        QTest::newRow("fill video, stills fill") << Scaling::Fill << Kind::Video << false << false;
        QTest::newRow("fill video, stills fit") << Scaling::Fill << Kind::Video << true << false;
        QTest::newRow("fit image, stills fill") << Scaling::Fit << Kind::Image << false << true;
        QTest::newRow("fit image, stills fit") << Scaling::Fit << Kind::Image << true << true;
        QTest::newRow("fit video, stills fill") << Scaling::Fit << Kind::Video << false << true;
        QTest::newRow("fit video, stills fit") << Scaling::Fit << Kind::Video << true << true;
    }
    void aFilesScalingDecidesWhetherItFits()
    {
        QFETCH(MediaAsset::Scaling, scaling);
        QFETCH(MediaAsset::Kind, kind);
        QFETCH(bool, stillsFit);
        QTEST(fits(scaling, kind, stillsFit), "expected");
    }

    // #420: images and videos both have a scaling, stored by name in its own column.
    void aFileKeepsItsScaling()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset still = asset("Baptism.jpg");
        MediaAsset video = asset("Countdown.mp4", MediaAsset::Kind::Video);
        video.atEnd = MediaAsset::AtEnd::Hold;
        QVERIFY(store.save(still).ok);
        QVERIFY(store.save(video).ok);
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Default);

        QVERIFY(store.setScaling(still.id, MediaAsset::Scaling::Fit).ok);
        QVERIFY(store.setScaling(video.id, MediaAsset::Scaling::Fill).ok);
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Fit);
        // The other columns and the other file don't change.
        const std::optional<MediaAsset> loaded = store.load(video.id);
        QCOMPARE(loaded->scaling, MediaAsset::Scaling::Fill);
        QCOMPARE(loaded->atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(loaded->originalName, video.originalName);
        QCOMPARE(loaded->contentHash, video.contentHash);

        // A later save of the asset keeps its scaling.
        still = *store.load(still.id);
        still.originalName = "Baptism 2026.jpg";
        QVERIFY(store.save(still).ok);
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Fit);

        const MediaStore::Result gone = store.setScaling(QUuid::createUuid(), MediaAsset::Scaling::Fit);
        QVERIFY(!gone.ok);
        QVERIFY2(gone.error.contains("no longer in the library"), qPrintable(gone.error));

        QSqlQuery q(library->database());
        q.prepare("SELECT scaling FROM media_asset WHERE id = ?");
        q.addBindValue(still.id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec() && q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("fit"));
        // A choice that only a newer build knows loads as the default instead of failing.
        QVERIFY(q.exec(QStringLiteral("UPDATE media_asset SET scaling = 'stretch'")));
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Default);
    }

    void scalingsHaveNames()
    {
        QCOMPARE(scalingName(MediaAsset::Scaling::Default), QStringLiteral("default"));
        QCOMPARE(scalingName(MediaAsset::Scaling::Fill), QStringLiteral("fill"));
        QCOMPARE(scalingName(MediaAsset::Scaling::Fit), QStringLiteral("fit"));
        QCOMPARE(scalingFromName("default"), std::optional(MediaAsset::Scaling::Default));
        QCOMPARE(scalingFromName("fill"), std::optional(MediaAsset::Scaling::Fill));
        QCOMPARE(scalingFromName("fit"), std::optional(MediaAsset::Scaling::Fit));
        QVERIFY(!scalingFromName("stretch"));
        QVERIFY(!scalingFromName(""));
    }

    // #495: videos imported before the end action existed keep looping.
    void videosFromBeforeTheEndActionKeepLooping()
    {
        QTemporaryDir dir;
        const std::vector<Migration> &all = Library::migrations();
        const auto before = std::find_if(all.begin(), all.end(), [](const Migration &m) {
            return m.statements.join(' ').contains("end_action");
        });
        QVERIFY(before != all.end());
        const QUuid id = QUuid::createUuid();
        {
            auto old = Library::open(dir.path(), std::vector<Migration>(all.begin(), before));
            QVERIFY2(old.library, qPrintable(old.message));
            const QString hash = sha256("old video");
            QSqlQuery q(old.library->database());
            q.prepare("INSERT INTO media_asset (id, content_hash, file, kind, created_at) VALUES (?, ?, ?, 'video', '')");
            q.addBindValue(id.toString(QUuid::WithoutBraces));
            q.addBindValue(hash);
            q.addBindValue(mediaFileFor(hash, "mp4"));
            QVERIFY(q.exec());
        }
        auto now = Library::open(dir.path());
        QVERIFY2(now.library, qPrintable(now.message));
        const std::optional<MediaAsset> loaded = MediaStore(*now.library).load(id);
        QVERIFY(loaded);
        QCOMPARE(loaded->kind, MediaAsset::Kind::Video);
        QCOMPARE(loaded->atEnd, MediaAsset::AtEnd::Loop);
    }

    // #420: files imported before scaling existed look the same as before.
    void mediaFromBeforeScalingIsOnTheDefault()
    {
        QTemporaryDir dir;
        const std::vector<Migration> &all = Library::migrations();
        const auto before = std::find_if(all.begin(), all.end(), [](const Migration &m) {
            return m.statements.join(' ').contains("ADD COLUMN scaling");
        });
        QVERIFY(before != all.end());
        MediaAsset still = asset("Cross.png");
        {
            auto old = Library::open(dir.path(), std::vector<Migration>(all.begin(), before));
            QVERIFY2(old.library, qPrintable(old.message));
            QSqlQuery q(old.library->database());
            q.prepare("INSERT INTO media_asset (id, content_hash, file, kind, created_at) VALUES (?, ?, ?, 'image', '')");
            still.id = QUuid::createUuid();
            q.addBindValue(still.id.toString(QUuid::WithoutBraces));
            q.addBindValue(still.contentHash);
            q.addBindValue(still.file);
            QVERIFY(q.exec());
        }
        auto now = Library::open(dir.path());
        QVERIFY2(now.library, qPrintable(now.message));
        const std::optional<MediaAsset> loaded = MediaStore(*now.library).load(still.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->scaling, MediaAsset::Scaling::Default);
    }
};

QTEST_GUILESS_MAIN(MediaBehaviorTest)
#include "tst_mediabehavior.moc"
