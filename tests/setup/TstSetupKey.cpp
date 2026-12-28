// An installer built with a root certificate (CMake UPDRAFT_SETUP_ROOT) refuses every package that nobody of its fleet
// signed. This test links a copy of the setup library compiled with a throwaway one (tests/CMakeLists.txt).
#include "SetupFixture.h"
#include "support/File.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/Trust.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/setup/SetupSession.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <regex>
#include <string>

using namespace updraft;
using namespace updraft::setup;

namespace
{

// test-only: the certificate of this root is compiled into the library under test
const std::string kRootSecret =
    "nlMTt7xMXmA3WVgmIUyaHOKsidbBEzdvjqkHvk0jDGCUhqVxsREo0DtGLq6OgDQ7P8rFZ3ZSp9rX2U2masIygw==";

test::TestFleet::KeyPair rootKey()
{
    const std::string secret = base::Crypto::fromBase64(kRootSecret, base::Crypto::kSecretKeyBytes).value_or("");

    return { secret.substr(32), secret };
}

std::string sha(const std::string& path, std::int64_t* size)
{
    ::updraft::test::File f(path);

    f.open(::updraft::test::File::ReadOnly);

    *size = f.size();

    return std::string(::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(f.readAll())));
}

bool put(const std::string& path, const std::string& data)
{
    ::updraft::test::File f(path);

    return f.open(::updraft::test::File::WriteOnly | ::updraft::test::File::Truncate) &&
           f.write(data) == std::ssize(data);
}

}

class TstSetupKey
{
    ::updraft::test::TempDir m_dir;
    std::string root;
    std::string upkg;
    std::string hash;
    std::int64_t size = 0;

    std::string load(SetupOptions o)
    {
        o.sandbox = root + "/sb";

        SetupSession session(o);
        std::string err;

        return session.load(&err) ? "ok:" + session.packageTrust() : err;
    }

public:
    void initTestCase()
    {
        root = m_dir.path();
        upkg = root + "/hello.upkg";

        std::string why;

        REQUIRE_MESSAGE(buildHelloPackage(upkg, &why), (why).c_str());
        hash = sha(upkg, &size);
        UPDRAFT_COMPARE(Trust::rootKeyInText(SetupOptions::builtInRoot()), rootKey().publicKey);
    }

    void builtInRootIsRequired()
    {
        SetupOptions options;
        options.package = upkg;

        const auto refused = [&](const std::string& part)
        {
            const std::string said = load(options);

            REQUIRE_MESSAGE(base::Text::contains(said, part), said);
        };

        ::updraft::test::File::remove(upkg + ".sig");
        refused("not approved");

        // a --sha256 from the command line is no substitute for a signature
        options.expectedSha256 = hash;
        refused("not approved");
        options.expectedSha256.clear();

        test::TestFleet fleet(rootKey());
        test::TestFleet stranger;
        const std::string pat = fleet.person("pat", { Right::kRelease }, "Pat");
        const std::string sam = fleet.person("sam", { Right::kGrant }, "Sam");

        const auto put = [&](const std::string& sig)
        {
            REQUIRE(::put(upkg + ".sig", sig));
        };

        put(pkg::PackageSignature::sign(hash, size, pat, fleet.carried()));
        UPDRAFT_COMPARE(load(options), std::string("ok:signature"));

        // another root may not take over, not even when the package is signed under it
        const std::string theirs = stranger.person("pat", { Right::kRelease });
        const std::string named = m_dir.path() + "/other.pem";
        const std::string mine = m_dir.path() + "/mine.pem";

        REQUIRE(::put(named, stranger.root.front().pem()));
        REQUIRE(::put(mine, fleet.root.front().pem()));
        options.root = named;
        refused("only trusts its built-in");
        options.root = m_dir.path() + "/none.pem";
        refused("not a root certificate");
        options.root = mine; // naming the built-in one itself is fine
        UPDRAFT_COMPARE(load(options), std::string("ok:signature"));
        options.root.clear();

        put(pkg::PackageSignature::sign(hash, size, theirs, stranger.carried()));
        refused("its trust file is refused");
        put(pkg::PackageSignature::sign(hash, size, theirs,
                                        fleet.carried())); // someone else's key under our trust file
        refused("package signature");
        put(pkg::PackageSignature::sign(hash, size, sam, fleet.carried()));
        refused("Sam may not approve this for every machine");
        put(pkg::PackageSignature::sign(std::string(64, '0'), size, pat, fleet.carried()));
        refused("different package");

        // the same statement signed as anything else is not a package signature
        put(CarriedProof::make(DocumentKind::Release, base::Json().set("sha256", hash).set("size", size).dump(), pat,
                               fleet.carried()));
        refused("package signature");
        put(Signatures::file(DocumentKind::Release, "{\"product\":\"x\"}",
                             pat)); // a .sig as release and policy write them
        refused("not approved");
    }

    // An installer is kept for years: what counts is the day it was signed.
    void anInstallerOutlivesTheCertificate()
    {
        const auto then = base::Time::now() - std::chrono::hours(24 * 900);
        test::TestFleet fleet(rootKey(), then);
        const std::string pat = fleet.person("pat", { Right::kRelease });
        const std::string text = base::Json().set("sha256", hash).set("size", size).dump();
        SetupOptions options;
        options.package = upkg;

        REQUIRE(put(upkg + ".sig", CarriedProof::make(DocumentKind::Package, text, pat, fleet.carried(),
                                                      then + std::chrono::hours(24))));
        UPDRAFT_COMPARE(load(options), std::string("ok:signature"));
        REQUIRE(
            put(upkg + ".sig", CarriedProof::make(DocumentKind::Package, text, pat,
                                                  fleet.carried()))); // today, with a certificate that ended long ago
        REQUIRE(base::Text::contains(load(options), "package signature"));

        // the fleet has another root by now: its signature brings the way there along
        fleet.changeRoot();
        fleet.file.serial = 2;
        REQUIRE(put(upkg + ".sig", CarriedProof::make(DocumentKind::Package, text, pat, fleet.carried(),
                                                      then + std::chrono::hours(24))));
        UPDRAFT_COMPARE(load(options), std::string("ok:signature"));

        auto lost = fleet.carried();

        lost.roots.clear();
        REQUIRE(put(upkg + ".sig",
                    CarriedProof::make(DocumentKind::Package, text, pat, lost, then + std::chrono::hours(24))));
        REQUIRE(base::Text::contains(load(options), "its trust file is refused"));
    }

    void embeddersVouchWithTheManifestHash()
    {
        SetupOptions options;
        options.package = upkg;

        ::updraft::test::File::remove(upkg + ".sig");
        options.trustedSha256 = hash; // the agent: hash from a signed manifest
        UPDRAFT_COMPARE(load(options), std::string("ok:manifest"));
        options.trustedSha256 = std::string(64, '1');
        REQUIRE(::updraft::base::Text::contains(load(options), "approved manifest says"));
    }
};

UPDRAFT_CASE(TstSetupKey, builtInRootIsRequired)
UPDRAFT_CASE(TstSetupKey, anInstallerOutlivesTheCertificate)
UPDRAFT_CASE(TstSetupKey, embeddersVouchWithTheManifestHash)
