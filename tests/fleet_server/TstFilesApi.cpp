// The fleet server's shelf for encrypted files, over real requests: what people leave for machines, what machines leave
// for people, and who gets none of it.
#include "../accounts/AccountsServer.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/TempDir.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/files/Parcel.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <filesystem>

using namespace updraft;
using base::Crypto;
using base::Json;
using base::Time;
using files::Parcel;
using Kind = files::Operation::Kind;

class TstFilesApi
{
public:
    void aParcelGoesToTheMachine()
    {
        start();

        const std::string body = bytes(3 * Parcel::kLocked + 500);

        // nothing goes out before all of it is here
        const auto begun = begin(body.size());

        REQUIRE_MESSAGE(begun.status == 200, begun.text);

        const fleet::Command c = command(Kind::Send, body.size());

        REQUIRE(base::Text::contains(push(c).text, "not all of the files"));
        UPDRAFT_COMPARE(put(0, body.substr(0, Parcel::kLocked)), std::string("200 1"));
        UPDRAFT_COMPARE(put(3, body.substr(3 * Parcel::kLocked)), std::string("409 1"));  // from there instead
        UPDRAFT_COMPARE(put(1, body.substr(Parcel::kLocked, 100)), std::string("400 1")); // half a chunk

        // it stops, the server too, and it goes on where it was
        restart();
        UPDRAFT_COMPARE(begin(body.size()).body["have"].asInt(), 1);
        UPDRAFT_COMPARE(put(1, body.substr(Parcel::kLocked)), std::string("200 4"));

        const auto sent = push(c);

        REQUIRE_MESSAGE(sent.status == 200, sent.text);
        UPDRAFT_COMPARE(begin(body.size()).status, 409); // it is the command's now
        UPDRAFT_COMPARE(s->call("DELETE", "/admin/files/" + kName, admin).status, 404);

        const auto got = machine("/v1/files/" + c.id + "/get/1/3", {});

        UPDRAFT_COMPARE(got.status, 200);
        REQUIRE(got.body == body.substr(Parcel::kLocked));
        UPDRAFT_COMPARE(machine("/v1/files/" + c.id + "/get/4/1", {}).status, 400);
        UPDRAFT_COMPARE(machine("/v1/files/" + c.id + "/get/0/65", {}).status, 400);
        UPDRAFT_COMPARE(machine("/v1/files/another/get/0/1", {}).status, 404);
        UPDRAFT_COMPARE(machine("/v1/files/" + c.id + "/begin", {}).status, 404); // nothing comes back of this one
    }

    void anotherMachineGetsNothing()
    {
        start();

        const std::string body = bytes(900);

        REQUIRE(begin(body.size()).status == 200);
        UPDRAFT_COMPARE(put(0, body), std::string("200 1"));

        const fleet::Command c = command(Kind::Send, body.size(), std::string(32, 'a'));

        REQUIRE(push(c).status == 200);
        UPDRAFT_COMPARE(machine("/v1/files/" + c.id + "/get/0/1", {}).status, 404);
        UPDRAFT_COMPARE(test::Fetch::run("POST", s->base() + "/v1/files/" + c.id + "/get/0/1", "nobody").status, 401);
    }

    void machinesLeaveTheirs()
    {
        start();

        const fleet::Command c = command(Kind::Get, 0);
        const std::string body = bytes(Parcel::kLocked + 700);

        const auto letter = [](const std::string& text, std::size_t size)
        {
            return Json().set("size", std::int64_t(size)).set("letter", Crypto::toBase64(text)).dump();
        };

        REQUIRE(push(c).status == 200);

        const std::string at = "/v1/files/" + c.id;

        UPDRAFT_COMPARE(machine(at + "/put/0", body.substr(0, Parcel::kLocked)).status, 404); // begin it first
        UPDRAFT_COMPARE(machine(at + "/begin", letter("first", body.size())).status, 200);
        UPDRAFT_COMPARE(machine(at + "/put/0", body.substr(0, Parcel::kLocked)).status, 200);

        Json all = s->call("GET", "/admin/files/" + c.id, admin).body["parcels"];

        UPDRAFT_COMPARE(all.size(), 1U);
        UPDRAFT_COMPARE(all[0]["machine"].asString(), kMachine);
        REQUIRE((!all[0]["ready"].asBool() && all[0]["have"].asInt() == 1));
        UPDRAFT_COMPARE(all[0]["letter"].asString(), Crypto::toBase64("first"));

        // what changed meanwhile begins anew, the same goes on
        UPDRAFT_COMPARE(
            Json::parse(machine(at + "/begin", letter("first", body.size())).body)->operator[]("have").asInt(), 1);
        UPDRAFT_COMPARE(
            Json::parse(machine(at + "/begin", letter("second", body.size())).body)->operator[]("have").asInt(), 0);
        UPDRAFT_COMPARE(machine(at + "/put/0", body).status, 200);

        const auto got = test::Fetch::run("GET", s->base() + "/admin/files/" + c.id + "/" + kMachine + "/0/2", admin);

        UPDRAFT_COMPARE(got.status, 200);
        REQUIRE(got.body == body);
    }

    void thereIsALimit()
    {
        start(3 * Parcel::kLocked);
        UPDRAFT_COMPARE(begin(4 * Parcel::kLocked).status, 507);
        UPDRAFT_COMPARE(begin(7).status, 400); // no parcel has this size
        UPDRAFT_COMPARE(begin(2 * Parcel::kLocked).status, 200);
        UPDRAFT_COMPARE(begin(2 * Parcel::kLocked, std::string(32, 'b')).status, 507); // promised is taken
        UPDRAFT_COMPARE(begin(900, "../../etc/passwd").status, 400);
        UPDRAFT_COMPARE(s->call("DELETE", "/admin/files/" + kName, admin).status, 200);
        UPDRAFT_COMPARE(begin(2 * Parcel::kLocked, std::string(32, 'b')).status, 200);
    }

    void offUntilItHasAFolder()
    {
        start(kRoom, false);
        REQUIRE(!s->call("GET", "/admin/files", admin).body["on"].asBool());
        UPDRAFT_COMPARE(begin(900).status, 409);
        REQUIRE(base::Text::contains(push(command(Kind::Get, 0)).text, "keeps no files"));

        const auto there = push(command(Kind::Delete, 0)); // nothing travels

        REQUIRE_MESSAGE(there.status == 200, there.text);
    }

    void whatNobodyNeedsGoes()
    {
        std::string why;
        const auto db = db::Database::open("sqlite::memory:", &why);

        REQUIRE_MESSAGE(db, why);

        FileShelf shelf(*db);
        const auto now = Time::now();

        const auto names = [this]
        {
            std::error_code ec;
            int n = 0;

            for (const auto& one : std::filesystem::directory_iterator(folder, ec))
            {
                n += one.is_regular_file() ? 1 : 0;
            }

            return n;
        };

        REQUIRE((shelf.createTable(&why) && shelf.open({ folder }, &why)));

        for (const char c : { 'a', 'b' })
        {
            UPDRAFT_COMPARE(shelf.begin(std::string(32, c), 900, "ada", now).why, std::string());
            REQUIRE(shelf.put(std::string(32, c), "ada", 0, bytes(900), now).why.empty());
        }

        UPDRAFT_COMPARE(shelf.put(std::string(32, 'a'), "eve", 0, bytes(900), now).status, 404);
        shelf.take(std::string(32, 'a'), "c1", now);
        REQUIRE(base::Fs::writeFileAtomic(folder + "/" + std::string(32, 'c'), "nobody knows it"));
        REQUIRE(base::Fs::writeFileAtomic(folder + "/README", "not ours"));
        shelf.tick(now);
        UPDRAFT_COMPARE(names(), 3);
        shelf.tick(now + std::chrono::hours(30)); // no command named it
        UPDRAFT_COMPARE(names(), 2);
        shelf.tick(now + std::chrono::hours(24 * 8));
        UPDRAFT_COMPARE(names(), 1);
    }

private:
    static constexpr std::int64_t kRoom = std::int64_t(1) << 30;
    static inline const std::string kName = std::string(32, '1');
    static inline const std::string kMachine = std::string(32, 'e'); // whom TestMachines means by a body without a name

    static std::string bytes(std::size_t n)
    {
        std::string out(n, 'x');

        for (std::size_t i = 0; i < n; i += 97)
        {
            out[i] = char('a' + i % 23);
        }

        return out;
    }

    void start(std::int64_t limit = kRoom, bool on = true) // each time anew
    {
        const std::string place = dir.filePath("server-" + std::to_string(++servers));

        REQUIRE(base::Fs::makeDirs(place));
        s = std::make_unique<test::AccountsServer>(place + "/fleet.sqlite");
        s->options().files.folder = on ? place + "/files" : std::string();
        s->options().files.keepFree = 0;
        s->options().files.limit = limit;
        s->options().http.maxRequest = 1 << 20;
        s->start();
        admin = s->anAdmin();
    }

    void restart()
    {
        s->stop();
        s->start();
        admin = s->anAdmin();
    }

    test::AccountsServer::Answer begin(std::size_t size, const std::string& name = kName) const
    {
        return s->call("POST", "/admin/files", admin, Json().set("name", name).set("size", std::int64_t(size)));
    }

    std::string put(int chunk, const std::string& body) const // "200 4": what it has by then
    {
        const auto a = test::Fetch::run("PUT", s->base() + "/admin/files/" + kName + "/" + std::to_string(chunk), admin,
                                        body, "application/octet-stream");

        return std::to_string(a.status) + " " + std::to_string(Json::parse(a.body).value_or(Json())["have"].asInt());
    }

    test::Fetch::Answer machine(const std::string& path, const std::string& body) const
    {
        return test::Fetch::run("POST", s->base() + path, {}, body);
    }

    fleet::Command command(Kind kind, std::size_t size, const std::string& to = kMachine)
    {
        fleet::FileJob job;

        job.op.kind = kind;
        job.op.paths = { kind == Kind::Send ? "a.txt" : "/srv/a.txt" };
        job.back = kind == Kind::Get;

        if (kind == Kind::Send)
        {
            job.op.to = "/srv";
            job.parcel = kName;
            job.size = size;
            job.key = std::string(Parcel::kKey, 'k');
        }

        fleet::CommandTarget target;

        target.machines = { to };

        auto built = fleet::CommandBuilder::buildFileJob(job, target, Time::now(), serial, 60);

        REQUIRE_MESSAGE(built.command, built.error);
        serial = built.command->serial;
        built.command->account = by.id();
        built = sealed_script::ScriptSealer::seal(*built.command, { { to, Crypto::generateKeyPair().publicKey } }, {},
                                                  by.pair.secretKey);
        REQUIRE_MESSAGE(built.command, built.error);
        return *built.command;
    }

    test::AccountsServer::Answer push(const fleet::Command& c) const
    {
        return s->call("POST", "/admin/commands", admin, *Json::parse(test::Operators::sign(c, by)));
    }

    test::TempDir dir;
    std::string folder = dir.filePath("shelf");
    int servers = 0;
    std::unique_ptr<test::AccountsServer> s;
    std::string admin;
    std::int64_t serial = 0;
    test::Operator by = test::Operator::everything();
};

UPDRAFT_CASE(TstFilesApi, aParcelGoesToTheMachine)
UPDRAFT_CASE(TstFilesApi, anotherMachineGetsNothing)
UPDRAFT_CASE(TstFilesApi, machinesLeaveTheirs)
UPDRAFT_CASE(TstFilesApi, thereIsALimit)
UPDRAFT_CASE(TstFilesApi, offUntilItHasAFolder)
UPDRAFT_CASE(TstFilesApi, whatNobodyNeedsGoes)
