// M6: the publisher side. Unit tests for the policy editor / manifest builder, then the full control-plane loop through
// the real updraftctl binary against the fake GitHub: cert request -> release create -> policy promote (staged) ->
// agent installs -> rollout 100 -> recall -> agent rolls back. Everything the agent consumes was produced by the CLI.
#include "../../libs/ctl/src/HttpSync.h"
#include "../agent/AgentFixture.h"
#include "../agent/Fixture.h"
#include "../agent/TestEngine.h"
#include "CtlResult.h"
#include "support/Dir.h"
#include "support/FakeGitHub.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/JsonOps.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/SignedWith.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "support/Wait.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Process.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/publish/ManifestInput.h"
#include "updraft/publish/PolicyEditor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <regex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

using namespace updraft;

// Manifest parsing with the Qt error type these tests compare against.
static std::optional<Manifest> parseM(std::string_view json, std::string* err = nullptr)
{
    std::string why;
    auto manifest = Manifest::fromJson(json, &why);

    if (err)
    {
        *err = why;
    }

    return manifest;
}

using namespace updraft::publish;

namespace
{

// The fake server lives in this process, so the CLI runs on a worker while our event loop keeps serving.
// It starts through posix_spawn (base::Process), not QProcess's fork(): under ASan on macOS a fork() child can
// inherit the sanitizer's allocation lock held by another thread and abort before it gets to exec.
// stdout and stderr arrive together, in both fields.
CtlResult runCtl(const std::vector<std::string>& args, const ::updraft::base::Environment& env)
{
    updraft::base::Process::Options options;
    options.timeoutMs = 60000;
    options.environment = env; // exactly these variables, as `env -i` gave

#ifdef _WIN32
    // Windows cannot load its socket and crypto providers without SystemRoot
    if (!options.environment->contains("SystemRoot"))
    {
        options.environment->insert("SystemRoot", ::updraft::base::Environment::system().value("SystemRoot"));
    }
#endif

    updraft::base::Process::Outcome r;
    std::atomic<bool> done = false;

    const auto work = [&]
    {
        r = updraft::base::Process::run(UPDRAFTCTL_EXE, args, options);
        done = true;
    };

    std::thread worker(work);

    while (!done)
    {
        ::updraft::test::Wait::pump(std::chrono::milliseconds(10));
    }

    worker.join();

    const std::string text = r.output + r.error;

    return { r.crashed || !r.started ? -1 : r.exitCode, text, text };
}

Policy parsePolicy(std::string_view json)
{
    std::string why;
    const auto policy = Policy::fromJson(json, &why);

    if (!policy)
    {
        ::updraft::test::Log::fatal("policy invalid: %s", why.c_str());
    }

    return *policy;
}

}

class TstPublish
{
    // HttpSync blocks on its own loop; the fake servers answer from this thread's Qt events, so the call runs aside.
    static HttpSync::Reply served(const std::function<HttpSync::Reply()>& call)
    {
        HttpSync::Reply reply;
        std::atomic<bool> done = false;

        const auto work = [&]
        {
            reply = call();
            done = true;
        };

        std::thread worker(work);

        while (!done)
        {
            ::updraft::test::Wait::pump(std::chrono::milliseconds(10));
        }

        worker.join();
        return reply;
    }

public:
    void vendorInstallersAreDescribedHashedAndSigned()
    {
        ::updraft::test::TempDir dir;

        REQUIRE(dir.isValid());

        const ::updraft::base::Crypto::KeyPair kp = ::updraft::base::Crypto::generateKeyPair();
        ::updraft::test::File key(dir.filePath("k.key"));

        REQUIRE(key.open(::updraft::test::File::WriteOnly));
        key.write(::updraft::base::Crypto::toBase64(kp.secretKey));
        key.close();

        const std::string bytes = "#!/bin/sh\nexit 0\n";
        ::updraft::test::File inst(dir.filePath("setup-linux.run"));

        REQUIRE(inst.open(::updraft::test::File::WriteOnly));
        inst.write(bytes);
        inst.close();

        ::updraft::base::Environment env; // the fleet of this test, not the one this computer may know
        ::updraft::test::TestFleet fleet;

        fleet.enter("ci", Account::Kind::Service, { Right::kRelease }, {}, kp);
        fleet.tell(dir.path(), &env);

        auto ctl = runCtl(
        {
            "external", "add", dir.filePath("setup-linux.run"), "--platform", "linux-x64", "--type", "custom", "--arg",
            "--quiet", "--timeout-min", "30", "-o", dir.filePath("a.json")
        },
                          env);

        REQUIRE_MESSAGE(ctl.code == 0, (ctl.err).c_str());
        ctl = runCtl(
        {
            "external", "add", "--url", "https://download.example.org/qt-online-installer.exe", "--platform",
            "windows-x64", "--type", "qtifw", "--sha256", std::string(64, 'a'), "--size", "4096",
            "--license-name", "LGPL-3.0", "--license-url", "https://www.gnu.org/licenses/lgpl-3.0.txt", "-o",
            dir.filePath("b.json")
        },
                     env);
        REQUIRE_MESSAGE(ctl.code == 0, (ctl.err).c_str());

        for (const auto& [file, text, known] :
             {
                 std::tuple("fix.applescript", "tell application \"Finder\" to empty trash\n", true),
                 std::tuple("fix.BAT", "@echo off\r\n", true),
                 std::tuple("compiled.applescript", "FasdUAS 1.101.10", false)
             })
        {
            std::ofstream(dir.filePath(file), std::ios::binary)
                << text << (known ? std::string() : std::string(4, '\0')); // a compiled script is not text
            ctl = runCtl(
                { "external", "add", dir.filePath(file), "--platform", "macosx-ppc", "-o", dir.filePath("s.json") },
                env);
            UPDRAFT_COMPARE(ctl.code == 0, known);
        }

        // archives and disk images are for the old Macs, whose client copies the application out of them
        for (const auto& [file, platform, known] :
             {
                 std::tuple("app.sit", "macos9-ppc", true), std::tuple("app.sit", "macos9-m68k", true),
                 std::tuple("app.sit", "macosx-x86", true), std::tuple("app.dmg", "macosx-ppc", true),
                 std::tuple("app.dmg", "macos9-ppc", false), std::tuple("app.dmg", "windows-x64", false),
                 std::tuple("app.sit", "macos-arm64", false), std::tuple("app.sit", "windows9x-x86", false)
             })
        {
            std::ofstream(dir.filePath(file), std::ios::binary) << "SIT!";
            ctl = runCtl(
                { "external", "add", dir.filePath(file), "--platform", platform, "-o", dir.filePath("s.json") }, env);
            UPDRAFT_COMPARE(ctl.code == 0, known);
            REQUIRE((known || ctl.err.find("can be published for") != std::string::npos));
        }

        // this agent installs from a disk image, once it is one
        for (const auto& [bytes, known, said] :
             {
                 std::tuple(std::string(600, 'x'), false, "does not look like a disk image"),
                 std::tuple("encrcdsa" + std::string(600, 'x'), false, "encrypted"),
                 std::tuple(std::string(600, 'x') + "koly" + std::string(508, '\0'), true, "")
             })
        {
            std::ofstream(dir.filePath("app.dmg"), std::ios::binary) << bytes;
            ctl = runCtl(
            {
                "external", "add", dir.filePath("app.dmg"), "--platform", "macos-arm64", "--signer-team", "ABCDE12345",
                "-o", dir.filePath("s.json")
            },
                         env);
            UPDRAFT_COMPARE(ctl.code == 0, known);
            REQUIRE_MESSAGE(ctl.err.find(said) != std::string::npos, ctl.err.c_str());
        }

        REQUIRE(::updraft::base::Fs::readFile(dir.filePath("s.json"), 4096).value_or("").find("\"dmg\"") !=
                std::string::npos);
        REQUIRE(runCtl(
        {
            "external", "add", dir.filePath("setup-linux.run"), "--platform", "linux-x64", "-o", dir.filePath("c.json")
        },
                       env)
                    .code != 0); // cannot tell the type: asks for --type
        REQUIRE(
            runCtl(
            {
                "external", "add", "--url", "http://plain.example/x.exe", "--platform", "windows-x64", "--type",
                "nsis", "--sha256", std::string(64, 'b'), "--size", "1", "-o", dir.filePath("d.json")
            },
                   env)
                .code == 0); // the spec itself is fine...

        ctl = runCtl(
        {
            "release", "create", "--key", dir.filePath("k.key"), "--product", "vendor-tool", "--version", "2.0.0",
            "--external", dir.filePath("a.json"), "--external", dir.filePath("b.json"), "--out-dir",
            dir.filePath("out"), "--released", "2026-12-18T00:00:00Z"
        },
                     env);
        REQUIRE_MESSAGE(ctl.code == 0, (ctl.err).c_str());

        ::updraft::test::File mf(dir.filePath("out/manifest.json"));

        REQUIRE(mf.open(::updraft::test::File::ReadOnly));

        const std::string json = mf.readAll();
        std::string why;
        const auto parsed = parseM(json, &why);

        REQUIRE_MESSAGE(parsed, (why).c_str());
        UPDRAFT_COMPARE(parsed->product, std::string("vendor-tool"));

        const Artifact* hosted = parsed->artifactFor("linux-x64");
        const Artifact* pinned = parsed->artifactFor("windows-x64");

        REQUIRE((hosted && pinned));
        UPDRAFT_COMPARE(hosted->asset, std::string("setup-linux.run"));
        UPDRAFT_COMPARE(hosted->sha256, ::updraft::base::Crypto::sha256Hex(bytes));
        UPDRAFT_COMPARE(hosted->size, std::int64_t(bytes.size()));
        UPDRAFT_COMPARE(hosted->installer->args, std::vector<std::string>{ "--quiet" });
        UPDRAFT_COMPARE(hosted->installer->timeoutMinutes, 30);
        UPDRAFT_COMPARE(pinned->url, std::string("https://download.example.org/qt-online-installer.exe"));
        UPDRAFT_COMPARE(pinned->installer->license->name, std::string("LGPL-3.0"));

        ::updraft::test::File sig(dir.filePath("out/manifest.json.sig"));

        REQUIRE(sig.open(::updraft::test::File::ReadOnly));
        REQUIRE_MESSAGE(
            ::updraft::test::SignedWith::key(kp.publicKey, DocumentKind::Release, json, std::string(sig.readAll())),
            "the manifest must be signed");

        // in a release with several products it is called after its own
        ctl = runCtl(
        {
            "release", "create", "--key", dir.filePath("k.key"), "--product", "vendor-tool", "--version", "2.0.0",
            "--external", dir.filePath("a.json"), "--shared", "--out-dir", dir.filePath("shared")
        },
                     env);
        REQUIRE_MESSAGE(ctl.code == 0, ctl.err);
        REQUIRE(::updraft::test::FileInfo::exists(dir.filePath("shared/vendor-tool.manifest.json")));
        REQUIRE(::updraft::test::FileInfo::exists(dir.filePath("shared/vendor-tool.manifest.json.sig")));
        REQUIRE(!::updraft::test::FileInfo::exists(dir.filePath("shared/manifest.json")));

        // a plain-http address is refused where the manifest is built, so it can never be published
        ctl = runCtl(
        {
            "release", "create", "--key", dir.filePath("k.key"), "--product", "vendor-tool", "--version", "2.0.0",
            "--external", dir.filePath("d.json"), "--out-dir", dir.filePath("out2")
        },
                     env);
        REQUIRE(ctl.code != 0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(ctl.err, "refused by agents"), (ctl.err).c_str());

        // no product/version for an installer-only release
        ctl = runCtl(
        {
            "release", "create", "--key", dir.filePath("k.key"), "--external", dir.filePath("a.json"), "--out-dir",
            dir.filePath("out3")
        },
                     env);
        REQUIRE(ctl.code != 0);
    }

    // updraftctl's blocking HTTP (measuring vendor downloads): follows a redirect to another host, drops the token on
    // the way, streams the body, and refuses a loop.
    void httpSyncFollowsRedirectsSafely()
    {
        updraft::test::FakeGitHub gh;

        REQUIRE(gh.start());

        const std::string data(300000, 'v');
        const std::int64_t id = gh.addAsset("acme", "tool", "v1", "setup.exe", data);

        gh.rawResponses["/vendor"] = "HTTP/1.1 302 Found\r\nLocation: " + gh.altBaseUrl().toEncoded() + "/dl/" +
                                     std::to_string(id) + "\r\nContent-Length: 0\r\n\r\n";
        gh.rawResponses["/loop"] = "HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n";

        updraft::io::HttpRequest req;
        req.url = (gh.baseUrl().toString() + "/vendor");

        req.setHeader("Authorization", "Bearer secret");

        updraft::base::Sha256 hash;
        std::int64_t size = 0;
        HttpSync::Options options;
        options.followRedirects = true;

        options.onChunk = [&](std::string_view b)
        {
            size += std::int64_t(b.size());
            hash.add(b);
            return true;
        };

        const auto call = [&]
        {
            return HttpSync::run(req, options);
        };

        const HttpSync::Reply reply = served(call);

        REQUIRE_MESSAGE(reply.error.empty(), reply.error.c_str());
        UPDRAFT_COMPARE(reply.status, 200);
        UPDRAFT_COMPARE(size, std::int64_t(data.size()));
        UPDRAFT_COMPARE(hash.finish(), ::updraft::base::Crypto::sha256(data));

        const auto dl = gh.requestsMatching("/dl/");

        UPDRAFT_COMPARE(dl.size(), 1);
        REQUIRE_MESSAGE(!dl[0].headers.contains("authorization"), "token followed the redirect to another origin");

        req.url = (gh.baseUrl().toString() + "/loop");

        const auto followRedirects = [&]
        {
            return HttpSync::run(req, options);
        };

        UPDRAFT_COMPARE(served(followRedirects).error, std::string("too many redirects"));

        // without followRedirects the 302 itself is the answer
        const auto runWithoutOptions = [&]
        {
            return HttpSync::run(req);
        };

        UPDRAFT_COMPARE(served(runWithoutOptions).status, 302);
    }

    void promoteRolloutRecallSemantics()
    {
        const ::updraft::base::Crypto::KeyPair kp = ::updraft::base::Crypto::generateKeyPair();
        auto ed = PolicyEditor::empty();

        UPDRAFT_COMPARE(ed.promote("app", "stable", "1.0.0"), std::string());
        REQUIRE(ed.finish(std::string_view(kp.secretKey), nullptr));
        UPDRAFT_COMPARE(ed.promote("app", "stable", "1.1.0", 10), std::string());
        REQUIRE(ed.warnings().empty()); // previous (1.0.0) exists: no warning

        const auto result = ed.finish(std::string_view(kp.secretKey), nullptr);

        REQUIRE(result);
        UPDRAFT_COMPARE(result->serial, 2);
        REQUIRE_MESSAGE(
            ::updraft::test::SignedWith::key(kp.publicKey, DocumentKind::Policy, result->json, result->signature),
            "signature must verify");

        const Policy pol = parsePolicy(result->json);
        const auto& channel = pol.products.at("app").channels.at("stable");

        UPDRAFT_COMPARE(channel.version.toString(), std::string("1.1.0"));
        UPDRAFT_COMPARE(channel.rolloutPct, 10);
        UPDRAFT_COMPARE(channel.previous->toString(), std::string("1.0.0"));

        // staged rollout: some machines get 1.1.0, the rest stay on 1.0.0; at 100% everybody moves
        int on11 = 0;

        for (int i = 0; i < 400; ++i)
        {
            ResolveContext ctx;
            ctx.product = "app";
            ctx.platform = "linux-x64";
            ctx.machineId = "m" + std::to_string(i);
            ctx.installed = base::Version::parse("1.0.0");

            const auto resolved = pol.resolve(ctx);
            if (resolved.target && resolved.target->toString() == "1.1.0")
            {
                ++on11;
            }
        }

        REQUIRE_MESSAGE((on11 > 10 && on11 < 90), (std::to_string(on11)).c_str());
        UPDRAFT_COMPARE(ed.setRollout("app", "stable", 100), std::string());

        UPDRAFT_COMPARE(ed.recall("app", "1.1.0"), std::string());

        const auto otherResult = ed.finish(std::string_view(kp.secretKey), nullptr);
        const Policy after = parsePolicy(otherResult->json);

        UPDRAFT_COMPARE(after.products.at("app").channels.at("stable").version.toString(), std::string("1.0.0"));
        REQUIRE(after.products.at("app").isRecalled(*base::Version::parse("1.1.0")));

        ResolveContext on;
        on.product = "app";
        on.platform = "linux-x64";
        on.machineId = "m";
        on.installed = base::Version::parse("1.1.0");
        const auto down = after.resolve(on);

        UPDRAFT_COMPARE(down.action, Resolution::Action::Downgrade);
        UPDRAFT_COMPARE(down.target->toString(), std::string("1.0.0"));
        REQUIRE_MESSAGE(!ed.promote("app", "stable", "1.1.0").empty(), "promoting a recalled version must be refused");
        UPDRAFT_COMPARE(ed.unrecall("app", "1.1.0"), std::string());
    }

    void everySigningRenewsAnExpiringPolicy()
    {
        const auto kp = ::updraft::base::Crypto::generateKeyPair();
        const base::TimePoint day = *base::Time::parseIso("2026-12-01T00:00:00Z");
        auto ed = PolicyEditor::empty();

        UPDRAFT_COMPARE(ed.promote("app", "stable", "1.0.0"), std::string());
        UPDRAFT_COMPARE(ed.finish(std::string_view(kp.secretKey), nullptr, day)->expires,
                        std::string("2027-03-01T00:00:00Z")); // a new policy: 90 days
        UPDRAFT_COMPARE(ed.setValidity(0), std::string());

        const auto plain = ed.finish(std::string_view(kp.secretKey), nullptr, day);

        REQUIRE((plain && plain->expires.empty() && !::updraft::base::Text::contains(plain->json, "expires")));
        REQUIRE(!ed.setValidity(-1).empty());
        REQUIRE(!ed.setValidity(3651).empty());
        UPDRAFT_COMPARE(ed.setValidity(30), std::string());

        const auto first = ed.finish(std::string_view(kp.secretKey), nullptr, day);

        UPDRAFT_COMPARE(first->expires, std::string("2026-12-31T00:00:00Z"));
        UPDRAFT_COMPARE(parsePolicy(first->json).format, 1);

        auto later = PolicyEditor::parse(first->json);

        REQUIRE(later);
        UPDRAFT_COMPARE(later->finish(std::string_view(kp.secretKey), nullptr, day + std::chrono::hours(48))->expires,
                        std::string("2027-01-02T00:00:00Z"));
        UPDRAFT_COMPARE(later->setValidity(0), std::string());
        REQUIRE(later->finish(std::string_view(kp.secretKey), nullptr, day)->expires.empty());

        // a date someone wrote by hand stays, and is never signed once it is over
        auto fixed = PolicyEditor::parse(R"({"serial":1,"expires":"2026-12-02T00:00:00Z","products":{}})");
        std::string why;

        REQUIRE(fixed->finish(std::string_view(kp.secretKey), &why, day));
        REQUIRE(!fixed->finish(std::string_view(kp.secretKey), &why, day + std::chrono::hours(48)));
        REQUIRE(::updraft::base::Text::contains(why, "expired"));

        for (const char* bad : { "\"soon\"", "7", "null", "\"2026-12-02T00:00:00\"" })
        {
            REQUIRE_MESSAGE(!Policy::fromJson("{\"serial\":1,\"products\":{},\"expires\":" + std::string(bad) + "}"),
                            bad);
        }
    }

    void editorRefusesBadInput()
    {
        auto ed = PolicyEditor::empty();

        REQUIRE(!ed.promote("app", "stable", "banana").empty());
        REQUIRE(!ed.promote("app", "stable", "1.0.0", 101).empty());
        REQUIRE(!ed.promote("", "stable", "1.0.0").empty());
        REQUIRE(!ed.recall("ghost", "1.0.0").empty());
        UPDRAFT_COMPARE(ed.promote("app", "stable", "1.0.0"), std::string());
        REQUIRE_MESSAGE(!ed.recall("app", "1.0.0").empty(), "channel targets 1.0.0 and has nothing to fall back to");
        UPDRAFT_COMPARE(ed.recall("app", "1.0.0", "0.9.0"), std::string()); // explicit fallback
        REQUIRE(!ed.pin("app", "bogus", "1.0.0").empty());
        REQUIRE(!ed.pin("app", "machine:", "1.0.0").empty());
        UPDRAFT_COMPARE(ed.pin("app", "machine:abc", "0.9.0"), std::string());
        REQUIRE(!ed.unpin("app", "machine:zzz").empty());
        UPDRAFT_COMPARE(ed.unpin("app", "machine:abc"), std::string());
        REQUIRE(!PolicyEditor::parse("{not json"));
        REQUIRE(!PolicyEditor::parse(R"({"serial":1,"products":{"a":{"channels":{"stable":{"version":"x"}}}}})"));

        std::string why;

        REQUIRE(!ed.finish("short-key", &why)); // a bad key is an error, not a silently unsigned policy
        REQUIRE(base::Text::contains(why, "could not be approved"));
    }

    void editorPreservesUnknownFieldsAndRecallWarnsAboutPins()
    {
        const ::updraft::base::Crypto::KeyPair kp = ::updraft::base::Crypto::generateKeyPair();
        auto ed = PolicyEditor::parse(
            R"({"serial":7,"x_note":"keep me","products":{"app":{"channels":{"stable":{"version":"2.0.0","previous":"1.0.0"}},"pins":{"machine:m1":"2.0.0"},"extra":1}}})");

        REQUIRE(ed);
        UPDRAFT_COMPARE(ed->recall("app", "2.0.0"), std::string());
        REQUIRE(base::Text::contains(base::Text::join(ed->warnings(), "\n"), "pin machine:m1"));

        const auto result = ed->finish(std::string_view(kp.secretKey), nullptr);

        UPDRAFT_COMPARE(result->serial, 8);
        REQUIRE((base::Text::contains(result->json, "x_note") && base::Text::contains(result->json, "\"extra\"")));
    }

    void editorWritesScheduleKeysAndOnlyThenMarksTheFormat()
    {
        const ::updraft::base::Crypto::KeyPair kp = ::updraft::base::Crypto::generateKeyPair();
        auto ed = PolicyEditor::parse(R"({"serial":1,"products":{"app":{"channels":{"stable":{"version":"1.0.0"}}}}})");

        REQUIRE(ed);

        // a plain policy stays format 1: older agents read it
        REQUIRE(!::updraft::test::JsonOps::parse(ed->finish(std::string_view(kp.secretKey), nullptr)->json)
                     .contains("format"));
        UPDRAFT_COMPARE(ed->promote("app", "stable", "2.0.0", 10), std::string());

        PolicyEditor::ChannelOptions options;
        options.installAt = std::string("2099-12-20T02:00:00Z");
        options.predownload = true;
        options.next = std::string("2.1.0");
        options.forceAfterHours = 72;

        UPDRAFT_COMPARE(ed->setChannelOptions("app", "stable", options), std::string());
        UPDRAFT_COMPARE(
            ed->setSchedule("app", "lab",
                            ::updraft::test::JsonOps::object(
                                { { "days", ::updraft::test::JsonOps::array({ "sat" }) }, { "at", "03:00" } })),
            std::string());

        auto result = ed->finish(std::string_view(kp.secretKey), nullptr);

        REQUIRE(result);

        const Policy pol = parsePolicy(result->json);

        UPDRAFT_COMPARE(pol.format, 2);

        const ChannelTarget& target = pol.products.at("app").channels.at("stable");

        REQUIRE((target.installAt && target.predownload && target.next && target.forceAfterHours == 72));
        REQUIRE(pol.products.at("app").schedules.count("host-group:lab"));

        // promoting the next version drops the old version's date and the announcement it just fulfilled
        UPDRAFT_COMPARE(ed->promote("app", "stable", "2.1.0", 100), std::string());
        result = ed->finish(std::string_view(kp.secretKey), nullptr);

        const Policy pol1 = parsePolicy(result->json);
        const ChannelTarget& t2 = pol1.products.at("app").channels.at("stable");

        REQUIRE((!t2.installAt && !t2.next && t2.predownload));

        // removing everything new returns it to format 1
        PolicyEditor::ChannelOptions off;
        off.predownload = false;

        UPDRAFT_COMPARE(ed->setChannelOptions("app", "stable", off), std::string());
        UPDRAFT_COMPARE(ed->clearSchedule("app", "lab"), std::string());
        REQUIRE(!::updraft::test::JsonOps::parse(ed->finish(std::string_view(kp.secretKey), nullptr)->json)
                     .contains("format"));

        // bad input
        PolicyEditor::ChannelOptions bad;
        bad.installAt = std::string("tonight");

        REQUIRE(!ed->setChannelOptions("app", "stable", bad).empty());
        bad = {};
        bad.next = std::string("x");
        REQUIRE(!ed->setChannelOptions("app", "stable", bad).empty());
        REQUIRE(!ed->setChannelOptions("app", "nochannel", off).empty());
        REQUIRE(!ed->setSchedule("app", "", ::updraft::test::JsonOps::object({ { "at", "03:00" } })).empty());
        REQUIRE(!ed->setSchedule("app", "lab", ::updraft::test::JsonOps::object({ { "at", "nope" } })).empty());
        REQUIRE(!ed->clearSchedule("app", "lab").empty());
    }

    void manifestBuilderValidatesAndApproves()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto lin = fixture.makePackage("1.0.0", { { "a", "x" } }, &why, "linux-x64");
        const auto mac = fixture.makePackage("1.0.0", { { "a", "x" } }, &why, "macos-arm64");
        const auto other = fixture.makePackage("2.0.0", { { "a", "x" } }, &why, "windows-x64");

        REQUIRE_MESSAGE((!lin.pkg.empty() && !mac.pkg.empty() && !other.pkg.empty()), (why).c_str());

        ManifestInput in;
        in.packages = { lin.path, mac.path };
        in.released = "2026-12-01T10:00:00Z";
        in.upgradeFrom = ">=0.9.0";
        const auto ok = ManifestBuilder::build(in, std::string_view(fixture.keys.secretKey));

        REQUIRE_MESSAGE(ok, (ok ? "" : ok.error().message.c_str()));
        REQUIRE(
            ::updraft::test::SignedWith::key(fixture.keys.publicKey, DocumentKind::Release, ok->json, ok->signature));

        const auto parsed = parseM(ok->json, &why);

        REQUIRE_MESSAGE(parsed, (why).c_str());
        UPDRAFT_COMPARE(parsed->artifacts.size(), 2);
        REQUIRE(parsed->artifactFor("macos-arm64"));
        UPDRAFT_COMPARE(parsed->artifacts[0].sha256, ::updraft::base::Crypto::sha256Hex(lin.pkg));

        // reproducible: same inputs, same bytes
        UPDRAFT_COMPARE(ManifestBuilder::build(in, std::string_view(fixture.keys.secretKey))->json, ok->json);

        // mixed versions, duplicates and empty input are refused
        in.packages = { lin.path, other.path };
        REQUIRE(!ManifestBuilder::build(in, std::string_view(fixture.keys.secretKey)));
        in.packages = { lin.path, lin.path };
        REQUIRE(!ManifestBuilder::build(in, std::string_view(fixture.keys.secretKey)));
        in.packages = {};
        REQUIRE(!ManifestBuilder::build(in, std::string_view(fixture.keys.secretKey)));
        in.packages = { lin.path };
        in.upgradeFrom = "not-a-range";
        REQUIRE_MESSAGE(!ManifestBuilder::build(in, std::string_view(fixture.keys.secretKey)),
                        "a manifest agents would reject must not be produced");
    }

    // For what Windows Installer put there: today's Windows, and the client for Windows 2000 to 8.1.
    void anInstallerIsForOneWindows()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto lin = fixture.makePackage("1.0.0", { { "a", "x" } }, &why, "linux-x64");
        const std::string msi = lin.path + ".msi";
        const std::string old = lin.path + "-old.msi";

        REQUIRE((base::Fs::writeFileAtomic(msi, "new") && base::Fs::writeFileAtomic(old, "old")));

        const auto made = [&](const std::string& platform, const std::string& file)
        {
            ManifestInput in;

            in.packages = { lin.path };

            in.windowsInstallers =
            {
                {
                    "windows-x64",
                    msi
                },
                {
                    platform,
                    file
                }
            };

            return ManifestBuilder::build(in, std::string_view(fixture.keys.secretKey));
        };

        const auto both = made("windowsnt-x86", old);

        REQUIRE_MESSAGE(both, (both ? "" : both.error().message));

        const auto parsed = parseM(both->json, &why);

        REQUIRE_MESSAGE(parsed, why);
        REQUIRE((parsed->artifactFor("windows-x64-msi") && parsed->artifactFor("windowsnt-x86-msi")));
        REQUIRE(!made("windows9x-x86", old)); // which has no Windows Installer
        REQUIRE(!made("linux-x64", old));
        REQUIRE(!made("windowsnt-x86", lin.path));
    }

    void cliPublishesAndTheAgentFollowsPolicy()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.gh.requiredToken = "s3cret";

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why);

        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), (why).c_str());

        ::updraft::base::Environment env = ::updraft::base::Environment::system();

        env.insert("GITHUB_TOKEN", "s3cret");

        const std::string api = fixture.gh.baseUrl().toString();
        const std::string keyPrefix = fixture.root + "/signing";
        const std::vector<std::string> common = { "--api", api };

        // the key of an account: its file is private, only the request is shown, and overwriting it is refused
        const std::vector<std::string> ask =
        {
            "cert", "request", "cli", "--key-out", keyPrefix + ".key", "--out", keyPrefix + ".csr"
        };

        const auto kg = runCtl(ask, env);

        UPDRAFT_COMPARE(kg.code, 0);
        REQUIRE(!::updraft::base::Text::contains(
            kg.out, ::updraft::base::Text::trimmed(std::string(readAll(keyPrefix + ".key")))));
#ifndef _WIN32
        UPDRAFT_COMPARE(::updraft::test::FileInfo(keyPrefix + ".key").permissions() &
                            (::updraft::test::File::ReadGroup | ::updraft::test::File::ReadOther |
                             ::updraft::test::File::WriteGroup | ::updraft::test::File::WriteOther),
                        ::updraft::test::File::Permissions());
#endif
        UPDRAFT_COMPARE(runCtl(ask, env).code, 1);

        // what that key signs counts because of its account, and nothing else does
        const std::string made =
            ::updraft::base::Crypto::fromBase64(::updraft::base::Text::trimmed(readAll(keyPrefix + ".key")), 64)
                .value_or("");

        fixture.fleet.file.accounts.clear();
        fixture.fleet.enter("cli", Account::Kind::Person, { Right::kRelease, Right::kPolicy }, "Pat",
                            { made.substr(32), made });
        fixture.publishTrust();
        fixture.fleet.tell(fixture.root, &env);

        // release create: wrong token is a clear failure and uploads nothing
        ::updraft::base::Environment bad = env;

        bad.insert("GITHUB_TOKEN", "wrong");

        auto fail =
            runCtl(::updraft::test::ListOps::concat(std::vector<std::string>
            {
                "release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path
            },
                                                    common),
                   bad);

        UPDRAFT_COMPARE(fail.code, 1);
        REQUIRE_MESSAGE(
            (::updraft::base::Text::contains(fail.err, "401") || ::updraft::base::Text::contains(fail.err, "token")),
            (fail.err).c_str());
        REQUIRE(fixture.gh.assetNames("acme", "app", "v1.0.0").empty());

        // a notes file that is not there is a mistake, not empty notes
        const auto missing =
            runCtl(::updraft::test::ListOps::concat(
                       std::vector<std::string>
                       {
                           "release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--notes-file",
                           fixture.root + "/none.md", v1.path
                       },
                       common),
                   env);

        UPDRAFT_COMPARE(missing.code, 1);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(missing.err, "none.md"), (missing.err).c_str());
        REQUIRE(fixture.gh.assetNames("acme", "app", "v1.0.0").empty());
        REQUIRE(writeFile(fixture.root + "/notes.md", "## What's new\n"));

        for (const auto& v : { std::pair{ std::string("1.0.0"), v1.path }, std::pair{ std::string("2.0.0"), v2.path } })
        {
            const auto ctl = runCtl(
                ::updraft::test::ListOps::concat(std::vector<std::string>
                {
                    "release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--notes-file",
                    fixture.root + "/notes.md", v.second
                },
                                                 common),
                env);

            REQUIRE_MESSAGE(ctl.code == 0, (ctl.err).c_str());
        }

        REQUIRE((std::find(fixture.gh.assetNames("acme", "app", "v1.0.0").begin(),
                           fixture.gh.assetNames("acme", "app", "v1.0.0").end(),
                           "manifest.json.sig") != fixture.gh.assetNames("acme", "app", "v1.0.0").end()));
        UPDRAFT_COMPARE(
            runCtl(::updraft::test::ListOps::concat(std::vector<std::string>
            {
                "release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path
            },
                                                    common),
                   env)
                .code,
            1); // tag exists

        auto promote = [&](const std::vector<std::string>& a)
        {
            return runCtl(
                ::updraft::test::ListOps::concat(
                    ::updraft::test::ListOps::concat(
                        ::updraft::test::ListOps::concat(std::vector<std::string>{ "policy" }, a),
                        std::vector<std::string>{ "--repo", "acme/policy", "--key", keyPrefix + ".key", "--push" }),
                    common),
                env);
        };

        AgentConfig cfg = fixture.config();
        cfg.github.token = "s3cret";
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        auto step = promote({ "promote", "acme-app", "1.0.0" });

        REQUIRE_MESSAGE(step.code == 0, (step.err).c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));

        // staged: 2.0.0 at 0% -> nobody moves; 100% -> everybody does
        step = promote({ "promote", "acme-app", "2.0.0", "--rollout", "0" });
        REQUIRE_MESSAGE(step.code == 0, (step.err).c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        step = promote({ "rollout", "acme-app", "100" });
        REQUIRE_MESSAGE(step.code == 0, (step.err).c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));

        // recall -> automatic downgrade
        step = promote({ "recall", "acme-app", "v2.0.0" });
        REQUIRE_MESSAGE(step.code == 0, (step.err).c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));

        // the person's word went in, so that it holds when a fleet server signs the policy again
        UPDRAFT_COMPARE(parsePolicy(fixture.gh.fileData("acme", "policy", "channels.json")).stepBacks.size(),
                        std::size_t(1));

        // serial increased with every edit and the stored pair verifies with the CLI's own verify command
        UPDRAFT_COMPARE(parsePolicy(fixture.gh.fileData("acme", "policy", "channels.json")).serial,
                        std::int64_t(4)); // promote, promote, rollout, recall
        REQUIRE(writeFile(fixture.root + "/pol/channels.json", fixture.gh.fileData("acme", "policy", "channels.json")));
        REQUIRE(writeFile(fixture.root + "/pol/channels.json.sig",
                          fixture.gh.fileData("acme", "policy", "channels.json.sig")));

        const auto ver = runCtl({ "verify", fixture.root + "/pol/channels.json" }, env);

        REQUIRE_MESSAGE((ver.code == 0 && ::updraft::base::Text::contains(ver.out, "serial 4")),
                        (ver.out + ver.err).c_str());

        // a tampered document does not verify
        REQUIRE(writeFile(fixture.root + "/pol/channels.json",
                          fixture.gh.fileData("acme", "policy", "channels.json") + " "));
        UPDRAFT_COMPARE(runCtl({ "verify", fixture.root + "/pol/channels.json" }, env).code, 1);

        // local (offline) mode: edit a file, then `show`
        const std::string local = fixture.root + "/local/channels.json";

        ::updraft::test::Dir().mkpath(fixture.root + "/local");

        auto lp =
            runCtl({ "policy", "promote", "acme-app", "3.0.0", "--file", local, "--key", keyPrefix + ".key" }, env);

        REQUIRE_MESSAGE(lp.code == 0, (lp.err).c_str());
        REQUIRE(::updraft::test::FileInfo::exists(local + ".sig"));
        REQUIRE(::updraft::base::Text::contains(runCtl({ "policy", "show", "--file", local }, env).out, "3.0.0"));
    }

    void deltaTravelsFromTheCliToTheAgent()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string big(200'000, '\0');

        ::updraft::test::Random rng(9);
        for (char& c : big)
        {
            c = char(rng.bounded(256u));
        }

        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", big } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", big } }, &why);

        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), (why).c_str());

        ::updraft::base::Environment env = ::updraft::base::Environment::system();

        env.insert("GITHUB_TOKEN", "t0k");
        fixture.gh.requiredToken = "t0k";

        const std::vector<std::string> common = { "--api", fixture.gh.baseUrl().toString() };
        const std::string keyPrefix = fixture.root + "/signing";

        UPDRAFT_COMPARE(
            runCtl({ "cert", "request", "cli", "--key-out", keyPrefix + ".key", "--out", keyPrefix + ".csr" }, env)
                .code,
            0);

        // what that key signs counts because of its account, and nothing else does
        const std::string made =
            ::updraft::base::Crypto::fromBase64(::updraft::base::Text::trimmed(readAll(keyPrefix + ".key")), 64)
                .value_or("");

        fixture.fleet.file.accounts.clear();
        fixture.fleet.enter("cli", Account::Kind::Person, { Right::kRelease, Right::kPolicy }, "Pat",
                            { made.substr(32), made });
        fixture.publishTrust();
        fixture.fleet.tell(fixture.root, &env);

        const auto ctl = runCtl({ "delta", v1.path, v2.path, "-o", fixture.root + "/d.udelta", "--level", "5" }, env);

        REQUIRE_MESSAGE(ctl.code == 0, (ctl.err).c_str());
        REQUIRE(::updraft::test::FileInfo(fixture.root + "/d.udelta").size() < std::ssize(v2.pkg) / 5);

        // a delta that does not rebuild a package of the release is refused before anything is uploaded
        UPDRAFT_COMPARE(
            runCtl(::updraft::test::ListOps::concat(
                       std::vector<std::string>
                       {
                           "release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--delta",
                           "1.0.0=" + fixture.root + "/d.udelta", v1.path
                       },
                       common),
                   env)
                .code,
            1);
        REQUIRE(fixture.gh.assetNames("acme", "app", "v1.0.0").empty());

        UPDRAFT_COMPARE(
            runCtl(::updraft::test::ListOps::concat(std::vector<std::string>
            {
                "release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path
            },
                                                    common),
                   env)
                .code,
            0);

        const auto r2 =
            runCtl(::updraft::test::ListOps::concat(
                       std::vector<std::string>
                       {
                           "release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--delta",
                           "1.0.0=" + fixture.root + "/d.udelta", v2.path
                       },
                       common),
                   env);

        REQUIRE_MESSAGE(r2.code == 0, (r2.err).c_str());
        REQUIRE((std::find(fixture.gh.assetNames("acme", "app", "v2.0.0").begin(),
                           fixture.gh.assetNames("acme", "app", "v2.0.0").end(),
                           "d.udelta") != fixture.gh.assetNames("acme", "app", "v2.0.0").end()));

        AgentConfig cfg = fixture.config();
        cfg.github.token = "t0k";
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        auto promote = [&](const std::vector<std::string>& a)
        {
            return runCtl(
                ::updraft::test::ListOps::concat(
                    ::updraft::test::ListOps::concat(
                        ::updraft::test::ListOps::concat(std::vector<std::string>{ "policy" }, a),
                        std::vector<std::string>{ "--repo", "acme/policy", "--key", keyPrefix + ".key", "--push" }),
                    common),
                env);
        };

        REQUIRE(promote({ "promote", "acme-app", "1.0.0" }).code == 0);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(promote({ "promote", "acme-app", "2.0.0" }).code == 0);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));

        bool usedDelta = false;

        for (const auto& v : engine.history(50))
        {
            usedDelta |= ::updraft::base::Text::contains(v["message"].asString(), "rebuilt from a delta");
        }

        REQUIRE(usedDelta);
    }

    // `--delta-last`: the publisher names no file, and the agent still downloads only the difference.
    void deltasAreBuiltFromTheLastReleases()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        ::updraft::test::Random rng(11);

        const auto noise = [&]
        {
            std::string text(200'000, '\0');

            for (char& c : text)
            {
                c = char(rng.bounded(256u));
            }

            return text;
        };

        const std::string big = noise();
        const auto v0 = fixture.makePackage("0.9.0", { { "app.txt", "zero" }, { "big.bin", noise() } },
                                            &why); // shares nothing with 2.0.0
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", big } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", big } }, &why);

        REQUIRE_MESSAGE((!v0.pkg.empty() && !v1.pkg.empty() && !v2.pkg.empty()), why.c_str());

        ::updraft::base::Environment env = ::updraft::base::Environment::system();

        fixture.fleet.tell(fixture.root, &env);
        fixture.staticRoot = fixture.root + "/www";
        fixture.publishTrust();
        REQUIRE(writeFile(fixture.root + "/pub.key", ::updraft::base::Crypto::toBase64(fixture.keys.secretKey)));

        const std::string www = fixture.root + "/www";

        const auto release = [&](std::vector<std::string> more)
        {
            std::vector<std::string> args{ "release", "create", "--key", fixture.root + "/pub.key" };

            args.insert(args.end(), more.begin(), more.end());
            return runCtl(args, env);
        };

        const auto first = release({ "--to", "dir:" + www, "--delta-last", "2", v0.path });

        REQUIRE_MESSAGE((first.code == 0 && ::updraft::base::Text::contains(first.out, "no deltas")),
                        (first.out + first.err).c_str());
        REQUIRE(release({ "--to", "dir:" + www, v1.path }).code == 0);

        const auto promote = [&](const std::string& v)
        {
            return runCtl(
            {
                "policy", "promote", "acme-app", v, "--file", www + "/channels.json", "--key", fixture.root + "/pub.key"
            },
                          env)
                .code;
        };

        REQUIRE(promote("1.0.0") == 0);

        AgentConfig cfg = fixture.config();
        cfg.source.kind = "https";
        cfg.source.url = ::updraft::test::Url::fromLocalFile(www).toString();
        cfg.policyRepo = {};
        cfg.products[0].repo = {};
        TestEngine engine(cfg);
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));

        // what cannot work is refused before anything is written
        UPDRAFT_COMPARE(release({ "--to", "dir:" + www, "--delta-from", v2.path, v1.path }).code,
                        1); // newer than the release
        UPDRAFT_COMPARE(release({ "--to", "dir:" + www, "--delta-from", v2.path, v2.path }).code,
                        1); // the same version
        UPDRAFT_COMPARE(release({ "--to", "dir:" + www, "--delta-last", "0", v2.path }).code, 2);
        UPDRAFT_COMPARE(release({ "--repo", "acme/app", "--delta-last", "1", v2.path }).code, 2);
        UPDRAFT_COMPARE(release({ "--out-dir", fixture.root + "/o", "--delta-from", v1.path, v2.path }).code, 2);
        REQUIRE(!::updraft::test::FileInfo::exists(www + "/releases/acme-app/v2.0.0"));

        const auto currentRelease = release(
        {
            "--to", "dir:" + www, "--delta-last", "5", "--delta-from", v1.path, v2.path
        }); // 1.0.0 named twice: made once

        REQUIRE_MESSAGE(currentRelease.code == 0, currentRelease.err.c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(currentRelease.out, "from 1.0.0 for") &&
                         ::updraft::base::Text::contains(currentRelease.out, "instead of")),
                        currentRelease.out.c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(currentRelease.out, "no delta from 0.9.0"),
                        currentRelease.out.c_str());

        const auto manifest = ::updraft::base::Json::parse(readAll(www + "/releases/acme-app/v2.0.0/manifest.json"))
                                  .value_or(::updraft::base::Json());

        UPDRAFT_COMPARE(manifest["artifacts"].array().at(0)["delta_from"].size(), std::size_t(1));
        REQUIRE(promote("2.0.0") == 0);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));

        bool usedDelta = false;

        for (const auto& v : engine.history(50))
        {
            usedDelta |= ::updraft::base::Text::contains(v["message"].asString(), "rebuilt from a delta");
        }

        REQUIRE(usedDelta);
    }
};

UPDRAFT_CASE(TstPublish, deltasAreBuiltFromTheLastReleases)
UPDRAFT_CASE(TstPublish, vendorInstallersAreDescribedHashedAndSigned)
UPDRAFT_CASE(TstPublish, httpSyncFollowsRedirectsSafely)
UPDRAFT_CASE(TstPublish, promoteRolloutRecallSemantics)
UPDRAFT_CASE(TstPublish, editorRefusesBadInput)
UPDRAFT_CASE(TstPublish, editorPreservesUnknownFieldsAndRecallWarnsAboutPins)
UPDRAFT_CASE(TstPublish, editorWritesScheduleKeysAndOnlyThenMarksTheFormat)
UPDRAFT_CASE(TstPublish, manifestBuilderValidatesAndApproves)
UPDRAFT_CASE(TstPublish, anInstallerIsForOneWindows)
UPDRAFT_CASE(TstPublish, cliPublishesAndTheAgentFollowsPolicy)
UPDRAFT_CASE(TstPublish, deltaTravelsFromTheCliToTheAgent)
UPDRAFT_CASE(TstPublish, everySigningRenewsAnExpiringPolicy)
