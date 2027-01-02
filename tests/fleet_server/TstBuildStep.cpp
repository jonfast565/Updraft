// An old machine as a step of a build: updraftctl with an access key that may run commands sends the sources, runs a
// script and gets the result, with nobody looking, and reaches nothing but the folder that the machine's owner named.
#include "../../apps/updraft-macosx/src/MacOSXDisks.h"
#include "../legacy/FakeComputer.h"
#include "AutomationBench.h"
#include "support/CtlSession.h"
#include "support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Process.h"

#include <cstdlib>
#include <filesystem>
#include <future>
#include <memory>

using namespace updraft;
using base::Fs;
using base::Json;
using base::Text;
using test::AutomationBench;
using test::OldPc;

class TstBuildStep
{
    struct Bench
    {
        test::TempDir place;
        std::string root = std::filesystem::canonical(place.path()).string();
        std::string builds = root + "/there/builds";
        std::string mine = root + "/mine";
        macosx::MacOSXDisks drives;
        std::unique_ptr<FakeComputer> computer;
        std::unique_ptr<AutomationBench> b;

        std::future<base::Process::Outcome> vm; // a real old system, instead of the one made up here

        explicit Bench(bool folder = true, bool vouched = true)
        {
            REQUIRE((Fs::makeDirs(builds) && Fs::makeDirs(mine)));
            computer = std::make_unique<FakeComputer>(root + "/there");

            const auto give = [this](OldPc& pc)
            {
                pc.m.drives = &drives;
                pc.m.ground = computer.get();
            };

            Json automation = Json().set("enabled", true);

            if (folder)
            {
                automation.set("build_folder", builds);
            }

            b = std::make_unique<AutomationBench>(
                true, vouched,
                Json().set("files", Json().set("enabled", true).set("change", true)).set("automation", automation),
                give);
            b->shelf = root + "/shelf";
            b->maxRequest = 4 << 20;
            b->again();

            if (vouched)
            {
                b->grant({ "command:run-script", "command:file-job", "command:job" });
            }

            setenv("UPDRAFT_ROOT", b->rootFile.c_str(), 1);
        }

        struct Said
        {
            int code;
            std::string out;
            std::string err;
        };

        // updraftctl as a build system runs it, while the old machine asks its server again and again.
        Said ctl(std::vector<std::string> args, const std::string& scopes = "read run")
        {
            test::CtlSession::use(b->accessKey(scopes, "build-" + std::to_string(++m_keys)));
            args.insert(args.begin(), { "fleet", "push", "--automatic", "--reason", "build 12" });
            args.insert(args.end(), { "--machine", b->machine, "--server", b->s->base() });
            b->s->clock += 2;

            auto work = [args]
            {
                return base::Process::run(UPDRAFTCTL_EXE, args);
            };

            auto running = std::async(std::launch::async, std::move(work));

            while (running.wait_for(std::chrono::milliseconds(200)) != std::future_status::ready)
            {
                if (!vm.valid())
                {
                    b->pc.run();
                }
            }

            const auto done = running.get();

            return { done.exitCode, done.output, done.errorOutput };
        }

        void join(const char* program, const std::string& there)
        {
            const std::string port = std::to_string(b->s->server().oldClientsPort());
            const std::string server = "http://10.0.2.100";
            const std::string file = root + "/config.jsn";
            const Json config =
                Json()
                    .set("root_certificate", base::Crypto::toBase64(b->fleet.root.front().der()))
                    .set("source", Json().set("url", server + "/updates"))
                    .set("report", Json().set("url", server).set("commands", true).set("identify", true))
                    .set("enroll_code", b->code())
                    .set("proxy", "none")
                    .set("files", Json().set("enabled", true).set("change", true))
                    .set("automation", Json().set("enabled", true).set("build_folder", there))
                    .set("scripts", Json().set("enabled", true).set("interpreters", Json(Json::Array{ "osascript" })));

            write(file, config.dump());

            const auto work = [program = std::string(program), file, port]
            {
                base::Process::Options options;
                options.timeoutMs = 900'000;
                options.captureStderr = true;

                return base::Process::run(program, { file, port }, options);
            };

            vm = std::async(std::launch::async, work);

            while (b->machines().size() < 2)
            {
                REQUIRE_MESSAGE(vm.wait_for(std::chrono::milliseconds(500)) != std::future_status::ready,
                                "the emulator ended before it joined");
            }

            const std::string madeUp = b->machine;
            for (const Json& m : b->machines().array())
            {
                if (m["machine"].asString() != madeUp)
                {
                    b->machine = m["machine"].asString();
                }
            }

            b->vouch();
            b->grant({ "command:run-script", "command:file-job", "command:job" });
            std::puts("joined");
        }

        void write(const std::string& path, const std::string& text) const
        {
            REQUIRE(Fs::makeDirs(path.substr(0, path.rfind('/'))));
            REQUIRE(Fs::writeFileAtomic(path, text));
        }

        static std::string read(const std::string& path) { return Fs::readFile(path, 1 << 20).value_or("(none)"); }

    private:
        int m_keys = 0;
    };

public:
    // UPDRAFT_OLD_BUILD=PROGRAM: PROGRAM CONFIG.JSN PORT starts a Mac OS 9 whose disk "Updraft" has the client and
    // the empty folder "Builds". It reaches the server's PORT of this computer as 10.0.2.100.
    void aRealOldMac()
    {
        const char* program = std::getenv("UPDRAFT_OLD_BUILD");

        if (!program)
        {
            return;
        }

        Bench bench(true, false);

        bench.join(program, "Updraft:Builds");
        bench.write(bench.mine + "/app/main.c", "int main;");
        bench.write(bench.mine + "/build.applescript",
                    "set made to open for access file \"Updraft:Builds:app:made\" with write permission\n"
                    "write \"built from \" & (read file \"Updraft:Builds:app:main.c\") to made\n"
                    "close access made\n"
                    "\"built \" & (6 * 7)\n");

        const auto step = [&](const std::vector<std::string>& args)
        {
            const auto said = bench.ctl(args);

            std::printf("%d: %s%s\n", said.code, said.out.c_str(), said.err.c_str());
            std::fflush(stdout);
            return said;
        };

        CHECK(
            step({ "--action", "file-job", "--send", bench.mine + "/app", "--to", "/Updraft/Builds", "--wait" }).code ==
            0);

        const auto built = step(
        {
            "--action", "run-script", "--script", bench.mine + "/build.applescript", "--interpreter", "osascript",
            "--wait"
        });

        CHECK((built.code == 0 && Text::contains(built.out, "built 42")));
        CHECK(
            step({ "--action", "file-job", "--get", "/Updraft/Builds/app/made", "--out", bench.mine + "/got" }).code ==
            0);

        for (const auto& e : std::filesystem::recursive_directory_iterator(bench.mine + "/got"))
        {
            std::printf("got %s\n", e.path().c_str());
            CHECK((e.is_directory() || Bench::read(e.path().string()) == "built from int main;"));
        }

        CHECK(step({ "--action", "file-job", "--get", "/Updraft/Client/config.jsn", "--out", bench.mine }).code != 0);
        bench.vm.wait();
    }

    void sendBuildAndGet()
    {
        Bench bench;

        bench.write(bench.mine + "/app/main.c", "int main;");
        bench.write(bench.mine + "/build.bat", "make\n");

        bench.b->pc.m.onRun = [&](const legacy::RunRequest& r)
        {
            bench.write(bench.builds + "/out/app.sit", "built from " + Bench::read(bench.builds + "/app/main.c"));
            REQUIRE(Fs::writeFileAtomic(r.output, "1 file built\r\n"));
        };

        bench.b->pc.m.result.said = "result 7"; // what a script returns where it prints nothing, as on Mac OS 9

        const auto sent =
            bench.ctl({ "--action", "file-job", "--send", bench.mine + "/app", "--to", bench.builds, "--wait" });

        REQUIRE_MESSAGE(sent.code == 0, (sent.out + sent.err));
        UPDRAFT_COMPARE(Bench::read(bench.builds + "/app/main.c"), std::string("int main;"));

        const auto built = bench.ctl({ "--action", "run-script", "--script", bench.mine + "/build.bat", "--wait" });

        REQUIRE_MESSAGE(
            (built.code == 0 && Text::contains(built.out, "1 file built") && Text::contains(built.out, "result 7")),
            (built.out + built.err));

        const auto got =
            bench.ctl({ "--action", "file-job", "--get", bench.builds + "/out/app.sit", "--out", bench.mine + "/got" });

        REQUIRE_MESSAGE(got.code == 0, (got.out + got.err));

        UPDRAFT_COMPARE(Bench::read(bench.mine + "/got/OLDPC/app.sit"), std::string("built from int main;"));
    }

    void onlyInItsFolder()
    {
        Bench bench;

        bench.write(bench.mine + "/a.txt", "a");
        bench.write(bench.root + "/there/private/b.txt", "b");
        std::filesystem::create_symlink(bench.root + "/there/private", bench.builds + "/way");

        const auto fails = [&](const std::vector<std::string>& args, const std::string& because)
        {
            const auto said = bench.ctl(args);

            REQUIRE_MESSAGE((said.code != 0 && Text::contains(said.out + said.err, because)),
                            ("not '" + because + "': " + said.out + said.err));
        };

        const std::string away = bench.root + "/there/private";

        fails({ "--action", "file-job", "--send", bench.mine + "/a.txt", "--to", away, "--wait" }, "owner's list");
        fails({ "--action", "file-job", "--send", bench.mine + "/a.txt", "--to", bench.builds + "/way", "--wait" },
              "link");
        fails({ "--action", "file-job", "--get", away + "/b.txt", "--out", bench.mine }, "failed");
        fails({ "--action", "file-job", "--get", bench.builds + "/way/b.txt", "--out", bench.mine }, "failed");
        fails({ "--action", "file-job", "--get", bench.builds + "/../private/b.txt", "--out", bench.mine }, "");
        fails({ "--action", "file-job", "--delete", bench.builds + "/way", "--wait" }, "nothing else");
        fails({ "--action", "file-job", "--copy", bench.builds, "--to", bench.builds, "--wait" }, "nothing else");
        fails({ "--action", "file-job", "--get", bench.builds }, "--out");
        REQUIRE(!Fs::existsAny(away + "/a.txt"));
        UPDRAFT_COMPARE(Bench::read(away + "/b.txt"), std::string("b"));
    }

    void onlyWhereItsOwnerNamedOne()
    {
        Bench bench(false);

        bench.write(bench.mine + "/a.txt", "a");

        const auto said =
            bench.ctl({ "--action", "file-job", "--send", bench.mine + "/a.txt", "--to", bench.builds, "--wait" });

        REQUIRE_MESSAGE((said.code != 0 && Text::contains(said.out + said.err, "automation.build_folder")),
                        (said.out + said.err));
        REQUIRE(!Fs::existsAny(bench.builds + "/a.txt"));
    }

    // What such a key reaches outside of /mcp, and what it doesn't.
    void aKeyForRunningReachesNoMore()
    {
        Bench bench(false);
        test::AccountsServer& s = *bench.b->s;
        const std::string run = bench.b->accessKey("read run", "build");

        const auto byPerson = [&](const std::string& path)
        {
            return s.call("GET", path, bench.b->admin).status;
        };

        UPDRAFT_COMPARE(s.call("GET", "/admin/machines", run).status, 200);

        const auto joined = s.call("GET", "/admin/enrollment", run);

        UPDRAFT_COMPARE(joined.status, 200);
        REQUIRE((joined.body["machines"].size() == 1 && !joined.body.contains("codes")));

        for (const char* path :
             { "/admin/accounts", "/admin/audit", "/admin/rules", "/admin/commands", "/admin/session" })
        {
            REQUIRE_MESSAGE(s.call("GET", path, run).status == 401, path);
        }

        const std::string command = "cmd-0000000000000000";
        for (const std::string& path : { "/admin/commands/" + command + "/envelope", "/admin/files/" + command })
        {
            REQUIRE(byPerson(path) != 403);
            UPDRAFT_COMPARE(s.call("GET", path, run).status, 403); // no automation approved that one
        }

        UPDRAFT_COMPARE(s.call("GET", "/admin/machines", bench.b->accessKey("read private change", "other")).status,
                        401);
    }

    void aKeyThatMayNotRunLeavesNothing()
    {
        Bench bench;

        bench.write(bench.mine + "/a.txt", "a");

        const auto said = bench.ctl(
            { "--action", "file-job", "--send", bench.mine + "/a.txt", "--to", bench.builds, "--wait" }, "read");

        REQUIRE_MESSAGE((said.code != 0 && Text::contains(said.out + said.err, "does not work here")),
                        (said.out + said.err));
    }
};

UPDRAFT_CASE(TstBuildStep, sendBuildAndGet)
UPDRAFT_CASE(TstBuildStep, onlyInItsFolder)
UPDRAFT_CASE(TstBuildStep, onlyWhereItsOwnerNamedOne)
UPDRAFT_CASE(TstBuildStep, aKeyForRunningReachesNoMore)
UPDRAFT_CASE(TstBuildStep, aKeyThatMayNotRunLeavesNothing)
UPDRAFT_CASE(TstBuildStep, aRealOldMac)
