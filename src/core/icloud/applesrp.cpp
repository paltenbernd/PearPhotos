#include "applesrp.h"
#include <QCryptographicHash>
#include <memory>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {

// The 2048 bit prime of RFC 5054 (generator 2).
const char kPrime2048[] =
    "AC6BDB41324A9A9BF166DE5E1389582FAF72B6651987EE07FC3192943DB56050A37329CBB4A099ED8193E0757767A13DD52312AB4B03310D"
    "CD7F48A9DA04FD50E8083969EDB767B0CF6095179A163AB3661A05FBD5FAAAE82918A9962F0B93B855F97993EC975EEAA80D740ADBF4FF74"
    "7359D041D5C33EA71D281E446B14773BCA97B43A23FB801676BD207A436C6481F1D2B9078717461A5B9D32E688F87748544523B524B0D57D"
    "5EA77A2775D2ECFA032CFBDBF52FB3786160279004E57AE6AF874E7303CE53299CCC041C7BC308D82A5698F3A8D0C38271AE35F8E9DBFBB6"
    "94B5C803D89F7AE435DE236D525F54759B65E372FCD68EF20FA7111F9E4AFF73";

// Frees an OpenSSL big number.
struct BigNumDeleter
{
    // Frees the number (and clears its memory: it may hold a secret).
    void operator()(BIGNUM *number) const { BN_clear_free(number); }
};

// Frees an OpenSSL big-number scratch context.
struct BigNumContextDeleter
{
    // Frees the context.
    void operator()(BN_CTX *context) const { BN_CTX_free(context); }
};

using BigNum = std::unique_ptr<BIGNUM, BigNumDeleter>;
using BigNumContext = std::unique_ptr<BN_CTX, BigNumContextDeleter>;

// A big number from big-endian bytes.
BigNum fromBytes(const QByteArray &bytes)
{
    return BigNum(BN_bin2bn(reinterpret_cast<const unsigned char *>(bytes.constData()), int(bytes.size()), nullptr));
}

// The big-endian bytes of a number without leading zeros (Python's long_to_bytes).
QByteArray toBytes(const BIGNUM *number)
{
    QByteArray bytes(BN_num_bytes(number), '\0');
    BN_bn2bin(number, reinterpret_cast<unsigned char *>(bytes.data()));
    return bytes;
}

// The bytes of a number, left-padded with zeros to width bytes.
QByteArray padded(const BIGNUM *number, int width)
{
    QByteArray bytes = toBytes(number);
    if (bytes.size() < width)
        bytes.prepend(QByteArray(width - bytes.size(), '\0'));
    return bytes;
}

// SHA-256 of data.
QByteArray sha256(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

// The prime N.
BigNum prime()
{
    BIGNUM *number = nullptr;
    BN_hex2bn(&number, kPrime2048);
    return BigNum(number);
}

// The generator g = 2.
BigNum generator()
{
    BigNum g(BN_new());
    BN_set_word(g.get(), 2);
    return g;
}

} // namespace

// Creates a client with a random (or the given) secret a and computes A = g^a mod N.
AppleSrp::AppleSrp(const QByteArray &secretA)
    : m_a(secretA)
{
    if (m_a.isEmpty()) {
        m_a.resize(256);
        RAND_bytes(reinterpret_cast<unsigned char *>(m_a.data()), int(m_a.size()));
    }
    const BigNumContext context(BN_CTX_new());
    const BigNum n = prime();
    const BigNum g = generator();
    const BigNum a = fromBytes(m_a);
    BigNum bigA(BN_new());
    BN_mod_exp(bigA.get(), g.get(), a.get(), n.get(), context.get());
    m_A = toBytes(bigA.get());
}

// The public value A.
QByteArray AppleSrp::publicA() const
{
    return m_A;
}

// Apple's password key.
QByteArray AppleSrp::passwordKey(const QString &password, const QByteArray &salt, int iterations,
                                 const QString &protocol)
{
    QByteArray digest = sha256(password.toUtf8());
    if (protocol == QLatin1String("s2k_fo"))
        digest = digest.toHex();
    QByteArray key(32, '\0');
    PKCS5_PBKDF2_HMAC(digest.constData(), int(digest.size()), reinterpret_cast<const unsigned char *>(salt.constData()),
                      int(salt.size()), iterations, EVP_sha256(), int(key.size()),
                      reinterpret_cast<unsigned char *>(key.data()));
    return key;
}

// Computes the proofs for Apple's challenge.
bool AppleSrp::processChallenge(const QString &accountName, const QByteArray &passwordKey, const QByteArray &salt,
                                const QByteArray &serverB)
{
    const BigNumContext context(BN_CTX_new());
    const BigNum n = prime();
    const BigNum g = generator();
    const int width = BN_num_bytes(n.get());
    const QByteArray nBytes = toBytes(n.get());

    const BigNum b = fromBytes(serverB);
    BigNum check(BN_new());
    BN_mod(check.get(), b.get(), n.get(), context.get());
    if (BN_is_zero(check.get()))
        return false;

    const BigNum a = fromBytes(m_a);
    const BigNum bigA = fromBytes(m_A);

    // k = H(N | PAD(g)), u = H(PAD(A) | PAD(B))
    const BigNum k = fromBytes(sha256(nBytes + padded(g.get(), width)));
    const BigNum u = fromBytes(sha256(padded(bigA.get(), width) + padded(b.get(), width)));
    if (BN_is_zero(u.get()))
        return false;

    // x = H(s | H(":" | key)) (no user name in x)
    const BigNum x = fromBytes(sha256(salt + sha256(QByteArray(":") + passwordKey)));

    // S = (B - k * g^x) ^ (a + u * x) mod N
    BigNum v(BN_new());
    BN_mod_exp(v.get(), g.get(), x.get(), n.get(), context.get());
    BigNum kv(BN_new());
    BN_mod_mul(kv.get(), k.get(), v.get(), n.get(), context.get());
    BigNum base(BN_new());
    BN_mod_sub(base.get(), b.get(), kv.get(), n.get(), context.get());
    BigNum ux(BN_new());
    BN_mul(ux.get(), u.get(), x.get(), context.get());
    BigNum exponent(BN_new());
    BN_add(exponent.get(), a.get(), ux.get());
    BigNum s(BN_new());
    BN_mod_exp(s.get(), base.get(), exponent.get(), n.get(), context.get());
    const QByteArray key = sha256(toBytes(s.get()));

    // M1 = H(H(N) xor H(PAD(g)) | H(I) | s | A | B | K), M2 = H(A | M1 | K)
    const QByteArray hn = sha256(nBytes);
    const QByteArray hg = sha256(padded(g.get(), width));
    QByteArray hxor(hn.size(), '\0');
    for (int i = 0; i < hn.size(); ++i)
        hxor[i] = char(hn.at(i) ^ hg.at(i));
    m_m1 = sha256(hxor + sha256(accountName.toUtf8()) + salt + m_A + toBytes(b.get()) + key);
    m_m2 = sha256(m_A + m_m1 + key);
    return true;
}

// The client proof M1.
QByteArray AppleSrp::m1() const
{
    return m_m1;
}

// The expected server proof M2.
QByteArray AppleSrp::m2() const
{
    return m_m2;
}
