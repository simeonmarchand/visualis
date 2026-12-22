#pragma once

#include "library/songlibrary.h"
#include "library/templateeditor.h"
#include "library/templatelibrary.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

#include <memory>

inline QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

// The ids of the editor's boxes, in list order.
inline QStringList regionIds(const TemplateEditor &editor)
{
    QStringList out;
    for (const QVariant &r : editor.regions())
        out << r.toMap().value("id").toString();
    return out;
}

// JSON written with single quotes, so it reads in a C++ string.
inline QJsonObject json(const char *text) { return QJsonDocument::fromJson(QByteArray(text).replace('\'', '"')).object(); }
inline QVariantMap map(const char *text) { return json(text).toVariantMap(); }

constexpr int kAllEdges = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;

// Shared by tst_templateeditor and tst_themeview: a new library per test, the engine and a
// TemplateEditor that the engine made. A test class derives from it, calls QVERIFY(initHarness())
// from init(), and calls resetHarness() from cleanup().
class TemplateHarness : public QObject
{
protected:
    [[nodiscard]] bool initHarness()
    {
        if (!m_dir.isValid())
            return false;
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        if (!m_songs || !m_templates || !m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))))
            return false;
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nTemplateEditor {}", {});
        m_editor.reset(qobject_cast<TemplateEditor *>(component.create()));
        if (!m_editor)
            qWarning("%s", qPrintable(component.errorString()));
        return m_editor != nullptr;
    }

    void resetHarness()
    {
        m_editor.reset();
        m_engine.reset();
    }

    visualis::RegionStyle styleOf(const QString &id) const
    {
        return m_templates->templates().value(QUuid::fromString(id)).regions.value(0).style;
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<TemplateEditor> m_editor;
    SongLibrary *m_songs = nullptr;
    TemplateLibrary *m_templates = nullptr;
};
