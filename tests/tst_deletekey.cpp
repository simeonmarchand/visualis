#include "ui/deletekey.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtTest>

#include <memory>

namespace {

// A shown window with a clipping list of three rows, each 100 x 20, at the top left.
class Rows : public QObject
{
public:
    Rows()
    {
        window.resize(400, 300);
        list.setParentItem(window.contentItem());
        list.setSize({100, 60});
        list.setClip(true);
        for (int i = 0; i < 3; ++i)
            row[i] = add(QStringLiteral("item:%1").arg(i), i * 20);
        window.show();
    }

    std::unique_ptr<DeleteTarget> add(const QString &key, qreal y)
    {
        auto target = std::make_unique<DeleteTarget>();
        target->setParentItem(&list);
        target->setPosition({0, y});
        target->setSize({100, 20});
        target->setKey(key);
        connect(target.get(), &DeleteTarget::requested, this, [this, key] { deleted << key; });
        connect(target.get(), &DeleteTarget::commandRequested, this,
                [this, key](const QString &command) { ran << command + ' ' + key; });
        return target;
    }

    void pressMouse(Qt::MouseButton button = Qt::LeftButton)
    {
        QTest::mouseClick(&window, button, {}, QPoint(300, 200));
    }

    QQuickWindow window;
    QQuickItem list;
    std::unique_ptr<DeleteTarget> row[3];
    DeleteKey key;
    QStringList deleted;
    QStringList ran;
};

} // namespace

// Tests what the Delete key acts on (#557). Each list that uses the key has a smoke test in the tests
// for its view.
class DeleteKeyTest : public QObject
{
    Q_OBJECT

private slots:
    void deletesThePickedRowOnce()
    {
        Rows rows;
        rows.key.press();
        QVERIFY(rows.deleted.isEmpty());   // nothing picked

        rows.key.pick(rows.row[1].get());
        QCOMPARE(rows.key.picked(), QStringLiteral("item:1"));
        QCOMPARE(rows.key.window(), &rows.window);
        rows.key.press();
        QCOMPARE(rows.deleted, QStringList{"item:1"});
        QVERIFY(rows.key.picked().isEmpty());
        QVERIFY(!rows.key.window());

        rows.key.press();   // the list may show another item there by now
        QCOMPARE(rows.deleted, QStringList{"item:1"});
    }

    void aLaterPickReplacesTheEarlierOne()
    {
        Rows rows;
        rows.key.pick(rows.row[1].get());
        rows.key.pick(rows.row[2].get());
        rows.key.press();
        QCOMPARE(rows.deleted, QStringList{"item:2"});
    }

    void aPressAnywhereInTheWindowForgetsThePick()
    {
        for (const Qt::MouseButton button : {Qt::LeftButton, Qt::RightButton}) {
            Rows rows;
            rows.key.pick(rows.row[1].get());
            QSignalSpy changed(&rows.key, &DeleteKey::pickedChanged);
            rows.pressMouse(button);
            QCOMPARE(changed.size(), 1);
            rows.key.press();
            QVERIFY(rows.deleted.isEmpty());
        }
    }

    // The lists rebuild their rows on every change, so the pick stays after the row that made it is gone.
    void aRebuiltRowKeepsThePick()
    {
        Rows rows;
        rows.key.pick(rows.row[1].get());
        rows.row[1].reset();
        rows.row[1] = rows.add(QStringLiteral("item:1"), 20);
        rows.key.press();
        QCOMPARE(rows.deleted, QStringList{"item:1"});
    }

    void aRowThatIsGoneIsNotDeleted()
    {
        Rows rows;
        rows.key.pick(rows.row[1].get());
        rows.row[1].reset();
        rows.key.press();
        QVERIFY(rows.deleted.isEmpty());
    }

    void aRowOffScreenIsNotDeleted_data()
    {
        QTest::addColumn<QString>("how");
        QTest::addColumn<bool>("deleted");
        QTest::newRow("hidden") << "hidden" << false;
        QTest::newRow("in a hidden list") << "list" << false;
        QTest::newRow("scrolled away") << "scrolled" << false;
        QTest::newRow("scrolled half away") << "half" << true;
        QTest::newRow("outside the window") << "outside" << false;
        QTest::newRow("in a hidden window") << "window" << false;
    }
    void aRowOffScreenIsNotDeleted()
    {
        QFETCH(QString, how);
        QFETCH(bool, deleted);
        Rows rows;
        rows.key.pick(rows.row[1].get());
        if (how == "hidden")
            rows.row[1]->setVisible(false);
        else if (how == "list")
            rows.list.setVisible(false);
        else if (how == "scrolled")
            rows.row[1]->setY(60);
        else if (how == "half")
            rows.row[1]->setY(50);
        else if (how == "outside")
            rows.list.setY(300);
        else
            rows.window.hide();
        rows.key.press();
        QCOMPARE(!rows.deleted.isEmpty(), deleted);
    }

    // A row's target is disabled while the row's own Delete command is disabled.
    void aDisabledRowIsNotDeleted()
    {
        Rows rows;
        rows.row[1]->setEnabled(false);
        rows.key.pick(rows.row[1].get());
        rows.key.press();
        QVERIFY(rows.deleted.isEmpty());

        rows.row[1]->setEnabled(true);
        rows.key.pick(rows.row[1].get());
        rows.list.setEnabled(false);
        rows.key.press();
        QVERIFY(rows.deleted.isEmpty());
    }

    // The same slide can be listed more than once, and only one of its rows may be on screen.
    void aRepeatedRowIsDeletedOnce()
    {
        Rows rows;
        const auto below = rows.add(QStringLiteral("item:1"), 80);
        const auto again = rows.add(QStringLiteral("item:1"), 40);
        rows.key.pick(rows.row[1].get());
        rows.row[1]->setVisible(false);
        rows.key.press();
        QCOMPARE(rows.deleted, QStringList{"item:1"});
    }

    void forgetDropsOnlyThatKindOfPick()
    {
        Rows rows;
        rows.key.pick(rows.row[1].get());
        rows.key.forget(QStringLiteral("slide"));
        QCOMPARE(rows.key.picked(), QStringLiteral("item:1"));
        rows.key.forget(QStringLiteral("item"));
        rows.key.press();
        QVERIFY(rows.deleted.isEmpty());
    }

    void aRowCanBePickedByItsKey()
    {
        Rows rows;
        rows.key.pickKey(QStringLiteral("item:2"), &rows.list);
        rows.key.press();
        QCOMPARE(rows.deleted, QStringList{"item:2"});
    }

    void aTargetWithNoKeyPicksNothing()
    {
        Rows rows;
        rows.key.pick(rows.row[1].get());
        rows.row[2]->setKey({});
        rows.key.pick(rows.row[2].get());
        QVERIFY(rows.key.picked().isEmpty());
        rows.key.press();
        QVERIFY(rows.deleted.isEmpty());
    }

    // The Edit menu's commands (#558) act on the same pick. They keep it, so Copy then Paste needs one click.
    void anotherCommandRunsOnThePickAndKeepsIt()
    {
        Rows rows;
        rows.key.run(QStringLiteral("copy"));
        QVERIFY(rows.ran.isEmpty());   // nothing picked

        rows.key.pick(rows.row[1].get());
        rows.key.run(QStringLiteral("copy"));
        rows.key.run(QStringLiteral("paste"));
        QCOMPARE(rows.ran, (QStringList{"copy item:1", "paste item:1"}));
        QCOMPARE(rows.key.picked(), QStringLiteral("item:1"));
        QVERIFY(rows.deleted.isEmpty());

        rows.row[1]->setEnabled(false);
        rows.key.run(QStringLiteral("copy"));
        rows.row[1]->setEnabled(true);
        rows.row[1]->setY(60);   // scrolled away
        rows.key.run(QStringLiteral("copy"));
        QCOMPARE(rows.ran.size(), 2);
    }
};

QTEST_MAIN(DeleteKeyTest)
#include "tst_deletekey.moc"
