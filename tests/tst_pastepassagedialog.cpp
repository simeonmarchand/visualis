#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "testkeychain.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

// PastePassageDialog (Phase 4 spec, section 7). Storing the passage on the reading waits on
// #206's ServiceItem.passage, so for now the dialog is reached only from this test. KJV text.
class PastePassageDialogTest : public QObject
{
    Q_OBJECT

    QQmlApplicationEngine *m_engine = nullptr;
    std::unique_ptr<QObject> m_root;
    QList<QQmlError> m_warnings;

    QObject *dialog() const { return m_root->property("dialog").value<QObject *>(); }
    QObject *child(const char *name) const { return dialog()->findChild<QObject *>(name); }

    void openFor(const QString &reference)
    {
        dialog()->setProperty("reference", reference);
        dialog()->setProperty("translation", QStringLiteral("KJV"));
        QMetaObject::invokeMethod(dialog(), "open");
        QTRY_VERIFY(dialog()->property("opened").toBool());
    }

    static QString john3(const QString &numbers)
    {
        QString text;
        if (numbers.contains("16"))
            text += QStringLiteral("16 For God so loved the world, that he gave his only begotten Son, that whosoever "
                                   "believeth in him should not perish, but have everlasting life. ");
        if (numbers.contains("17"))
            text += QStringLiteral("17 For God sent not his Son into the world to condemn the world; but that the world "
                                   "through him might be saved.");
        return text + QStringLiteral("\n\nhttps://bible.com/bible/1/jhn.3.16-17.KJV");
    }

private slots:
    void initTestCase() { useTestKeychainEntry(); }

    void init()
    {
        m_engine = new QQmlApplicationEngine(this);
        m_warnings.clear();
        connect(m_engine, &QQmlEngine::warnings, this, [this](const QList<QQmlError> &w) { m_warnings += w; });
        QQmlComponent component(m_engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 900; height: 700; visible: true\n"
                          "    property alias dialog: d\n"
                          "    PastePassageDialog { id: d }\n"
                          "}\n",
                          QUrl("qrc:/tst_pastepassagedialog/main.qml"));
        m_root.reset(component.create());
        QVERIFY2(m_root, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(m_root.get())));
    }

    void cleanup()
    {
        QVERIFY2(m_warnings.isEmpty(), qPrintable(m_warnings.value(0).toString()));
        m_root.reset();
        delete m_engine;
    }

    // The preview numbers each verse; OK hands back the parsed passage with its translation.
    void aMatchingPasteIsPreviewedAndHandedBack()
    {
        openFor(QStringLiteral("John 3:16-17"));
        QCOMPARE(dialog()->property("title").toString(), QStringLiteral("Paste John 3:16-17 (KJV)"));
        child("passageText")->setProperty("text", john3("16 17"));

        QObject *preview = child("passagePreview");
        QTRY_COMPARE(preview->property("count").toInt(), 2);
        QCOMPARE(qobject_cast<QQuickItem *>(preview)->parentItem()->childItems().value(0)->property("modelData").toMap().value("label"),
                 QVariant(QStringLiteral("16")));
        QVERIFY(!qobject_cast<QQuickItem *>(child("passageMismatches"))->isVisible());
        QVERIFY(child("passageWarnings")->property("text").toString().contains("https://bible.com"));
        QVERIFY(child("passageAccept")->property("enabled").toBool());

        QSignalSpy pasted(dialog(), SIGNAL(pasted(QVariant)));
        QMetaObject::invokeMethod(dialog(), "accept");
        QCOMPARE(pasted.size(), 1);
        const QVariantMap passage = pasted.at(0).at(0).toMap();
        QCOMPARE(passage.value("translation").toString(), QStringLiteral("KJV"));
        QCOMPARE(passage.value("reference").toString(), QStringLiteral("John 3:16–17"));
        QCOMPARE(passage.value("text").toString(), john3("16 17"));
        const QVariantList verses = passage.value("verses").toList();
        QCOMPARE(verses.size(), 2);
        QCOMPARE(verses[0].toMap().value("verse").toInt(), 16);
        QCOMPARE(verses[1].toMap().value("book").toString(), QStringLiteral("JHN"));
        QVERIFY(verses[1].toMap().value("text").toString().endsWith("might be saved."));
    }

    // A verse the reference names but the paste lacks is shown, and OK waits for a fix.
    void aMismatchIsShownAndBlocksOk()
    {
        openFor(QStringLiteral("John 3:16-17"));
        child("passageText")->setProperty("text", john3("16"));
        QTRY_COMPARE(child("passagePreview")->property("count").toInt(), 1);
        QTRY_VERIFY(qobject_cast<QQuickItem *>(child("passageMismatches"))->isVisible());
        QCOMPARE(child("passageMismatches")->property("text").toString(),
                 QStringLiteral("John 3:17 isn't in the pasted text."));
        QVERIFY(!child("passageAccept")->property("enabled").toBool());

        child("passageText")->setProperty("text", john3("16 17"));
        QTRY_VERIFY(child("passageAccept")->property("enabled").toBool());
        QVERIFY(!qobject_cast<QQuickItem *>(child("passageMismatches"))->isVisible());
    }

    void aReferenceThatCantBeReadIsShown()
    {
        openFor(QStringLiteral("Ju 3"));   // shown before anything is pasted
        QTRY_VERIFY(qobject_cast<QQuickItem *>(child("passageMismatches"))->isVisible());
        QVERIFY(child("passageMismatches")->property("text").toString().contains("could be Judges or Jude"));
        QVERIFY(!child("passageAccept")->property("enabled").toBool());
    }

    // Before a paste there's nothing to flag, but nothing to accept either.
    void anEmptyPasteShowsNoMismatch()
    {
        openFor(QStringLiteral("John 3:16-17"));
        QVERIFY(!qobject_cast<QQuickItem *>(child("passageMismatches"))->isVisible());
        QVERIFY(!child("passageAccept")->property("enabled").toBool());
    }

    // Opening again starts from an empty paste.
    void reopeningClearsThePaste()
    {
        openFor(QStringLiteral("John 3:16-17"));
        child("passageText")->setProperty("text", john3("16 17"));
        QMetaObject::invokeMethod(dialog(), "reject");
        QTRY_VERIFY(!dialog()->property("visible").toBool());
        openFor(QStringLiteral("John 3:16"));
        QCOMPARE(child("passageText")->property("text").toString(), QString());
        QCOMPARE(child("passagePreview")->property("count").toInt(), 0);
    }
};

QTEST_MAIN(PastePassageDialogTest)
#include "tst_pastepassagedialog.moc"
