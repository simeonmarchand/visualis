#include "library/reflowtyping.h"

#include "library/songlibrary.h"

#include <QQmlEngine>
#include <QTextDocument>

#include <utility>

using namespace visualis;

namespace {
// Pauses within this time of each other make one undo step, as in SongEditor.
constexpr int kTypingMergeMs = 5000;
}

ReflowTyping::ReflowTyping(QObject *parent)
    : QObject(parent)
    , m_history([](const Typed &a, const Typed &b) { return a.text == b.text; })
{
    m_pause.setSingleShot(true);
    m_pause.setInterval(kPauseMs);
    connect(&m_pause, &QTimer::timeout, this, &ReflowTyping::settle);
}

ReflowTyping::ReflowTyping(HeldTyping *heldTyping, SongEditor *session, QObject *parent)
    : ReflowTyping(parent)
{
    m_session = session;
    follow(heldTyping);
}

void ReflowTyping::componentComplete()
{
    if (QQmlEngine *engine = qmlEngine(this); engine && !m_held)
        follow(engine->singletonInstance<HeldTyping *>("Visualis.Ui", "HeldTyping"));
}

void ReflowTyping::follow(HeldTyping *heldTyping)
{
    m_held = heldTyping;
    connect(m_held, &HeldTyping::settleWanted, this, &ReflowTyping::settle);
    connect(m_held, &HeldTyping::sessionTook, this, [this](const QString &text) {
        sessionTook(text);
        if (m_document && m_document->textDocument())
            m_document->textDocument()->clearUndoRedoStacks();
    });
    connect(m_held, &HeldTyping::changed, this, &ReflowTyping::changed);
    connect(m_held, &HeldTyping::changed, this, &ReflowTyping::historyChanged);   // canUndo follows `held`
    connect(m_held, &HeldTyping::found, this, [this](const QString &songId) {
        if (songId == m_from.songId)
            followSession();   // the field shows the song without it
    });
    connect(m_held, &HeldTyping::discarded, this, [this](const QString &songId) {
        if (songId != m_from.songId)
            return;
        m_history.commit({m_from.base, m_from.base}, 0, {});
        emit historyChanged();
        emit textReset();
    });
    connect(m_session, &SongEditor::leavingDocument, this, &ReflowTyping::settle);
    connect(m_session, &SongEditor::lyricsReset, this, &ReflowTyping::followSession);
    connect(m_session, &SongEditor::historyChanged, this, &ReflowTyping::historyChanged);
    m_held->setSession(m_session);
    followSession();
}

bool ReflowTyping::sessionHasSong() const
{
    return m_held && m_session->loaded() && m_session->songId() == m_from.songId;
}

// The session has another song, or this song's lyrics aren't the ones that the operator typed into.
void ReflowTyping::followSession()
{
    m_pause.stop();
    // Typing that is still waiting for the pause belongs to the song as it was. leavingDocument usually
    // settles it first, but an edit from elsewhere or a delete doesn't send leavingDocument.
    if (const std::optional<QString> typed = std::exchange(m_pending, std::nullopt);
        typed && *typed != m_clean && *typed != m_from.base) {
        HeldText typing = m_from;
        typing.text = *typed;
        // The field can show typing that was held already, on older lyrics.
        if (const std::optional<HeldText> held = m_held->heldTyping(m_from.songId))
            typing.base = held->base;
        m_held->hold(typing);
    }
    const SongLibrary *library = m_held->songLibrary();
    m_from = {.songId = m_session->songId(), .title = m_session->title(), .folder = library->folder(),
              .text = {}, .base = m_session->lyrics()};
    m_clean = m_from.base;
    m_held->sessionReset();
    m_history.reset({m_clean, m_clean});
    if (const std::optional<HeldText> held = m_held->heldTyping(m_from.songId))
        m_history.commit({held->text, held->base}, 0, {});
    emit changed();
    emit historyChanged();
    emit textReset();
}

QString ReflowTyping::text() const
{
    return m_held ? now().text : QString();
}

ReflowTyping::Typed ReflowTyping::now() const
{
    if (const std::optional<HeldText> held = m_held->heldTyping(m_from.songId))
        return {held->text, held->base};
    return {m_session->lyrics(), m_from.base};
}

void ReflowTyping::typed(const QString &text)
{
    if (!sessionHasSong())
        return;
    m_pending = text;
    m_pause.start();
}

void ReflowTyping::settle()
{
    m_pause.stop();
    if (!m_pending)
        return;
    const QString text = *std::exchange(m_pending, std::nullopt);
    if (!sessionHasSong())
        return;
    const Typed typed{text, now().base};
    m_history.commit(typed, 0, QStringLiteral("typing"), kTypingMergeMs);
    take(typed);
    emit historyChanged();
}

// Saves `typed` as the song's lyrics, or holds it.
void ReflowTyping::take(const Typed &typed)
{
    if (typed.text == m_clean || typed.text == m_from.base) {
        m_held->drop(m_from.songId);
        return;
    }
    HeldText typing = m_from;
    typing.text = typed.text;
    typing.base = typed.base;
    if (m_held->mustHold(typing.songId) || typed.base != m_from.base) {
        m_held->hold(typing);
        return;
    }
    // The session can have an older copy than the library. If the lyrics changed, this comes back through
    // followSession, and the field now shows the newer ones.
    m_session->refreshFromLibrary();
    if (m_from.songId != typing.songId || m_from.base != typing.base) {
        m_held->hold(typing);
        followSession();   // shows the typing again
        return;
    }
    const SongStore::Result r = m_session->saveLyrics(typed.text, Library::Transaction::Lock::NowOrBusy);
    if (r.ok) {
        sessionTook(typed.text);
    } else {
        m_held->hold(typing);
        m_held->notSaved(m_from.songId, r);
    }
}

void ReflowTyping::sessionTook(const QString &text)
{
    m_clean = text;
    m_from.base = m_session->lyrics();
    m_history.reset({text, m_from.base});
    emit historyChanged();
}

void ReflowTyping::endTypingStep()
{
    settle();
    m_history.breakMerge();
    if (m_session)
        m_session->endTypingStep();
}

bool ReflowTyping::undoIsSessions() const
{
    return !m_history.canUndo() && !held() && m_session && m_session->canUndo();
}

bool ReflowTyping::redoIsSessions() const
{
    return !m_history.canRedo() && !held() && m_session && m_session->canRedo();
}

bool ReflowTyping::canUndo() const
{
    return m_history.canUndo() || undoIsSessions();
}

bool ReflowTyping::canRedo() const
{
    return m_history.canRedo() || redoIsSessions();
}

void ReflowTyping::undo()
{
    settle();
    if (undoIsSessions())
        m_session->undo();
    else if (m_history.canUndo())
        showStep(m_history.undo({now(), 0})->doc);
}

void ReflowTyping::redo()
{
    settle();
    if (redoIsSessions())
        m_session->redo();
    else if (m_history.canRedo())
        showStep(m_history.redo({now(), 0})->doc);
}

bool ReflowTyping::undoChangesAir(const OnAir &onAir) const
{
    return undoIsSessions() && m_session->undoChangesAir(onAir);
}

bool ReflowTyping::redoChangesAir(const OnAir &onAir) const
{
    return redoIsSessions() && m_session->redoChangesAir(onAir);
}

void ReflowTyping::showStep(const Typed &step)
{
    take(step);
    emit historyChanged();
    emit textReset();
}

void ReflowTyping::apply()
{
    if (m_held)
        m_held->apply(m_from.songId, m_held->changeFor(m_from.songId));
}

void ReflowTyping::discard()
{
    if (m_held)
        m_held->discard(m_from.songId);
}
