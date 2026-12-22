#pragma once

#include "library/templateeditor.h"
#include "library/templatelibrary.h"
#include "operatorharness.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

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

// The operator harness plus the template library, shared by tst_templateeditor and tst_themeview. A
// test class derives from it, calls QVERIFY(initTemplates()) from init(), and calls m_engine.reset()
// from cleanup().
class TemplateHarness : public OperatorHarness
{
protected:
    [[nodiscard]] bool initTemplates()
    {
        if (!initHarness())
            return false;
        m_templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        return m_templates != nullptr;
    }

    TemplateLibrary *m_templates = nullptr;
};
