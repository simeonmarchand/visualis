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
    const int index = m_live->slideIndex();
    if (index >= 0) {
        const LiveItem &item = m_live->item();
        const LiveSlide &slide = item.slides.at(index);
        // A media item's slide has neither, so its template draws nothing.
        if (slide.content || slide.lowerThird) {
            ids << item.templateOf(slide).id.toString(QUuid::WithoutBraces);
            if (item.referenceTmpl)
                ids << item.referenceTmpl->id.toString(QUuid::WithoutBraces);
            ids.removeDuplicates();
        }
    }
    if (ids == m_ids)
        return;
    m_ids = ids;
    emit changed();
}
