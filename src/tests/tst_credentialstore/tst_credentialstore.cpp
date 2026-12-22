#include "storage/credentialstore.h"
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

// Tests of the encrypted password storage (file backend only - the tests
// never touch the real keyring).
class TestCredentialStore : public QObject
{
    Q_OBJECT
private slots:
    // Passwords survive a new store instance (persistent) and are not stored in clear text.
    void persistsEncrypted();
    // Overwriting and deleting.
    void overwritesAndDeletes();
};

// Persistent and encrypted.
void TestCredentialStore::persistsEncrypted()
{
    QTemporaryDir dir;
    {
        CredentialStore store(false, dir.path());
        QVERIFY(store.savePassword(QStringLiteral("acc1"), QStringLiteral("s3cr3t-P\xC3\xA4ss")));
    }
    CredentialStore reopened(false, dir.path());
    QCOMPARE(reopened.loadPassword(QStringLiteral("acc1")), QStringLiteral("s3cr3t-P\xC3\xA4ss"));
    QFile file(dir.filePath(QStringLiteral("credentials.enc")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray content = file.readAll();
    QVERIFY(!content.contains("s3cr3t"));
    QVERIFY(file.permissions() & QFile::ReadOwner);
    QVERIFY(!(file.permissions() & QFile::ReadOther));
    QVERIFY(reopened.loadPassword(QStringLiteral("unknown")).isEmpty());
}

// Overwrite and delete.
void TestCredentialStore::overwritesAndDeletes()
{
    QTemporaryDir dir;
    CredentialStore store(false, dir.path());
    store.savePassword(QStringLiteral("a"), QStringLiteral("one"));
    store.savePassword(QStringLiteral("b"), QStringLiteral("two"));
    store.savePassword(QStringLiteral("a"), QStringLiteral("three"));
    QCOMPARE(store.loadPassword(QStringLiteral("a")), QStringLiteral("three"));
    store.deletePassword(QStringLiteral("a"));
    QVERIFY(store.loadPassword(QStringLiteral("a")).isEmpty());
    QCOMPARE(store.loadPassword(QStringLiteral("b")), QStringLiteral("two"));
}

QTEST_GUILESS_MAIN(TestCredentialStore)
#include "tst_credentialstore.moc"
