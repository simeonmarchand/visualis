#include "ui/viewsetting.h"

#include <algorithm>

namespace {
constexpr int kSaveDelayMs = 500;
}

TileWidthSetting::TileWidthSetting(const QString &key, int min, int max, int usual)
    : m_key(key)
    , m_min(min)
    , m_max(max)
    , m_value(usual)
{
    bool isNumber = false;
    const int width = QSettings().value(m_key).toInt(&isNumber);
    if (isNumber)
        m_value = std::clamp(width, m_min, m_max);

    m_saveSoon.setSingleShot(true);
    m_saveSoon.setInterval(kSaveDelayMs);
    QObject::connect(&m_saveSoon, &QTimer::timeout, &m_saveSoon, [this] { save(); });
}

TileWidthSetting::~TileWidthSetting()
{
    if (m_saveSoon.isActive())
        save();
}

bool TileWidthSetting::set(int width)
{
    width = std::clamp(width, m_min, m_max);
    if (width == m_value)
        return false;
    m_value = width;
    m_saveSoon.start();
    return true;
}

void TileWidthSetting::save()
{
    QSettings().setValue(m_key, m_value);
}
