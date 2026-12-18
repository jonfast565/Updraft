#include "updraft/core/Crypto.h"
#include "updraft/model/SignedDocument.h"

#include <QtTest>

using namespace updraft;

class TstCrypto : public QObject {
    Q_OBJECT
private slots:
    void signVerifyRoundTrip()
    {
        const auto kp = crypto::generateKeyPair();
        QCOMPARE(kp.publicKey.size(), 32);
        QCOMPARE(kp.secretKey.size(), 64);
        const QByteArray msg = "hello updraft";
        const QByteArray sig = crypto::sign(msg, kp.secretKey);
        QCOMPARE(sig.size(), 64);
        QVERIFY(crypto::verify(msg, sig, kp.publicKey));
    }

    void signedDocumentGood()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray doc = R"({ "serial": 1,  "products": {} })";
        const QByteArray sigFile = signDocument(doc, kp.secretKey);
        QCOMPARE(verifySignedDocument(doc, sigFile, kp.publicKey.toBase64()), QString());
    }

    void signedDocumentTamperedByte()
    {
        const auto kp = crypto::generateKeyPair();
        QByteArray doc = R"({"serial": 1, "products": {}})";
        const QByteArray sigFile = signDocument(doc, kp.secretKey);
        doc[12] = '2';
        QVERIFY(!verifySignedDocument(doc, sigFile, kp.publicKey.toBase64()).isEmpty());
    }

    void signedDocumentWhitespaceChangeFails()
    {
        // Re-serializing JSON must not be "close enough": signatures cover raw bytes.
        const auto kp = crypto::generateKeyPair();
        const QByteArray doc = R"({"serial": 1})";
        const QByteArray sigFile = signDocument(doc, kp.secretKey);
        QVERIFY(!verifySignedDocument(R"({"serial":1})", sigFile, kp.publicKey.toBase64()).isEmpty());
    }

    void signedDocumentWrongKey()
    {
        const auto kp = crypto::generateKeyPair();
        const auto other = crypto::generateKeyPair();
        const QByteArray doc = "{}";
        QVERIFY(!verifySignedDocument(doc, signDocument(doc, kp.secretKey), other.publicKey.toBase64()).isEmpty());
    }

    void malformedInputs()
    {
        const auto kp = crypto::generateKeyPair();
        QVERIFY(!verifySignedDocument("{}", "not base64!!", kp.publicKey.toBase64()).isEmpty());
        QVERIFY(!verifySignedDocument("{}", QByteArray(64, 'A').toBase64(), "short").isEmpty());
        QVERIFY(crypto::sign("x", "too short").isEmpty());
    }

    void sha256Known()
    {
        QCOMPARE(crypto::sha256Hex("abc"),
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }
};

QTEST_GUILESS_MAIN(TstCrypto)
#include "tst_crypto.moc"
