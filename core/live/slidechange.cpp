#include "slidechange.h"

#include "template/overrides.h"
#include "template/templatejson.h"

namespace visualis {

SlideChange slideChange(const QVariantMap &change, const TemplateSet &templates)
{
    // An edit that can't fail.
    const auto always = [](auto &&edit) {
        return SlideChange{[edit](QJsonObject &o) {
            edit(o);
            return QString();
        }, {}, {}};
    };
    if (const auto it = change.constFind("template"); it != change.cend()) {
        const QString text = it->toString();
        const QUuid id = QUuid::fromString(text);
        if (!text.isEmpty() && (id.isNull() || !templates.contains(id)))
            return {{}, QStringLiteral("slide template %1 isn't in the library; not set").arg(text),
                    QStringLiteral("That theme is no longer in the library.")};
        return always([id](QJsonObject &o) { overrides::setTemplate(o, id); });
    }
    if (const auto it = change.constFind("enabled"); it != change.cend())
        return always([enabled = it->toBool()](QJsonObject &o) { overrides::setSlideEnabled(o, enabled); });
    if (const auto it = change.constFind("background"); it != change.cend()) {
        const std::optional<BackgroundRef> background = parseBackground(it->toString());
        if (!background)
            return {{}, QStringLiteral("ignored a background that isn't one: \"%1\"").arg(it->toString()),
                    QStringLiteral("That isn't a background.")};
        return always([background = *background](QJsonObject &o) { overrides::setBackground(o, background); });
    }
    if (const auto it = change.constFind("transition"); it != change.cend()) {
        return {[transition = QJsonObject::fromVariantMap(it->toMap())](QJsonObject &o) {
            return overrides::setTransition(o, transition);
        }, {}, {}};
    }
    if (const auto it = change.constFind("label"); it != change.cend()) {
        const QVariantMap map = it->toMap();
        std::optional<overrides::SlideLabelRef> label;
        if (!map.isEmpty())
            label = {QUuid::fromString(map.value("id").toString()), map.value("name").toString()};
        return {[label](QJsonObject &o) { return overrides::setSlideLabel(o, label); }, {}, {}};
    }
    if (change.contains("resetTransition"))
        return always([](QJsonObject &o) { overrides::resetTransition(o); });
    return {{}, QStringLiteral("no such slide change: %1").arg(QStringList(change.keys()).join(QLatin1Char(','))),
            QStringLiteral("The slides didn't change.")};
}

SlideSettings slideSettings(const QList<SlideSource> &slides, const TemplateSet &templates)
{
    SlideSettings all;
    for (const SlideSource &slide : slides) {
        const QJsonObject &o = slide.overrides;
        const QUuid templateId = overrideTemplateId(o);
        const BackgroundRef background = overrideBackground(o);
        const bool enabled = overrides::slideEnabled(o);
        const std::optional<overrides::SlideLabelRef> label = overrides::slideLabel(o);
        const Template song = chooseTemplate(templates, slide.songTemplate).tmpl;
        const Transition transition =
            effectiveTransition(chooseSlideTemplate(song, templates, templateId).transitions.content, {o});
        if (!all.transition) {
            all.templateId = templateId;
            all.background = background;
            all.enabled = enabled;
            all.transition = transition;
            all.label = label;
        }
        all.templateMixed |= templateId != all.templateId;
        all.backgroundMixed |= background != all.background;
        all.enabledMixed |= enabled != all.enabled;
        all.transitionMixed |= transition != *all.transition;
        all.transitionOverridden |= overrides::overridesTransition(o);
        all.labelMixed |= (label ? label->id : QUuid()) != (all.label ? all.label->id : QUuid());
    }
    return all;
}

QVariantMap toVariantMap(const SlideSettings &s)
{
    return {
        {QStringLiteral("templateId"), s.templateId.isNull() ? QString() : s.templateId.toString(QUuid::WithoutBraces)},
        {QStringLiteral("templateMixed"), s.templateMixed},
        {QStringLiteral("backgroundId"), s.background.toString()},
        {QStringLiteral("backgroundMixed"), s.backgroundMixed},
        {QStringLiteral("enabled"), s.enabled},
        {QStringLiteral("enabledMixed"), s.enabledMixed},
        {QStringLiteral("transition"), s.transition ? transitionToJson(*s.transition).toVariantMap() : QVariantMap()},
        {QStringLiteral("transitionMixed"), s.transitionMixed},
        {QStringLiteral("transitionOverridden"), s.transitionOverridden},
        {QStringLiteral("label"), toVariantMap(s.label)},
        {QStringLiteral("labelMixed"), s.labelMixed},
    };
}

} // namespace visualis
