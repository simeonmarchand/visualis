#include "live/livedocument.h"

#include "song/slidelist.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

// The live slide's place in `slides`, as LiveDocument::row.
int rowOf(const LiveState &live, const QVariantList &slides)
{
    const SongSlide *now = live.currentSlide();
    if (!now)
        return -1;
    // A repeated group's slides share a key, so the slide is found by how many times it has played.
    qsizetype plays = std::count_if(live.slides().cbegin(), live.slides().cbegin() + live.slideIndex() + 1,
                                    [now](const LiveSlide &s) {
                                        return s.slide.groupId == now->groupId && s.slide.indexInGroup == now->indexInGroup;
                                    });
    const QString key = slideKey(now->groupId, now->indexInGroup);
    // PassageEditor names a reading's slide by its group, which has only that slide.
    const QString group = now->groupId.toString(QUuid::WithoutBraces);
    int row = -1;
    for (int i = 0; i < slides.size() && plays > 0; ++i) {
        const QString listed = slides[i].toMap().value(QStringLiteral("key")).toString();
        if (listed == key || listed == group) {
            row = i;
            --plays;
        }
    }
    const bool asLive = row >= 0 && slides[row].toMap().value(QStringLiteral("text")).toString() == now->text;
    return asLive ? row : -1;
}

} // namespace

LiveDocument::LiveDocument(QObject *parent)
    : QObject(parent)
{
}

LiveDocument::LiveDocument(LiveState *live, QObject *parent)
    : QObject(parent)
{
    follow(live);
}

void LiveDocument::componentComplete()
{
    if (QQmlEngine *engine = qmlEngine(this); engine && !m_live)
        follow(engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
}

void LiveDocument::follow(LiveState *live)
{
    m_live = live;
    if (live)
        connect(live, &LiveState::changed, this, &LiveDocument::update);
    update();
}

void LiveDocument::setDocumentId(const QString &id)
{
    if (id == m_documentId)
        return;
    m_documentId = id;
    emit documentIdChanged();
    update();
}

void LiveDocument::setSlides(const QVariantList &slides)
{
    if (slides == m_slides)
        return;
    m_slides = slides;
    emit slidesChanged();
    update();
}

void LiveDocument::update()
{
    const bool isLive = m_live && !m_documentId.isEmpty()
                        && (m_documentId == m_live->songId() || m_documentId == m_live->itemIdString());
    const int row = isLive ? rowOf(*m_live, m_slides) : -1;
    if (isLive == m_isLive && row == m_row)
        return;
    m_isLive = isLive;
    m_row = row;
    emit changed();
}
