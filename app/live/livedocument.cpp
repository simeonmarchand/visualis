#include "live/livedocument.h"

#include "song/slidelist.h"

#include <QQmlEngine>

using namespace visualis;

namespace {

// The live slide's place in `keys`. A repeated group's slides share a key, so it's found by how many
// times that key has played.
int rowOf(const LiveState &live, const QString &slideKey, const QStringList &keys)
{
    const SongSlide &now = live.slides().at(live.slideIndex()).slide;
    int plays = 0;
    for (int i = 0; i <= live.slideIndex(); ++i) {
        const SongSlide &s = live.slides().at(i).slide;
        if (s.groupId == now.groupId && s.indexInGroup == now.indexInGroup)
            ++plays;
    }
    int row = -1;
    for (int i = 0; i < keys.size() && plays > 0; ++i) {
        if (keys[i] == slideKey) {
            row = i;
            --plays;
        }
    }
    return row;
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

void LiveDocument::setSlideKeys(const QStringList &keys)
{
    if (keys == m_slideKeys)
        return;
    m_slideKeys = keys;
    emit slideKeysChanged();
    update();
}

void LiveDocument::update()
{
    const bool isLive = m_live && !m_documentId.isEmpty()
                        && (m_documentId == m_live->songId() || m_documentId == m_live->itemIdString());
    QString key;
    int row = -1;
    if (const SongSlide *slide = isLive ? m_live->currentSlide() : nullptr) {
        // PassageEditor names a reading's slide by its group, which has only that slide.
        const QString group = slide->groupId.toString(QUuid::WithoutBraces);
        key = m_slideKeys.contains(group) ? group : visualis::slideKey(slide->groupId, slide->indexInGroup);
        row = rowOf(*m_live, key, m_slideKeys);
    }
    if (isLive == m_isLive && key == m_slideKey && row == m_row)
        return;
    m_isLive = isLive;
    m_slideKey = key;
    m_row = row;
    emit changed();
}
