#include "updraft/base/Crypto.h"

#include "updraft/base/LegacyDigest.h"

#include <QCryptographicHash>
#include <QtTest>

using updraft::base::Crypto;

class TstBaseCrypto : public QObject {
    Q_OBJECT
private slots:
    void sha256KnownVectors()
    {
        QCOMPARE(Crypto::sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
        QCOMPARE(Crypto::sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }
    void base64IsStrict()
    {
        QCOMPARE(Crypto::toBase64("hello"), std::string("aGVsbG8="));
        QCOMPARE(*Crypto::fromBase64(" aGVs\nbG8= ", 5), std::string("hello"));
        QCOMPARE(*Crypto::fromBase64("aGVsbG8", 5), std::string("hello"));   // padding optional
        QVERIFY(!Crypto::fromBase64("aGVsbG8=", 4));                         // wrong size
        QVERIFY(!Crypto::fromBase64("aGVs*bG8=", 5));
        QVERIFY(!Crypto::fromBase64("aGVsbG8=x", 5));                        // trailing garbage
    }
    void signAndVerify()
    {
        const auto kp = Crypto::generateKeyPair();
        const std::string sig = Crypto::sign("doc", kp.secretKey);
        QCOMPARE(sig.size(), Crypto::kSignatureBytes);
        QVERIFY(Crypto::verify("doc", sig, kp.publicKey));
        QVERIFY(!Crypto::verify("doc ", sig, kp.publicKey));
        QVERIFY(Crypto::sign("doc", "short").empty());
        QVERIFY(!Crypto::verify("doc", sig.substr(1), kp.publicKey));
    }

    // RFC 1321 and RFC 3174 vectors, then every length around the 56/64-byte padding boundaries against Qt.
    void legacyDigests()
    {
        using updraft::base::Crypto;
        using updraft::base::LegacyDigest;
        QCOMPARE(Crypto::toHex(LegacyDigest::md5("")), std::string("d41d8cd98f00b204e9800998ecf8427e"));
        QCOMPARE(Crypto::toHex(LegacyDigest::md5("abc")), std::string("900150983cd24fb0d6963f7d28e17f72"));
        QCOMPARE(Crypto::toHex(LegacyDigest::md5("12345678901234567890123456789012345678901234567890123456789012345678901234567890")),
                 std::string("57edf4a22be3c955ac49da2e2107b67a"));
        QCOMPARE(Crypto::toHex(LegacyDigest::sha1("abc")), std::string("a9993e364706816aba3e25717850c26c9cd0d89d"));
        QCOMPARE(Crypto::toHex(LegacyDigest::sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
                 std::string("84983e441c3bd26ebaae4aa1f95129e5e54670f1"));
        for (int n = 0; n < 300; ++n) {
            std::string data;
            for (int i = 0; i < n; ++i) data += char((i * 131 + n) & 0xff);
            const QByteArray q = QByteArray::fromStdString(data);
            QCOMPARE(LegacyDigest::md5(data), QCryptographicHash::hash(q, QCryptographicHash::Md5).toStdString());
            QCOMPARE(LegacyDigest::sha1(data), QCryptographicHash::hash(q, QCryptographicHash::Sha1).toStdString());
        }
    }
};

QTEST_APPLESS_MAIN(TstBaseCrypto)
#include "tst_base_crypto.moc"
