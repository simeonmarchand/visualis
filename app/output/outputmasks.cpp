#include "output/outputmasks.h"

#include <QLoggingCategory>
#include <QMetaEnum>
#include <QSettings>

#include <algorithm>
#include <cmath>

Q_LOGGING_CATEGORY(lcMask, "visualis.output.mask")

namespace {

constexpr int kSaveDelayMs = 500;
constexpr double kStep = 0.5;
const QStringList kRoles = {QStringLiteral("audience"), QStringLiteral("stage")};
// By OutputMasks::Side, in `masks` and in the settings.
const std::array<QString, 4> kSideNames = {QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("top"),
                                           QStringLiteral("bottom")};

// A settings group of its own, separate from OutputController's outputs/<role> keys.
QString keyOf(const QString &role, const QString &name) { return "outputs/" + role + "-mask/" + name; }

double toStep(double percent, double smallest, double largest)
{
    return std::clamp(std::round(percent / kStep) * kStep, smallest, largest);
}

// The saved size, or `usual` if none is saved or the saved one isn't a number.
double savedSize(const QString &key, double smallest, double largest, double usual)
{
    const QVariant saved = QSettings().value(key);
    if (!saved.isValid())
        return usual;
    bool isNumber = false;
    const double percent = saved.toDouble(&isNumber);
    if (!isNumber || !std::isfinite(percent)) {
        qCWarning(lcMask).noquote() << "not a mask's size in" << key << ":" << saved.toString();
        return usual;
    }
    return toStep(percent, smallest, largest);
}

} // namespace

OutputMasks::OutputMasks(QObject *parent)
    : QObject(parent)
{
    for (const QString &role : kRoles)
        m_masks[role] = savedMask(role);
    m_saveSoon.setSingleShot(true);
    m_saveSoon.setInterval(kSaveDelayMs);
    connect(&m_saveSoon, &QTimer::timeout, this, &OutputMasks::save);
}

OutputMasks::~OutputMasks()
{
    save();
}

OutputMasks::Mask OutputMasks::savedMask(const QString &role)
{
    Mask mask;
    const QString shapeKey = keyOf(role, QStringLiteral("shape"));
    if (const QVariant saved = QSettings().value(shapeKey); saved.isValid()) {
        bool known = false;
        const int shape = QMetaEnum::fromType<Shape>().keyToValue(saved.toString().toUtf8().constData(), &known);
        if (known)
            mask.shape = Shape(shape);
        else
            qCWarning(lcMask).noquote() << "not a mask's shape in" << shapeKey << ":" << saved.toString();
    }
    for (size_t side = 0; side < kSideNames.size(); ++side)
        mask.sides[side] = savedSize(keyOf(role, kSideNames[side]), 0, kLargestSide, 0);
    mask.corner = savedSize(keyOf(role, QStringLiteral("corner")), kSmallestCorner, kLargestCorner, kUsualCorner);
    return mask;
}

QVariantMap OutputMasks::masks() const
{
    QVariantMap all;
    for (const QString &role : kRoles) {
        const Mask mask = m_masks.value(role);
        QVariantMap one{{QStringLiteral("shape"), mask.shape}, {QStringLiteral("corner"), mask.corner}};
        for (size_t side = 0; side < kSideNames.size(); ++side)
            one.insert(kSideNames[side], mask.sides[side]);
        all.insert(role, one);
    }
    return all;
}

QStringList OutputMasks::maskedRoles() const
{
    QStringList roles;
    for (const QString &role : kRoles) {
        if (m_masks.value(role).shape != Off)
            roles << role;
    }
    return roles;
}

void OutputMasks::setShape(const QString &role, Shape shape)
{
    if (!QMetaEnum::fromType<Shape>().valueToKey(shape)) {
        qCWarning(lcMask) << "not a mask's shape:" << int(shape);
        return;
    }
    change(role, [shape](Mask &mask) { mask.shape = shape; });
}

void OutputMasks::setSide(const QString &role, Side side, double percent)
{
    if (!QMetaEnum::fromType<Side>().valueToKey(side)) {
        qCWarning(lcMask) << "not a mask's side:" << int(side);
        return;
    }
    if (!std::isfinite(percent)) {
        qCWarning(lcMask) << "not a mask's size:" << percent;
        return;
    }
    change(role, [side, percent](Mask &mask) { mask.sides[side] = toStep(percent, 0, kLargestSide); });
}

void OutputMasks::setCorner(const QString &role, double percent)
{
    if (!std::isfinite(percent)) {
        qCWarning(lcMask) << "not a mask's size:" << percent;
        return;
    }
    change(role, [percent](Mask &mask) { mask.corner = toStep(percent, kSmallestCorner, kLargestCorner); });
}

void OutputMasks::resetSizes(const QString &role)
{
    change(role, [](Mask &mask) { mask = Mask{.shape = mask.shape}; });
}

void OutputMasks::change(const QString &role, const std::function<void(Mask &)> &edit)
{
    const auto mask = m_masks.find(role);
    if (mask == m_masks.end()) {
        qCWarning(lcMask).noquote() << "no mask for the output" << role;
        return;
    }
    const Mask before = *mask;
    edit(*mask);
    if (*mask == before)
        return;
    m_unsaved.insert(role);
    m_saveSoon.start();
    emit changed();
}

void OutputMasks::save()
{
    QSettings settings;
    for (const QString &role : std::as_const(m_unsaved)) {
        const Mask mask = m_masks.value(role);
        const QString shape = QString::fromLatin1(QMetaEnum::fromType<Shape>().valueToKey(mask.shape));
        settings.setValue(keyOf(role, QStringLiteral("shape")), shape);
        for (size_t side = 0; side < kSideNames.size(); ++side)
            settings.setValue(keyOf(role, kSideNames[side]), mask.sides[side]);
        settings.setValue(keyOf(role, QStringLiteral("corner")), mask.corner);
        qCInfo(lcMask).noquote() << role << "mask:" << shape << "left" << mask.sides[Left] << "right" << mask.sides[Right]
                                 << "top" << mask.sides[Top] << "bottom" << mask.sides[Bottom] << "corner" << mask.corner;
    }
    m_unsaved.clear();
}
