#include "singleinstanceguard.h"
#include <QSignalSpy>
#include <QTest>
#include <QUuid>

// Tests that only one window/instance can exist.
class TestSingleInstance : public QObject
{
    Q_OBJECT
private slots:
    // The second instance is refused and the first one is asked to raise its window.
    void secondInstanceIsRefused();
    // The key differs per user.
    void keyIsPerUser();
};

// Second instance.
void TestSingleInstance::secondInstanceIsRefused()
{
    // short: on macOS the socket lies in the long $TMPDIR, and socket paths may have at most 104 characters
    const QString key = QStringLiteral("ppt-") + QUuid::createUuid().toString(QUuid::Id128).left(8);
    SingleInstanceGuard first(key);
    QVERIFY(first.tryBecomePrimary());
    QSignalSpy raised(&first, &SingleInstanceGuard::anotherInstanceStarted);
    SingleInstanceGuard second(key);
    QVERIFY(!second.tryBecomePrimary());
    QVERIFY(raised.wait(3000));
    SingleInstanceGuard third(key);
    QVERIFY(!third.tryBecomePrimary());
    QVERIFY(raised.count() == 2 || raised.wait(3000));
}

// Per-user key.
void TestSingleInstance::keyIsPerUser()
{
    const QString key = SingleInstanceGuard::keyFor(QStringLiteral("de.hda.pearphotos"));
    QVERIFY(key.startsWith(QStringLiteral("de.hda.pearphotos-")));
    QVERIFY(key.endsWith(QString::fromLocal8Bit(qgetenv("USER"))));
}

QTEST_GUILESS_MAIN(TestSingleInstance)
#include "tst_singleinstance.moc"
