#include "support/SignedWith.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"

#include <string>

using namespace updraft;

class TstCrypto
{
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

    static bool genuine(const base::Crypto::KeyPair& kp, const std::string& doc, const std::string& sig,
                        DocumentKind kind = DocumentKind::Policy)
    {
        return test::SignedWith::key(kp.publicKey, kind, doc, sig);
    }

    void signedDocumentGood()
    {
        const auto kp = base::Crypto::generateKeyPair();
        const std::string doc = R"({ "serial": 1,  "products": {} })";

        REQUIRE(genuine(kp, doc, Signatures::file(DocumentKind::Policy, doc, kp.secretKey)));
    }

    void signedDocumentTamperedByte()
    {
        const auto kp = base::Crypto::generateKeyPair();
        std::string doc = R"({"serial": 1, "products": {}})";
        const std::string sig = Signatures::file(DocumentKind::Policy, doc, kp.secretKey);
        doc[12] = '2';

        REQUIRE(!genuine(kp, doc, sig));
    }

    void signedDocumentWhitespaceChangeFails()
    {
        // Re-serializing JSON must not be "close enough": signatures cover raw bytes.
        const auto kp = base::Crypto::generateKeyPair();
        const std::string sig = Signatures::file(DocumentKind::Policy, R"({"serial": 1})", kp.secretKey);

        REQUIRE(!genuine(kp, R"({"serial":1})", sig));
    }

    void signedDocumentWrongKeyOrKind()
    {
        const auto kp = base::Crypto::generateKeyPair();
        const std::string sig = Signatures::file(DocumentKind::Policy, "{}", kp.secretKey);

        REQUIRE((genuine(kp, "{}", sig) && !genuine(base::Crypto::generateKeyPair(), "{}", sig)));

        for (const DocumentKind other :
             { DocumentKind::Trust, DocumentKind::Root, DocumentKind::Release, DocumentKind::Command })
        {
            REQUIRE(!genuine(kp, "{}", sig, other));
        }
    }

    void malformedInputs()
    {
        const auto kp = base::Crypto::generateKeyPair();

        for (const std::string& bad :
             { std::string("not json!!"), test::TextOps::toBase64(std::string(64, 'A')), std::string() })
        {
            REQUIRE(!genuine(kp, "{}", bad));
        }

        REQUIRE(!test::SignedWith::key("short", DocumentKind::Policy, "{}",
                                       Signatures::file(DocumentKind::Policy, "{}", kp.secretKey)));
        REQUIRE(Signatures::file(DocumentKind::Policy, "{}", "too short").empty());
        REQUIRE(base::Crypto::sign("x", "too short").empty());
    }

    void sha256Known()
    {
        UPDRAFT_COMPARE(::updraft::base::Crypto::sha256Hex("abc"),
                        std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }
};

UPDRAFT_CASE(TstCrypto, signVerifyRoundTrip)
UPDRAFT_CASE(TstCrypto, signedDocumentGood)
UPDRAFT_CASE(TstCrypto, signedDocumentTamperedByte)
UPDRAFT_CASE(TstCrypto, signedDocumentWhitespaceChangeFails)
UPDRAFT_CASE(TstCrypto, signedDocumentWrongKeyOrKind)
UPDRAFT_CASE(TstCrypto, malformedInputs)
UPDRAFT_CASE(TstCrypto, sha256Known)
