#include "live/commands.h"

#include "live/livestate.h"
#include "live/macro.h"

#include <algorithm>

namespace visualis {

namespace {

bool isIndex(const QVariant &v)
{
    bool ok = false;
    return v.typeId() != QMetaType::QString && v.toInt(&ok) >= 0 && ok;
}

// goto_item takes an item, or [item, slide].
QVariantList itemParts(const QVariant &arg)
{
    return arg.typeId() == QMetaType::QVariantList ? arg.toList() : QVariantList{arg};
}

} // namespace

bool runCommand(LiveState &live, const QString &name, const QVariant &arg, QList<StepRun> *ran)
{
    if (name == "run_macro") {
        const std::optional<Macro> macro = live.macro(QUuid::fromString(arg.toString()));
        if (!macro)
            return false;
        const QList<StepRun> steps = runMacro(live, *macro);
        if (ran)
            *ran = steps;
        return std::ranges::any_of(steps, &StepRun::did);
    }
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
        const QVariantList parts = itemParts(arg);
        bool itemOk = false, slideOk = true;
        const int item = parts.value(0).toInt(&itemOk);
        const int slide = parts.size() > 1 ? parts[1].toInt(&slideOk) : 0;
        return itemOk && slideOk && parts.size() <= 2 && live.goToItem(item, slide);
    }
    if (name == "goto_group")
        return live.goToGroupWithHotKey(arg.toString().left(1));
    if (name == "goto_song_slide") {
        const std::optional<SongSlideRef> slide = songSlideRef(arg);
        return slide && live.goToSongSlide(*slide);
    }
    if (name == "play_pause_slides")
        return live.toggleSlideTimer();
    if (name == "clear_text") {
        live.clearText();
        return true;
    }
    if (name == "clear_lower_third") {
        live.clearLowerThird();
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
    if (name == "mute_background")
        return live.toggleBackgroundMuted();
    if (name == "next_background")
        return live.stepBackground(SequenceStep::Next);
    if (name == "prev_background")
        return live.stepBackground(SequenceStep::Previous);
    if (name == "set_background") {
        const BackgroundLayer before = live.storedBackground();
        return !arg.toString().isEmpty() && live.pickBackground(arg.toString()) && live.storedBackground() != before;
    }
    if (name == "clear_all") {
        live.clearAll();
        return true;
    }
    if (name == "toggle_prop")
        return live.props()->toggle(QUuid::fromString(arg.toString()));
    if (name == "clear_props") {
        live.props()->clear();
        return true;
    }
    if (name == "show_prop")
        return live.props()->putUp(QUuid::fromString(arg.toString()));
    if (name == "hide_prop")
        return live.props()->takeOff(QUuid::fromString(arg.toString()));
    if (name == "show_stage_message")
        return live.stageMessage()->show(QUuid::fromString(arg.toString()));
    if (name == "clear_stage_message") {
        live.stageMessage()->clear();
        return true;
    }
    if (name == "start_stage_timer")
        return live.stageTimer()->start(QUuid::fromString(arg.toString()));
    if (name == "pause_stage_timer")
        return live.stageTimer()->isPaused() ? live.stageTimer()->resume() : live.stageTimer()->pause();
    if (name == "restart_stage_timer")
        return live.stageTimer()->restart();
    if (name == "clear_stage_timer")
        return live.stageTimer()->clear();
    if (name == "black")
        return live.goToBlack();
    if (name == "logo")
        return live.goToLogo();
    if (name == "show_black")
        return live.setCover(LiveState::Cover::Black);
    if (name == "show_logo")
        return live.setCover(LiveState::Cover::Logo);
    if (name == "uncover")
        return live.setCover(LiveState::Cover::None);
    if (name == "set_stage_layout")
        return live.chooseStageLayout(QUuid::fromString(arg.toString()));
    return false;
}

namespace {

struct CommandInfo
{
    const char *name;
    const char *title;
    CommandArgument argument;
    bool canBeStep;   // see canBeStep()
};

// Every command runCommand knows, in the order Settings lists them.
constexpr CommandInfo kCommands[] = {
    {"run_macro", "Run Macro", CommandArgument::Macro, false},
    {"next_slide", "Next Slide", CommandArgument::None, true},
    {"prev_slide", "Previous Slide", CommandArgument::None, true},
    {"goto_slide", "Go to Slide", CommandArgument::SlideIndex, true},
    {"goto_group", "Go to Group", CommandArgument::GroupKey, true},
    {"goto_item", "Go to Item", CommandArgument::ItemIndex, true},
    {"goto_song_slide", "Go to Song Slide", CommandArgument::SongSlide, false},
    {"play_pause_slides", "Play/Pause Slide Timer", CommandArgument::None, false},
    {"clear_text", "Clear Text", CommandArgument::None, true},
    {"clear_lower_third", "Clear Lower Third", CommandArgument::None, true},
    {"set_background", "Set Background", CommandArgument::Background, true},
    {"clear_background", "Clear Background", CommandArgument::None, true},
    {"show_background", "Show Background", CommandArgument::None, true},
    {"fade_background", "Fade Background", CommandArgument::None, false},
    {"play_pause_background", "Play/Pause Background", CommandArgument::None, false},
    {"mute_background", "Mute/Unmute Background", CommandArgument::None, false},
    {"next_background", "Next Background", CommandArgument::None, true},
    {"prev_background", "Previous Background", CommandArgument::None, true},
    {"clear_all", "Clear All", CommandArgument::None, true},
    {"toggle_prop", "Show/Hide Prop", CommandArgument::Prop, false},
    {"show_prop", "Show Prop", CommandArgument::Prop, true},
    {"hide_prop", "Hide Prop", CommandArgument::Prop, true},
    {"clear_props", "Clear Props", CommandArgument::None, true},
    {"show_stage_message", "Show Stage Message", CommandArgument::StageMessage, true},
    {"clear_stage_message", "Clear Stage Message", CommandArgument::None, true},
    {"start_stage_timer", "Start Stage Timer", CommandArgument::StageTimer, true},
    {"pause_stage_timer", "Pause/Resume Stage Timer", CommandArgument::None, false},
    {"restart_stage_timer", "Restart Stage Timer", CommandArgument::None, true},
    {"clear_stage_timer", "Clear Stage Timer", CommandArgument::None, true},
    {"set_stage_layout", "Set Stage Layout", CommandArgument::StageLayout, true},
    {"black", "Black", CommandArgument::None, false},
    {"logo", "Logo", CommandArgument::None, false},
    {"show_black", "Show Black", CommandArgument::None, true},
    {"show_logo", "Show Logo", CommandArgument::None, true},
    {"uncover", "Remove Black or Logo", CommandArgument::None, true},
};

const CommandInfo *findCommand(const QString &name)
{
    for (const CommandInfo &c : kCommands) {
        if (name == QLatin1StringView(c.name))
            return &c;
    }
    return nullptr;
}

} // namespace

QVariant songSlideArgument(const SongSlideRef &slide)
{
    return QVariantList{slide.song.toString(QUuid::WithoutBraces), slideKey(slide.group, slide.index)};
}

std::optional<SongSlideRef> songSlideRef(const QVariant &arg)
{
    if (arg.typeId() != QMetaType::QVariantList)
        return std::nullopt;
    const QVariantList parts = arg.toList();
    if (parts.size() != 2)
        return std::nullopt;
    const QUuid song = QUuid::fromString(parts[0].toString());
    const auto slide = parseSlideKey(parts[1].toString());
    if (song.isNull() || !slide)
        return std::nullopt;
    return SongSlideRef{song, slide->first, slide->second};
}

QStringList commandNames()
{
    QStringList names;
    for (const CommandInfo &c : kCommands)
        names << QString::fromLatin1(c.name);
    return names;
}

CommandArgument commandArgument(const QString &name)
{
    const CommandInfo *c = findCommand(name);
    return c ? c->argument : CommandArgument::None;
}

const ArgumentInfo &argumentInfo(CommandArgument kind)
{
    static const QList<ArgumentInfo> kinds = {
        {CommandArgument::None, {}, {}, false, true},
        {CommandArgument::SlideIndex, QStringLiteral("slide"), {}, false, true},
        {CommandArgument::ItemIndex, QStringLiteral("item"), {}, false, true},
        {CommandArgument::GroupKey, QStringLiteral("group"), {}, false, true},
        {CommandArgument::SongSlide, QStringLiteral("song_slide"), {}, false, false},
        {CommandArgument::StageMessage, QStringLiteral("stage_message"), QStringLiteral("stage message"), true, true},
        {CommandArgument::StageTimer, QStringLiteral("stage_timer"), QStringLiteral("stage timer"), true, true},
        {CommandArgument::Prop, QStringLiteral("prop"), QStringLiteral("prop"), true, true},
        {CommandArgument::Background, QStringLiteral("background"), QStringLiteral("background"), false, true},
        {CommandArgument::StageLayout, QStringLiteral("stage_layout"), QStringLiteral("stage layout"), true, true},
        {CommandArgument::Macro, QStringLiteral("macro"), QStringLiteral("macro"), true, true},
    };
    const auto found = std::ranges::find(kinds, kind, &ArgumentInfo::kind);
    Q_ASSERT(found != kinds.cend());   // tst_macro checks every command's kind
    return found == kinds.cend() ? kinds.first() : *found;
}

CommandArgument commandArgumentFromName(const QString &name)
{
    for (int kind = 0; kind <= int(CommandArgument::Macro); ++kind) {
        if (argumentInfo(CommandArgument(kind)).name == name)
            return CommandArgument(kind);
    }
    return CommandArgument::None;
}

QVariant defaultArgument(CommandArgument kind)
{
    switch (kind) {
    case CommandArgument::SlideIndex:
    case CommandArgument::ItemIndex: return 0;
    case CommandArgument::GroupKey: return QStringLiteral("A");
    case CommandArgument::Background: return QStringLiteral("#000000");
    case CommandArgument::None:
    case CommandArgument::SongSlide:
    case CommandArgument::StageMessage:
    case CommandArgument::StageTimer:
    case CommandArgument::Prop:
    case CommandArgument::StageLayout:
    case CommandArgument::Macro: break;
    }
    return {};
}

QString argumentProblem(const QString &name, const QVariant &arg)
{
    const auto needs = [&name](bool ok, const char *what) {
        return ok ? QString() : QStringLiteral("%1 needs %2.").arg(commandTitle(name), QLatin1StringView(what));
    };
    const auto needsId = [&](const char *what) { return needs(!QUuid::fromString(arg.toString()).isNull(), what); };
    switch (commandArgument(name)) {
    case CommandArgument::None:
        return {};
    case CommandArgument::SlideIndex:
        return needs(isIndex(arg), "a slide number");
    case CommandArgument::ItemIndex:
        return needs(isIndex(arg), "an item number");
    case CommandArgument::GroupKey: {
        const QString key = arg.toString();
        return needs(key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z', "a hot key, A to Z");
    }
    case CommandArgument::SongSlide:
        return songSlideRef(arg) ? QString()
                                 : QStringLiteral("Go to Song Slide is set from the slide: right-click it in Show, "
                                                  "then choose Hot Key….");
    case CommandArgument::StageMessage:
        return needsId("a message");
    case CommandArgument::StageTimer:
        return needsId("a timer");
    case CommandArgument::Prop:
        return needsId("a prop");
    case CommandArgument::StageLayout:
        return needsId("a stage layout");
    case CommandArgument::Macro:
        return needsId("a macro");
    case CommandArgument::Background: {
        const std::optional<BackgroundRef> background = parseBackground(arg.toString());
        return needs(background && !background->isNull(), "a background");
    }
    }
    return {};
}

bool canBeStep(const QString &name)
{
    const CommandInfo *c = findCommand(name);
    return c && c->canBeStep;
}

QString commandTitle(const QString &name)
{
    const CommandInfo *c = findCommand(name);
    return c ? QString::fromLatin1(c->title) : QString();
}

QString commandText(const QString &name, const QVariant &arg)
{
    const QString title = commandTitle(name);
    if (title.isEmpty())
        return commandCode(name, arg);
    switch (commandArgument(name)) {
    case CommandArgument::None:
    case CommandArgument::SongSlide:   // only the app can name the song and slide
    case CommandArgument::StageMessage:   // the message
    case CommandArgument::StageTimer:     // the timer
    case CommandArgument::Prop:           // the prop
    case CommandArgument::Background:     // the media file
    case CommandArgument::StageLayout:    // the layout
    case CommandArgument::Macro:          // and the macro
        return title;
    case CommandArgument::SlideIndex: {
        // A missing or unreadable argument isn't shown, rather than read as slide 1.
        bool ok = false;
        const int slide = arg.toInt(&ok);
        return ok ? QStringLiteral("%1 %2").arg(title).arg(slide + 1) : title;
    }
    case CommandArgument::ItemIndex: {
        const QVariantList parts = itemParts(arg);
        bool itemOk = false, slideOk = false;
        const int item = parts.value(0).toInt(&itemOk);
        if (!itemOk)
            return title;
        QString text = QStringLiteral("%1 %2").arg(title).arg(item + 1);
        const int slide = parts.value(1).toInt(&slideOk);
        if (slideOk)
            text += QStringLiteral(", slide %1").arg(slide + 1);
        return text;
    }
    case CommandArgument::GroupKey: {
        const QString group = arg.toString();
        return group.isEmpty() ? title : title + QLatin1Char(' ') + group;
    }
    }
    return title;
}

QString commandCode(const QString &name, const QVariant &arg)
{
    if (!arg.isValid())
        return name;
    // An [item, slide] argument prints as "2 5". arg.toString() would print nothing.
    const QString argText = arg.typeId() == QMetaType::QVariantList ? arg.toStringList().join(QLatin1Char(' ')) : arg.toString();
    return name + QLatin1Char(' ') + argText;
}

QJsonValue argumentToJson(const QVariant &argument)
{
    return argument.isValid() ? QJsonValue::fromVariant(argument) : QJsonValue();
}

QVariant argumentFromJson(const QJsonValue &v)
{
    if (v.isDouble() && v.toDouble() == double(v.toInt()))
        return v.toInt();
    if (v.isString())
        return v.toString();
    if (v.isUndefined() || v.isNull())
        return {};
    return v.toVariant();   // anything else fails argumentProblem
}

} // namespace visualis
