// Who may join the fleet, whose key counts, and what a stolen machine can't do: nothing in another one's name.
#include "../accounts/AccountsServer.h"
#include "Files.h"
#include "ProofLedger.h"
#include "TestFleet.h"
#include "updraft/agent/MachineIdentity.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/certs/MachineVouch.h"

using namespace updraft;
using accounts::Role;
using base::Crypto;
using base::Json;
using base::Text;
using base::Time;
using base::TimePoint;
using test::AccountsServer;
using test::TestMachines;

namespace
{

const std::string kOne(32, '1'), kTwo(32, '2');
constexpr std::chrono::hours kDay{ 24 };

// A machine that does by hand what the agent does.
struct Hand
{
    std::string machine, realm;
    Crypto::KeyPair key = Crypto::generateKeyPair();
    std::string run = "00000000000000b1";
    std::int64_t counter = 1'000'000;

    Json joining(const EnrolCode& c) const
    {
        return Json()
            .set("code", Crypto::toBase64(c.open()))
            .set("statement", MachineKey::make(machine, key.secretKey))
            .set("check", EnrolCode::check(c.secret(), machine, key.publicKey));
    }

    std::string header(const std::string& path, const std::string& body, const std::string& method = "POST")
    {
        MachineProof p;
        p.machine = machine;
        p.run = run;
        p.counter = ++counter;
        return p.header({ method, path, body }, realm, key.secretKey);
    }
};

struct Bench
{
    AccountsServer s;
    Crypto::KeyPair maker = Crypto::generateKeyPair(); // the personal key of whoever makes the codes

    std::string admin;

    Bench()
    {
        s.start();
        s.add("root-admin", Role::Admin);
        admin = s.token("root-admin");
    }

    template <class F>
    auto reg(F f)
    {
        decltype(f(std::declval<MachineRegister&>())) r{};
        s.server().exclusively(
            [&]
            {
                r = f(TestMachines::registerOf(s.server()));
            });
        return r;
    }

    EnrolCode code(int uses = 1, const std::string& only = {}, std::chrono::hours lasts = kDay)
    {
        const EnrolCode c = *EnrolCode::from(Crypto::randomBytes(EnrolCode::kHalf), maker.secretKey);
        Json o = Json()
                     .set("hash", c.hash())
                     .set("label", "Front desk")
                     .set("uses", uses)
                     .set("until", Time::toIso(Time::now() + lasts));

        if (!only.empty())
        {
            o.set("machine", only);
        }

        const auto a = s.call("POST", "/admin/enrolment/codes", "shared", o);
        REQUIRE_MESSAGE(a.status == 200, a.text);
        return c;
    }

    AccountsServer::Answer post(const std::string& path, const std::string& body, const std::string& authorization)
    {
        io::HttpRequest r;
        r.method = "POST";
        r.url = s.base() + path;
        r.body = body;
        r.setHeader("Content-Type", "application/json");
        r.setHeader("Authorization",
                    authorization.empty() ? "none" : authorization); // or the test helper would sign it
        const auto a = test::Fetch::run(std::move(r));
        return { a.status, Json::parse(a.body).value_or(Json()), a.body };
    }

    AccountsServer::Answer join(Hand* m, const EnrolCode& c)
    {
        const auto a = post("/v1/enrol", m->joining(c).dump(), {});

        if (a.status == 200)
        {
            m->realm = a.body["realm"].asString();
        }

        return a;
    }

    Hand joined(const std::string& machine)
    {
        Hand m
        {
            machine,
            {}
        };

        const auto a = join(&m, code());
        REQUIRE_MESSAGE(a.status == 200, a.text);
        return m;
    }

    AccountsServer::Answer send(Hand* m, const std::string& path, const Json& body)
    {
        const std::string text = body.dump();
        return post(path, text, m->header(path, text));
    }

    Json listed(const std::string& machine)
    {
        const Json all = s.call("GET", "/admin/enrolment", "shared").body;
        for (const Json& m : all["machines"].array())
        {
            if (m["machine"].asString() == machine)
            {
                return m;
            }
        }

        return Json();
    }

    AccountsServer::Answer access(const std::string& machine, const char* what)
    {
        return s.call("POST", "/admin/machines/" + machine + "/access", admin, Json().set("access", what));
    }
};

Json facts(const std::string& machine)
{
    return Json()
        .set("machine", machine)
        .set("reports",
             Json::Array
             {
                 Json().set("type", "telemetry").set("machine", machine).set("facts", Json().set("disk.free_gb", 4))
             });
}

} // namespace

class TstMachineRegister
{
public:
    void aCodeLetsInWhomItIsFor()
    {
        Bench b;
        const EnrolCode one = b.code(), forTwo = b.code(1, kTwo), ended = b.code(1, {}, std::chrono::hours(1));

        Hand m
        {
            kOne,
            {}
        };

        UPDRAFT_COMPARE(
            b.join(&m, *EnrolCode::from(Crypto::randomBytes(16), b.maker.secretKey)).body["code"].asString(),
            std::string("code")); // never made here
        UPDRAFT_COMPARE(b.join(&m, forTwo).status, 403);
        const auto late = b.reg(
            [&](MachineRegister& r)
            {
                return r.enrol(m.joining(ended), Time::now() + std::chrono::hours(2));
            });
        UPDRAFT_COMPARE(late.body["code"].asString(), std::string("code"));
        REQUIRE(b.join(&m, one).status == 200);
        REQUIRE(!m.realm.empty());
        UPDRAFT_COMPARE(b.join(&m, one).status, 200); // the answer got lost: the same once more

        Hand other
        {
            kTwo,
            {}
        };

        UPDRAFT_COMPARE(b.join(&other, one).status, 403); // used up
        UPDRAFT_COMPARE(b.join(&other, forTwo).status, 200);

        // the server knows neither half of a code that would let it make one up, and the list shows no secret
        const std::string all = b.s.call("GET", "/admin/enrolment", "shared").text;
        REQUIRE(Text::contains(all, one.hash()));

        for (const std::string& secret : { one.text(), Crypto::toBase64(one.open()), Crypto::toBase64(one.secret()) })
        {
            REQUIRE(!Text::contains(all, secret));
        }

        // and whoever made it sees that the key is the machine's own
        const Json seen = b.listed(kOne);
        const std::string secret = EnrolCode::secretFor(seen["code"].asString(), b.maker.secretKey);
        REQUIRE(
            EnrolCode::checks(seen["check"].asString(), secret, kOne, *Crypto::fromBase64(seen["key"].asString(), 32)));
        REQUIRE(!EnrolCode::checks(seen["check"].asString(), secret, kOne, Crypto::generateKeyPair().publicKey));
    }

    void aCodeForManyIsUsedThatOften()
    {
        Bench b;
        const EnrolCode c = b.code(3);

        for (int i = 0; i < 5; ++i)
        {
            Hand m
            {
                std::string(31, '0') + std::to_string(i),
                {}
            };

            UPDRAFT_COMPARE(b.join(&m, c).status, i < 3 ? 200 : 403);
        }

        UPDRAFT_COMPARE(b.s.call("DELETE", "/admin/enrolment/codes/" + c.hash(), "shared").status, 200);
        UPDRAFT_COMPARE(b.s.call("DELETE", "/admin/enrolment/codes/" + c.hash(), "shared").status, 404);
    }

    void nobodyTakesAMachinesPlace()
    {
        Bench b;
        Hand real = b.joined(kOne), thief{ kOne, {} };
        UPDRAFT_COMPARE(b.join(&thief, b.code()).body["code"].asString(), std::string("known"));
        REQUIRE(!b.listed(kOne)["asked"].asString().empty()); // the console sees that someone tried
        UPDRAFT_COMPARE(b.send(&real, "/v1/report", facts(kOne)).status, 200);
        REQUIRE((b.access(kOne, "again").status == 403 &&
                 b.access(kOne, "again").body["set_up"].asBool())); // a session alone gives nobody its place
        b.s.enrol(b.admin);
        UPDRAFT_COMPARE(b.access(kOne, "again").status, 200); // set up anew: an admin says so
        UPDRAFT_COMPARE(b.join(&thief, b.code()).status, 200);
        UPDRAFT_COMPARE(b.send(&real, "/v1/report", facts(kOne)).status, 401);
    }

    // What a stolen machine can't do, though it has a good key.
    void aStolenMachineSpeaksForItselfOnly()
    {
        Bench b;
        Hand stolen = b.joined(kOne), other = b.joined(kTwo);
        REQUIRE(b.send(&other, "/v1/report", facts(kTwo)).status == 200);

        UPDRAFT_COMPARE(b.send(&stolen, "/v1/report", facts(kTwo)).body["accepted"].asInt(),
                        std::int64_t(0)); // reports as another
        const auto asks =
            b.send(&stolen, "/v1/report", Json().set("machine", kTwo).set("reports", Json(Json::Array{})));
        UPDRAFT_COMPARE(asks.status, 200);
        REQUIRE(!asks.body.contains("commands")); // or reads what is for it
        stolen.machine = kTwo;
        UPDRAFT_COMPARE(b.send(&stolen, "/v1/report", facts(kTwo)).body["code"].asString(), std::string("wrong-key"));
        stolen.machine = kOne;
        const Json another =
            Json().set("statement", MachineKey::make(kTwo, Crypto::generateKeyPair().secretKey, stolen.key.secretKey));
        UPDRAFT_COMPARE(b.send(&stolen, "/v1/renew", another).status, 400); // renews another's key

        for (const char* path : { "/admin/machines", "/admin/enrolment", "/admin/commands" }) // is no person
        {
            UPDRAFT_COMPARE(test::Fetch::run(
                                [&]
                                {
                                    io::HttpRequest r;
                                    r.method = "GET";
                                    r.url = b.s.base() + path;
                                    r.setHeader("Authorization", stolen.header(path, {}, "GET"));
                                    return r;
                                }())
                                .status,
                            401);
        }
    }

    void whatWasSignedCountsOnceAndHereOnly()
    {
        Bench b, elsewhere;
        Hand m = b.joined(kOne);
        const std::string body = facts(kOne).dump(), header = m.header("/v1/report", body);
        UPDRAFT_COMPARE(b.post("/v1/report", body, header).status, 200);
        UPDRAFT_COMPARE(b.post("/v1/report", body, header).body["code"].asString(), std::string("seen"));
        UPDRAFT_COMPARE(b.post("/v1/report", body + " ", m.header("/v1/report", body)).status,
                        401);                                                                // changed on the way
        UPDRAFT_COMPARE(b.post("/v1/live", body, m.header("/v1/report", body)).status, 401); // meant for something else
        Hand there = elsewhere.joined(kOne);
        there.key = m.key;
        UPDRAFT_COMPARE(elsewhere.post("/v1/report", body, m.header("/v1/report", body)).status, 401);
        UPDRAFT_COMPARE(b.post("/v1/report", body, {}).body["code"].asString(), std::string("not-enrolled"));
        REQUIRE(Text::contains(b.s.call("GET", "/admin/audit?after=0&limit=100", "shared").text, "machine-enrolled"));
    }

    void shuttingOutWorksAtOnce()
    {
        Bench b;
        Hand m = b.joined(kOne);
        REQUIRE(b.send(&m, "/v1/report", facts(kOne)).status == 200);
        UPDRAFT_COMPARE(b.access(kOne, "shut").status, 200);
        UPDRAFT_COMPARE(b.send(&m, "/v1/report", facts(kOne)).body["code"].asString(), std::string("shut-out"));
        UPDRAFT_COMPARE(b.send(&m, "/v1/renew",
                               Json().set("statement",
                                          MachineKey::make(kOne, Crypto::generateKeyPair().secretKey, m.key.secretKey)))
                            .status,
                        403);

        Hand again
        {
            kOne,
            {}
        };

        UPDRAFT_COMPARE(b.join(&again, b.code()).status, 409); // a code alone does not bring it back
        UPDRAFT_COMPARE(b.access(kOne, "open").status, 200);
        UPDRAFT_COMPARE(b.send(&m, "/v1/report", facts(kOne)).status, 200);
        UPDRAFT_COMPARE(b.access(kTwo, "shut").status, 404);
        UPDRAFT_COMPARE(b.access(kOne, "whatever").status, 400);
    }

    // Two disks with one key take turns; both are shut out until someone has looked.
    void twoCopiesAreFoundOut()
    {
        Bench b;
        Hand m = b.joined(kOne), copy = m;
        REQUIRE(b.send(&m, "/v1/report", facts(kOne)).status == 200);
        copy.run = "00000000000000b2";
        copy.counter = m.counter + 100;
        REQUIRE(b.send(&copy, "/v1/report", facts(kOne)).status == 200); // could be the same machine, started again
        m.counter = copy.counter + 100;
        UPDRAFT_COMPARE(b.send(&m, "/v1/report", facts(kOne)).body["code"].asString(), std::string("copied"));
        UPDRAFT_COMPARE(b.send(&copy, "/v1/report", facts(kOne)).body["code"].asString(), std::string("copied"));
        UPDRAFT_COMPARE(b.listed(kOne)["access"].asString(), std::string("copied"));
        UPDRAFT_COMPARE(b.access(kOne, "open").status, 409);
    }

    // A VM set back to a snapshot: its next number was used already, and the server says where to go on.
    void aMachineSetBackGoesOn()
    {
        Bench b;
        Hand m = b.joined(kOne);
        m.counter += 5000;
        REQUIRE(b.send(&m, "/v1/report", facts(kOne)).status == 200);
        m.run = "00000000000000b9";
        m.counter -= 4000;
        const auto a = b.send(&m, "/v1/report", facts(kOne));
        UPDRAFT_COMPARE(a.body["code"].asString(), std::string("behind"));
        m.counter = *a.body["next"].integer() - 1;
        UPDRAFT_COMPARE(b.send(&m, "/v1/report", facts(kOne)).status, 200);
    }

    void aKeyIsRenewedAndTheChainKept()
    {
        Bench b;
        Hand m = b.joined(kOne);
        const std::string first = m.key.publicKey;
        const Hand before = m;
        const auto next = Crypto::generateKeyPair();
        const Json asks = Json().set("statement", MachineKey::make(kOne, next.secretKey, m.key.secretKey));
        UPDRAFT_COMPARE(b.send(&m, "/v1/renew", Json().set("statement", MachineKey::make(kOne, next.secretKey))).status,
                        403); // the old key has to say so
        UPDRAFT_COMPARE(b.send(&m, "/v1/renew", asks).status, 200);
        UPDRAFT_COMPARE(b.send(&m, "/v1/renew", asks).status, 200); // the answer got lost: the old key still opens
        // it stopped before it saved that one, and makes another
        const auto instead = Crypto::generateKeyPair();
        UPDRAFT_COMPARE(
            b.send(&m, "/v1/renew", Json().set("statement", MachineKey::make(kOne, instead.secretKey, m.key.secretKey)))
                .status,
            200);
        Hand old = m;
        m.key = instead;
        UPDRAFT_COMPARE(b.send(&m, "/v1/report", facts(kOne)).status, 200);
        old.counter = m.counter + 1;
        UPDRAFT_COMPARE(b.send(&old, "/v1/report", facts(kOne)).status,
                        401); // the new one was used, so the old one is over
        std::vector<MachineKey> chain;

        const Json seen = b.listed(kOne);
        for (const Json& one : seen["chain"].array())
        {
            chain.push_back(*MachineKey::parse(one.asString(), nullptr));
        }

        UPDRAFT_COMPARE(chain.size(), std::size_t(2));
        REQUIRE(MachineKey::latest(first, kOne, chain) == m.key.publicKey);
    }

    // The agent's own half: lost answers, a renewal, a damaged file.
    void theAgentKeepsItsKey()
    {
        Bench b;
        test::TempDir dir;
        std::string why;
        agent::MachineIdentity id(dir.path());
        REQUIRE((id.load(&why) && !id.joined()));
        UPDRAFT_COMPARE(id.authorization("POST", b.s.base() + "/v1/report", "{}"), std::string());
        const EnrolCode c = b.code();
        const auto body = id.join(c, kOne, &why);
        REQUIRE_MESSAGE(body, why);
        REQUIRE(b.post("/v1/enrol", body->dump(), {}).status == 200); // and it stops before it reads the answer

        agent::MachineIdentity later(dir.path());
        REQUIRE((later.load(&why) && !later.joined()));
        const auto again = later.join(c, kOne, &why);
        const auto a = b.post("/v1/enrol", again->dump(), {});
        REQUIRE_MESSAGE(a.status == 200, a.text);
        REQUIRE((later.accepted(a.body, kOne, &why) && later.joined()));
        const auto send = [&](agent::MachineIdentity& who)
        {
            const std::string t = facts(kOne).dump();
            return b.post("/v1/report", t, who.authorization("POST", b.s.base() + "/v1/report", t)).status;
        };

        UPDRAFT_COMPARE(send(later), 200);

        REQUIRE(!later.renewal(Time::now() + 59 * kDay, &why));
        const auto renewal = later.renewal(Time::now() + 61 * kDay, &why);
        REQUIRE_MESSAGE(renewal, why);
        const std::string key = later.key(), text = renewal->dump();
        const auto r = b.post("/v1/renew", text, later.authorization("POST", b.s.base() + "/v1/renew", text));
        REQUIRE((r.status == 200 && later.renewed(r.body, &why) && later.key() != key));
        UPDRAFT_COMPARE(send(later), 200);
        agent::MachineIdentity third(dir.path());
        REQUIRE((third.load(&why) && third.key() == later.key()));
        UPDRAFT_COMPARE(send(third), 200);
#ifndef _WIN32
        UPDRAFT_COMPARE(int(std::filesystem::status(dir.path() + "/machine.json").permissions()) & 077, 0);
#endif
        REQUIRE(base::Fs::writeFileAtomic(dir.path() + "/machine.json", "junk"));
        REQUIRE(!third.load(&why));
        REQUIRE(Text::contains(why, "damaged"));
    }

    // What a console believes: the person who made the code sees that the key is the machine's own, vouches, and everybody can check that.
    void aPersonVouchesAndEverybodyCanCheck()
    {
        using certs::EnrolledMachine;
        using certs::MachineVouch;
        using Standing = EnrolledMachine::Standing;
        test::TestFleet fleet;
        const std::string alex = fleet.person("alex", { "enrol" }), sam = fleet.person("sam", { "release" });
        const auto certificate = [&](const char* id)
        {
            return *certs::Certificate::parse(fleet.account(id).certificates.front().x509, nullptr);
        };

        const auto read = [&](const Json& entry, const std::vector<std::string>& mine)
        {
            return *EnrolledMachine::read(entry, fleet.trust(), fleet.root, mine);
        };

        Bench b;
        b.maker.secretKey = alex;
        Hand m = b.joined(kOne);
        REQUIRE(read(b.listed(kOne), { alex }).standing == Standing::Fits);
        REQUIRE(read(b.listed(kOne), { sam }).standing == Standing::Open);
        // a server that puts a key of its own in the machine's place
        const auto servers = Crypto::generateKeyPair();
        Json lie = b.listed(kOne);
        lie.set("key", Crypto::toBase64(servers.publicKey))
            .set("chain", Json::Array{ Json(MachineKey::make(kOne, servers.secretKey)) });
        REQUIRE(read(lie, { alex }).standing == Standing::Open);

        const auto vouch = [&](const std::string& text)
        {
            return b.s.call("POST", "/admin/machines/" + kOne + "/vouch", "shared", Json().set("vouch", text)).status;
        };

        UPDRAFT_COMPARE(MachineVouch::make(kOne, m.key.publicKey, "", certificate("alex"), sam, Time::now()),
                        std::string());
        UPDRAFT_COMPARE(vouch(MachineVouch::make(kOne, m.key.publicKey, "", certificate("sam"), sam, Time::now())),
                        200);
        const auto notHers = read(b.listed(kOne), { alex });
        REQUIRE((notHers.standing == Standing::Fits && Text::contains(notHers.note, "may not vouch")));
        REQUIRE(!notHers.called("Lobby")); // whoever made the code knows the key by it, not the name
        REQUIRE(MachineVouch::make(kOne, m.key.publicKey, "Lobby\n", certificate("alex"), alex, Time::now())
                    .empty()); // not as it is shown
        UPDRAFT_COMPARE(
            vouch(MachineVouch::make(kOne, m.key.publicKey, "Lobby", certificate("alex"), alex, Time::now())), 200);
        const auto seen = read(b.listed(kOne), { sam });
        REQUIRE((seen.name == "Lobby" && seen.called("Lobby") && seen.called("") && !seen.called("Hall")));
        REQUIRE(seen.standing == Standing::Vouched);
        UPDRAFT_COMPARE(seen.by, std::string("alex"));

        const auto next = Crypto::generateKeyPair(); // the machine renews by itself: nobody has to vouch again
        REQUIRE(
            b.send(&m, "/v1/renew", Json().set("statement", MachineKey::make(kOne, next.secretKey, m.key.secretKey)))
                .status == 200);
        const Json renewed = b.listed(kOne);
        REQUIRE(read(renewed, { sam }).standing == Standing::Vouched);
        REQUIRE((read(renewed, { sam }).key == next.publicKey && read(renewed, { sam }).called("Lobby")));
        lie = renewed;
        lie.set("key", Crypto::toBase64(servers.publicKey));
        REQUIRE(read(lie, { sam }).standing == Standing::Broken);
        Json another = renewed; // the word for one machine is none for the next
        another.set("machine", kTwo);
        REQUIRE(read(another, { alex }).standing == Standing::Open);

        fleet.changeRoot(); // its certificate comes from the root before; the account goes on
        REQUIRE(read(renewed, {}).standing == Standing::Vouched);
        fleet.account("alex").may = { "release" };
        REQUIRE(read(renewed, {}).standing != Standing::Vouched);
        const test::TestFleet stranger;
        REQUIRE(EnrolledMachine::read(renewed, stranger.trust(), stranger.root, {})->standing != Standing::Vouched);
    }

    void whoMayDoWhat()
    {
        Bench b;

        for (const auto& [name, role] : std::vector<std::pair<std::string, Role>>
        {
            { "vera", Role::Viewer },
            { "otto", Role::Operator },
            { "ada", Role::Admin }
        })
        {
            b.s.add(name, role);
        }

        const std::string viewer = b.s.token("vera"), op = b.s.token("otto"), admin = b.s.token("ada");
        (void)b.joined(kOne);
        UPDRAFT_COMPARE(b.s.call("GET", "/admin/enrolment", viewer).status, 403);
        UPDRAFT_COMPARE(b.s.call("GET", "/admin/enrolment", op).status, 200);
        UPDRAFT_COMPARE(
            b.s.call("POST", "/admin/machines/" + kOne + "/access", op, Json().set("access", "shut")).status, 403);
        UPDRAFT_COMPARE(
            b.s.call("POST", "/admin/machines/" + kOne + "/access", admin, Json().set("access", "shut")).status, 200);
        UPDRAFT_COMPARE(b.s.call("POST", "/admin/machines/" + kOne + "/vouch", op, Json().set("vouch", "junk")).status,
                        400);

        for (const Json& bad :
             {
                 Json(Json::Object{}),
                 Json().set("hash", std::string(64, 'a')).set("uses", 0).set("until", Time::toIso(Time::now() + kDay)),
                 Json()
                     .set("hash", std::string(64, 'a'))
                     .set("uses", 1)
                     .set("until", Time::toIso(Time::now() + 400 * kDay)),
                 Json()
                     .set("hash", std::string(64, 'a'))
                     .set("uses", 5)
                     .set("old", true)
                     .set("until", Time::toIso(Time::now() + kDay))
             })
        {
            UPDRAFT_COMPARE(b.s.call("POST", "/admin/enrolment/codes", op, bad).status, 400);
        }
    }

    void theLedgerSurvivesWhatItIsGiven()
    {
        using V = ProofLedger::Verdict;
        ProofLedger l;
        REQUIRE(l.take("a", 100) == V::Fresh);
        REQUIRE(l.take("a", 102) == V::Fresh);
        REQUIRE(l.take("a", 101) == V::Fresh); // sent together, came in another order
        REQUIRE(l.take("a", 101) == V::Seen);
        l = ProofLedger::fromJson(l.toJson());
        REQUIRE(l.take("a", 102) == V::Seen);

        for (int i = 0; i < 100; ++i)
        {
            REQUIRE(l.take("a", 200 + i) == V::Fresh);
        }

        REQUIRE(l.take("a", 103) != V::Fresh);
        REQUIRE(l.take("b", 150) == V::Behind);
        REQUIRE(l.take("b", l.next()) == V::Fresh);
        REQUIRE(l.take("a", l.next()) == V::Copied);
        REQUIRE(ProofLedger::fromJson(Json("junk")).next() >= 0);

        // Old clients: each answer offers the next run.
        const auto both = [](ProofLedger* l, const std::string& run, std::int64_t n, const std::string& offer)
        {
            const V v = l->take(run, n);

            if (v == V::Fresh)
            {
                l->offer(offer);
            }

            *l = ProofLedger::fromJson(l->toJson());
            return v;
        };

        ProofLedger o;
        REQUIRE((both(&o, "r0", 1, "r1") == V::Fresh && both(&o, "r1", 2, "r2") == V::Fresh));
        REQUIRE((o.take("r1", 2) == V::Seen && o.take("r0", 1) == V::Seen)); // recorded and sent again
        REQUIRE(both(&o, "r1", 3, "r3") == V::Fresh);                        // the answer got lost
        REQUIRE((both(&o, "r3", 4, "r4") == V::Fresh && both(&o, "r4", 5, "r5") == V::Fresh));
        REQUIRE((both(&o, "r1", 6, "r6") == V::Fresh && both(&o, "r6", 7, "r7") == V::Fresh)); // restored from a backup
        REQUIRE((o.take("r5", 7) == V::Seen && o.take("r5", 8) == V::Copied)); // the other one goes on too
        ProofLedger same;                                                      // copied before the next request
        REQUIRE((both(&same, "a", 1, "b") == V::Fresh && both(&same, "b", 2, "c") == V::Fresh &&
                 both(&same, "b", 3, "d") == V::Fresh));
        REQUIRE(same.take("c", 4) == V::Copied);
    }
};

UPDRAFT_CASE(TstMachineRegister, aCodeLetsInWhomItIsFor)
UPDRAFT_CASE(TstMachineRegister, aCodeForManyIsUsedThatOften)
UPDRAFT_CASE(TstMachineRegister, nobodyTakesAMachinesPlace)
UPDRAFT_CASE(TstMachineRegister, aStolenMachineSpeaksForItselfOnly)
UPDRAFT_CASE(TstMachineRegister, whatWasSignedCountsOnceAndHereOnly)
UPDRAFT_CASE(TstMachineRegister, shuttingOutWorksAtOnce)
UPDRAFT_CASE(TstMachineRegister, twoCopiesAreFoundOut)
UPDRAFT_CASE(TstMachineRegister, aMachineSetBackGoesOn)
UPDRAFT_CASE(TstMachineRegister, aKeyIsRenewedAndTheChainKept)
UPDRAFT_CASE(TstMachineRegister, theAgentKeepsItsKey)
UPDRAFT_CASE(TstMachineRegister, aPersonVouchesAndEverybodyCanCheck)
UPDRAFT_CASE(TstMachineRegister, whoMayDoWhat)
UPDRAFT_CASE(TstMachineRegister, theLedgerSurvivesWhatItIsGiven)
