#include "live/livetemplates.h"

#include <QQmlEngine>

using namespace visualis;

LiveTemplates::LiveTemplates(LiveState *live, QObject *parent)
    : QObject(parent)
    , m_live(live)
{
    connect(live, &LiveState::changed, this, &LiveTemplates::update);
    update();
}

LiveTemplates *LiveTemplates::create(QQmlEngine *qml, QJSEngine *)
{
    return new LiveTemplates(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
}

void LiveTemplates::update()
{
    QStringList ids;
    bool editsReachLive = false;
    QString backgroundId;
    const int index = m_live->slideIndex();
    if (index >= 0) {
        const LiveItem &item = m_live->item();
        const LiveSlide &slide = item.slides.at(index);
        // A media item's slide has neither, so its template draws nothing.
        if (slide.content || slide.lowerThird) {
            const QString own = item.templateOf(slide).id.toString(QUuid::WithoutBraces);
            ids << own;
            if (item.referenceTmpl)
                ids << item.referenceTmpl->id.toString(QUuid::WithoutBraces);
            ids.removeDuplicates();
            // LiveState::setService renders the live item again only if the service still has it.
            editsReachLive = m_live->heldBack().isEmpty() && (!item.source || m_live->itemIndex() >= 0);
            const bool usesTemplates = slide.content && (!item.source || item.source->kind != ServiceItem::Kind::Presentation);
            if (usesTemplates && (!slide.background || slide.background->source == SlideBackground::Source::Template))
                backgroundId = own;
        }
    }
    if (ids == m_ids && editsReachLive == m_editsReachLive && backgroundId == m_backgroundId)
        return;
    m_ids = ids;
    m_editsReachLive = editsReachLive;
    m_backgroundId = backgroundId;
    emit changed();
}
