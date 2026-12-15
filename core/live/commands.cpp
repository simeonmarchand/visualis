#include "live/commands.h"

#include "live/livestate.h"

#include <QHash>

namespace visualis {

bool runCommand(LiveState &live, const QString &name, const QVariant &arg)
{
    if (name == "next_slide")
        return live.next();
    if (name == "prev_slide")
        return live.previous();
    if (name == "goto_slide") {
        bool ok = false;
        const int n = arg.toInt(&ok);
        return ok && live.goToSlide(n);
    }
    if (name == "goto_item") {
        const QVariantList parts = arg.typeId() == QMetaType::QVariantList ? arg.toList() : QVariantList{arg};
        bool itemOk = false, slideOk = true;
        const int item = parts.value(0).toInt(&itemOk);
        const int slide = parts.size() > 1 ? parts[1].toInt(&slideOk) : 0;
        return itemOk && slideOk && parts.size() <= 2 && live.goToItem(item, slide);
    }
    if (name == "goto_group")
        return live.goToGroupWithHotKey(arg.toString().left(1));
    if (name == "clear_text") {
        live.clearText();
        return true;
    }
    if (name == "clear_background") {
        live.clearBackground();
        return true;
    }
    if (name == "show_background") {
        live.showBackground();
        return true;
    }
    if (name == "fade_background")
        return live.fadeBackground();
    if (name == "play_pause_background")
        return live.toggleBackgroundPaused();
    if (name == "clear_all") {
        live.clearAll();
        return true;
    }
    if (name == "black")
        return live.goToBlack();
    if (name == "logo")
        return live.goToLogo();
    return false;
}

QStringList commandNames()
{
    return {"next_slide", "prev_slide", "goto_slide", "goto_group", "goto_item",
            "clear_text", "clear_background", "show_background", "fade_background", "play_pause_background",
            "clear_all", "black", "logo"};
}

CommandArgument commandArgument(const QString &name)
{
    if (name == "goto_slide")
        return CommandArgument::SlideIndex;
    if (name == "goto_item")
        return CommandArgument::ItemIndex;
    if (name == "goto_group")
        return CommandArgument::GroupKey;
    return CommandArgument::None;
}

QString commandTitle(const QString &name)
{
    static const QHash<QString, QString> titles = {
        {"next_slide", "Next Slide"},
        {"prev_slide", "Previous Slide"},
        {"goto_slide", "Go to Slide"},
        {"goto_group", "Go to Group"},
        {"goto_item", "Go to Item"},
        {"clear_text", "Clear Text"},
        {"clear_background", "Clear Background"},
        {"show_background", "Show Background"},
        {"fade_background", "Fade Background"},
        {"play_pause_background", "Play/Pause Background"},
        {"clear_all", "Clear All"},
        {"black", "Black"},
        {"logo", "Logo"},
    };
    return titles.value(name);
}

} // namespace visualis
