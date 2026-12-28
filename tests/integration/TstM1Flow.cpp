// M1 exit criterion: fetch a signed manifest from (fake) GitHub, verify it, then download
// and verify the platform artifact while surviving a dropped connection and a restart.
#include "support/FakeGitHub.h"
#include "support/File.h"
#include "support/MapOps.h"
#include "support/Random.h"
#include "support/SignedWith.h"
#include "support/Spy.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestDownloads.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/Manifest.h"
#include "updraft/state/StateDb.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/transfer/DownloadRequest.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <regex>
#include <string>

using namespace updraft;
using namespace updraft::test;

class TstM1Flow
{
public:
    void signedManifestToVerifiedPackage()
    {
        FakeGitHub gh;

        REQUIRE(gh.start());

        ::updraft::test::TempDir dir;

        const auto keys = ::updraft::base::Crypto::generateKeyPair();
        std::string pkg(2 * 1024 * 1024, '\0');

        ::updraft::test::Random(7).fillRange(reinterpret_cast<std::uint32_t*>(pkg.data()), std::ssize(pkg) / 4);

        const std::string platform = ::updraft::base::Platform::currentPlatformId();
        const std::string assetName = "acme-1.4.2-" + platform + ".upkg";
        const std::string manifest = ::updraft::base::Text::qtArg(
            ::updraft::base::Text::qtArg(::updraft::test::TextOps::args(std::string(R"({
  "product": "acme-app", "version": "1.4.2", "released": "2026-12-01T10:00:00Z",
  "artifacts": [ {"platform": "%1", "asset": "%2", "size": %3, "sha256": "%4"} ]
})"),
                                                                        { platform, assetName }),
                                         std::to_string(pkg.size())),
            ::updraft::base::Crypto::sha256Hex(pkg));

        gh.addAsset("acme", "app", "v1.4.2", assetName, pkg);
        gh.addAsset("acme", "app", "v1.4.2", "manifest.json", manifest);
        gh.addAsset("acme", "app", "v1.4.2", "manifest.json.sig",
                    Signatures::file(DocumentKind::Release, manifest, keys.secretKey));

        GitHubConfig cfg;
        cfg.apiBase = gh.baseUrl().toString();
        cfg.token = "tok";

        TestLoop::install();

        io::CurlHttpClient http(TestLoop::loop());
        GitHubClient client(cfg, http);
        const RepoRef repo{ "acme", "app" };

        const auto start = [&](auto cb)
        {
            client.releaseByTag(repo, "v1.4.2", cb);
        };

        auto rel = await<base::Result<Release>>(start);

        REQUIRE((rel && rel->ok()));

        const ReleaseAsset* mAsset = (*rel)->asset("manifest.json");
        const ReleaseAsset* sAsset = (*rel)->asset("manifest.json.sig");

        REQUIRE((mAsset && sAsset));

        const auto fetchManifest = [&](auto cb)
        {
            client.fetchAsset(*mAsset, cb);
        };

        auto mBytes = await<base::Result<std::string>>(fetchManifest);

        const auto fetchSignature = [&](auto cb)
        {
            client.fetchAsset(*sAsset, cb);
        };

        auto sBytes = await<base::Result<std::string>>(fetchSignature);

        REQUIRE((mBytes && mBytes->ok() && sBytes && sBytes->ok()));

        // Wrong key must be rejected before parsing.
        REQUIRE(!SignedWith::key(::updraft::base::Crypto::generateKeyPair().publicKey, DocumentKind::Release, **mBytes,
                                 **sBytes));
        REQUIRE(!SignedWith::key(keys.publicKey, DocumentKind::Policy, **mBytes,
                                 **sBytes)); // nor as another kind of document
        REQUIRE(SignedWith::key(keys.publicKey, DocumentKind::Release, **mBytes, **sBytes));

        std::string err;
        const auto readManifest = Manifest::fromJson(std::string_view(**mBytes), &err);

        REQUIRE_MESSAGE(readManifest, err.c_str());

        const Artifact* art = readManifest->artifactFor(platform);

        REQUIRE(art);

        const ReleaseAsset* pkgAsset = (*rel)->asset(art->asset);

        REQUIRE(pkgAsset);
        UPDRAFT_COMPARE(pkgAsset->size, art->size);

        // Download: dropped once, then the "daemon" restarts mid-download.
        StateDb db;

        REQUIRE(db.open(dir.filePath("state.db")));
        gh.dropDlAfter = 512 * 1024;
        gh.dropDlTimes = 2;

        DownloadRequest dr;
        dr.request = client.assetDownloadRequest(pkgAsset->apiUrl);
        dr.destPath = dir.filePath("cache/" + art->asset);
        dr.expectedSize = art->size;
        dr.expectedSha256 = art->sha256;

        int id = 0;

        {
            TestDownloads first(&db);
            DownloadManager::Options options;
            options.baseRetryDelayMs = 10;
            options.maxAttempts = 2; // first drop -> retry with Range, second drop -> give up

            first.setOptions(options);

            ::updraft::test::Spy failed(&first, &TestDownloads::failed);

            id = first.enqueue(dr);
            REQUIRE(failed.wait(15000));
        }

        UPDRAFT_COMPARE(db.download(id)->received, 1024 * 1024);

        TestDownloads second(&db);
        DownloadManager::Options options;
        options.baseRetryDelayMs = 10;

        second.setOptions(options);

        const auto requestFactory = [&client](const std::string& u)
        {
            return client.assetDownloadRequest(u);
        };

        second.setRequestFactory(requestFactory);

        ::updraft::test::Spy done(&second, &TestDownloads::finished);

        REQUIRE(second.resume(id));
        REQUIRE(done.wait(15000));

        ::updraft::test::File f(dr.destPath);

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(::updraft::base::Crypto::sha256Hex(f.readAll()), art->sha256);

        const auto dls = gh.requestsMatching("/dl/" + std::to_string(pkgAsset->id));

        UPDRAFT_COMPARE(dls.size(), 3);
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(dls[1].headers, "range"), std::string("bytes=524288-"));
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(dls[2].headers, "range"), std::string("bytes=1048576-"));

        for (const auto& r : dls)
        {
            REQUIRE(!r.headers.contains("authorization"));
        }

        // Resumed request went back through the API (fresh redirect), with auth.
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(
                            gh.requestsMatching("/repos/acme/app/releases/assets/").back().headers, "authorization"),
                        std::string("Bearer tok"));
    }
};

UPDRAFT_CASE(TstM1Flow, signedManifestToVerifiedPackage)
