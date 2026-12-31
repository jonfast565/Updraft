// Vendor installers: the runner (exit codes, timeout, cancel, no shell, hash re-check) and the agent's gates
// (off by default, product and host allow-lists, no credentials to the vendor, failure is reported as a failure).
#include "AgentFixture.h"
#include "EventSpy.h"
#include "ExternalScript.h"
#include "Fixture.h"
#include "support/Dir.h"
#include "support/Env.h"
#include "support/File.h"
#include "support/JsonOps.h"
#include "support/TempDir.h"
#include "TestEngine.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/CodeSign.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using updraft::base::Text;

namespace
{

std::string writeScript(const std::string& path, const std::string& body)
{
    ::updraft::test::File f(path);

    if (!f.open(::updraft::test::File::WriteOnly))
    {
        return {};
    }

    f.write(("#!/bin/sh\n" + body + "\n"));
    f.close();
    ::updraft::test::File::setPermissions(path,
                                          ::updraft::test::File::permissions(path) | ::updraft::test::File::ExeOwner);
    return path;
}

InstallerSpec customSpec(const std::vector<std::string>& args = {})
{
    InstallerSpec spec;
    spec.type = InstallerSpec::Type::Custom;

    for (const std::string& a : args)
    {
        spec.args.push_back(a);
    }

    spec.rebootCodes = { 7 };
    return spec;
}

ExternalScript makeScript(const std::string& dir, const std::string& name, const std::string& body)
{
    ExternalScript script;
    script.path = writeScript(dir + "/" + name, body);
    const std::string bytes = updraft::test::readAll(script.path);
    script.sha = ::updraft::base::Crypto::sha256Hex(bytes);
    script.size = std::ssize(bytes);

    return script;
}

// The manifest for a vendor installer served as a hosted asset or pinned to `url`.
std::string externalManifest(const std::string& version, const ExternalScript& s, const std::string& url,
                             const std::string& asset)
{
    ::updraft::base::Json inst = ::updraft::test::JsonOps::object(
        { { "type", "custom" }, { "args", ::updraft::test::JsonOps::array({ "--go" }) } });
    ::updraft::base::Json art = ::updraft::test::JsonOps::object(
        { { "platform", Fixture::host() }, { "size", double(s.size) }, { "sha256", s.sha }, { "installer", inst } });

    if (url.empty())
    {
        art.set("asset", asset);
    }
    else
    {
        art.set("url", url);
    }

    ::updraft::base::Json m =
        ::updraft::test::JsonOps::object(
        {
            { "product", "acme-app" },
            { "version", version },
            { "released", "2026-12-01T10:00:00Z" },
            { "artifacts", ::updraft::test::JsonOps::array({ art }) }
        });

    return ::updraft::base::Json(m).dump();
}

}

class TstExternal
{
public:
    void exitCodesDecideTheOutcome()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        ::updraft::test::TempDir d;
        const std::atomic<bool> noCancel{ false };
        ExternalInstaller::Host host;
        host.cancel = &noCancel;
        const ExternalScript ok = makeScript(d.path(), "ok.sh", "exit 0");

        REQUIRE(ExternalInstaller::run(customSpec(), ok.path, ok.sha, ok.size, "macos", host).ok);

        const ExternalScript reboot = makeScript(d.path(), "reboot.sh", "exit 7");
        const auto rr = ExternalInstaller::run(customSpec(), reboot.path, reboot.sha, reboot.size, "macos", host);

        REQUIRE((rr.ok && rr.rebootRequired));

        const ExternalScript bad = makeScript(d.path(), "bad.sh", "echo boom; exit 1");
        const auto br = ExternalInstaller::run(customSpec(), bad.path, bad.sha, bad.size, "macos", host);

        REQUIRE(!br.ok);
        REQUIRE_MESSAGE((Text::contains(br.error, "code 1") && Text::contains(br.error, "boom")), br.error.c_str());
    }

    void aChangedFileNeverRuns()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        ::updraft::test::TempDir d;
        const ExternalScript script = makeScript(d.path(), "i.sh", "touch " + d.path() + "/ran");
        ::updraft::test::File f(script.path);

        REQUIRE(f.open(::updraft::test::File::Append));
        f.write("# tampered\n");
        f.close();

        const auto result = ExternalInstaller::run(customSpec(), script.path, script.sha, script.size, "macos", {});

        REQUIRE(!result.ok);
        REQUIRE(Text::contains(result.error, "no longer matches"));
        REQUIRE(!::updraft::test::File::exists(d.path() + "/ran"));
    }

    void argumentsAreNotParsedByAShell()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        ::updraft::test::TempDir d;
        const std::string marker = d.path() + "/pwned";
        const ExternalScript script =
            makeScript(d.path(), "i.sh", "test \"$1\" = '$(touch " + marker + ");`id`;x' || exit 3");
        const auto result = ExternalInstaller::run(customSpec({ "$(touch " + marker + ");`id`;x" }), script.path,
                                                   script.sha, script.size, "macos", {});

        REQUIRE_MESSAGE(result.ok, result.error.c_str());
        REQUIRE(!::updraft::test::File::exists(marker));
    }

    void fileAndRootPlaceholdersAreExpanded()
    {
        InstallerSpec spec;
        spec.type = InstallerSpec::Type::Qtifw;
        spec.root = "/opt/qt";
        std::string why;
        const auto command = ExternalInstaller::command(spec, "/c/qt.run", "linux", &why);

        REQUIRE_MESSAGE(command, why.c_str());
        UPDRAFT_COMPARE(command->program, std::string("/c/qt.run"));

        const auto has = [&](const char* a)
        {
            return std::ranges::find(command->args, a) != command->args.end();
        };

        REQUIRE((has("--accept-licenses") && has("--accept-obligations")));
        REQUIRE(command->args.size() >= 2);
        UPDRAFT_COMPARE(std::vector<std::string>(command->args.end() - 2, command->args.end()),
                        std::vector<std::string>({ "--root", "/opt/qt" }));

        InstallerSpec msi;
        msi.type = InstallerSpec::Type::Msi;

        REQUIRE(!ExternalInstaller::command(msi, "/x.msi", "macos", &why));
        REQUIRE(Text::contains(why, "windows"));

        // Windows Installer opens no path with forward slashes
        const auto windows = ExternalInstaller::command(msi, "C:/state/cache/x.msi", "windows", &why);

        REQUIRE((windows && windows->args.at(1) == "C:\\state\\cache\\x.msi"));
        msi.uninstall.emplace();

        const auto removal = ExternalInstaller::uninstallCommand(msi, "C:/state/cache/x.msi", "windows", &why);

        REQUIRE((removal && removal->args.at(1) == "C:\\state\\cache\\x.msi"));
    }

    void aSlowInstallerIsStopped()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        ::updraft::test::TempDir d;
        const ExternalScript script = makeScript(d.path(), "slow.sh", "sleep 30");
        std::atomic<bool> cancel{ false };
        ExternalInstaller::Host host;
        host.cancel = &cancel;

        const auto work = [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            cancel = true;
        };

        std::thread thread(work);
        const auto result = ExternalInstaller::run(customSpec(), script.path, script.sha, script.size, "macos", host);

        thread.join();
        REQUIRE(!result.ok);
        REQUIRE_MESSAGE(Text::contains(result.error, "cancelled"), result.error.c_str());
    }

    // The cache calls every file .upkg; Apple's installer only takes a package that is called one.
    void aCachedPackageIsRunUnderItsOwnName()
    {
#ifndef __APPLE__
        UPDRAFT_SKIP("macOS packages");
#endif

        ::updraft::test::TempDir d;
        const std::string file = d.path() + "/vendor-1.0.0-macos-arm64.upkg";
        const std::string built = d.path() + "/built.pkg";

        ::updraft::test::Dir().mkpath(d.path() + "/root");
        REQUIRE(base::Process::run("/usr/bin/pkgbuild",
        {
            "--quiet", "--root", d.path() + "/root", "--identifier", "org.example.p", "--version", "1", built
        })
                    .ok());
        std::filesystem::rename(built, file);

        const std::string bytes = updraft::test::readAll(file);
        InstallerSpec spec;
        spec.type = InstallerSpec::Type::Pkg;
        spec.args = { "-pkginfo", "-pkg", "{file}" }; // only reads it: installing needs root
        const auto result = ExternalInstaller::run(spec, file, ::updraft::base::Crypto::sha256Hex(bytes),
                                                   std::ssize(bytes), "macos", {});

        REQUIRE_MESSAGE(result.ok, result.error.c_str());

        std::string why;

        REQUIRE(!ExternalInstaller::verifySigner({ {}, "ABCDE12345" }, file, "macos", &why));
        REQUIRE_MESSAGE(Text::contains(why, "not validly signed"), why.c_str());
    }

    void anUncheckableSignerIsARefusal()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        ::updraft::test::TempDir d;
        const ExternalScript script = makeScript(d.path(), "i.sh", "touch " + d.path() + "/ran");
        InstallerSpec spec = customSpec();

        spec.signer = InstallerSpec::Signer
        {
            "The Vendor",
            "ABCDE12345"
        };

        for (const char* os : { "linux", "windows", "macos" })
        {
            // macOS can check, but this script is not signed
            const auto result = ExternalInstaller::run(spec, script.path, script.sha, script.size, os, {});

            REQUIRE_MESSAGE(!result.ok, os);
        }

        REQUIRE(!::updraft::test::File::exists(d.path() + "/ran"));
        UPDRAFT_COMPARE(mac_apps::CodeSign::teamIdFrom(
                            "Authority=Developer ID Application: Qt Group (L8SZTZ6M2P)\nTeamIdentifier=L8SZTZ6M2P"),
                        std::string("L8SZTZ6M2P"));
        UPDRAFT_COMPARE(mac_apps::CodeSign::teamIdFrom("   1. Developer ID Installer: The Vendor (ABCDE12345)"),
                        std::string("ABCDE12345"));
        REQUIRE(mac_apps::CodeSign::teamIdFrom("nothing here").empty());
    }

    // Windows' own check, on a signed program that comes with Windows 11.
    void windowsSignersAreChecked()
    {
        std::string why;

        REQUIRE(!ExternalInstaller::verifySigner({ "", "ABCDE12345" }, "x.exe", "windows", &why));
        REQUIRE(::updraft::base::Text::contains(why, "subject"));
#ifndef _WIN32
        REQUIRE(!ExternalInstaller::verifySigner({ "The Vendor", "" }, "x.exe", "windows", &why));
        REQUIRE(!why.empty());
#else
        const std::string edge = "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe";

        if (!::updraft::base::Fs::existsAny(edge))
        {
            UPDRAFT_SKIP("no signed program to look at");
        }

        ::updraft::test::TempDir d;

        const auto check = [&](const std::string& file, const std::string& subject)
        {
            return ExternalInstaller::verifySigner({ subject, "" }, file, "windows", &why);
        };

        const bool ok = check(edge, "Microsoft Corporation");

        MESSAGE("signature check: " << (ok ? std::string("passed") : why));
        REQUIRE((ok || ::updraft::base::Text::contains(why, "could not be checked"))); // no way to the CA from here

        if (ok)
        {
            UPDRAFT_COMPARE(why, std::string());

            for (const char* other : { "Microsoft", "microsoft corporation", "The Vendor" })
            {
                REQUIRE_MESSAGE(!check(edge, other), other);
                REQUIRE_MESSAGE(::updraft::base::Text::contains(why, "signed by Microsoft Corporation"), why);
            }
        }

        const std::string changed = d.path() + "/changed.exe";
        const std::string plain = d.path() + "/plain.exe";
        std::error_code ec;

        std::filesystem::copy_file(::updraft::base::Fs::path(edge), ::updraft::base::Fs::path(changed), ec);

        std::fstream io(::updraft::base::Fs::path(changed), std::ios::in | std::ios::out | std::ios::binary);

        io.seekp(8192);
        io.write("changed!", 8);
        io.close();
        REQUIRE(!check(changed, "Microsoft Corporation"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(why, "changed after it was signed"), why);
        REQUIRE(::updraft::base::Fs::writeFileAtomic(plain, "MZ not a program"));
        REQUIRE(!check(plain, "Microsoft Corporation"));
#endif
    }

    void environmentIsScrubbed()
    {
        ::updraft::test::Env::set("DYLD_INSERT_LIBRARIES", "/tmp/evil.dylib");
        ::updraft::test::Env::set("LD_PRELOAD", "/tmp/evil.so");

        const base::Environment env = ExternalInstaller::cleanEnvironment("macos");

        REQUIRE((!env.contains("DYLD_INSERT_LIBRARIES") && !env.contains("LD_PRELOAD")));
        REQUIRE(env.contains("PATH"));
        ::updraft::test::Env::unset("DYLD_INSERT_LIBRARIES");
        ::updraft::test::Env::unset("LD_PRELOAD");
    }

    // The child really gets that environment and nothing else.
    void theInstallerSeesOnlyTheCleanEnvironment()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("POSIX env");
#endif
        ::updraft::test::Env::set("LD_PRELOAD", "e");

        std::vector<std::string> lines;
        ExternalInstaller::Host host;

        host.line = [&](const std::string& l)
        {
            lines.push_back(l);
        };

        InstallerSpec spec = customSpec();
        const auto result = ExternalInstaller::execute({ "/usr/bin/env", {} }, spec, "macos", host);

        ::updraft::test::Env::unset("LD_PRELOAD");
        REQUIRE_MESSAGE(result.ok, result.error.c_str());
        std::ranges::sort(lines);
        UPDRAFT_COMPARE(lines, ExternalInstaller::cleanEnvironment("macos").entries());
    }

    void anAgentRunsNoneWithoutAGrant()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const ExternalScript script = makeScript(f.root, "setup.sh", "touch " + f.root + "/ran; exit 0");
        const std::string text = externalManifest("1.0.0", script, {}, "setup.sh");

        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(script.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", text);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig",
                      std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                   std::string_view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");

        AgentConfig config = f.config();

        {
            // nobody let it in
            TestEngine engine(config);

            {
                std::string err;

                REQUIRE_MESSAGE(engine.start(&err), err.c_str());
            }

            REQUIRE(runUntilIdle(engine));
            REQUIRE(f.installed(engine.db()).empty());
            REQUIRE(!::updraft::test::File::exists(f.root + "/ran"));
        }

        f.offer("acme-app", Fixture::release());

        {
            // let in, but not with a vendor's installer
            TestEngine engine(config);

            {
                std::string err;

                REQUIRE_MESSAGE(engine.start(&err), err.c_str());
            }

            REQUIRE(runUntilIdle(engine));
            REQUIRE(!::updraft::test::File::exists(f.root + "/ran"));
        }

        f.allowVendor();
        config.externalInstallers.enabled = false;

        {
            // this machine's owner has turned them all off
            TestEngine engine(config);

            {
                std::string err;

                REQUIRE_MESSAGE(engine.start(&err), err.c_str());
            }

            REQUIRE(runUntilIdle(engine));
            REQUIRE(!::updraft::test::File::exists(f.root + "/ran"));
        }

        config.externalInstallers.enabled = true;

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(::updraft::test::File::exists(f.root + "/ran"), 5000);
        UPDRAFT_TRY_COMPARE(f.installed(engine.db()), std::string("1.0.0"), 5000);
    }

    // Switched on by whoever owns the machine: the signed release and policy are enough, until somebody takes a grant
    // back.
    void withoutAGrantWhereTheSettingsSaySo()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const auto publish = [](Fixture& x)
        {
            const ExternalScript script = makeScript(x.root, "setup.sh", "touch " + x.root + "/ran; exit 0");
            const std::string text = externalManifest("1.0.0", script, {}, "setup.sh");

            x.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(script.path));
            x.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", text);
            x.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig",
                          std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                       std::string_view(x.keys.secretKey))));
        };

        publish(f);
        f.setPolicy(1, "1.0.0");

        AgentConfig config = f.config();
        config.externalInstallers.withoutGrant = true;
        Grant gone;
        gone.kind = Grant::Kind::Withdrawn;

        f.offer("acme-app", gone);

        {
            TestEngine engine(config);

            {
                std::string err;

                REQUIRE_MESSAGE(engine.start(&err), err.c_str());
            }

            REQUIRE(runUntilIdle(engine));
            REQUIRE(!::updraft::test::File::exists(f.root + "/ran"));
        }

        Fixture other;

        REQUIRE(other.init());
        publish(other);
        other.setPolicy(1, "1.0.0");
        config = other.config();
        config.externalInstallers.withoutGrant = true;

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(::updraft::test::File::exists(other.root + "/ran"), 5000);
        UPDRAFT_TRY_COMPARE(other.installed(engine.db()), std::string("1.0.0"), 5000);
    }

    void aPinnedDownloadStaysOnItsHostAndSendsNoCredentials()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const ExternalScript script = makeScript(f.root + "/", "vendor.sh", "exit 0");

        ::updraft::test::Dir().mkpath(f.root + "/vendor");
        REQUIRE(::updraft::test::File::copy(script.path, f.root + "/vendor/vendor.sh"));

        test::StaticHost vendor(f.root + "/vendor");

        REQUIRE(vendor.start());

        const std::string url = vendor.baseUrl().toString() + "vendor.sh";
        const std::string text = externalManifest("1.0.0", script, url, {});

        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", text);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig",
                      std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                   std::string_view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");

        AgentConfig config = f.config();

        f.allowVendor();

        {
            // the host is not allowed
            TestEngine engine(config);

            {
                std::string err;

                REQUIRE_MESSAGE(engine.start(&err), err.c_str());
            }

            REQUIRE(runUntilIdle(engine));
            REQUIRE(vendor.requests().empty());
        }

        f.allowVendor({ "127.0.0.1" });

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY_COMPARE(f.installed(engine.db()), std::string("1.0.0"), 5000);
        REQUIRE(!vendor.requests().empty());

        for (const auto& r : vendor.requests())
        {
            REQUIRE_MESSAGE(!r.headers.contains("authorization"),
                            "the update source's credentials must never reach the vendor");
        }
    }

    void aLicenceMustBeAcceptedInTheGrant()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const ExternalScript script = makeScript(f.root, "setup.sh", "touch " + f.root + "/ran");
        ::updraft::base::Json o = ::updraft::test::JsonOps::parse(externalManifest("1.0.0", script, {}, "setup.sh"));
        ::updraft::base::Json arts = o["artifacts"];
        ::updraft::base::Json art = arts[0], inst = art["installer"];

        inst.set("license", ::updraft::test::JsonOps::object(
        {
            { "name", "LGPL-3.0" },
            { "text_url", "https://example.org/lgpl.txt" },
            { "sha256", std::string(64, 'a') }
        }));
        art.set("installer", inst);
        o.set("artifacts", ::updraft::test::JsonOps::array({ art }));

        const std::string text = ::updraft::base::Json(o).dump();

        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(script.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", text);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig",
                      std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                   std::string_view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");

        AgentConfig config = f.config();

        f.allowVendor();

        {
            TestEngine engine(config);

            {
                std::string err;

                REQUIRE_MESSAGE(engine.start(&err), err.c_str());
            }

            REQUIRE(runUntilIdle(engine));
            REQUIRE(!::updraft::test::File::exists(f.root + "/ran"));
        }

        {
            // a signed command that accepts the licence is enough, and only for that licence
            TestEngine engine(config);

            {
                std::string err;

                REQUIRE_MESSAGE(engine.start(&err), err.c_str());
            }

            engine.acceptLicense("acme-app", "GPL-2.0");
            REQUIRE(runUntilIdle(engine));
            REQUIRE(!::updraft::test::File::exists(f.root + "/ran"));
            engine.acceptLicense("acme-app", "LGPL-3.0");

            std::string ierr;

            REQUIRE_MESSAGE(engine.install("acme-app", "1.0.0", &ierr),
                            ierr.c_str()); // what a signed install command does
            UPDRAFT_TRY(::updraft::test::File::exists(f.root + "/ran"), 5000);
            ::updraft::test::File::remove(f.root + "/ran");
        }

        f.allowVendor({}, { "LGPL-3.0" });
        config.stateDir = (f.root + "/state2"); // a machine that has not installed it yet

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(::updraft::test::File::exists(f.root + "/ran"), 5000);
    }

    void anAttendedInstallerIsHeldUntilTheUserStartsIt()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const ExternalScript script = makeScript(f.root, "setup.sh", "touch " + f.root + "/ran");
        ::updraft::base::Json o = ::updraft::test::JsonOps::parse(externalManifest("1.0.0", script, {}, "setup.sh"));
        ::updraft::base::Json art = o["artifacts"][0], inst = art["installer"];

        inst.set("attended", true);
        art.set("installer", inst);
        o.set("artifacts", ::updraft::test::JsonOps::array({ art }));

        const std::string text = ::updraft::base::Json(o).dump();

        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(script.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", text);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig",
                      std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                   std::string_view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");

        AgentConfig config = f.config();

        f.allowVendor();

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        EventSpy ev(engine);

        REQUIRE(runUntilIdle(engine));
        REQUIRE(!::updraft::test::File::exists(f.root + "/ran"));
        REQUIRE(f.installed(engine.db()).empty());
        REQUIRE(runUntilIdle(engine)); // a later check neither re-downloads nor announces it again

        int ready = 0;

        for (const auto& a : ev)
        {
            ready += a.name == "updateReady";
        }

        UPDRAFT_COMPARE(ready, 1);

        std::string err;

        REQUIRE(!engine.launchInstaller("acme-app", "9.9.9", &err));
        REQUIRE_MESSAGE(engine.launchInstaller("acme-app", "1.0.0", &err), err.c_str());
        UPDRAFT_TRY(::updraft::test::File::exists(f.root + "/ran"), 5000);
        REQUIRE_MESSAGE(f.installed(engine.db()).empty(),
                        "Updraft cannot see how a vendor GUI ends, so it must not record an install");
    }

    void aSystemAgentNeverStartsAWindow()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        AgentConfig config = f.config();
        config.scope = Scope::System;
        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        std::string err;

        REQUIRE(!engine.launchInstaller("acme-app", {}, &err));
    }

    void aVendorInstallRollsBackByUninstallingThenReinstalling()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const std::string log = f.root + "/log";

        const ExternalScript un = makeScript(f.root, "uninstall.sh", "echo uninstall >> " + log);
        for (const std::string v : { "1.0.0", "2.0.0" })
        {
            const ExternalScript script = makeScript(f.root, "setup-" + v + ".sh", "echo install-" + v + " >> " + log);
            ::updraft::base::Json o =
                ::updraft::test::JsonOps::parse(externalManifest(v, script, {}, "setup-" + v + ".sh"));
            ::updraft::base::Json art = o["artifacts"][0], inst = art["installer"];

            inst.set("uninstall", ::updraft::test::JsonOps::object({ { "program", un.path } }));
            art.set("installer", inst);
            o.set("artifacts", ::updraft::test::JsonOps::array({ art }));

            const std::string text = ::updraft::base::Json(o).dump();

            f.gh.addAsset("acme", "app", "v" + v, "setup-" + v + ".sh", updraft::test::readAll(script.path));
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json", text);
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json.sig",
                          std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                       std::string_view(f.keys.secretKey))));
        }

        AgentConfig config = f.config();

        f.allowVendor();

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(f.installed(engine.db()), std::string("2.0.0"));

        std::string err;

        REQUIRE_MESSAGE(engine.rollback("acme-app", {}, &err), err.c_str());
        UPDRAFT_TRY_COMPARE(f.installed(engine.db()), std::string("1.0.0"), 20000);
        UPDRAFT_COMPARE(updraft::test::readAll(log),
                        std::string("install-1.0.0\ninstall-2.0.0\nuninstall\ninstall-1.0.0\n"));
    }

    void aVendorInstallWithoutAnUninstallCannotBeRolledBack()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        for (const std::string v : { "1.0.0", "2.0.0" })
        {
            const ExternalScript script = makeScript(f.root, "setup-" + v + ".sh", "exit 0");
            const std::string text = externalManifest(v, script, {}, "setup-" + v + ".sh");

            f.gh.addAsset("acme", "app", "v" + v, "setup-" + v + ".sh", updraft::test::readAll(script.path));
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json", text);
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json.sig",
                          std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                       std::string_view(f.keys.secretKey))));
        }

        AgentConfig config = f.config();

        f.allowVendor();

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));

        std::string err;

        REQUIRE(!engine.rollback("acme-app", {}, &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "no way to uninstall"), err.c_str());
        UPDRAFT_COMPARE(f.installed(engine.db()), std::string("2.0.0"));
    }

    void aFailedUninstallLeavesTheInstalledVersionAlone()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const std::string log = f.root + "/log";

        const ExternalScript un = makeScript(f.root, "uninstall.sh", "exit 9");
        for (const std::string v : { "1.0.0", "2.0.0" })
        {
            const ExternalScript script = makeScript(f.root, "setup-" + v + ".sh", "echo install-" + v + " >> " + log);
            ::updraft::base::Json o =
                ::updraft::test::JsonOps::parse(externalManifest(v, script, {}, "setup-" + v + ".sh"));
            ::updraft::base::Json art = o["artifacts"][0], inst = art["installer"];

            inst.set("uninstall", ::updraft::test::JsonOps::object({ { "program", un.path } }));
            art.set("installer", inst);
            o.set("artifacts", ::updraft::test::JsonOps::array({ art }));

            const std::string text = ::updraft::base::Json(o).dump();

            f.gh.addAsset("acme", "app", "v" + v, "setup-" + v + ".sh", updraft::test::readAll(script.path));
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json", text);
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json.sig",
                          std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                       std::string_view(f.keys.secretKey))));
        }

        AgentConfig config = f.config();

        f.allowVendor();

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));

        std::string err;

        REQUIRE_MESSAGE(engine.rollback("acme-app", {}, &err), err.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(f.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(
            updraft::test::readAll(log),
            std::string("install-1.0.0\ninstall-2.0.0\n")); // the old installer never ran over a half-removed one
    }

    void aFailingInstallerIsReportedAsFailed()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("shell-script installers");
#endif

        Fixture f;

        REQUIRE(f.init());

        const ExternalScript script = makeScript(f.root, "setup.sh", "exit 5");
        const std::string text = externalManifest("1.0.0", script, {}, "setup.sh");

        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(script.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", text);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig",
                      std::string(Signatures::file(DocumentKind::Release, std::string_view(text),
                                                   std::string_view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");

        AgentConfig config = f.config();

        f.allowVendor();

        TestEngine engine(config);

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        REQUIRE(runUntilIdle(engine));
        REQUIRE(f.installed(engine.db()).empty());
    }

    // An installer sees the system's own places and nothing that steers what it loads or where it connects.
    void whatAnInstallerSeesOnEachSystem()
    {
        const std::map<std::string, std::string> vars =
        {
            {
                "SystemRoot",
                "C:\\Windows"
            },
            {
                "ProgramData",
                "PD"
            },
            {
                "ProgramFiles(x86)",
                "PF86"
            },
            {
                "LC_ALL",
                "de_DE.UTF-8"
            },
            {
                "TMPDIR",
                "/tmp/x"
            },
            {
                "LD_PRELOAD",
                "e"
            },
            {
                "DYLD_FOO",
                "e"
            },
            {
                "http_proxy",
                "http://u:p@proxy"
            }
        };

        std::map<std::string, std::string> before;

        for (const auto& [name, value] : vars)
        {
            if (updraft::test::Env::isSet(name))
            {
                before[name] = updraft::test::Env::get(name);
            }

            updraft::test::Env::set(name, value);
        }

        const auto sees = [](const char* os)
        {
            const auto list = ExternalInstaller::cleanEnvironment(os).entries();

            return std::set<std::string>(list.begin(), list.end());
        };

        const auto windows = sees("windows");
        const auto mac = sees("macos");
        const auto linux_ = sees("linux");

        for (const auto& [name, value] : vars)
        {
            before.contains(name) ? updraft::test::Env::set(name, before[name]) : updraft::test::Env::unset(name);
        }

        REQUIRE(windows.contains("PATH=C:\\Windows\\System32;C:\\Windows;C:\\Windows\\System32\\Wbem;"
                                 "C:\\Windows\\System32\\WindowsPowerShell\\v1.0"));
        REQUIRE((windows.contains("ProgramData=PD") && windows.contains("ProgramFiles(x86)=PF86")));
        REQUIRE((!windows.contains("LC_ALL=de_DE.UTF-8") && !windows.contains("TMPDIR=/tmp/x")));
#ifndef _WIN32
        REQUIRE(mac == linux_);
        REQUIRE((mac.contains("PATH=/usr/bin:/bin:/usr/sbin:/sbin") && mac.contains("LC_ALL=de_DE.UTF-8") &&
                 mac.contains("TMPDIR=/tmp/x") && !mac.contains("ProgramData=PD")));
#endif

        for (const auto& seen : { windows, mac, linux_ })
        {
            REQUIRE((!seen.contains("LD_PRELOAD=e") && !seen.contains("DYLD_FOO=e") &&
                     !seen.contains("http_proxy=http://u:p@proxy")));
        }
    }
};

UPDRAFT_CASE(TstExternal, exitCodesDecideTheOutcome)
UPDRAFT_CASE(TstExternal, aChangedFileNeverRuns)
UPDRAFT_CASE(TstExternal, argumentsAreNotParsedByAShell)
UPDRAFT_CASE(TstExternal, fileAndRootPlaceholdersAreExpanded)
UPDRAFT_CASE(TstExternal, aSlowInstallerIsStopped)
UPDRAFT_CASE(TstExternal, aCachedPackageIsRunUnderItsOwnName)
UPDRAFT_CASE(TstExternal, anUncheckableSignerIsARefusal)
UPDRAFT_CASE(TstExternal, environmentIsScrubbed)
UPDRAFT_CASE(TstExternal, theInstallerSeesOnlyTheCleanEnvironment)
UPDRAFT_CASE(TstExternal, anAgentRunsNoneWithoutAGrant)
UPDRAFT_CASE(TstExternal, withoutAGrantWhereTheSettingsSaySo)
UPDRAFT_CASE(TstExternal, aPinnedDownloadStaysOnItsHostAndSendsNoCredentials)
UPDRAFT_CASE(TstExternal, aLicenceMustBeAcceptedInTheGrant)
UPDRAFT_CASE(TstExternal, anAttendedInstallerIsHeldUntilTheUserStartsIt)
UPDRAFT_CASE(TstExternal, aSystemAgentNeverStartsAWindow)
UPDRAFT_CASE(TstExternal, aVendorInstallRollsBackByUninstallingThenReinstalling)
UPDRAFT_CASE(TstExternal, aVendorInstallWithoutAnUninstallCannotBeRolledBack)
UPDRAFT_CASE(TstExternal, aFailedUninstallLeavesTheInstalledVersionAlone)
UPDRAFT_CASE(TstExternal, aFailingInstallerIsReportedAsFailed)
UPDRAFT_CASE(TstExternal, windowsSignersAreChecked)
UPDRAFT_CASE(TstExternal, whatAnInstallerSeesOnEachSystem)
