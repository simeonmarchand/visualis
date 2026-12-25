#pragma once

#include "live/liveitem.h"
#include "template/template.h"

#include "pixelrows.h"

#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <memory>
#include <optional>

namespace audiencetext {

// The audience output's size, 1080 lines high.
inline const QSize kWide(1920, 1080);

// The frame is short, so a few lines are enough to reach its smallest size.
inline visualis::RegionStyle lyricBox()
{
    visualis::RegionStyle style;
    style.frame = QRectF(0.3, 0.3, 0.4, 0.2);
    style.maxSize = 0.085;
    style.minSize = 0.035;
    return style;
}

inline visualis::ContentRegion region(const QString &text, const visualis::RegionStyle &style = lyricBox(), bool styled = false)
{
    return visualis::ContentRegion{text, style, styled, 0};
}

} // namespace audiencetext

// Draws a region with the real AudienceLyrics, so a test can compare the C++ layout with the output's own text.
// The test links visualis_uiplugin and imports Visualis_UiPlugin.
class AudienceText
{
public:
    // How the audience output's text item draws a region, in pixels.
    struct TextDrawn {
        int pixelSize = 0;   // of the words
        double width = 0;
        double height = 0;
        int lines = 0;
        bool cut = false;
        double spare = 0;   // the height left in the box; negative when the text doesn't fit
        bool operator==(const TextDrawn &) const = default;
        friend char *toString(const TextDrawn &d)
        {
            return qstrdup(qPrintable(QStringLiteral("%1 px, %2 x %3 in %4 lines, cut %5")
                                          .arg(d.pixelSize).arg(d.width).arg(d.height).arg(d.lines).arg(d.cut)));
        }
    };

    // `outputAspect` is the shape of the output that a preview stands for, or 0 for an output of its own shape.
    TextDrawn drawn(const visualis::ContentRegion &r, const QRectF &dragged = {}, QSizeF size = audiencetext::kWide, double outputAspect = 0)
    {
        QQuickItem *item = drawnItem(r, size, dragged, outputAspect);
        if (!item)
            return {};
        item->ensurePolished();   // as before a frame; a changed smallest size waits for it
        TextDrawn d{item->property("fontInfo").value<QJSValue>().property("pixelSize").toInt(),
                    item->property("contentWidth").toDouble(), item->property("contentHeight").toDouble(),
                    item->property("lineCount").toInt(), item->property("truncated").toBool()};
        d.spare = d.cut || d.width > item->width() ? -1 : item->height() - d.height;
        return d;
    }

    // Returns the bounds of each row of light pixels that the output shows, from the top down.
    QList<QRect> rowsOfLetters() { return pixelRows(shot(), GroupRows::Touching, 100); }

    // Returns what the output shows, drawn over black.
    QImage shot()
    {
        if (!m_window) {
            m_window = std::make_unique<QQuickWindow>();
            m_window->setColor(Qt::black);
            m_window->resize(audiencetext::kWide);
            m_window->show();
        }
        m_lyrics->setParentItem(m_window->contentItem());
        return m_window->grabWindow();
    }

    // Reads from the audience output's text item whether it cuts `r`'s text. Returns nullopt when there is
    // no text item.
    std::optional<bool> outputCuts(const visualis::ContentRegion &r, QSize size)
    {
        const QQuickItem *item = drawnItem(r, size);
        return item ? std::optional(item->property("truncated").toBool()) : std::nullopt;
    }

    // Returns the audience output's text item, showing `r`. `dragged` is a frame that Edit previews.
    // `outputAspect` means the same as in drawn().
    QQuickItem *drawnItem(const visualis::ContentRegion &r, QSizeF size, const QRectF &dragged = {}, double outputAspect = 0)
    {
        if (!m_engine)
            m_engine = std::make_unique<QQmlApplicationEngine>();
        if (!m_lyrics || outputAspect != m_outputAspect) {   // a new item, so 0 leaves AudienceLyrics' own default
            m_outputAspect = outputAspect;
            QQmlComponent component(m_engine.get());
            component.setData("import Visualis.Ui\nAudienceLyrics { showsLive: false"
                                  + (outputAspect > 0 ? "; outputAspect: " + QByteArray::number(outputAspect, 'g', 17) : QByteArray())
                                  + " }", {});
            m_lyrics.reset(qobject_cast<QQuickItem *>(component.create()));
            if (!m_lyrics) {
                qWarning() << component.errorString();
                return nullptr;
            }
        }
        m_lyrics->setSize(size);
        m_lyrics->setProperty("frameOverride", dragged);
        visualis::Content content;
        content.regions.insert(QStringLiteral("main"), r);
        m_lyrics->setProperty("content", QVariant::fromValue(content));
        const QString shown = m_lyrics->property("showingA").toBool() ? QStringLiteral("lyricsA") : QStringLiteral("lyricsB");
        QQuickItem *item = m_lyrics->findChild<QQuickItem *>(shown);
        return item && item->property("text").toString() == r.text ? item : nullptr;
    }

    // Returns the AudienceLyrics that drawnItem made.
    QQuickItem *lyrics() const { return m_lyrics.get(); }

private:
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QQuickItem> m_lyrics;
    double m_outputAspect = 0;
};
