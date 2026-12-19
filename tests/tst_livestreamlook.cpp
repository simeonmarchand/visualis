#include "output/livestreamlook.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

// Tests for #386, covering what the livestream output draws behind the slide text and whether it
// draws the text. tst_outputs checks that the livestream window draws these.
class LivestreamLookTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup() { QSettings().clear(); }

    // A new install draws the slide text over black, and offers green as the key color.
    void theDefaultIsLyricsOverBlack()
    {
        LivestreamLook look;
        QVERIFY(!look.keyed());
        QVERIFY(look.showsLyrics());
        QCOMPARE(look.keyColor(), QStringLiteral("#00FF00"));
        QCOMPARE(look.backgroundColor(), QStringLiteral("#000000"));
    }

    void keyingDrawsTheKeyColor()
    {
        LivestreamLook look;
        QSignalSpy changed(&look, &LivestreamLook::changed);
        look.setKeyed(true);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(look.backgroundColor(), QStringLiteral("#00FF00"));
        look.setKeyColor("#0000ff");
        QCOMPARE(changed.count(), 2);
        QCOMPARE(look.keyColor(), QStringLiteral("#0000FF"));
        QCOMPARE(look.backgroundColor(), QStringLiteral("#0000FF"));
        look.setKeyed(false);
        QCOMPARE(look.backgroundColor(), QStringLiteral("#000000"));
        QCOMPARE(look.keyColor(), QStringLiteral("#0000FF"));   // kept for the next time it's keyed
    }

    // Setting the current value again emits no change signal, so QML bindings don't loop.
    void settingTheSameValueSignalsNothing()
    {
        LivestreamLook look;
        QSignalSpy changed(&look, &LivestreamLook::changed);
        look.setKeyed(false);
        look.setShowsLyrics(true);
        look.setKeyColor("#00ff00");
        QCOMPARE(changed.count(), 0);
    }

    // The church sets this up once, and a relaunch keeps it.
    void theLookIsKeptForTheNextLaunch()
    {
        {
            LivestreamLook look;
            look.setKeyed(true);
            look.setKeyColor("#123456");
            look.setShowsLyrics(false);
        }
        LivestreamLook later;
        QVERIFY(later.keyed());
        QCOMPARE(later.keyColor(), QStringLiteral("#123456"));
        QVERIFY(!later.showsLyrics());
    }

    // A key color must be a solid "#RRGGBB". Any other value is refused, and the stream stays keyed
    // on the current color.
    void aColorThatIsntHexIsRefused_data()
    {
        QTest::addColumn<QString>("color");
        QTest::newRow("empty") << QString();
        QTest::newRow("name") << QStringLiteral("green");
        QTest::newRow("with alpha") << QStringLiteral("#8000FF00");
        QTest::newRow("short") << QStringLiteral("#0F0");
    }
    void aColorThatIsntHexIsRefused()
    {
        QFETCH(QString, color);
        LivestreamLook look;
        look.setKeyed(true);
        QSignalSpy changed(&look, &LivestreamLook::changed);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("key color"));
        look.setKeyColor(color);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(look.backgroundColor(), QStringLiteral("#00FF00"));
    }

    // If someone edits the saved color by hand into an invalid value, the output draws the default
    // key color instead of a broken one.
    void aBadSavedColorDrawsTheDefault()
    {
        QSettings().setValue("outputs/livestream-look/key-color", "not a color");
        LivestreamLook look;
        QCOMPARE(look.keyColor(), QStringLiteral("#00FF00"));
    }
};

QTEST_MAIN(LivestreamLookTest)
#include "tst_livestreamlook.moc"
