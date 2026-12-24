// Old systems as members of a fleet: the real client code against the real fleet server, over plain HTTP that somebody listens to.
#include "SigningBench.h"

#include "../lite/LiteFixture.h"
#include "../lite/SocketStream.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/lite/Cli.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/model/SealedPost.h"
#include "updraft/secret_store/SecretStore.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <future>

using namespace updraft;
using accounts::Role;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using lite::Cli;
using Standing = certs::EnrolledMachine::Standing;

class TstOldMembers {
    struct Bench : test::SigningBench {
        std::string sam = fleet.person("sam", {"enrol", "protected-settings"});
        Bench()
        {
            oldClientsPort = 0;
            open();
            admit();
            publishFleet();
            REQUIRE(change(promote("1.0.0")).status == 200);
        }
        std::string url() { return "http://127.0.0.1:" + std::to_string(s->server().oldClientsPort()); }
        std::string code()
        {
            const auto c = *EnrolCode::from(Crypto::randomBytes(EnrolCode::kHalf), sam);
            const auto a = post("/admin/enrolment/codes", Json().set("hash", c.hash()).set("uses", 1).set("until", Time::toIso(Time::now() + std::chrono::hours(24))).set("old", true));
            REQUIRE_MESSAGE(a.status == 200, a.text);
            return c.text();
        }
        Json machines() { return s->call("GET", "/admin/enrolment", admin).body["machines"]; }
        certs::EnrolledMachine machine()
        {
            const auto m = certs::EnrolledMachine::read(machines()[0], now(), fleet.root, {sam});
            REQUIRE(m);
            return *m;
        }
        Json settings(const std::string &id) { return s->call("GET", "/admin/machine-settings/machines/" + id, admin).body; }
        void set(const Json &what)
        {
            const auto a = s->call("PUT", "/admin/machine-settings", admin, Json().set("scope", "fleet").set("name", "").set("set", what));
            REQUIRE_MESSAGE(a.status == 200, a.text);
        }
        void sign()   // what waits for a person
        {
            Json files = Json::Array{};
            const Json waiting = s->call("GET", "/admin/machine-settings/waiting", admin).body["files"];
            for (const Json &one : waiting.array()) files.push(Json().set("file", one["file"]).set("signature", Signatures::file(DocumentKind::Settings, one["file"].asString(), sam)));
            REQUIRE(files.size() > 0);
            const auto a = post("/admin/machine-settings/signed", Json().set("files", files));
            REQUIRE_MESSAGE(a.status == 200, a.text);
        }
    };

    struct OldPc {
        test::FakeMachine m;
        std::string folder, line;       // `line`: all that went over the network
        int code = -1;
        std::string error;
        lite::View view;
        std::vector<std::string> sent;  // each connection's bytes, both ways
        OldPc(Bench &b, const std::string &name, const std::string &enrolCode, Json more = Json::Object{}) : folder(b.dir.path() + "/" + name)
        {
            m.name = name;
            m.time = Time::now();
            m.onConnect = [this](const std::string &server, int port, std::string *why) { return test::SocketStream::to(server, port, why, &line); };
            REQUIRE(Fs::makeDirs(folder));
            more.set("root_certificate", Crypto::toBase64(b.fleet.root.front().der())).set("source", Json().set("url", b.url() + "/updates"));
            more.set("report", Json().set("url", b.url()).set("telemetry", true));
            if (!enrolCode.empty()) more.set("enrol_code", enrolCode);
            REQUIRE(Fs::writeFileAtomic(folder + "/config.jsn", more.dump()));
        }
        int run(const std::vector<std::string> &args = {"check"})
        {
            Cli cli(m, folder);
            code = cli.run(args);
            error = cli.error();
            view = cli.view();
            m.time += std::chrono::seconds(2);
            m.uptime += 2;
            return code;
        }
        std::string fact(const std::string &name) const
        {
            for (const auto &[n, v] : view.facts) if (n == name) return v;
            return {};
        }
        Json state() const { return Json::parse(Fs::readFile(folder + "/state.jsn", 1 << 22).value_or("")).value_or(Json()); }
        std::string config() const { return Fs::readFile(folder + "/config.jsn", 1 << 20).value_or(""); }
    };
    static Json json(const char *text) { return *Json::parse(text); }

    // An old system in an emulator. The fleet sets what it installs; for the products it needs a person, once the machine is known.
    struct Live {
        Bench b;
        std::string folder = b.dir.path() + "/vm", root = UPDRAFT_SOURCE_DIR, platform, config;
        Live(const std::string &platformName, const std::string &asset, const std::string &script) : platform(platformName)
        {
            const std::string at = b.updates + "/releases/app/v1.0.0", server = "http://10.0.2.100";
            const Json artifact = Json().set("platform", platform).set("asset", asset).set("size", std::int64_t(script.size())).set("sha256", Crypto::sha256Hex(script)).set("installer", Json().set("type", "custom"));
            const std::string manifest = Json().set("product", "app").set("version", "1.0.0").set("artifacts", Json(Json::Array{artifact})).dump();
            REQUIRE(Fs::makeDirs(at));
            REQUIRE((Fs::writeFileAtomic(at + "/" + asset, script) && Fs::writeFileAtomic(at + "/manifest.json", manifest) && Fs::writeFileAtomic(at + "/manifest.json.sig", Signatures::file(DocumentKind::Release, manifest, b.alex))));
            b.set(json(R"({"install_mode":"auto","host_groups":["old"],"products":[{"name":"app"}],"external_installers.enabled":true,"external_installers.products":["app"]})"));
            config = Json().set("root_certificate", Crypto::toBase64(b.fleet.root.front().der())).set("source", Json().set("url", server + "/updates"))
                         .set("report", Json().set("url", server).set("telemetry", true)).set("enrol_code", b.code()).set("locks", Json(Json::Array{"host_groups"})).dump();
        }
        void run(std::vector<std::string> command)
        {
            command.insert(command.begin(), "SERVE=80:" + std::to_string(b.s->server().oldClientsPort()));
            auto vm = std::async(std::launch::async, [&] {
                base::Process::Options o;
                o.timeoutMs = 400000;
                o.captureStderr = true;
                return base::Process::run("/usr/bin/env", command, o);
            });
            const auto waits = [&] { return b.s->call("GET", "/admin/machine-settings/waiting", b.admin).body["files"].size() > 0; };
            while (vm.wait_for(std::chrono::milliseconds(200)) != std::future_status::ready && !waits()) {}
            const bool joined = waits();
            if (joined) b.sign();
            const auto r = vm.get();
            REQUIRE_MESSAGE(joined, (r.output + r.errorOutput));
        }
        std::string file(const std::string &name) const { return Fs::readFile(folder + "/result/" + name, 1 << 20).value_or("(no " + name + ")"); }
        void look(const std::string &configFile, const std::string &proof)
        {
            const auto m = b.machine();
            CHECK(m.standing == Standing::Fits);
            CHECK((Text::contains(file(configFile), "root_certificate") && !Text::contains(file(configFile), "enrol_code")));
            CHECK_MESSAGE(Text::contains(file(proof), "installed"), file(proof));
            const Json seen = b.settings(m.machine)["seen"];
            CHECK_MESSAGE((seen["everyday"].asInt() > 0 && seen["protected"].asInt() > 0 && !seen["trial"].asBool() && seen["locks"].size() == 1), seen.dump());
            const std::string known = b.s->call("GET", "/admin/machines/" + m.machine, b.admin).body.dump();
            CHECK_MESSAGE((Text::contains(known, platform) && Text::contains(known, "\"installed\":\"1.0.0\"")), known);
        }
    };

public:
    void joinsReportsAndTakesSettings()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code(), json(R"({"locks":["install_mode"]})"));
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());
        REQUIRE(!Text::contains(pc.config(), "enrol_code"));                 // nobody finds it there afterwards
        const auto joined = b.machine();
        REQUIRE(joined.standing == Standing::Fits);                         // its key was made from this code, whatever the server says
        UPDRAFT_COMPARE(pc.fact("Key of this computer"), KeyFingerprint::of(joined.key));
        const std::string id = joined.machine;
        const Json known = b.s->call("GET", "/admin/machines/" + id, b.admin).body;
        REQUIRE_MESSAGE((Text::contains(known.dump(), "windows9x-x86") && Text::contains(known.dump(), "agent.old_system")), known.dump());
        REQUIRE(!Text::contains(known.dump(), "OLDPC"));
        UPDRAFT_COMPARE(b.settings(id)["seen"]["locks"][0].asString(), std::string("install_mode"));

        // Everyday ones from the server and the products from a person: read at once, in the same run.
        b.set(json(R"({"install_mode":"auto","host_groups":["old"],"terminal.enabled":true,"products":[{"name":"app","repo":"o/r","channel":"stable"}],"external_installers.enabled":true,"external_installers.products":["app"]})"));
        REQUIRE(pc.run() == Cli::Ok);
        b.sign();
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        REQUIRE((pc.view.software.size() == 1 && pc.view.software[0].name == "app"));
        UPDRAFT_COMPARE(pc.fact("Groups"), std::string("old"));
        UPDRAFT_COMPARE(pc.fact("Settings by the fleet"), std::string("5, 1 of them not possible here"));   // install_mode is locked
        const Json seen = b.settings(id)["seen"];
        REQUIRE((seen["everyday"].asInt() > 0 && seen["protected"].asInt() > 0 && !seen["trial"].asBool()));
        UPDRAFT_COMPARE(seen["ignored"].dump(), std::string(R"(["terminal.enabled"])"));
        UPDRAFT_COMPARE(b.s->call("GET", "/admin/machine-settings/waiting", b.admin).body["files"].size(), std::size_t(0));

        // What it can't use is refused with the reason, and the rest goes on.
        b.set(json(R"({"source.url":"https://updates.example.org/"})"));
        b.sign();
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE_MESSAGE(Text::contains(b.settings(id)["seen"]["refused"]["protected"]["why"].asString(), "https:"), b.settings(id).dump());
        UPDRAFT_COMPARE(pc.view.software.size(), std::size_t(1));
    }

    void tellsHowAnInstallEnded()
    {
        Bench b;
        const std::string bytes = "@echo off\r\n", at = b.updates + "/releases/app/v1.0.0";
        const Json artifact = Json().set("platform", "windows9x-x86").set("asset", "APP.BAT").set("size", std::int64_t(bytes.size())).set("sha256", Crypto::sha256Hex(bytes)).set("installer", Json().set("type", "custom"));
        const std::string manifest = Json().set("product", "app").set("version", "1.0.0").set("artifacts", Json(Json::Array{artifact})).dump();
        REQUIRE(Fs::makeDirs(at));
        REQUIRE((Fs::writeFileAtomic(at + "/APP.BAT", bytes) && Fs::writeFileAtomic(at + "/manifest.json", manifest) && Fs::writeFileAtomic(at + "/manifest.json.sig", Signatures::file(DocumentKind::Release, manifest, b.alex))));
        OldPc pc(b, "OLDPC", b.code(), json(R"({"products":[{"name":"app"}],"external_installers":{"enabled":true,"products":["app"]}})"));
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        const auto app = [&] { return b.s->call("GET", "/admin/fleet?product=app", b.admin).body["products"][0]; };
        REQUIRE_MESSAGE(Text::contains(app()["ready"].dump(), "approval"), app().dump());
        pc.m.result.exitCode = 1;
        REQUIRE(pc.run({"install", "app"}) == Cli::Failed);
        UPDRAFT_COMPARE(app()["outcomes"]["failed"].asInt(), std::int64_t(1));
        pc.m.result.exitCode = 0;
        // nobody answers when it has something to say: said the next time
        const auto network = pc.m.onConnect;
        pc.m.onRun = [&](const lite::RunRequest &) { pc.m.onConnect = {}; };
        REQUIRE_MESSAGE(pc.run({"install", "app"}) == Cli::Ok, pc.error);
        UPDRAFT_COMPARE(pc.state()["unsent"].size(), std::size_t(1));
        pc.m.onConnect = network;
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(app()["outcomes"]["succeeded"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE(pc.state()["unsent"].size(), std::size_t(0));
        REQUIRE(Text::contains(app()["versions"].dump(), "1.0.0"));
    }

    // The real programs on the real systems, in emulators that reach this server and nothing else. Images are only read.
    // UPDRAFT_WINDOWS95=<disk image> build/mac-debug/tests/tst_old_members -tc='*aRealWindows95*'
    void aRealWindows95()
    {
        const char *image = std::getenv("UPDRAFT_WINDOWS95");
        if (!image) return;
        Live l("windows9x-x86", "APP.BAT", "@echo off\r\necho installed > C:\\UPDRAFT\\PROOF.TXT\r\n");
        REQUIRE((Fs::makeDirs(l.folder + "/APP") && Fs::writeFileAtomic(l.folder + "/APP/config.jsn", l.config)));
        std::filesystem::copy_file(l.root + "/build/win9x/updraft9x.exe", l.folder + "/APP/UPDRAFT9X.EXE");
        std::string go = "cd APP\r\n";
        for (int i = 0; i < 12; ++i) go += "UPDRAFT9X.EXE check > ..\\CHECK.TXT\r\n";
        REQUIRE(Fs::writeFileAtomic(l.folder + "/GO.BAT", go + "UPDRAFT9X.EXE status > ..\\STATUS.TXT\r\ncopy config.jsn ..\\CONFIG.JSN\r\n"));
        l.run({"QEMU=1", l.root + "/tools/win9x/run-on-windows95.sh", image, l.folder, "300"});
        l.look("CONFIG.JSN", "PROOF.TXT");
        CHECK(Text::contains(l.file("STATUS.TXT"), "app  1.0.0"));
    }

    // UPDRAFT_MACOS9_CD=<install CD> UPDRAFT_MACOS9_DISK=<initialised disk>, and HFS as in run-on-macos9.sh. UPDRAFT_RESULTS=<folder> keeps the pictures.
    void aRealMacOs9()
    {
        const char *cd = std::getenv("UPDRAFT_MACOS9_CD"), *disk = std::getenv("UPDRAFT_MACOS9_DISK");
        if (!cd || !disk) return;
        Live l("macos9-ppc", "app.applescript", "set f to open for access file \"Updraft:Proof\" with write permission\nwrite \"installed\" to f\nclose access f\n");
        REQUIRE((Fs::makeDirs(l.folder) && Fs::writeFileAtomic(l.folder + "/config.jsn", l.config)));
        l.run({l.root + "/tools/oldsystems/run-on-macos9.sh", cd, disk, l.folder, "6"});
        if (const char *keep = std::getenv("UPDRAFT_RESULTS")) std::filesystem::copy(l.folder + "/result", keep, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
        l.look("config.jsn", "Proof");
    }

    void theListenerLearnsNothing()
    {
        Bench b;
        const std::string code = b.code();
        OldPc pc(b, "OLDPC", code);
        REQUIRE(pc.run() == Cli::Ok);
        const std::string id = b.machine().machine, member = pc.state()["member"].dump();
        for (const std::string &secret : {id, std::string("reports"), std::string("settings_seen"), std::string("windows9x"), std::string("statement"), std::string("Updraft-Machine"), pc.state()["member"]["realm"].asString()})
            REQUIRE_MESSAGE(!Text::contains(pc.line, secret), secret);
        const auto c = EnrolCode::parse(code, nullptr);
        for (const std::string &half : {c->open(), c->secret()}) REQUIRE((!Text::contains(pc.line, Crypto::toBase64(half)) && !Text::contains(pc.line, half)));

        // Sent once more, as recorded: the server has seen it. Changed: it does not open.
        const std::string start = "POST /v1/old", http = pc.line;
        const std::size_t last = http.rfind(start), body = http.find("\r\n\r\n", last) + 4, end = http.find("HTTP/1.", body);
        const std::string recorded = http.substr(body, end - body);
        const auto plain = [&](const std::string &text) { return test::Fetch::run("POST", b.url() + "/v1/old", {}, text); };
        const auto again = plain(recorded);
        UPDRAFT_COMPARE(again.status, 200);
        const auto e = SealedPost::parse(recorded, nullptr);
        REQUIRE(e);
        std::string key;
        const auto shared = Crypto::agree(*Crypto::fromBase64(pc.state()["member"]["key"].asString(), 64), e->to);   // what only this machine and the server know
        REQUIRE(SealedPost::open(*e, shared, &key));
        std::string why;
        const auto said = SealedPost::openAnswer(again.body, key, &why);
        REQUIRE((said && said->status == 409));
        Json changed = *Json::parse(recorded);
        std::string box = *Crypto::fromBase64Up(changed["box"].asString(), 1 << 20);
        box[box.size() / 2] = char(box[box.size() / 2] ^ 1);
        UPDRAFT_COMPARE(plain(changed.set("box", Crypto::toBase64(box)).dump()).status, 400);
        for (const char *bad : {"", "{}", R"({"format":1})", R"({"format":2,"from":"","to":"","box":""})"}) UPDRAFT_COMPARE(plain(bad).status, 400);
        // An answer is for one request only, and a request sent back is no answer.
        const std::size_t answers = http.find("\r\n\r\n", http.find("HTTP/1.", http.find(start))) + 4;
        const std::string earlier = http.substr(answers, http.find("GET ", answers) == std::string::npos ? std::string::npos : std::min(http.find("GET ", answers), http.find(start, answers)) - answers);
        REQUIRE((!SealedPost::openAnswer(earlier, key, &why) && !SealedPost::openAnswer(recorded, key, &why)));
    }

    // Whoever stands in for the server gets nothing: the trust file says whose key counts.
    void talksOnlyToTheFleetsServer()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        const auto thief = Crypto::generateKeyPair();
        std::string asked;
        const auto real = pc.m.onConnect;
        class Reply : public lite::Stream {
        public:
            Reply(std::string answer, std::string *asked, std::unique_ptr<lite::Stream> real) : m_answer(std::move(answer)), m_asked(asked), m_real(std::move(real)) {}
            bool write(const char *from, std::size_t n) override
            {
                const std::string text(from, n);
                m_mine = Text::contains(text, "/v1/old");
                if (m_mine) *m_asked += text;
                return m_mine || m_real->write(from, n);
            }
            std::ptrdiff_t read(char *to, std::size_t max) override
            {
                if (!m_mine) return m_real->read(to, max);
                const std::size_t n = std::min(max, m_answer.size());
                m_answer.copy(to, n);
                m_answer.erase(0, n);
                return std::ptrdiff_t(n);
            }
            bool finish() override { return true; }
        private:
            std::string m_answer, *m_asked;
            std::unique_ptr<lite::Stream> m_real;
            bool m_mine = false;
        };
        const std::string hello = Json().set("key", Crypto::toBase64(thief.publicKey)).dump();
        pc.m.onConnect = [&](const std::string &s, int p, std::string *w) -> std::unique_ptr<lite::Stream> { return std::make_unique<Reply>("HTTP/1.0 200 OK\r\n\r\n" + hello, &asked, real(s, p, w)); };
        REQUIRE(pc.run() == Cli::Ok);                                        // updates go on without it
        REQUIRE_MESSAGE(Text::contains(pc.fact("Fleet server"), "not in the trust file"), pc.fact("Fleet server"));
        REQUIRE(!Text::contains(asked, "POST"));
        REQUIRE(Text::contains(pc.config(), "enrol_code"));

        // Nor to a person's key, a build server's, or a server that is for other machines.
        const Trust t = b.now();
        const auto of = [](const std::string &secret) { return secret.substr(32); };
        REQUIRE(Text::contains(t.serverProblem(of(b.sam), b.machines().size() ? "" : std::string(32, 'a'), Time::now()), "not in the trust file"));
        pc.m.onConnect = real;
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());
    }

    void renewsItsKeyWithoutRandomNumbers()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        REQUIRE(pc.run() == Cli::Ok);
        const auto first = b.machine();
        const std::string sams = certs::MachineVouch::make(first.machine, first.key, *certs::Certificate::parse(b.fleet.account("sam").certificates.front().x509, nullptr), b.sam, Time::now());
        REQUIRE(b.post("/admin/machines/" + first.machine + "/vouch", Json().set("vouch", sams)).status == 200);
        // the server's certificate would have ended for this computer's clock, so only its own key is old
        Json s = pc.state();
        const auto age = [&](int days) {
            Json member = pc.state()["member"];
            Json all = pc.state();
            REQUIRE(Fs::writeFileAtomic(pc.folder + "/state.jsn", all.set("member", member.set("made", Time::toIso(pc.m.time - std::chrono::hours(24 * days)))).dump()));
        };
        age(59);
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE(b.machine().key == first.key);
        age(61);
        REQUIRE(pc.run() == Cli::Ok);
        const auto second = b.machine();
        REQUIRE((second.key != first.key && second.standing == Standing::Vouched));   // it follows from the key somebody vouched for
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());

        // The answer gets lost: the server has the new key already, and the computer asks again with the old one.
        age(61);
        const auto network = pc.m.onConnect;
        int posts = 0;
        pc.m.onConnect = [&](const std::string &server, int port, std::string *why) -> std::unique_ptr<lite::Stream> {
            class Deaf : public lite::Stream {
            public:
                Deaf(std::unique_ptr<lite::Stream> s, int *posts) : m_s(std::move(s)), m_posts(posts) {}
                bool write(const char *from, std::size_t n) override { m_deaf = Text::contains(std::string(from, n), "POST") && ++*m_posts == 2; return m_s->write(from, n); }
                std::ptrdiff_t read(char *to, std::size_t max) override { const auto n = m_s->read(to, max); return m_deaf ? -1 : n; }
                bool finish() override { return true; }
            private:
                std::unique_ptr<lite::Stream> m_s;
                int *m_posts;
                bool m_deaf = false;
            };
            auto s = network(server, port, why);
            return s ? std::make_unique<Deaf>(std::move(s), &posts) : nullptr;
        };
        REQUIRE(pc.run() == Cli::Ok);
        pc.m.onConnect = network;
        REQUIRE(pc.run() == Cli::Ok);
        const auto third = b.machine();
        REQUIRE((third.key != second.key && third.standing == Standing::Vouched && pc.state()["member"]["next"].isNull()));
        UPDRAFT_COMPARE(pc.fact("Key of this computer"), KeyFingerprint::of(third.key));
    }

    void aClockThatGoesBackACopyAndTheDoor()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        REQUIRE(pc.run() == Cli::Ok);
        pc.m.time -= std::chrono::minutes(3);                                 // and the records say less than the server knows
        Json member = pc.state()["member"], all = pc.state();
        REQUIRE(Fs::writeFileAtomic(pc.folder + "/state.jsn", all.set("member", member.set("counter", 5)).dump()));
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());

        // Two computers from one disk
        OldPc twin(b, "TWIN", {});
        std::filesystem::copy_file(pc.folder + "/state.jsn", twin.folder + "/state.jsn");
        twin.m.name = "OLDPC";
        for (int i = 0; i < 2; ++i) { twin.run(); pc.run(); }
        REQUIRE_MESSAGE((Text::contains(pc.fact("Fleet server"), "another copy") && Text::contains(twin.fact("Fleet server"), "another copy")), pc.fact("Fleet server"));

        // Let in again, with a new code; an old one is no way back
        const std::string id = b.machines()[0]["machine"].asString();
        REQUIRE(b.post("/admin/machines/" + id + "/access", Json().set("access", "again")).status == 200);
        Json c = *Json::parse(pc.config());
        REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", c.set("enrol_code", b.code()).dump()));
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());
        REQUIRE(b.machine().standing == Standing::Fits);
        REQUIRE(b.post("/admin/machines/" + id + "/access", Json().set("access", "shut")).status == 200);
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE(Text::contains(pc.fact("Fleet server"), "shut out"));
    }

    void goesBackWithoutItsServer()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        REQUIRE(pc.run() == Cli::Ok);
        const auto network = pc.m.onConnect;
        b.set(json(R"({"host_groups":["old"]})"));
        // the settings arrive, and from then on nobody answers
        int reports = 0;
        pc.m.onConnect = [&](const std::string &server, int port, std::string *why) -> std::unique_ptr<lite::Stream> {
            if (pc.state()["settings"].isString() && !Json::parse(pc.state()["settings"].asString()).value_or(Json())["trial"].isNull() && ++reports) { *why = "gone"; return nullptr; }
            return network(server, port, why);
        };
        pc.run();
        REQUIRE(reports > 0);
        UPDRAFT_COMPARE(pc.fact("Groups"), std::string("old"));
        for (int i = 0; i < SettingsKeeper::kStarts; ++i) pc.run();
        UPDRAFT_COMPARE(pc.fact("Groups"), std::string());
        pc.m.onConnect = network;
        REQUIRE(pc.run() == Cli::Ok);                                        // tried once more, now it works
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Groups"), std::string("old"));
    }

    // It stopped while the code was taken out of the settings.
    void theSettingsSurviveTheCode()
    {
        Bench b;
        OldPc pc(b, "OLDPC", {});
        std::filesystem::rename(pc.folder + "/config.jsn", pc.folder + "/config.new");
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE(Text::contains(pc.fact("Fleet server"), "needs an enrolment code"));
        REQUIRE(Fs::existsAny(pc.folder + "/config.jsn"));

        FleetServer::Options o;                                               // without a key of its own there is nothing to seal for
        o.http.port = 0;
        o.oldClientsPort = 0;
        std::string why;
        FleetServer none(o);
        REQUIRE((!none.start(&why) && Text::contains(why, "sign-as")));
    }
};

UPDRAFT_CASE(TstOldMembers, joinsReportsAndTakesSettings)
UPDRAFT_CASE(TstOldMembers, tellsHowAnInstallEnded)
UPDRAFT_CASE(TstOldMembers, aRealWindows95)
UPDRAFT_CASE(TstOldMembers, aRealMacOs9)
UPDRAFT_CASE(TstOldMembers, theListenerLearnsNothing)
UPDRAFT_CASE(TstOldMembers, talksOnlyToTheFleetsServer)
UPDRAFT_CASE(TstOldMembers, renewsItsKeyWithoutRandomNumbers)
UPDRAFT_CASE(TstOldMembers, aClockThatGoesBackACopyAndTheDoor)
UPDRAFT_CASE(TstOldMembers, goesBackWithoutItsServer)
UPDRAFT_CASE(TstOldMembers, theSettingsSurviveTheCode)
