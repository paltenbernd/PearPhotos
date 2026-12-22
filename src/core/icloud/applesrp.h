#ifndef APPLESRP_H
#define APPLESRP_H

#include <QByteArray>
#include <QString>

// The client side of the SRP-6a password check Apple uses for signing in
// to iCloud (idmsa.apple.com, protocols "s2k" and "s2k_fo"): the password
// itself is never sent. Group: RFC 5054 2048 bit, hash: SHA-256, RFC 5054
// padding, no user name in x - the same variant pyicloud uses.
class AppleSrp
{
public:
    // Creates a client with a random secret a (or the given one, for tests).
    explicit AppleSrp(const QByteArray &secretA = QByteArray());

    // The public value A to send to Apple ("a" in /signin/init).
    QByteArray publicA() const;

    // Apple's password key: PBKDF2-SHA256 over SHA-256(password) (hex text for s2k_fo).
    static QByteArray passwordKey(const QString &password, const QByteArray &salt, int iterations,
                                  const QString &protocol);

    // Computes the proofs for Apple's challenge (salt and B from /signin/init).
    // Returns false for an invalid challenge.
    bool processChallenge(const QString &accountName, const QByteArray &passwordKey, const QByteArray &salt,
                          const QByteArray &serverB);

    // The client proof M1 and the expected server proof M2 ("m1", "m2" in /signin/complete).
    QByteArray m1() const;
    QByteArray m2() const;

private:
    QByteArray m_a;
    QByteArray m_A;
    QByteArray m_m1;
    QByteArray m_m2;
};

#endif // APPLESRP_H
