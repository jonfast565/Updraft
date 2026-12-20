#include "updraft/model/SignedDocument.h"

#include "Test.h"
#include "TextOps.h"
#include "updraft/base/Crypto.h"
#include <string>

using namespace updraft;

class TstCrypto {
public:
    void signVerifyRoundTrip()
    {
        const auto kp = ::updraft::base::Crypto::generateKeyPair();
        UPDRAFT_COMPARE(kp.publicKey.size(), 32);
        UPDRAFT_COMPARE(kp.secretKey.size(), 64);
        const std::string msg = "hello updraft";
        const std::string sig = ::updraft::base::Crypto::sign(msg, kp.secretKey);
        UPDRAFT_COMPARE(sig.size(), 64);
        REQUIRE(::updraft::base::Crypto::verify(msg, sig, kp.publicKey));
    }

    void signedDocumentGood()
    {
        const auto kp = ::updraft::base::Crypto::generateKeyPair();
        const std::string doc = R"({ "serial": 1,  "products": {} })";
        const std::string sigFile = std::string(SignedDocument::sign(std::string_view(doc), std::string_view(kp.secretKey)));
        UPDRAFT_COMPARE(std::string(SignedDocument::verify(std::string_view(doc), std::string_view(sigFile), std::string_view(::updraft::test::TextOps::toBase64(kp.publicKey)))), std::string());
    }

    void signedDocumentTamperedByte()
    {
        const auto kp = ::updraft::base::Crypto::generateKeyPair();
        std::string doc = R"({"serial": 1, "products": {}})";
        const std::string sigFile = std::string(SignedDocument::sign(std::string_view(doc), std::string_view(kp.secretKey)));
        doc[12] = '2';
        REQUIRE(!std::string(SignedDocument::verify(std::string_view(doc), std::string_view(sigFile), std::string_view(::updraft::test::TextOps::toBase64(kp.publicKey)))).empty());
    }

    void signedDocumentWhitespaceChangeFails()
    {
        // Re-serializing JSON must not be "close enough": signatures cover raw bytes.
        const auto kp = ::updraft::base::Crypto::generateKeyPair();
        const std::string doc = R"({"serial": 1})";
        const std::string sigFile = std::string(SignedDocument::sign(std::string_view(doc), std::string_view(kp.secretKey)));
        REQUIRE(!std::string(SignedDocument::verify(std::string_view(R"({"serial":1})"), std::string_view(sigFile), std::string_view(::updraft::test::TextOps::toBase64(kp.publicKey)))).empty());
    }

    void signedDocumentWrongKey()
    {
        const auto kp = ::updraft::base::Crypto::generateKeyPair();
        const auto other = ::updraft::base::Crypto::generateKeyPair();
        const std::string doc = "{}";
        REQUIRE(!std::string(SignedDocument::verify(std::string_view(doc), std::string_view(std::string(SignedDocument::sign(std::string_view(doc), std::string_view(kp.secretKey)))), std::string_view(::updraft::test::TextOps::toBase64(other.publicKey)))).empty());
    }

    void malformedInputs()
    {
        const auto kp = ::updraft::base::Crypto::generateKeyPair();
        REQUIRE(!std::string(SignedDocument::verify(std::string_view("{}"), std::string_view("not base64!!"), std::string_view(::updraft::test::TextOps::toBase64(kp.publicKey)))).empty());
        REQUIRE(!std::string(SignedDocument::verify(std::string_view("{}"), std::string_view(::updraft::test::TextOps::toBase64(std::string(64, 'A'))), std::string_view("short"))).empty());
        REQUIRE(::updraft::base::Crypto::sign("x", "too short").empty());
    }

    void sha256Known()
    {
        UPDRAFT_COMPARE(::updraft::base::Crypto::sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }
};

UPDRAFT_CASE(TstCrypto, signVerifyRoundTrip)
UPDRAFT_CASE(TstCrypto, signedDocumentGood)
UPDRAFT_CASE(TstCrypto, signedDocumentTamperedByte)
UPDRAFT_CASE(TstCrypto, signedDocumentWhitespaceChangeFails)
UPDRAFT_CASE(TstCrypto, signedDocumentWrongKey)
UPDRAFT_CASE(TstCrypto, malformedInputs)
UPDRAFT_CASE(TstCrypto, sha256Known)
