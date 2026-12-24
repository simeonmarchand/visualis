#pragma once

#include "background/backgroundplayer.h"
#include "background/backgroundsequence.h"
#include "live/livestate.h"

#include <QHash>
#include <QSet>
#include <QtTest>

#include "fakebackgroundsource.h"

#include <memory>

// A BackgroundSequence with a real LiveState and BackgroundPlayer, for the tests of its run (#574) and
// of the operator's steps (#423). Fakes replace the player's sources and the clock, so the tests don't
// wait for a file's full duration.
class BackgroundSequenceFixture : public QObject
{
protected:
    using LiveState = visualis::LiveState;
    using MediaAsset = visualis::MediaAsset;
    using MediaCheck = visualis::MediaCheck;
    using MediaStatus = visualis::MediaStatus;

    static constexpr visualis::Transition kCut{visualis::TransitionKind::Cut, 600};

    void initFixture()
    {
        m_now = 1'000'000;
        m_sources.clear();
        m_live = std::make_unique<LiveState>();
        m_live->setMediaCheck([this](const QUuid &id) {
            ++m_checks;
            if (const auto left = m_vanishAfter.find(id); left != m_vanishAfter.end() && (*left)-- == 0) {
                m_vanishAfter.erase(left);
                m_missing << id;
            }
            if (m_files.contains(id) && !m_missing.contains(id))
                return m_files[id];
            MediaCheck c = m_files.value(id);
            c.status = MediaStatus::Missing;
            c.message = QStringLiteral("\"%1\" is missing from the media folder.").arg(c.path);
            return c;
        });
        m_player = std::make_unique<BackgroundPlayer>(m_live.get(), [this](MediaAsset::Kind kind) {
            auto source = std::make_unique<FakeSource>(kind);
            m_sources << source.get();
            return std::unique_ptr<BackgroundSource>(std::move(source));
        });
        m_sequence = std::make_unique<BackgroundSequence>(
            m_live.get(), m_player.get(), [this](const QUuid &playlist) {
                ++m_lists;
                return m_playlists.value(playlist);
            },
            [this](const QUuid &file) { return m_files.value(file).path; });
        m_sequence->setClock([this] { return m_now; });
    }

    void cleanupFixture()
    {
        m_sequence.reset();
        m_player.reset();
        m_live.reset();
        m_files.clear();
        m_missing.clear();
        m_vanishAfter.clear();
        m_playlists.clear();
    }

    QUuid add(const QString &name, MediaAsset::Kind kind)
    {
        const QUuid id = QUuid::createUuid();
        MediaCheck c;
        c.status = MediaStatus::Ok;
        c.kind = kind;
        c.path = name;
        m_files[id] = c;
        return id;
    }
    QUuid still(const QString &name, qint64 ms)
    {
        const QUuid id = add(name, MediaAsset::Kind::Image);
        m_files[id].stillMs = ms;
        return id;
    }
    QUuid video(const QString &name, MediaAsset::AtEnd atEnd)
    {
        const QUuid id = add(name, MediaAsset::Kind::Video);
        m_files[id].atEnd = atEnd;
        return id;
    }
    QUuid playlist(const QList<QUuid> &files)
    {
        const QUuid id = QUuid::createUuid();
        m_playlists[id] = files;
        return id;
    }
    void editPlaylist(const QUuid &id, const QList<QUuid> &files)
    {
        m_playlists[id] = files;
        m_sequence->refresh();
    }
    // Puts a file on screen, as a click in the media pane does.
    void pick(const QUuid &file, const QUuid &list)
    {
        QVERIFY(m_live->pickBackground(file.toString(), list.isNull() ? QString() : list.toString()));
        if (m_player->showing().mediaAsset() != file)
            ready(m_files[file].path);
        QCOMPARE(m_player->showing().mediaAsset(), file);
    }
    void pass(qint64 ms)
    {
        m_now += ms;
        m_sequence->advanceIfDue();
    }
    QUuid wanted() const { return m_live->background().background.mediaAsset(); }

    FakeSource *source(const QString &path) const
    {
        for (FakeSource *s : m_sources) {
            if (s->running && s->path == path)
                return s;
        }
        return nullptr;
    }
    void ready(const QString &path)
    {
        QVERIFY2(source(path), qPrintable(path));
        source(path)->becomeReady();
    }
    void fail(const QString &path)
    {
        QVERIFY2(source(path), qPrintable(path));
        source(path)->fail("no picture");
    }
    void end(const QString &path)
    {
        QVERIFY2(source(path), qPrintable(path));
        source(path)->end();
        m_sequence->advanceIfDue();
    }
    int totalLoads() const
    {
        int n = 0;
        for (const FakeSource *s : m_sources)
            n += s->loads;
        return n;
    }

    qint64 m_now = 0;
    int m_checks = 0;   // files checked on disk
    int m_lists = 0;    // playlists read
    QHash<QUuid, MediaCheck> m_files;
    QSet<QUuid> m_missing;
    QHash<QUuid, int> m_vanishAfter;   // the file goes missing after this many more checks
    QHash<QUuid, QList<QUuid>> m_playlists;
    QList<FakeSource *> m_sources;
    std::unique_ptr<LiveState> m_live;
    std::unique_ptr<BackgroundPlayer> m_player;
    std::unique_ptr<BackgroundSequence> m_sequence;
};
