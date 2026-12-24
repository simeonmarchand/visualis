#include "live/cuttext.h"

#include "output/outputcontroller.h"
#include "scripture/layouttextmeasure.h"

#include <QElapsedTimer>
#include <QQmlEngine>

#include <algorithm>
#include <cmath>

using namespace visualis;

namespace {

constexpr int kSliceMs = 4;

// In the order the message names them. Both columns of a side-by-side reading read the same.
const std::pair<QString, QString> kRegionNames[] = {
    {QStringLiteral("main"), QStringLiteral("the text")},
    {QStringLiteral("main_2"), QStringLiteral("the text")},
    {QStringLiteral("reference"), QStringLiteral("the reference")},
    {QStringLiteral("attribution"), QStringLiteral("the attribution")},
    {QStringLiteral("attribution_2"), QStringLiteral("the attribution")},
    {QStringLiteral("credit"), QStringLiteral("the credit line")},
};

QStringList namesOf(QStringList regions)
{
    QStringList names;
    for (const auto &[id, name] : kRegionNames) {
        if (regions.removeAll(id) > 0 && !names.contains(name))
            names << name;
    }
    if (!regions.isEmpty())
        names << QStringLiteral("a text box");
    return names;
}

} // namespace

CutText::CutText(Measure isCut, QObject *parent)
    : QObject(parent), m_isCut(std::move(isCut))
{
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &CutText::measureSlice);
}

CutText *CutText::create(QQmlEngine *qml, QJSEngine *)
{
    auto *cutText = new CutText(textIsCut);
    auto *outputs = qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    const auto follow = [cutText, outputs] { cutText->setAudienceAspect(outputs->audienceAspect()); };
    connect(outputs, &OutputController::placementChanged, cutText, follow);
    follow();
    return cutText;
}

void CutText::setAudienceAspect(qreal aspect)
{
    if (!std::isfinite(aspect) || aspect <= 0)
        return;
    const QSize size(qMax(1, qRound(1080 * aspect)), 1080);
    if (size == m_size)
        return;
    m_size = size;
    m_known.clear();
    m_count = 0;
    m_queue.clear();
    m_timer.stop();
    announce();
}

std::optional<bool> CutText::known(const ContentRegion &region)
{
    if (region.text.trimmed().isEmpty())
        return false;
    if (const auto it = m_known.constFind(region.text); it != m_known.cend()) {
        for (const Known &k : *it) {
            if (k.styled == region.styled && k.style == region.style)
                return k.cut;
        }
    }
    // Only between runs, so whoever waits for an answer gets it.
    if (m_count >= kKept && m_queue.isEmpty()) {
        m_known.clear();
        m_count = 0;
    }
    m_known[region.text].append({region.styled, region.style, std::nullopt});
    ++m_count;
    m_queue.enqueue(region);
    m_timer.start();
    return std::nullopt;
}

CutText::Answer CutText::answerFor(const Content &content)
{
    Answer answer = Answer::Fits;
    for (const ContentRegion &region : content.regions) {
        const std::optional<bool> cut = known(region);   // asked for every region, so all are queued
        if (cut.value_or(false))
            answer = Answer::Cut;
        else if (!cut && answer == Answer::Fits)
            answer = Answer::Unknown;
    }
    return answer;
}

QStringList CutText::cutRegions(const Content &content)
{
    QStringList ids;
    for (auto it = content.regions.cbegin(); it != content.regions.cend(); ++it) {
        if (known(*it).value_or(false))
            ids << it.key();
    }
    ids.sort();
    return ids;
}

QString CutText::messageFor(const Content &content)
{
    const QStringList names = namesOf(cutRegions(content));
    if (names.isEmpty())
        return {};
    if (names.size() == 1)
        return QStringLiteral("The end of %1 is cut off on the screen.").arg(names.first());
    return QStringLiteral("The ends of %1 and %2 are cut off on the screen.")
        .arg(names.first(names.size() - 1).join(QStringLiteral(", ")), names.last());
}

void CutText::measureSlice()
{
    QElapsedTimer spent;
    spent.start();
    bool foundCut = false;
    while (!m_queue.isEmpty() && spent.elapsed() < kSliceMs) {
        const ContentRegion region = m_queue.dequeue();
        const bool cut = m_isCut(region, m_size);
        foundCut = foundCut || cut;
        for (Known &k : m_known[region.text]) {
            if (k.styled == region.styled && k.style == region.style)
                k.cut = cut;
        }
    }
    const bool done = m_queue.isEmpty();
    if (done)
        m_timer.stop();
    if (foundCut)
        announce();
    if (done)
        emit finished();
}

void CutText::announce()
{
    ++m_revision;
    emit changed();
}
