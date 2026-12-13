#include "deck/convertercheck.h"

using namespace visualis;

ConverterCheck::ConverterCheck(ConverterProbe probe, QObject *parent)
    : QObject(parent)
    , m_probe(std::move(probe))
{
    m_pool.setMaxThreadCount(1);
}

ConverterCheck::~ConverterCheck()
{
    m_cancel = true;   // so the pool's wait below doesn't sit out a slow soffice
}

namespace {
std::optional<ConverterProbe> &qmlProbe()
{
    static std::optional<ConverterProbe> probe;
    return probe;
}
} // namespace

ConverterCheck *ConverterCheck::create(QQmlEngine *, QJSEngine *)
{
    return new ConverterCheck(qmlProbe().value_or(ConverterProbe::system()));
}

void ConverterCheck::setQmlProbe(std::optional<ConverterProbe> probe)
{
    qmlProbe() = std::move(probe);
}

void ConverterCheck::search()
{
    if (m_status == Searching)
        return;
    m_status = Searching;
    emit changed();
    m_pool.start([this] {
        // Import drives only LibreOffice until #485; then this goes back to preferred().
        const Converter found = findConverters(m_probe, m_cancel).libreOffice;
        // Qt queues this call to this object's thread. The pool is destroyed first, so this object still exists.
        QMetaObject::invokeMethod(this, [this, found] {
            m_found = found;
            m_status = found.found() ? Found : Missing;
            emit changed();
        }, Qt::QueuedConnection);
    });
}
