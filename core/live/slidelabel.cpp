#include "live/slidelabel.h"

#include "library/hexcolor.h"

namespace visualis {

namespace {

QJsonObject slideLabelToJson(const SlideLabel &label)
{
    QJsonObject o = label.extra;
    o["id"] = label.id.toString(QUuid::WithoutBraces);
    o["name"] = label.name;
    if (!label.color.isEmpty())
        o["color"] = label.color;
    return o;
}

std::optional<SlideLabel> slideLabelFromJson(const QJsonValue &json, QString *problem)
{
    QJsonObject o = json.toObject();
    SlideLabel label;
    label.id = QUuid::fromString(o.take("id").toString());
    const std::optional<QString> name = slideLabelName(o.take("name").toString());
    if (label.id.isNull())
        *problem = QStringLiteral("it has no id");
    else if (!name)
        *problem = QStringLiteral("its name is empty or too long");
    if (!problem->isEmpty())
        return std::nullopt;
    label.name = *name;
    // The label is still usable without its color.
    const QJsonValue storedAs = o.take("color");
    const std::optional<QString> color = storedColor(storedAs.toString());
    if (!color || !(storedAs.isString() || storedAs.isUndefined() || storedAs.isNull()))
        *problem = QStringLiteral("its color can't be read, so it has none");
    label.color = color.value_or(QString());
    label.extra = o;
    return label;
}

} // namespace

std::optional<QString> slideLabelName(const QString &name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > overrides::kMaxSlideLabelNameLength)
        return std::nullopt;
    return trimmed;
}

QList<SlideLabel> builtInSlideLabels()
{
    // Never change these ids. Slides in saved songs refer to them.
    return {
        {QUuid(QStringLiteral("5b1de1a0-0405-4000-8000-000000000001")), QStringLiteral("Blank Slide"), {}, {}},
        {QUuid(QStringLiteral("5b1de1a0-0405-4000-8000-000000000002")), QStringLiteral("Instrumental"), {}, {}},
        {QUuid(QStringLiteral("5b1de1a0-0405-4000-8000-000000000003")), QStringLiteral("Repeat"), {}, {}},
        {QUuid(QStringLiteral("5b1de1a0-0405-4000-8000-000000000004")), QStringLiteral("Spoken Word"), {}, {}},
    };
}

const SavedListKind<SlideLabel> &savedSlideLabels()
{
    static const SavedListKind<SlideLabel> kind{{QStringLiteral("slide label"), QStringLiteral("slide labels"),
                                                 slideLabelToJson, slideLabelFromJson},
                                                QStringLiteral("slide_labels"),
                                                builtInSlideLabels};
    return kind;
}

QVariantMap toVariantMap(const std::optional<overrides::SlideLabelRef> &label)
{
    if (!label)
        return {};
    return {{QStringLiteral("id"), label->id.toString(QUuid::WithoutBraces)}, {QStringLiteral("name"), label->name}};
}

} // namespace visualis
