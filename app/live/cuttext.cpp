#include "live/cuttext.h"

#include "live/wordlist.h"
#include "output/outputcontroller.h"
#include "output/regionlayout.h"

#include <QElapsedTimer>
#include <QQmlEngine>

#include <utility>

using namespace visualis;

namespace {

constexpr int kSliceMs = 4;

// The regions are in the order that the message names them. The message uses the same name for both columns
// of a side-by-side reading.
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
    : QObject(parent), m_isCut(std::move(isCut)), m_size(measuringSize(16.0 / 9.0))
{
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &CutText::measureSlice);
}

CutText *CutText::create(QQmlEngine *qml, QJSEngine *)
{
    auto *cutText = new CutText(textIsCut);
    auto *outputs = qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    const auto follow = [cutText, outputs] { cutText->setOutputSize(measuringSize(outputs->audienceAspect())); };
    connect(outputs, &OutputController::placementChanged, cutText, follow);
    follow();
    return cutText;
}

void CutText::setOutputSize(QSize size)
{
    if (size.isEmpty() || size == m_size)
        return;
    m_size = size;
    m_known.clear();
    m_batch.clear();
    m_queue.clear();
    m_batchHasCut = false;
    m_timer.stop();
    raiseRevision();
    emit answersChanged();
}

std::optional<bool> CutText::known(const ContentRegion &region, QSize size)
{
    if (region.text.trimmed().isEmpty())
        return false;
    const Key key{size, region.text, region.styled, region.style};
    if (const auto it = m_known.constFind(key); it != m_known.cend())
        return *it;
    // This happens only when nothing is queued, so every caller that waits for an answer gets it.
    if (m_known.size() >= kKept && !busy())
        m_known.clear();
    m_known.insert(key, std::nullopt);
    m_queue.enqueue({region, size});
    if (!m_timer.isActive())   // starting it again would put the next slice off
        m_timer.start();
    return std::nullopt;
}

CutText::Answer CutText::answerFor(const Content &content)
{
    if (!content.showsOnMain())
        return Answer::Fits;
    const QSize size = measuringSize(content.shape, m_size);
    Answer answer = Answer::Fits;
    for (const ContentRegion &region : content.regions) {
        const std::optional<bool> cut = known(region, size);   // asked for every region, so all are queued
        if (cut.value_or(false))
            answer = Answer::Cut;
        else if (!cut && answer == Answer::Fits)
            answer = Answer::Unknown;
    }
    return answer;
}

QStringList CutText::cutRegions(const Content &content)
{
    if (!content.showsOnMain())
        return {};
    const QSize size = measuringSize(content.shape, m_size);
    QStringList ids;
    for (auto it = content.regions.cbegin(); it != content.regions.cend(); ++it) {
        if (known(*it, size).value_or(false))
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
    return (names.size() == 1 ? QStringLiteral("The end of %1 is") : QStringLiteral("The ends of %1 are")).arg(inWords(names))
           + QStringLiteral(" cut off on the screen.");
}

void CutText::measureSlice()
{
    QElapsedTimer spent;
    spent.start();
    if (m_batch.isEmpty())
        m_batch.swap(m_queue);
    while (!m_batch.isEmpty() && spent.elapsed() < kSliceMs) {
        const auto [region, size] = m_batch.dequeue();
        const bool cut = m_isCut(region, size);
        m_batchHasCut = m_batchHasCut || cut;
        m_known.insert({size, region.text, region.styled, region.style}, cut);
    }
    if (!m_batch.isEmpty())
        return;
    if (m_queue.isEmpty())
        m_timer.stop();
    if (std::exchange(m_batchHasCut, false))
        raiseRevision();
    emit answersChanged();
}

void CutText::raiseRevision()
{
    ++m_revision;
    emit revisionChanged();
}
