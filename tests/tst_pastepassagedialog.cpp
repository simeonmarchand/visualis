#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "scripture/bundledsource.h"
#include "scripture/passagepastepreview.h"
#include "scripture/usfx.h"
#include "testbibles.h"

#include <QTemporaryDir>

using namespace visualis;

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

// PastePassageDialog (Phase 4 spec, section 7). The Reading tab opens it (#207). KJV text.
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

    // The preview numbers each verse; OK hands back the text as pasted.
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

        // #207: the text is what the reading keeps; expansion parses it again.
        QSignalSpy pasted(dialog(), SIGNAL(pasted(QString)));
        QVERIFY(QMetaObject::invokeMethod(child("passageAccept"), "clicked"));
        QCOMPARE(pasted.size(), 1);
        QCOMPARE(pasted.at(0).at(0).toString(), john3("16 17"));
        // Open until the handler has saved it, so a refused save keeps the paste and says why.
        QVERIFY(dialog()->property("visible").toBool());
        dialog()->setProperty("problem", QStringLiteral("The library is in use by another program."));
        QTRY_VERIFY(qobject_cast<QQuickItem *>(child("passageMismatches"))->isVisible());
        QCOMPARE(child("passageMismatches")->property("text").toString(),
                 QStringLiteral("The library is in use by another program."));
        QCOMPARE(child("passageText")->property("text").toString(), john3("16 17"));

        QMetaObject::invokeMethod(dialog(), "close");
        QTRY_VERIFY(!dialog()->property("visible").toBool());
        openFor(QStringLiteral("John 3:16-17"));
        QCOMPARE(dialog()->property("problem").toString(), QString());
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

    // #207: "Edit pasted text" opens on the text the reading keeps, already previewed.
    void openingWithInitialTextShowsIt()
    {
        dialog()->setProperty("initialText", john3("16 17"));
        openFor(QStringLiteral("John 3:16-17"));
        QCOMPARE(child("passageText")->property("text").toString(), john3("16 17"));
        QTRY_COMPARE(child("passagePreview")->property("count").toInt(), 2);
        QVERIFY(child("passageAccept")->property("enabled").toBool());

        // An edit thrown away with Cancel is gone when the same text is opened again.
        child("passageText")->setProperty("text", john3("16"));
        QMetaObject::invokeMethod(dialog(), "reject");
        QTRY_VERIFY(!dialog()->property("visible").toBool());
        openFor(QStringLiteral("John 3:16-17"));
        QCOMPARE(child("passageText")->property("text").toString(), john3("16 17"));

        QMetaObject::invokeMethod(dialog(), "reject");
        QTRY_VERIFY(!dialog()->property("visible").toBool());
        dialog()->setProperty("initialText", QString());
        openFor(QStringLiteral("John 3:16-17"));
        QCOMPARE(child("passageText")->property("text").toString(), QString());
    }

    // #232 review 6: a line dropped between verses shows under the verse it followed.
    void aLineDroppedBetweenVersesShowsInPlace()
    {
        openFor(QStringLiteral("Psalm 3:2-3"));
        child("passageText")->setProperty("text", QStringLiteral("2 Many there be which say of my soul,\n"
                                                                 "There is no help for him in God.\nSelah\n"
                                                                 "3 But thou, O LORD, art a shield for me."));
        QObject *preview = child("passagePreview");
        QTRY_COMPARE(preview->property("count").toInt(), 2);
        const QList<QQuickItem *> rows = qobject_cast<QQuickItem *>(preview)->parentItem()->childItems();
        QStringList shown;
        for (QQuickItem *row : rows)
            for (QObject *label : row->findChildren<QObject *>("passageDroppedHere"))
                if (qobject_cast<QQuickItem *>(label)->isVisible())
                    shown << label->property("text").toString();
        QCOMPARE(shown, QStringList{"Dropped: Selah"});
    }

    // #232 review 7: a long list of mismatches scrolls instead of squeezing the paste.
    void manyMismatchesScrollInACappedBanner()
    {
        openFor(QStringLiteral("Gen 1-50"));
        child("passageText")->setProperty("text", QStringLiteral("1 In the beginning God created the heaven and the earth."));
        QTRY_VERIFY(child("passageMismatches")->property("text").toString().count('\n') > 20);
        auto *banner = qobject_cast<QQuickItem *>(child("passageMismatches"));
        QTRY_VERIFY(banner->height() > 0);
        QVERIFY2(banner->height() <= 110, qPrintable(QString::number(banner->height())));
    }

    // #232 review 2: a whole chapter is counted in the bundled Bible, so a paste that stops
    // early is a mismatch.
    void aWholeChapterIsCountedInTheBundledBible()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("bibles.sqlite");
        QFile f(QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(writeTestBibles(path, {{QStringLiteral("KJV"), importUsfx(f)}}), QString());

        PassagePastePreview preview;
        preview.setBiblesPath(path);
        preview.setReference(QStringLiteral("Psalm 1"));   // two verses in the fixture
        preview.setText(QStringLiteral("1 Blessed is the man."));
        QCOMPARE(preview.mismatches(), QStringList{"Psalm 1:2 isn't in the pasted text. If this translation ends Psalm 1 "
                                                   "at verse 1, type the reference as Psalm 1:1."});
        preview.setText(QStringLiteral("1 Blessed is the man.\n2 But his delight is in the law."));
        QVERIFY2(preview.ok(), qPrintable(preview.mismatches().join('\n')));

        // #232 review round 7: a typed end is counted too, so verses past the count are
        // taken as written but still warned about, first.
        preview.setReference(QStringLiteral("Psalm 1:1-4"));
        preview.setText(QStringLiteral("1 Blessed is the man.\n2 But his delight is in the law.\n3 And he shall be like "
                                       "a tree.\n4 The ungodly are not so."));
        QVERIFY2(preview.ok(), qPrintable(preview.mismatches().join('\n')));
        QVERIFY2(preview.warnings().value(0).contains("Psalm 1:3–4 are past the end of Psalm 1"),
                 qPrintable(preview.warnings().join('\n')));
        preview.setReference(QStringLiteral("Psalm 1"));
        preview.setText(QStringLiteral("1 Blessed is the man.\n2 But his delight is in the law."));

        preview.setBiblesPath(dir.filePath("missing.sqlite"));
        QVERIFY(preview.ok());
        QVERIFY(preview.warnings().join('\n').contains("Couldn't check that the paste reaches the end of Psalm 1"));
    }

    // Before a paste, the dialog flags nothing and accepts nothing. The exception is a
    // reference it can't read, which it flags at once.
    void beforeAPasteOnlyAnUnreadableReferenceIsAMismatch()
    {
        PassagePastePreview preview;
        preview.setReference(QStringLiteral("John 3:16-17"));
        QVERIFY(preview.verses().isEmpty());
        QVERIFY(preview.mismatches().isEmpty());
        QVERIFY(!preview.ok());

        // Clearing a paste returns the dialog to that state, as when it reopens with no stored text.
        preview.setText(QStringLiteral("16 For God so loved the world.\n17 For God sent not his Son."));
        QVERIFY2(preview.ok(), qPrintable(preview.mismatches().join('\n')));
        preview.setText(QString());
        QVERIFY(preview.verses().isEmpty());
        QVERIFY(preview.mismatches().isEmpty());
        QVERIFY(!preview.ok());

        preview.setReference(QStringLiteral("Ju 3"));
        QCOMPARE(preview.mismatches().size(), 1);
        QVERIFY2(preview.mismatches().first().contains("could be Judges or Jude"), qPrintable(preview.mismatches().first()));
        QVERIFY(!preview.ok());
    }

    // #232 review 8: typing that doesn't change the parse doesn't rebuild the preview.
    void anUnchangedParseIsNotAnnounced()
    {
        PassagePastePreview preview;
        preview.setReference(QStringLiteral("John 3:16"));
        preview.setText(QStringLiteral("16 For God so loved the world."));
        QSignalSpy changed(&preview, &PassagePastePreview::resultChanged);
        preview.setText(QStringLiteral("16 For God so loved the world.\n"));
        QCOMPARE(changed.size(), 0);
        preview.setText(QStringLiteral("16 For God so loved the world, that"));
        QCOMPARE(changed.size(), 1);
    }

    // #444: the reading's stored text, opened unchanged, is parsed against the reference it was
    // pasted for, as the slides parse it. Its repeated verses from an overlapping reference then
    // match after the reference merges. Once the user edits the text, the dialog parses it against
    // the current reference.
    void storedTextIsReadAgainstWhatItWasPastedForUntilEdited()
    {
        const QString stored = QStringLiteral("16 Sixteen.\n17 Seventeen.\n18 Eighteen.\n17 Seventeen.\n18 Eighteen.\n"
                                              "19 Nineteen.\n20 Twenty.");
        PassagePastePreview preview;
        preview.setReference(QStringLiteral("John 3:16-20"));
        preview.setStoredText(stored);
        preview.setStoredFor(QStringLiteral("John 3:16-18; 3:17-20"));
        preview.setText(stored);
        QVERIFY2(preview.ok(), qPrintable(preview.mismatches().join('\n')));
        QCOMPARE(preview.verses().size(), 7);

        preview.setText(stored + QStringLiteral(" Amen."));
        QVERIFY(!preview.ok());
        QVERIFY2(preview.mismatches().join('\n').contains("John 3:17 comes twice in the pasted text."),
                 qPrintable(preview.mismatches().join('\n')));

        // Undoing the edit restores the stored text.
        preview.setText(stored);
        QVERIFY2(preview.ok(), qPrintable(preview.mismatches().join('\n')));

        // A re-import while the dialog is open can leave a reference that no longer names the
        // verses the text was pasted for. The paste would be saved for the new reference, so the
        // dialog checks the text against it.
        preview.setReference(QStringLiteral("John 4:16-20"));
        QVERIFY(!preview.ok());
        preview.setReference(QStringLiteral("John 3:16-20"));
        QVERIFY(preview.ok());

        // With no stored reference, the dialog parses the text against the reading's reference.
        preview.setStoredFor(QString());
        QVERIFY(!preview.ok());
    }
};

QTEST_MAIN(PastePassageDialogTest)
#include "tst_pastepassagedialog.moc"
