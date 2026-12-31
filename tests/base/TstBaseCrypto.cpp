#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/LegacyDigest.h"

#include <string>

using updraft::base::Crypto;

class TstBaseCrypto
{
public:
    void sha256KnownVectors()
    {
        UPDRAFT_COMPARE(Crypto::sha256Hex(""),
                        std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
        UPDRAFT_COMPARE(Crypto::sha256Hex("abc"),
                        std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }

    // RFC 4231, test cases 1, 2 and 6 (a key longer than a block)
    void hmacSha256KnownVectors()
    {
        const auto hex = [](const std::string& data, const std::string& key)
        {
            return Crypto::toHex(Crypto::hmacSha256(data, key));
        };

        UPDRAFT_COMPARE(hex("Hi There", std::string(20, '\x0b')),
                        std::string("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"));
        UPDRAFT_COMPARE(hex("what do ya want for nothing?", "Jefe"),
                        std::string("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
        UPDRAFT_COMPARE(hex("Test Using Larger Than Block-Size Key - Hash Key First", std::string(131, '\xaa')),
                        std::string("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"));
    }

    void base64IsStrict()
    {
        UPDRAFT_COMPARE(Crypto::toBase64("hello"), std::string("aGVsbG8="));
        UPDRAFT_COMPARE(*Crypto::fromBase64(" aGVs\nbG8= ", 5), std::string("hello"));
        UPDRAFT_COMPARE(*Crypto::fromBase64("aGVsbG8", 5), std::string("hello")); // padding optional
        REQUIRE(!Crypto::fromBase64("aGVsbG8=", 4));                              // wrong size
        REQUIRE(!Crypto::fromBase64("aGVs*bG8=", 5));
        REQUIRE(!Crypto::fromBase64("aGVsbG8=x", 5)); // trailing garbage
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

    // RFC 1321 and RFC 3174 vectors.
    void legacyDigests()
    {
        using updraft::base::Crypto;
        using updraft::base::LegacyDigest;

        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::md5("")), std::string("d41d8cd98f00b204e9800998ecf8427e"));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::md5("abc")), std::string("900150983cd24fb0d6963f7d28e17f72"));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::md5(
                            "12345678901234567890123456789012345678901234567890123456789012345678901234567890")),
                        std::string("57edf4a22be3c955ac49da2e2107b67a"));

        const std::string text(1000, 'x');
        LegacyDigest::Md5 pieces;

        for (std::size_t at = 0; at < text.size(); at += 37)
        {
            pieces.add(std::string_view(text).substr(at, 37));
        }

        UPDRAFT_COMPARE(Crypto::toHex(pieces.finish()), Crypto::toHex(LegacyDigest::md5(text)));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::sha1("abc")),
                        std::string("a9993e364706816aba3e25717850c26c9cd0d89d"));
        UPDRAFT_COMPARE(Crypto::toHex(LegacyDigest::sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
                        std::string("84983e441c3bd26ebaae4aa1f95129e5e54670f1"));
    }

    // Every length around the 56 and 64 bytes where the padding changes, as a fingerprint of all the digests.
    void legacyDigestsAtEveryLength()
    {
        using updraft::base::LegacyDigest;
        std::string md5;
        std::string sha1;

        for (int n = 0; n < 300; ++n)
        {
            std::string data;

            for (int i = 0; i < n; ++i)
            {
                data += char((i * 131 + n) & 0xff);
            }

            md5 += LegacyDigest::md5(data);
            sha1 += LegacyDigest::sha1(data);
        }

        UPDRAFT_COMPARE(updraft::base::Crypto::sha256Hex(md5),
                        std::string("253900b5bb958abebf0c25b8f3a1afb13a7690edf401fcf03245a199fcb3cfa2"));
        UPDRAFT_COMPARE(updraft::base::Crypto::sha256Hex(sha1),
                        std::string("195b6b62c5deef2bbca4d8da4060ccc031f0207c5aa858234bfb13f87a4865b6"));
    }
};

UPDRAFT_CASE(TstBaseCrypto, sha256KnownVectors)
UPDRAFT_CASE(TstBaseCrypto, hmacSha256KnownVectors)
UPDRAFT_CASE(TstBaseCrypto, base64IsStrict)
UPDRAFT_CASE(TstBaseCrypto, signAndVerify)
UPDRAFT_CASE(TstBaseCrypto, legacyDigests)
UPDRAFT_CASE(TstBaseCrypto, legacyDigestsAtEveryLength)
