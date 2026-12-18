#include "updraft/base/Crypto.h"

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
};

QTEST_APPLESS_MAIN(TstBaseCrypto)
#include "tst_base_crypto.moc"
