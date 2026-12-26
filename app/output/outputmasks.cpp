#include "output/outputmasks.h"
#include "ui/viewsetting.h"

#include <QLoggingCategory>
#include <QSettings>

#include <algorithm>
#include <cmath>

Q_LOGGING_CATEGORY(lcMask, "visualis.output.mask")

namespace {

constexpr int kSaveDelayMs = 500;
const QString kShapeName = QStringLiteral("shape");   // in `masks` and in the settings
constexpr double kStep = 0.5;

struct SizeRule
{
    QString name;   // in `masks` and in the settings
    QString label;
    double smallest;
    double largest;
    double usual;

    double toStep(double percent) const { return std::clamp(std::round(percent / kStep) * kStep, smallest, largest); }
};

// Indexed by OutputMasks::Size. With two opposite sides at their largest, a tenth of the output is still
// visible.
const std::array<SizeRule, 5> kSizes = {{
    {QStringLiteral("left"), QStringLiteral("Left"), 0, 45, 0},
    {QStringLiteral("right"), QStringLiteral("Right"), 0, 45, 0},
    {QStringLiteral("top"), QStringLiteral("Top"), 0, 45, 0},
    {QStringLiteral("bottom"), QStringLiteral("Bottom"), 0, 45, 0},
    {QStringLiteral("corner"), QStringLiteral("Corners"), 1, 50, 10},
}};

// The masks have their own settings group, separate from OutputController's outputs/<role> keys.
QString keyOf(const QString &role, const QString &name) { return "outputs/" + role + "-mask/" + name; }

// Returns the saved size. If none is saved, or the saved one isn't a number, returns the usual size.
double savedSize(const QString &role, const SizeRule &rule)
{
    const QString key = keyOf(role, rule.name);
    const QVariant saved = QSettings().value(key);
    if (!saved.isValid())
        return rule.usual;
    bool isNumber = false;
    const double percent = saved.toDouble(&isNumber);
    if (!isNumber || !std::isfinite(percent)) {
        qCWarning(lcMask).noquote() << "not a mask's size in" << key << ":" << saved.toString();
        return rule.usual;
    }
    return rule.toStep(percent);
}

} // namespace

OutputMasks::OutputMasks(QObject *parent)
    : QObject(parent)
{
    for (const QString &role : roles())
        m_masks[role] = savedMask(role);
    m_saveSoon.setSingleShot(true);
    m_saveSoon.setInterval(kSaveDelayMs);
    connect(&m_saveSoon, &QTimer::timeout, this, &OutputMasks::save);
}

OutputMasks::~OutputMasks()
{
    save();
}

OutputMasks::Sizes OutputMasks::usualSizes()
{
    Sizes sizes;
    std::transform(kSizes.cbegin(), kSizes.cend(), sizes.begin(), [](const SizeRule &rule) { return rule.usual; });
    return sizes;
}

OutputMasks::Mask OutputMasks::savedMask(const QString &role)
{
    Mask mask;
    const QString shapeKey = keyOf(role, kShapeName);
    if (const std::optional<Shape> shape = savedEnum<Shape>(shapeKey))
        mask.shape = *shape;
    else if (const QVariant damaged = QSettings().value(shapeKey); damaged.isValid())
        qCWarning(lcMask).noquote() << "not a mask's shape in" << shapeKey << ":" << damaged.toString();
    for (size_t size = 0; size < kSizes.size(); ++size)
        mask.sizes[size] = savedSize(role, kSizes[size]);
    return mask;
}

QStringList OutputMasks::roles()
{
    return {QStringLiteral("audience"), QStringLiteral("stage")};
}

QVariantList OutputMasks::sizes()
{
    QVariantList all;
    for (size_t size = 0; size < kSizes.size(); ++size) {
        const SizeRule &rule = kSizes[size];
        all << QVariantMap{{QStringLiteral("size"), int(size)}, {QStringLiteral("name"), rule.name},
                           {QStringLiteral("label"), rule.label}, {QStringLiteral("smallest"), rule.smallest},
                           {QStringLiteral("largest"), rule.largest}};
    }
    return all;
}

QVariantMap OutputMasks::masks() const
{
    QVariantMap all;
    for (const QString &role : roles()) {
        const Mask mask = m_masks.value(role);
        QVariantMap one{{kShapeName, mask.shape}};
        for (size_t size = 0; size < kSizes.size(); ++size)
            one.insert(kSizes[size].name, mask.sizes[size]);
        all.insert(role, one);
    }
    return all;
}

QStringList OutputMasks::maskedRoles() const
{
    QStringList masked = roles();
    masked.removeIf([this](const QString &role) { return m_masks.value(role).shape == Off; });
    return masked;
}

void OutputMasks::setShape(const QString &role, Shape shape)
{
    if (!enumName(shape)) {
        qCWarning(lcMask) << "not a mask's shape:" << int(shape);
        return;
    }
    change(role, [shape](Mask &mask) { mask.shape = shape; });
}

void OutputMasks::setSize(const QString &role, Size size, double percent)
{
    if (!enumName(size) || !std::isfinite(percent)) {
        qCWarning(lcMask) << "not a mask's size:" << int(size) << percent;
        return;
    }
    change(role, [size, percent](Mask &mask) { mask.sizes[size] = kSizes[size].toStep(percent); });
}

void OutputMasks::resetSizes(const QString &role)
{
    change(role, [](Mask &mask) { mask.sizes = usualSizes(); });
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
        const QString shape = QString::fromLatin1(enumName(mask.shape));
        settings.setValue(keyOf(role, kShapeName), shape);
        QStringList saved{shape};
        for (size_t size = 0; size < kSizes.size(); ++size) {
            settings.setValue(keyOf(role, kSizes[size].name), mask.sizes[size]);
            saved << kSizes[size].name + ' ' + QString::number(mask.sizes[size]);
        }
        qCInfo(lcMask).noquote() << role << "mask:" << saved.join(", ");
    }
    m_unsaved.clear();
}
