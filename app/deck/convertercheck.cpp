#include "deck/convertercheck.h"

using namespace visualis;

ConverterCheck::ConverterCheck(std::optional<ConverterProbe> probe, QObject *parent)
    : QObject(parent)
    , m_probe(probe ? *probe : ConverterProbe::system(m_cancel))
{
    m_pool.setMaxThreadCount(1);
}

ConverterCheck::~ConverterCheck()
{
    *m_cancel = true;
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
    return new ConverterCheck(qmlProbe());
}

void ConverterCheck::setQmlProbe(std::optional<ConverterProbe> probe)
{
    qmlProbe() = std::move(probe);
}

QString ConverterCheck::name() const
{
    switch (m_found.kind) {
    case Converter::Kind::LibreOffice:
        return QStringLiteral("LibreOffice");
    case Converter::Kind::PowerPoint:
        return QStringLiteral("PowerPoint");
    case Converter::Kind::None:
        break;
    }
    return {};
}

void ConverterCheck::search()
{
    if (m_searching)
        return;
    m_searching = true;
    emit changed();
    m_pool.start([this, probe = m_probe] {
        const Converter found = findConverters(probe).preferred();
        // Queued to this object, on its thread. The pool is destroyed first, so this is still alive.
        QMetaObject::invokeMethod(this, [this, found] {
            m_found = found;
            m_searching = false;
            emit changed();
        }, Qt::QueuedConnection);
    });
}
