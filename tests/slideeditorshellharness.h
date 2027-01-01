#pragma once

#include "fakeslidesession.h"
#include "quickitems.h"

#include <QQmlApplicationEngine>

// A SlideEditorShell in a window of its own, on a FakeSlideSession.
class SlideEditorShellHarness : public QObject
{
protected:
    static void click(QQuickWindow *window, QQuickItem *item)
    {
        QTest::mouseClick(window, Qt::LeftButton, {}, centreOf(*item));
    }

    [[nodiscard]] bool openShell()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_session = std::make_unique<visualis::FakeSlideSession>();
        QQmlComponent component(m_engine.get());
        component.setData(R"(
            import QtQuick
            import Visualis.Ui
            Window {
                width: 1280; height: 800; visible: true
                required property SlideSession session
                SlideEditorShell {
                    objectName: "shell"
                    anchors.fill: parent
                    session: parent.Window.window.session
                    documentTabTitle: "Passage"
                    documentPanel: Component {
                        Rectangle {
                            objectName: "passagePanel"
                            implicitHeight: 40
                            property int applied: 0
                            function applyPendingFields() { ++applied }
                        }
                    }
                }
            }
        )", QUrl(QStringLiteral("qrc:/tst_slideeditorshell.qml")));
        m_window.reset(qobject_cast<QQuickWindow *>(
            component.createWithInitialProperties({{"session", QVariant::fromValue<QObject *>(m_session.get())}})));
        if (!m_window) {
            qWarning("%s", qPrintable(component.errorString()));
            return false;
        }
        m_shell = findItem(m_window->contentItem(), "shell");
        return m_shell && QTest::qWaitForWindowExposed(m_window.get());
    }

    void closeShell()
    {
        m_window.reset();
        m_engine.reset();
        m_session.reset();
    }

    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<visualis::FakeSlideSession> m_session;
    std::unique_ptr<QQuickWindow> m_window;
    QQuickItem *m_shell = nullptr;
};
