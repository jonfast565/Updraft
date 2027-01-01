// The files of an old computer: how it reads and writes its disks, and with the real fleet server what commands send,
// get and do there, and somebody who looks around in the console.
#include "../../apps/updraft-macosx/src/MacOSXDisks.h"
#include "../legacy/FakeComputer.h"
#include "../legacy/PretendScreen.h"
#include "OldBench.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "support/Test.h"
#include "updraft/base/Process.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/file_post/FilePost.h"
#include "updraft/file_session/Transfers.h"
#include "updraft/file_session/ViewerSession.h"
#include "updraft/files/Parcel.h"
#include "updraft/fleet/FilesGrant.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/legacy/DiskNames.h"
#include "updraft/legacy/FileLine.h"
#include "updraft/legacy/FileOrders.h"
#include "updraft/legacy/OldDisk.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iterator>
#include <mutex>
#include <thread>

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using file_session::ViewerSession;
using files::FileBook;
using files::Operation;
using fleet::Command;
using fleet::CommandAction;
using legacy::Charset;
using legacy::Cli;
using legacy::DiskNames;
using legacy::FileLine;
using legacy::OldDisk;
using legacy::Paths;
using test::OldPc;
using Kind = Operation::Kind;

class TstOldFiles
{
    static Json on(bool change = true) { return Json().set("enabled", true).set("change", change); }

    // The server with a relay and a shelf, an old computer, and Kim's own folder.
    struct Bench : test::OrdersBench
    {
        macosx::MacOSXDisks drives;
        test::PretendScreen screen;
        std::unique_ptr<FakeComputer> computer;
        std::unique_ptr<OldPc> pc;
        std::string there; // a folder of the old computer
        std::string here;
        std::string key;
        std::string token;

        explicit Bench(const Json& files = on(), bool seen = true, bool real = false)
        {
            s.reset();
            s = std::make_unique<test::AccountsServer>(tokens);
            s->options().updates.folder = updates;
            s->options().rootFile = rootFile;
            s->options().approver = { approveAs, keys };
            s->options().oldClientsPort = 0;
            s->options().desk.on = true;
            s->options().files.folder = Bench::real(dir.path()) + "/shelf";
            s->options().files.keepFree = 0;
            s->options().http.maxRequest = 4 << 20;
            s->start();

            here = Bench::real(dir.path()) + "/here";
            REQUIRE(Fs::makeDirs(here));

            if (real)
            {
                return; // its computer is another one
            }

            there = Bench::real(dir.path()) + "/there";
            REQUIRE(Fs::makeDirs(there));
            computer = std::make_unique<FakeComputer>(there);
            pc = std::make_unique<OldPc>(*this, "OLDPC", OldBench::code(), Json().set("files", files));
            pc->m.drives = &drives;
            pc->m.ground = computer.get();
            pc->m.shown = seen ? &screen : nullptr;
            REQUIRE_MESSAGE(pc->run() == Cli::Ok, pc->error);
            machine = this->OldBench::machine().machine;
            key = this->OldBench::machine().key;
        }

        static std::string real(const std::string& path) { return std::filesystem::canonical(path).string(); }

        file_post::FilePost mail() { return file_post::FilePost({ s->base(), admin }); }

        // As the console makes it: sealed for that machine, and for whoever may read what comes back.
        std::string job(Operation op, const file_post::FilePost::Left& left = {})
        {
            Command c = command(CommandAction::FileJob);

            c.fileJob.back = op.kind == Kind::Get;
            c.fileJob.op = std::move(op);
            c.fileJob.parcel = left.parcel;
            c.fileJob.key = left.key;
            c.fileJob.size = left.size;

            const auto built = sealed_script::ScriptSealer::seal(c, { { machine, key } }, { kim.substr(32) }, kim);

            REQUIRE_MESSAGE(built.command, built.error);
            return send(*built.command);
        }

        std::string sendFiles(const std::vector<std::string>& paths, const std::string& to, bool replace = false)
        {
            const auto left = mail().leave(paths);

            REQUIRE_MESSAGE(left, left.error().message);

            Operation op;

            op.kind = Kind::Send;
            op.paths = left->names;
            op.to = to;
            op.replace = replace;

            return job(op, *left);
        }

        std::string check(const std::string& id) // somebody looks for updates on the old computer
        {
            pc->run();
            return result(id);
        }

        static std::string bytes(std::size_t n)
        {
            std::string out(n, 'x');

            for (std::size_t i = 0; i < n; ++i)
            {
                out[i] = char(i * 131 % 251);
            }

            return out;
        }

        static void write(const std::string& path, const std::string& text)
        {
            REQUIRE(Fs::makeDirs(path.substr(0, path.rfind('/'))));
            REQUIRE(Fs::writeFileAtomic(path, text));
        }

        static std::string read(const std::string& path) { return Fs::readFile(path, 1 << 28).value_or("(none)"); }

        Json parcels(const std::string& id) { return s->call("GET", "/admin/files/" + id, admin).body["parcels"]; }

        // What the machine left for Kim, into a folder here.
        std::string take(const std::string& id)
        {
            const Json all = parcels(id);

            REQUIRE(all.size() == 1);

            const auto open = [this](std::string_view about, std::string_view letter)
            {
                return SealedLetter::open(kim, about, letter);
            };

            std::string why;
            const auto opened = fleet::MachineLetter::open(
                fleet::MachineLetter::aboutParcel(id, machine),
                Crypto::fromBase64Up(all[0]["letter"].asString(), 1 << 16).value_or(""), open, key, &why);

            REQUIRE_MESSAGE(opened, why);
            return mail().take({ id, machine, *opened, std::uint64_t(all[0]["size"].asInt()) }, here);
        }
    };

    // Somebody in the console who looks at its files.
    struct Visit
    {
        Bench& b;
        file_session::Transfers transfers;
        std::unique_ptr<ViewerSession> v;
        std::thread client;
        std::mutex lock;
        std::condition_variable changed;
        std::optional<files::Messages::Welcome> welcome;
        std::map<std::uint32_t, std::pair<files::Messages::Paged, std::string>> paged;
        std::map<std::uint32_t, std::string> done;
        std::map<std::uint64_t, files::Listed> rows;
        std::string ended;
        std::string code;
        std::string id;

        Visit(Bench& bench, bool change)
            : b(bench),
              transfers({ bench.here + "/.half", 0, [] {} })
        {
            ViewerSession::Options options;
            options.keys = sealed::Handshake::KeyPair::make();

            Command c = b.command(CommandAction::Files);

            c.expires = c.issued + std::chrono::hours(1);
            c.files.session = fleet::FilesGrant::newSession();
            c.files.viewerKey = options.keys.publicKey;
            c.files.relay = "wss://fleet.example.com:8445";
            c.files.minutes = 30;
            c.files.change = change;

            id = b.send(c);

            const auto answer = b.OldBench::post("/admin/desk/ticket", Json().set("session", c.files.session));

            REQUIRE_MESSAGE(answer.status == 200, answer.text);
            options.session = c.files.session;
            options.machineId = b.machine;
            options.expectedKey = b.key;

            desk_net::RelayLink::Options link;
            link.url = "ws://127.0.0.1:" + std::to_string(b.s->server().port());
            link.session = c.files.session;
            link.role = desk_net::RelayLink::Role::Viewer;
            link.ticket = answer.body["ticket"].asString();

            v = std::make_unique<ViewerSession>(std::make_unique<desk_net::RelayLink>(link), options, transfers,
                                                events());
            v->start();

            const auto work = [this]
            {
                if (b.pc)
                {
                    b.pc->run();
                }
            };

            client = std::thread(work);
        }

        ~Visit()
        {
            if (v)
            {
                v->end();
            }

            if (client.joinable())
            {
                client.join();
            }

            v.reset();
        }

        template <class F>
        void set(F f)
        {
            {
                const std::lock_guard guard(lock);

                f();
            }

            changed.notify_all();
        }

        template <class F>
        bool until(F f)
        {
            std::unique_lock guard(lock);

            return changed.wait_for(guard, std::chrono::seconds(b.pc ? 20 : 240), f);
        }

        ViewerSession::Events events()
        {
            using M = files::Messages;
            ViewerSession::Events e;

            e.answered = [this](const std::string&, const std::string& c, bool)
            {
                const auto key = [&]
                {
                    code = c;
                };

                set(key);
            };

            e.welcome = [this](const M::Welcome& w)
            {
                const auto key = [&]
                {
                    welcome = w;
                };

                set(key);
            };

            e.paged = [this](const M::Paged& p, const std::string& why)
            {
                const auto key = [&]
                {
                    paged[p.id] = { p, why };
                };

                set(key);
            };

            e.done = [this](std::uint32_t n, const std::string& why)
            {
                const auto key = [&]
                {
                    done[n] = why;
                };

                set(key);
            };

            e.rows = [this](const std::vector<files::Listed>& news, bool all)
            {
                const auto key = [&]
                {
                    if (all)
                    {
                        rows.clear();
                    }

                    for (const files::Listed& one : news)
                    {
                        rows[one.number] = one;
                    }
                };

                set(key);
            };

            e.ended = [this](const std::string& why)
            {
                const auto key = [&]
                {
                    ended = why;
                };

                set(key);
            };

            e.present = [](const M::Present&) {};
            e.measured = [](const M::Measured&, const std::string&) {};
            e.inspected = [](const M::Inspected&, const std::string&) {};
            e.part = [](const M::Part&, const std::string&) {};
            e.found = [](const M::Found&) {};
            e.searched = [](std::uint32_t, const std::string&) {};
            return e;
        }

        bool opens()
        {
            const auto done = [&]
            {
                return welcome.has_value() || !ended.empty();
            };

            return until(done) && welcome;
        }

        std::vector<files::Entry> list(const std::string& folder, std::string* why = nullptr)
        {
            files::Messages::Page question;

            question.look.folder = folder;
            question.count = files::Messages::kRows;
            question.fresh = true;

            const auto n = v->page(question);

            const auto done = [&]
            {
                return paged.contains(n);
            };

            REQUIRE(until(done));

            if (why)
            {
                *why = paged[n].second;
            }

            return paged[n].first.items;
        }

        // Asks for it and waits for its end: "" or why not.
        std::string does(const Operation& op, const std::vector<std::string>& mine = {})
        {
            const auto n = v->add(op, mine);

            const auto l1 = [&]
            {
                return done.contains(n);
            };

            REQUIRE(until(l1));

            if (!done[n].empty())
            {
                return done[n];
            }

            const auto isOver = [this]
            {
                return !rows.empty() && rows.rbegin()->second.over();
            };

            REQUIRE(until(isOver));

            const std::lock_guard guard(lock);

            return rows.rbegin()->second.code;
        }
    };

    static Operation op(Kind kind, std::vector<std::string> paths, const std::string& to = {})
    {
        Operation out;

        out.kind = kind;
        out.paths = std::move(paths);
        out.to = to;

        return out;
    }

    // A computer that runs in an emulator beside this.
    struct Real
    {
        Bench b
        {
            on(),
            true,
            true
        };
        std::future<base::Process::Outcome> vm;

        explicit Real(const char* program)
        {
            const char* at = std::getenv("UPDRAFT_OLD_SERVER");
            const std::string port = std::to_string(b.s->server().oldClientsPort());
            const std::string server = at ? std::string(at) : "http://10.0.2.2:" + port;
            const std::string file = b.dir.path() + "/config.jsn";
            const Json config = Json()
                                    .set("root_certificate", Crypto::toBase64(b.fleet.root.front().der()))
                                    .set("source", Json().set("url", server + "/updates"))
                                    .set("report", Json().set("url", server).set("commands", true))
                                    .set("enroll_code", b.code())
                                    .set("proxy", "none")
                                    .set("files", on());

            REQUIRE(Fs::writeFileAtomic(file, config.dump()));
            b.there = std::getenv("UPDRAFT_OLD_THERE");

            const auto work = [program = std::string(program), file, port]
            {
                base::Process::Options options;
                options.timeoutMs = 1'500'000;
                options.captureStderr = true;

                return base::Process::run(program, { file, port }, options);
            };

            vm = std::async(std::launch::async, work);

            const auto joined = [this]
            {
                return b.machines().size() == 1;
            };

            REQUIRE_MESSAGE(until(joined), "it never joined");
            b.machine = b.OldBench::machine().machine;
            b.key = b.OldBench::machine().key;
            std::puts("joined");
        }

        template <class F>
        bool until(F f)
        {
            while (!f())
            {
                if (vm.wait_for(std::chrono::milliseconds(500)) == std::future_status::ready)
                {
                    const auto r = vm.get();

                    std::printf("the emulator ended: %s%s\n", r.output.c_str(), r.errorOutput.c_str());
                    return false;
                }
            }

            return true;
        }

        std::string after(const std::string& id)
        {
            std::string said;

            const auto over = [&]
            {
                said = b.result(id);
                return said != "nothing" && !said.starts_with("running");
            };

            return until(over) ? said : "never";
        }
    };

public:
    // UPDRAFT_OLD_FILES=PROGRAM UPDRAFT_OLD_THERE=/FOLDER: PROGRAM CONFIG.JSN PORT starts an old system whose client
    // checks again and again. It reaches the server's PORT of this computer as 10.0.2.2, or as UPDRAFT_OLD_SERVER says.
    // FOLDER, as the console writes it, is one that is not there yet.
    void aRealOldSystem()
    {
        const char* program = std::getenv("UPDRAFT_OLD_FILES");

        if (!program)
        {
            return;
        }

        Real real(program);
        Bench& b = real.b;
        const std::string large = Bench::bytes(5 * files::Parcel::kPlain + 1234);

        Bench::write(b.here + "/out/large.bin", large);
        Bench::write(b.here + "/out/sub/small.txt", "small");

        const std::string made = b.job(op(Kind::MakeFolder, { b.there }));
        const std::string sent = b.sendFiles({ b.here + "/out" }, b.there);
        const std::string again = b.sendFiles({ b.here + "/out/sub/small.txt" }, b.there + "/out/sub");
        const std::string copy = b.job(op(Kind::Copy, { b.there + "/out/sub" }, b.there));
        const std::string rename = b.job(op(Kind::Rename, { b.there + "/sub/small.txt" }, "other.txt"));
        const std::string moved = b.job(op(Kind::Move, { b.there + "/sub/other.txt" }, b.there + "/out"));
        const std::string got = b.job(op(Kind::Get, { b.there + "/out" }));

        CHECK_EQ(real.after(made), "applied");
        CHECK_EQ(real.after(sent), "applied");
        CHECK_EQ(real.after(again), "failed exists");
        CHECK_EQ(real.after(copy), "applied");
        CHECK_EQ(real.after(rename), "applied");
        CHECK_EQ(real.after(moved), "applied");
        CHECK_EQ(real.after(got), "applied");
        std::filesystem::remove_all(b.here + "/out");
        CHECK_EQ(b.take(got), "");
        CHECK(Bench::read(b.here + "/out/large.bin") == large);
        CHECK_EQ(Bench::read(b.here + "/out/sub/small.txt"), "small");
        CHECK_EQ(Bench::read(b.here + "/out/other.txt"), "small");
        std::puts("commands done");

        Visit v(b, true);

        REQUIRE_MESSAGE(v.opens(), v.ended);

        std::string why;

        for (const files::Entry& drive : v.list("", &why))
        {
            std::printf("drive: %s\n", drive.name.c_str());
        }

        CHECK_EQ(why, "");

        for (const files::Entry& one : v.list(b.there + "/out", &why))
        {
            std::printf("there: %s, %llu bytes\n", one.name.c_str(), static_cast<unsigned long long>(one.size));
        }

        CHECK_EQ(why, "");
        REQUIRE(Fs::makeDirs(b.here + "/got"));
        CHECK_EQ(v.does(op(Kind::Get, { b.there + "/out" }), { b.here + "/got" }), "");

        const auto arrived = [&]
        {
            return Bench::read(b.here + "/got/out/large.bin") == large;
        };

        CHECK(test::Wait::waitFor(arrived, 10000));
        CHECK_EQ(v.does(op(Kind::Delete, { b.there })), "");
        v.v->end();
        CHECK_EQ(real.after(v.id), "applied ended-by-viewer");
        real.vm.wait(); // what the disk looks like then
    }

    void pathsInBothSpellings()
    {
        const DiskNames windows(Paths::Style::Windows, Charset::Name::Windows1252);
        const DiskNames mac(Paths::Style::Classic, Charset::Name::MacRoman);
        const DiskNames risc(Paths::Style::RiscOs, Charset::Name::RiscOsLatin1);

        UPDRAFT_COMPARE(windows.native("C:/Brief an K\xc3\xb6ln.txt"), std::string("C:\\Brief an K\xf6ln.txt"));
        UPDRAFT_COMPARE(windows.path("C:\\Brief an K\xf6ln.txt"), std::string("C:/Brief an K\xc3\xb6ln.txt"));
        UPDRAFT_COMPARE(windows.top("C:\\"), std::string("C:/"));
        UPDRAFT_COMPARE(windows.native("C:/\xe4\xb8\xad"), std::string()); // no such letter there
        CHECK_FALSE(windows.survives("what?.txt"));
        CHECK(windows.possible("README.TXT", true));
        CHECK_FALSE(windows.possible("a longer name.txt", true));
        CHECK_FALSE(windows.possible("a.b.c", true));
        CHECK(windows.possible("a longer name.txt", false));
        CHECK_FALSE(windows.possible("aux", false));

        UPDRAFT_COMPARE(mac.native("/Macintosh HD/1:2/\xc3\xa4"), std::string("Macintosh HD:1/2:\x8a"));
        UPDRAFT_COMPARE(mac.path("Macintosh HD:1/2:\x8a"), std::string("/Macintosh HD/1:2/\xc3\xa4"));
        UPDRAFT_COMPARE(mac.top("Macintosh HD:"), std::string("/Macintosh HD"));
        CHECK(mac.survives("1/2"));
        CHECK_FALSE(mac.possible(std::string(40, 'a'), false)); // HFS takes 31

        UPDRAFT_COMPARE(risc.native("/ADFS::HardDisc4.$/Apps/x.txt"), std::string("ADFS::HardDisc4.$.Apps.x/txt"));
        UPDRAFT_COMPARE(risc.path("ADFS::HardDisc4.$.Apps.x/txt"), std::string("/ADFS::HardDisc4.$/Apps/x.txt"));
        UPDRAFT_COMPARE(risc.top("ADFS::HardDisc4.$"), std::string("/ADFS::HardDisc4.$"));
        UPDRAFT_COMPARE(risc.name("x/txt"), std::string("x.txt"));
    }

    void theDisk()
    {
        test::TempDir dir;
        const std::string at = Bench::real(dir.path());
        test::FakeMachine m;
        macosx::MacOSXDisks calls;
        OldDisk disk(m, calls);

        Bench::write(at + "/a/old.txt", "old");
        std::filesystem::permissions(at + "/a/old.txt", std::filesystem::perms(0640));
        std::filesystem::create_symlink(at + "/a", at + "/way");

        std::vector<files::Entry> all;

        UPDRAFT_COMPARE(disk.list(at, &all, {}), std::string());
        UPDRAFT_COMPARE(all.size(), 2U);
        UPDRAFT_COMPARE(disk.list(at + "/way", &all, {}), std::string("link"));
        UPDRAFT_COMPARE(disk.list(at + "/a/old.txt", &all, {}), std::string("not-folder"));
        UPDRAFT_COMPARE(disk.list(at + "/none", &all, {}), std::string("gone"));

        std::string why;
        auto sink = disk.fill(at + "/a/UP001000.PRT", false, &why);

        REQUIRE_MESSAGE(sink, why);
        REQUIRE((sink->write("hel") && sink->close()));
        sink = disk.fill(at + "/a/UP001000.PRT", true, &why); // it goes on
        REQUIRE(sink);
        UPDRAFT_COMPARE(sink->size(), 3U);
        REQUIRE((sink->write("lo") && sink->close()));
        sink.reset();

        UPDRAFT_COMPARE(disk.settle(at + "/a/UP001000.PRT", at + "/a/old.txt", false, 0, {}), std::string("exists"));
        UPDRAFT_COMPARE(disk.settle(at + "/a/UP001000.PRT", at + "/a/old.txt", true, 1'000'000'000'000, {}),
                        std::string());
        UPDRAFT_COMPARE(Bench::read(at + "/a/old.txt"), std::string("hello"));
        CHECK(std::filesystem::status(at + "/a/old.txt").permissions() == std::filesystem::perms(0640));

        files::Entry e;

        UPDRAFT_COMPARE(disk.look(at + "/a/old.txt", &e), std::string());
        UPDRAFT_COMPARE(e.changed, 1'000'000'000'000);
        UPDRAFT_COMPARE(std::distance(std::filesystem::directory_iterator(at + "/a"), {}), 1);

        UPDRAFT_COMPARE(disk.makeFolder(at + "/a"), std::string("exists"));
        UPDRAFT_COMPARE(disk.makeFolder(at + "/b"), std::string());
        UPDRAFT_COMPARE(disk.rename(at + "/a/old.txt", at + "/a/OLD.txt"), std::string());
        UPDRAFT_COMPARE(disk.rename(at + "/a", at + "/b"), std::string("exists"));
        UPDRAFT_COMPARE(disk.remove(at + "/a"), std::string("not-empty"));
        UPDRAFT_COMPARE(disk.remove(at + "/way"), std::string()); // the link, and not what it leads to
        CHECK(std::filesystem::exists(at + "/a/OLD.txt"));
    }

    void whatTheWindowReads()
    {
        test::TempDir dir;
        test::FakeMachine m;
        FileLine one;

        one.number = 7;
        one.text = "Receiving a.txt from Kim";
        one.state = "Running, 45%";
        one.percent = 45;

        const auto back = FileLine::read(FileLine::ini({ FileLine::session("Kim"), one }));

        UPDRAFT_COMPARE(back.size(), 2U);
        UPDRAFT_COMPARE(back[0].number, FileLine::kSession);
        UPDRAFT_COMPARE(back[1].number, 7U);
        UPDRAFT_COMPARE(back[1].percent, 45);
        UPDRAFT_COMPARE(back[1].text, one.text);

        std::string why;

        REQUIRE(FileLine::ask(m, dir.path(), { FileLine::Wish::Pause, 7 }, &why));
        REQUIRE(FileLine::ask(m, dir.path(), { FileLine::Wish::Stop, 8 }, &why));

        const auto asked = FileLine::wishes(m, dir.path());

        UPDRAFT_COMPARE(asked.size(), 2U);
        CHECK((asked[0].wish == FileLine::Wish::Pause && asked[0].number == 7));
        CHECK(FileLine::wishes(m, dir.path()).empty()); // each counts once
    }

    void commandsBothWays()
    {
        Bench b;
        const std::string large = Bench::bytes(5 * files::Parcel::kPlain + 1234);

        Bench::write(b.here + "/out/large.bin", large);
        Bench::write(b.here + "/out/sub/small.txt", "small");

        const std::string sent = b.sendFiles({ b.here + "/out" }, b.there);

        UPDRAFT_COMPARE(b.check(sent), std::string("applied"));
        CHECK(Bench::read(b.there + "/out/large.bin") == large);
        UPDRAFT_COMPARE(Bench::read(b.there + "/out/sub/small.txt"), std::string("small"));

        const std::string again = b.sendFiles({ b.here + "/out/sub/small.txt" }, b.there + "/out/sub");

        UPDRAFT_COMPARE(b.check(again), std::string("failed exists"));

        const std::string got = b.job(op(Kind::Get, { b.there + "/out" }));

        UPDRAFT_COMPARE(b.check(got), std::string("applied"));
        std::filesystem::remove_all(b.here + "/out");
        UPDRAFT_COMPARE(b.take(got), std::string());
        CHECK(Bench::read(b.here + "/out/large.bin") == large);

        // The window's bar said it, and the list has it.
        const auto said = [](const auto& one)
        {
            return one.first == "Receiving out from Kim" && one.second > 0;
        };

        CHECK(std::ranges::any_of(b.pc->m.bar, said));

        const auto lines = FileLine::read(Bench::read(b.pc->folder + "/" + FileLine::kList));

        UPDRAFT_COMPARE(lines.size(), 3U);
        UPDRAFT_COMPARE(lines[0].state, std::string("Done"));
        UPDRAFT_COMPARE(lines[0].text, std::string("Sending out to Kim"));
        CHECK(lines[1].failed);

        // No name went over the line in clear, and the server knows only how many there are.
        CHECK_FALSE(Text::contains(b.pc->line, "small.txt"));

        const Json queue = b.s->call("GET", "/admin/files/queue/" + b.machine, b.admin).body;

        CHECK_FALSE(Text::contains(queue.dump(), "large.bin"));
        CHECK(Text::contains(queue.dump(), "sealed"));
    }

    void commandsThatChange()
    {
        Bench b;

        Bench::write(b.there + "/a/x.txt", "x");

        const std::string folder = b.job(op(Kind::MakeFolder, { b.there + "/new" }));
        const std::string copy = b.job(op(Kind::Copy, { b.there + "/a" }, b.there + "/new"));
        const std::string rename = b.job(op(Kind::Rename, { b.there + "/a/x.txt" }, "y.txt"));
        const std::string gone = b.job(op(Kind::Delete, { b.there + "/a" }));
        const std::string own = b.job(op(Kind::Get, { b.pc->folder + "/state.jsn" }));
        const std::string place = b.job(op(Kind::Delete, { "{logs}/x" }));

        b.pc->run();
        UPDRAFT_COMPARE(b.result(folder), std::string("applied"));
        UPDRAFT_COMPARE(b.result(copy), std::string("applied"));
        UPDRAFT_COMPARE(b.result(rename), std::string("applied"));
        UPDRAFT_COMPARE(b.result(gone), std::string("applied"));
        UPDRAFT_COMPARE(b.result(own), std::string("failed own")); // it has this computer's key
        UPDRAFT_COMPARE(b.result(place), std::string("refused no-place"));
        UPDRAFT_COMPARE(Bench::read(b.there + "/new/a/x.txt"), std::string("x"));
        CHECK_FALSE(std::filesystem::exists(b.there + "/a"));
    }

    void whatIsOffIsRefused()
    {
        Bench b(on(false));

        Bench::write(b.there + "/a.txt", "a");

        const std::string gone = b.job(op(Kind::Delete, { b.there + "/a.txt" }));
        const std::string got = b.job(op(Kind::Get, { b.there + "/a.txt" }));

        b.pc->run();
        UPDRAFT_COMPARE(b.result(gone), std::string("refused files-change-off"));
        UPDRAFT_COMPARE(b.result(got), std::string("applied"));

        Bench off(Json().set("enabled", false));
        const std::string none = off.job(op(Kind::Get, { off.there + "/a.txt" }));

        UPDRAFT_COMPARE(off.check(none), std::string("refused files-off"));
    }

    // The server is away in the middle: it goes on at the next check, and only then the command is over.
    void aBreakInTheMiddle()
    {
        Bench b;
        const std::string large = Bench::bytes(12 * files::Parcel::kPlain);

        Bench::write(b.here + "/large.bin", large);

        const std::string sent = b.sendFiles({ b.here + "/large.bin" }, b.there);
        const auto real = b.pc->m.onConnect;
        int left = 7; // requests: the list of files, a report or two, and some parts

        b.pc->m.onConnect = [&](const std::string& server, int port, std::string* why)
        {
            if (left-- <= 0)
            {
                *why = "no answer";

                return std::unique_ptr<legacy::Stream>();
            }

            return real(server, port, why);
        };

        b.pc->run();
        CHECK_FALSE(std::filesystem::exists(b.there + "/large.bin"));

        b.pc->m.onConnect = real;
        b.pc->run();
        UPDRAFT_COMPARE(b.result(sent), std::string("applied"));
        CHECK(Bench::read(b.there + "/large.bin") == large);
        UPDRAFT_COMPARE(std::distance(std::filesystem::directory_iterator(b.there), {}), 1); // nothing half is left
    }

    void aPersonLooksAround()
    {
        Bench b;

        Bench::write(b.there + "/letters/a.txt", "hello");

        Visit v(b, true);

        REQUIRE(v.opens());
        CHECK(v.welcome->change);

        const auto banner = b.screen.seen();

        REQUIRE(banner);
        CHECK(Text::contains(banner->what, "change this computer's files"));

        {
            const std::lock_guard guard(v.lock);

            UPDRAFT_COMPARE(banner->code, v.code);
        }

        std::string why;
        const auto names = v.list(b.there + "/letters", &why);

        UPDRAFT_COMPARE(why, std::string());
        UPDRAFT_COMPARE(names.size(), 1U);
        UPDRAFT_COMPARE(names[0].name, std::string("a.txt"));
        CHECK(v.list(b.pc->folder, &why).empty());
        UPDRAFT_COMPARE(why, std::string("own"));

        const std::string large = Bench::bytes(700'000);

        Bench::write(b.here + "/large.bin", large);
        UPDRAFT_COMPARE(v.does(op(Kind::Send, { "large.bin" }, b.there + "/letters"), { b.here + "/large.bin" }),
                        std::string());
        CHECK(Bench::read(b.there + "/letters/large.bin") == large);
        REQUIRE(Fs::makeDirs(b.here + "/got"));
        UPDRAFT_COMPARE(v.does(op(Kind::Get, { b.there + "/letters" }), { b.here + "/got" }), std::string());

        const auto arrived = [&]
        {
            return Bench::read(b.here + "/got/letters/large.bin") == large;
        };

        CHECK(test::Wait::waitFor(arrived, 10000));
        UPDRAFT_COMPARE(v.does(op(Kind::Delete, { b.there + "/letters/a.txt" })), std::string());

        v.v->end();
        v.client.join();
        UPDRAFT_COMPARE(b.result(v.id), std::string("applied ended-by-viewer"));
        CHECK_FALSE(b.screen.visible);
    }

    void onlyLooking()
    {
        Bench b;

        Bench::write(b.there + "/a.txt", "hello");

        Visit v(b, false);

        REQUIRE(v.opens());
        CHECK_FALSE(v.does(op(Kind::Delete, { b.there + "/a.txt" })).empty());
        CHECK(std::filesystem::exists(b.there + "/a.txt"));
    }

    // Also where nothing can be shown but the window of this client.
    void thePersonThereEndsIt()
    {
        Bench b(on(), false);

        b.pc->m.ticks = true;
        Visit v(b, true);

        REQUIRE(v.opens());

        const auto lines = FileLine::read(Bench::read(b.pc->folder + "/" + FileLine::kList));

        REQUIRE(!lines.empty());
        UPDRAFT_COMPARE(lines[0].number, FileLine::kSession);

        test::FakeMachine window;
        std::string why;

        REQUIRE(FileLine::ask(window, b.pc->folder, { FileLine::Wish::Stop, FileLine::kSession }, &why));

        const auto done = [&]
        {
            return !v.ended.empty();
        };

        REQUIRE(v.until(done));
        UPDRAFT_COMPARE(v.ended, std::string("ended-here"));
        v.client.join();
        UPDRAFT_COMPARE(b.result(v.id), std::string("applied ended-here"));
    }

    void aSystemWithoutIt()
    {
        Bench b;

        b.pc->m.drives = nullptr;

        b.pc->run();

        Command c = b.command(CommandAction::Files);

        c.expires = c.issued + std::chrono::hours(1);
        c.files.session = fleet::FilesGrant::newSession();
        c.files.viewerKey = Crypto::generateKeyPair().publicKey;
        c.files.relay = "wss://fleet.example.com:8445";
        c.files.minutes = 30;

        // it said so, and nobody has to wait for its answer
        const auto answer = b.post("/admin/commands", *Json::parse(fleet::CommandSigner::sign(c, b.kim)));

        UPDRAFT_COMPARE(answer.status, 400);
        CHECK(Text::contains(answer.text, "too old"));
    }
};

UPDRAFT_CASE(TstOldFiles, aRealOldSystem)
UPDRAFT_CASE(TstOldFiles, pathsInBothSpellings)
UPDRAFT_CASE(TstOldFiles, theDisk)
UPDRAFT_CASE(TstOldFiles, whatTheWindowReads)
UPDRAFT_CASE(TstOldFiles, commandsBothWays)
UPDRAFT_CASE(TstOldFiles, commandsThatChange)
UPDRAFT_CASE(TstOldFiles, whatIsOffIsRefused)
UPDRAFT_CASE(TstOldFiles, aBreakInTheMiddle)
UPDRAFT_CASE(TstOldFiles, aPersonLooksAround)
UPDRAFT_CASE(TstOldFiles, onlyLooking)
UPDRAFT_CASE(TstOldFiles, thePersonThereEndsIt)
UPDRAFT_CASE(TstOldFiles, aSystemWithoutIt)
