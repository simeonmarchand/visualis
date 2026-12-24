#include "media/mediasequence.h"

#include <QtTest>

using namespace visualis;

// Tests which file a media playlist moves to (#574), forward or back (#423).
class MediaSequenceTest : public QObject
{
    Q_OBJECT

private slots:
    void goesOnInOrderAndWraps()
    {
        QCOMPARE(next({a, b, c}, a), b);
        QCOMPARE(next({a, b, c}, b), c);
        QCOMPARE(next({a, b, c}, c), a);
        QCOMPARE(next({c, a, b}, c), a);   // the order is the playlist's
    }

    void hasNowhereToGo()
    {
        QCOMPARE(next({a}, a), QUuid());
        QCOMPARE(next({}, a), QUuid());
        QCOMPARE(next({b, c}, a), QUuid());   // the current file isn't in it
        QCOMPARE(next({a, b, c}, a, {b, c}), QUuid());
    }

    void skipsFilesThatCantBeShown()
    {
        QCOMPARE(next({a, b, c}, a, {b}), c);
        QCOMPARE(next({a, b, c}, b, {c}), a);
        QCOMPARE(next({a, b, c}, a, {a}), b);   // whether the current file is usable doesn't matter
    }

    // #423. Previous follows the same rules in the other direction.
    void goesBack()
    {
        QCOMPARE(previous({a, b, c}, c), b);
        QCOMPARE(previous({a, b, c}, a), c);   // wraps
        QCOMPARE(previous({a, b, c}, c, {b}), a);
        QCOMPARE(previous({a, b, c}, a, {b, c}), QUuid());
        QCOMPARE(previous({a}, a), QUuid());
        QCOMPARE(previous({b, c}, a), QUuid());
    }

private:
    static QUuid next(const QList<QUuid> &files, const QUuid &current, const QList<QUuid> &unusable = {})
    {
        return step(SequenceStep::Next, files, current, unusable);
    }
    static QUuid previous(const QList<QUuid> &files, const QUuid &current, const QList<QUuid> &unusable = {})
    {
        return step(SequenceStep::Previous, files, current, unusable);
    }
    static QUuid step(SequenceStep direction, const QList<QUuid> &files, const QUuid &current, const QList<QUuid> &unusable)
    {
        return stepInSequence(files, current, direction, [&](const QUuid &id) { return !unusable.contains(id); });
    }

    const QUuid a = QUuid::createUuid();
    const QUuid b = QUuid::createUuid();
    const QUuid c = QUuid::createUuid();
};

QTEST_GUILESS_MAIN(MediaSequenceTest)
#include "tst_mediasequence.moc"
