#include "updraft/core/Crypto.h"
#include "updraft/core/QtText.h"
#include "updraft/model/SignedDocument.h"

#include "Test.h"
#include <QtCore>

using namespace updraft;

class TstCrypto : public QObject {
public:
    void signVerifyRoundTrip()
    {
        const auto kp = crypto::generateKeyPair();
        UPDRAFT_COMPARE(kp.publicKey.size(), 32);
        UPDRAFT_COMPARE(kp.secretKey.size(), 64);
        const QByteArray msg = "hello updraft";
        const QByteArray sig = crypto::sign(msg, kp.secretKey);
        UPDRAFT_COMPARE(sig.size(), 64);
        REQUIRE(crypto::verify(msg, sig, kp.publicKey));
    }

    void signedDocumentGood()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray doc = R"({ "serial": 1,  "products": {} })";
        const QByteArray sigFile = QtBytes::fromStd(SignedDocument::sign(QtBytes::view(doc), QtBytes::view(kp.secretKey)));
        UPDRAFT_COMPARE(QtBytes::text(SignedDocument::verify(QtBytes::view(doc), QtBytes::view(sigFile), QtBytes::view(kp.publicKey.toBase64()))), QString());
    }

    void signedDocumentTamperedByte()
    {
        const auto kp = crypto::generateKeyPair();
        QByteArray doc = R"({"serial": 1, "products": {}})";
        const QByteArray sigFile = QtBytes::fromStd(SignedDocument::sign(QtBytes::view(doc), QtBytes::view(kp.secretKey)));
        doc[12] = '2';
        REQUIRE(!QtBytes::text(SignedDocument::verify(QtBytes::view(doc), QtBytes::view(sigFile), QtBytes::view(kp.publicKey.toBase64()))).isEmpty());
    }

    void signedDocumentWhitespaceChangeFails()
    {
        // Re-serializing JSON must not be "close enough": signatures cover raw bytes.
        const auto kp = crypto::generateKeyPair();
        const QByteArray doc = R"({"serial": 1})";
        const QByteArray sigFile = QtBytes::fromStd(SignedDocument::sign(QtBytes::view(doc), QtBytes::view(kp.secretKey)));
        REQUIRE(!QtBytes::text(SignedDocument::verify(QtBytes::view(R"({"serial":1})"), QtBytes::view(sigFile), QtBytes::view(kp.publicKey.toBase64()))).isEmpty());
    }

    void signedDocumentWrongKey()
    {
        const auto kp = crypto::generateKeyPair();
        const auto other = crypto::generateKeyPair();
        const QByteArray doc = "{}";
        REQUIRE(!QtBytes::text(SignedDocument::verify(QtBytes::view(doc), QtBytes::view(QtBytes::fromStd(SignedDocument::sign(QtBytes::view(doc), QtBytes::view(kp.secretKey)))), QtBytes::view(other.publicKey.toBase64()))).isEmpty());
    }

    void malformedInputs()
    {
        const auto kp = crypto::generateKeyPair();
        REQUIRE(!QtBytes::text(SignedDocument::verify(QtBytes::view("{}"), QtBytes::view("not base64!!"), QtBytes::view(kp.publicKey.toBase64()))).isEmpty());
        REQUIRE(!QtBytes::text(SignedDocument::verify(QtBytes::view("{}"), QtBytes::view(QByteArray(64, 'A').toBase64()), QtBytes::view("short"))).isEmpty());
        REQUIRE(crypto::sign("x", "too short").isEmpty());
    }

    void sha256Known()
    {
        UPDRAFT_COMPARE(crypto::sha256Hex("abc"), QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }
};

UPDRAFT_CASE(TstCrypto, signVerifyRoundTrip)
UPDRAFT_CASE(TstCrypto, signedDocumentGood)
UPDRAFT_CASE(TstCrypto, signedDocumentTamperedByte)
UPDRAFT_CASE(TstCrypto, signedDocumentWhitespaceChangeFails)
UPDRAFT_CASE(TstCrypto, signedDocumentWrongKey)
UPDRAFT_CASE(TstCrypto, malformedInputs)
UPDRAFT_CASE(TstCrypto, sha256Known)
