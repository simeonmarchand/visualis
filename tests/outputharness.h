#pragma once

#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "media/mediastore.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/outputmasks.h"
#include "output/stagelayout.h"
#include "output/testpattern.h"

#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <vector>

namespace visualis {

// A song taken live from the library, through the built-in template.
inline LiveItem libraryItem(const Song &song, const QUuid &arrangement = {})
{
    return liveSong(song, arrangement, templateSet({}), {});
}

// Joy to the World (public domain), with a blank intro, a two-slide verse, and a chorus.
inline Song sample()
{
    Song s;
    s.title = "Joy to the World";
    s.groups = {
        Group{QUuid::createUuid(), "Intro", "#b3a624", {""}},
        Group{QUuid::createUuid(), "Verse 1", "#0078cc", {"Joy to the world\nThe Lord is come", "Let earth receive her King"}},
        Group{QUuid::createUuid(), "Chorus", "#cc004f", {"And heaven and nature sing"}},
    };
    const auto &g = s.groups;
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {g[0].id, g[1].id, g[2].id}, {}}};
    return s;
}

inline Song oneSlide(const QString &text)
{
    Song s;
    s.title = "Test";
    s.groups = {Group{QUuid::createUuid(), "Verse", "#0078cc", {text}}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id}, {}}};
    return s;
}

// `song` through its own template, which `edit` makes from the built-in one.
template <typename Edit>
LiveItem throughTemplate(Song song, Edit edit)
{
    Template t = builtInLyricsTemplate();
    t.id = QUuid::createUuid();
    t.name = "Test";
    edit(t);
    song.defaultTemplate = t.id;
    return liveSong(song, {}, templateSet({t}), {});
}

// Real output windows, rendered offscreen at 1920x1080, for the tests that check what the windows show. Set
// VISUALIS_SNAPSHOT_DIR to save a PNG of each check, so you can look at it.
class OutputHarness
{
protected:
    // Starts the QML engine and its LiveState. Returns whether both exist.
    bool startEngine()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        return m_live;
    }

    void closeOutputs()
    {
        m_windows.clear();
        m_engine.reset();
        m_live = nullptr;
        m_boxStage = {};
        m_boxWindow = nullptr;
        m_media.clear();
        m_scaling.clear();
    }

    LivestreamLook *livestreamLook() const
    {
        return m_engine->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook");
    }

    StageLayout *stageLayout() const
    {
        return m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
    }

    void openLibrary()
    {
        auto *songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        if (!songs->openLibrary(m_files.path() + "/library"))
            qFatal("library didn't open");
    }

    // Checks media against the files that addMedia and addStill make, not against a library.
    void checkTestMedia()
    {
        m_live->setMediaCheck([this](const QUuid &id) {
            MediaCheck c;
            c.status = m_media.contains(id) ? MediaStatus::Ok : MediaStatus::UnknownId;
            c.kind = m_media.value(id).first;
            c.path = m_media.value(id).second;
            c.scaling = m_scaling.value(id, MediaAsset::Scaling::Default);
            if (c.kind == MediaAsset::Kind::Image && !c.path.isEmpty()) {   // as an import stores it: turned
                const QImageReader reader(c.path);
                c.size = reader.transformation() & QImageIOHandler::TransformationRotate90 ? reader.size().transposed()
                                                                                           : reader.size();
            }
            return c;
        });
    }

    QUuid addMedia(MediaAsset::Kind kind, const QString &path)
    {
        const QUuid id = QUuid::createUuid();
        m_media[id] = {kind, path};
        return id;
    }

    // A still of one color, as a file the media check points at.
    QUuid addStill(const QColor &color, const QSize &size = {320, 180})
    {
        QImage image(size, QImage::Format_RGB32);
        image.fill(color);
        const QString path = m_files.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".png");
        if (!image.save(path))
            qFatal("can't write a test still");
        return addMedia(MediaAsset::Kind::Image, path);
    }

    OutputController *outputs() const
    {
        return m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    }

    OutputMasks *masks() const
    {
        return m_engine->singletonInstance<OutputMasks *>("Visualis.Ui", "OutputMasks");
    }

    TestPattern *testPattern() const
    {
        return m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
    }

    // A song with no text shadow, so its lyrics draw as plain Text. MultiEffect draws nothing offscreen.
    static LiveItem plainLyrics()
    {
        return throughTemplate(sample(), [](Template &t) { t.regions[0].style.shadow.enabled = false; });
    }

    // Each channel within 40 of the color's.
    static bool matches(const QColor &c, const QColor &color)
    {
        return qAbs(c.red() - color.red()) < 40 && qAbs(c.green() - color.green()) < 40
               && qAbs(c.blue() - color.blue()) < 40;
    }

    // Every pixel, so a thin glyph stroke over the color fails it.
    static bool isAll(const QImage &image, const QColor &color)
    {
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (!matches(image.pixelColor(x, y), color))
                    return false;
            }
        }
        return !image.isNull();
    }

    static bool isMostly(const QImage &image, const QColor &color)
    {
        int matching = 0, total = 0;
        for (int y = 0; y < image.height(); y += 16) {
            for (int x = 0; x < image.width(); x += 16, ++total) {
                matching += matches(image.pixelColor(x, y), color);
            }
        }
        return total > 0 && matching > total * 9 / 10;
    }

    // Searches the item tree, because a Repeater's delegates aren't QObject children of the window.
    static QQuickItem *findItem(QQuickWindow *w, const char *name) { return findItem(w->contentItem(), QLatin1String(name)); }
    static QQuickItem *findItem(QQuickItem *item, QLatin1String name)
    {
        if (item->objectName() == name)
            return item;
        for (QQuickItem *child : item->childItems()) {
            if (QQuickItem *found = findItem(child, name))
                return found;
        }
        return nullptr;
    }

    QQuickWindow *output(const QString &role)
    {
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "OutputWindow");
        std::unique_ptr<QObject> obj(component.createWithInitialProperties({{"role", role}}));
        auto *w = qobject_cast<QQuickWindow *>(obj.get());
        if (!w)
            qFatal("%s", qPrintable(component.errorString()));
        w->setGeometry(0, 0, 1920, 1080);
        w->show();
        if (!QTest::qWaitForWindowExposed(w))
            qFatal("output window not exposed");
        m_windows.push_back(std::move(obj));
        return w;
    }

    // The lyric Text that is fading in or shown. The other one is fading out or hidden.
    static QObject *lyricsLayer(QQuickWindow *w)
    {
        auto *layer = w->findChild<QObject *>("audienceLyrics");
        return layer ? layer : w->findChild<QObject *>("livestreamLyrics");
    }

    static QQuickItem *visibleLyrics(QQuickWindow *w)
    {
        auto *layer = lyricsLayer(w);
        if (!layer)
            return nullptr;
        return w->findChild<QQuickItem *>(layer->property("showingA").toBool() ? "lyricsA" : "lyricsB");
    }

    static QString shownLyrics(QQuickWindow *w)
    {
        QQuickItem *t = visibleLyrics(w);
        return t ? t->property("text").toString() : QString();
    }

    static QString text(QQuickWindow *w, const char *name)
    {
        auto *o = findItem(w, name);
        return o ? o->property("text").toString() : QStringLiteral("<missing %1>").arg(name);
    }

    // Returns a style with white text and no shadow, because the offscreen tests' renderer can't draw shadows.
    static RegionStyle plainBox()
    {
        RegionStyle s = builtInLyricsTemplate().regions[0].style;
        s.shadow.enabled = false;
        s.outline.width = 0;
        s.color = QStringLiteral("#ffffff");
        return s;
    }

    // Shows `words` in one box of `style`, on the audience output or on the stage. Returns its window.
    QQuickWindow *showBox(const QString &window, const RegionStyle &style, const QString &words)
    {
        if (!m_boxWindow) {
            openLibrary();
            m_boxWindow = output(window);
        }
        if (window == "stage") {
            m_boxStage.name = "One box";
            m_boxStage.kind = TemplateKind::Stage;
            m_boxStage.regions = {TextRegion{"current", "Current", style, {}}};
            auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
            if (!templates->save(m_boxStage).ok)
                return nullptr;
            stageLayout()->choose(m_boxStage.id.toString(QUuid::WithoutBraces));
        }
        m_live->show(throughTemplate(oneSlide(words), [&](Template &t) { t.regions[0].style = style; }), 0);
        return m_boxWindow;
    }

    static void snapshot(QQuickWindow *w, const QString &name)
    {
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        if (dir.isEmpty())
            return;
        QTest::qWait(LyricsFadeWaitMs);
        w->grabWindow().save(dir + "/" + name + ".png");
    }

    static constexpr int LyricsFadeWaitMs = 700;
    // Long enough that a stalled CI runner can't overshoot a fade that the test checks midway (#108).
    static constexpr int kLongFadeMs = 2000;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    Template m_boxStage;   // showBox's stage template and window
    QQuickWindow *m_boxWindow = nullptr;
    LiveState *m_live = nullptr;
    std::vector<std::unique_ptr<QObject>> m_windows;
    QTemporaryDir m_files;
    QHash<QUuid, std::pair<MediaAsset::Kind, QString>> m_media;
    QHash<QUuid, MediaAsset::Scaling> m_scaling;   // the files with their own scaling (#420)
};

} // namespace visualis
