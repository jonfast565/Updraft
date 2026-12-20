#include "updraft/base/Crypto.h"

#include "updraft/base/LegacyDigest.h"

#include <QCryptographicHash>
#include "Test.h"
#include <QtCore>

using updraft::base::Crypto;

class TstBaseCrypto : public QObject {
public:
    void sha256KnownVectors()
    {
        UPDRAFT_COMPARE(Crypto::sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
        UPDRAFT_COMPARE(Crypto::sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }
    void base64IsStrict()
    {
        UPDRAFT_COMPARE(Crypto::toBase64("hello"), std::string("aGVsbG8="));
        UPDRAFT_COMPARE(*Crypto::fromBase64(" aGVs\nbG8= ", 5), std::string("hello"));
        UPDRAFT_COMPARE(*Crypto::fromBase64("aGVsbG8", 5), std::string("hello"));   // padding optional
        REQUIRE(!Crypto::fromBase64("aGVsbG8=", 4));                         // wrong size
        REQUIRE(!Crypto::fromBase64("aGVs*bG8=", 5));
        REQUIRE(!Crypto::fromBase64("aGVsbG8=x", 5));                        // trailing garbage
    }
    void signAndVerify()
    {
        const auto kp = Crypto::generateKeyPair();
        const std::string sig = Crypto::sign("doc", kp.secretKey);
        UPDRAFT_COMPARE(sig.size(), Crypto::kSignatureBytes);
        REQUIRE(Crypto::verify("doc", sig, kp.publicKey));
        REQUIRE(!Crypto::verify("doc ", sig, kp.publicKey));
        REQUIRE(Crypto::sign("doc", "short").empty());
        REQUIRE(!Crypto::verify("doc", sig.substr(1), kp.publicKey));
    }

    // RFC 1321 and RFC 3174 vectors, then every length around the 56/64-byte padding boundaries against Qt.
    void legacyDigests()
    {
        using updraft::base::Crypto;
        using updraft::base::LegacyDigest;
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::md5("")), std::string("d41d8cd98f00b204e9800998ecf8427e"));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::md5("abc")), std::string("900150983cd24fb0d6963f7d28e17f72"));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::md5("12345678901234567890123456789012345678901234567890123456789012345678901234567890")), std::string("57edf4a22be3c955ac49da2e2107b67a"));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::sha1("abc")), std::string("a9993e364706816aba3e25717850c26c9cd0d89d"));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")), std::string("84983e441c3bd26ebaae4aa1f95129e5e54670f1"));
        for (int n = 0; n < 300; ++n) {
            std::string data;
            for (int i = 0; i < n; ++i) data += char((i * 131 + n) & 0xff);
            const QByteArray q = QByteArray::fromStdString(data);
            UPDRAFT_COMPARE(LegacyDigest::md5(data), QCryptographicHash::hash(q, QCryptographicHash::Md5).toStdString());
            UPDRAFT_COMPARE(LegacyDigest::sha1(data), QCryptographicHash::hash(q, QCryptographicHash::Sha1).toStdString());
        }
    }
};

UPDRAFT_CASE(TstBaseCrypto, sha256KnownVectors)
UPDRAFT_CASE(TstBaseCrypto, base64IsStrict)
UPDRAFT_CASE(TstBaseCrypto, signAndVerify)
UPDRAFT_CASE(TstBaseCrypto, legacyDigests)
