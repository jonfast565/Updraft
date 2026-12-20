// An installer built with a publisher key (CMake UPDRAFT_SETUP_PUBLIC_KEY) refuses every package that is not signed by
// it. This test links a copy of the setup library compiled with a throwaway test key (tests/CMakeLists.txt).
#include "SetupFixture.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/setup/SetupSession.h"

#include "Test.h"
#include "Files.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include <cstdint>
#include <iterator>
#include <string>

using namespace updraft;
using namespace updraft::setup;

namespace {
// test-only key pair; the public half is compiled into the library under test
const std::string kPub = "Ji+QHnw81A8CDX2XBhlxfBSW1vgU4Tyx8GjaGG+9QMs=";
const std::string kSecret = "6O0cDX48oB+/FhVvdCdEsW4cDOf5P0y/xuQDyLxW9iUmL5AefDzUDwINfZcGGXF8FJbW+BThPLHwaNoYb71Ayw==";

std::string sha(const std::string &path, std::int64_t *size)
{
    ::updraft::test::File f(path);
    f.open(::updraft::test::File::ReadOnly);
    *size = f.size();
    return std::string(::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(f.readAll())));
}
bool put(const std::string &path, const std::string &data)
{
    ::updraft::test::File f(path);
    return f.open(::updraft::test::File::WriteOnly | ::updraft::test::File::Truncate) && f.write(data) == std::ssize(data);
}
}

class TstSetupKey {
    ::updraft::test::TempDir m_dir;
    std::string root, upkg, hash;
    std::int64_t size = 0;

    std::string load(SetupOptions o)
    {
        o.sandbox = root + "/sb";
        SetupSession s(o);
        std::string err;
        return s.load(&err) ? "ok:" + s.packageTrust() : err;
    }

public:
    void initTestCase()
    {
        root = m_dir.path();
        upkg = root + "/hello.upkg";
        std::string why;
        REQUIRE_MESSAGE(buildHelloPackage(upkg, &why), (why).c_str());
        hash = sha(upkg, &size);
        UPDRAFT_COMPARE(SetupOptions::builtInPublicKey(), kPub);
    }

    void builtInKeyIsRequired()
    {
        SetupOptions o;
        o.package = upkg;
        ::updraft::test::File::remove(upkg + ".sig");
        REQUIRE(::updraft::base::Text::contains(load(o), "not signed"));
        // a --sha256 from the command line is no substitute for a signature
        o.expectedSha256 = hash;
        REQUIRE(::updraft::base::Text::contains(load(o), "not signed"));
        o.expectedSha256.clear();

        REQUIRE(put(upkg + ".sig", std::string(pkg::PackageSignature::sign((hash), size, std::string_view(*::updraft::base::Crypto::fromBase64(kSecret, 64))))));
        UPDRAFT_COMPARE(load(o), std::string("ok:signature"));

        // another key may not take over, not even when the package is signed by it
        const auto other = ::updraft::base::Crypto::generateKeyPair();
        o.publicKey = ::updraft::base::Crypto::toBase64(other.publicKey);
        REQUIRE(::updraft::base::Text::contains(load(o), "only trusts its built-in"));
        o.publicKey = std::string(kPub);                       // naming the built-in key itself is fine
        UPDRAFT_COMPARE(load(o), std::string("ok:signature"));
        o.publicKey.clear();

        REQUIRE(put(upkg + ".sig", std::string(pkg::PackageSignature::sign((hash), size, std::string_view(other.secretKey)))));
        REQUIRE(::updraft::base::Text::contains(load(o), "not valid for the publisher key"));
        REQUIRE(put(upkg + ".sig", std::string(pkg::PackageSignature::sign((std::string(64, '0')), size, std::string_view(*::updraft::base::Crypto::fromBase64(kSecret, 64))))));
        REQUIRE(::updraft::base::Text::contains(load(o), "different package"));
        // a manifest/policy signature by the same key is not a package signature
        const std::string manifest = "{\"product\":\"x\"}";            // a .sig as release/policy write them
        REQUIRE(put(upkg + ".sig", ::updraft::base::Crypto::toBase64(::updraft::base::Crypto::sign(manifest, *::updraft::base::Crypto::fromBase64(kSecret, 64))) + "\n"));
        REQUIRE(::updraft::base::Text::contains(load(o), "not a package signature"));
    }

    void embeddersVouchWithTheManifestHash()
    {
        SetupOptions o;
        o.package = upkg;
        ::updraft::test::File::remove(upkg + ".sig");
        o.trustedSha256 = hash;                                       // the agent: hash from a signed manifest
        UPDRAFT_COMPARE(load(o), std::string("ok:manifest"));
        o.trustedSha256 = std::string(64, '1');
        REQUIRE(::updraft::base::Text::contains(load(o), "signed manifest says"));
    }
};

UPDRAFT_CASE(TstSetupKey, builtInKeyIsRequired)
UPDRAFT_CASE(TstSetupKey, embeddersVouchWithTheManifestHash)
