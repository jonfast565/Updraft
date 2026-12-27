// Who may join the fleet, whose key counts, and what a stolen machine can't do: nothing in another one's name.
#include "../../apps/updraft-fleet-server/ProofLedger.h"
#include "Hand.h"
#include "MachineRegisterBench.h"
#include "support/TempDir.h"
#include "support/TestFleet.h"
#include "updraft/agent/MachineIdentity.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/certs/MachineVouch.h"

using namespace updraft;
using accounts::Role;
using base::Crypto;
using base::Json;
using base::Text;
using base::Time;

namespace
{

const std::string kOne(32, '1');
const std::string kTwo(32, '2');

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

}

class TstMachineRegister
{
public:
    void aCodeLetsInWhomItIsFor()
    {
        MachineRegisterBench bench;
        const EnrolCode one = bench.code();
        const EnrolCode forTwo = bench.code(1, kTwo);
        const EnrolCode ended = bench.code(1, {}, std::chrono::hours(1));

        Hand hand
        {
            kOne,
            {}
        };

        UPDRAFT_COMPARE(
            bench.join(&hand, *EnrolCode::from(Crypto::randomBytes(16), bench.maker.secretKey)).body["code"].asString(),
            std::string("code")); // never made here
        UPDRAFT_COMPARE(bench.join(&hand, forTwo).status, 403);
        const auto enrolLate = [&](MachineRegister& r)
        {
            return r.enrol(hand.joining(ended), Time::now() + std::chrono::hours(2));
        };

        const auto late = bench.reg(enrolLate);
        UPDRAFT_COMPARE(late.body["code"].asString(), std::string("code"));
        REQUIRE(bench.join(&hand, one).status == 200);
        REQUIRE(!hand.realm.empty());
        UPDRAFT_COMPARE(bench.join(&hand, one).status, 200); // the answer got lost: the same once more

        Hand other
        {
            kTwo,
            {}
        };

        UPDRAFT_COMPARE(bench.join(&other, one).status, 403); // used up
        UPDRAFT_COMPARE(bench.join(&other, forTwo).status, 200);

        // the server knows neither half of a code that would let it make one up, and the list shows no secret
        const std::string all = bench.s.call("GET", "/admin/enrolment", "shared").text;
        REQUIRE(Text::contains(all, one.hash()));

        for (const std::string& secret : { one.text(), Crypto::toBase64(one.open()), Crypto::toBase64(one.secret()) })
        {
            REQUIRE(!Text::contains(all, secret));
        }

        // and whoever made it sees that the key is the machine's own
        const Json seen = bench.listed(kOne);
        const std::string secret = EnrolCode::secretFor(seen["code"].asString(), bench.maker.secretKey);
        REQUIRE(
            EnrolCode::checks(seen["check"].asString(), secret, kOne, *Crypto::fromBase64(seen["key"].asString(), 32)));
        REQUIRE(!EnrolCode::checks(seen["check"].asString(), secret, kOne, Crypto::generateKeyPair().publicKey));
    }

    void aCodeForManyIsUsedThatOften()
    {
        MachineRegisterBench bench;
        const EnrolCode code = bench.code(3);

        for (int i = 0; i < 5; ++i)
        {
            Hand hand
            {
                std::string(31, '0') + std::to_string(i),
                {}
            };

            UPDRAFT_COMPARE(bench.join(&hand, code).status, i < 3 ? 200 : 403);
        }

        UPDRAFT_COMPARE(bench.s.call("DELETE", "/admin/enrolment/codes/" + code.hash(), "shared").status, 200);
        UPDRAFT_COMPARE(bench.s.call("DELETE", "/admin/enrolment/codes/" + code.hash(), "shared").status, 404);
    }

    void nobodyTakesAMachinesPlace()
    {
        MachineRegisterBench bench;
        Hand real = bench.joined(kOne);

        Hand thief
        {
            kOne,
            {}
        };

        UPDRAFT_COMPARE(bench.join(&thief, bench.code()).body["code"].asString(), std::string("known"));
        REQUIRE(!bench.listed(kOne)["asked"].asString().empty()); // the console sees that someone tried
        UPDRAFT_COMPARE(bench.send(&real, "/v1/report", facts(kOne)).status, 200);
        REQUIRE((bench.access(kOne, "again").status == 403 &&
                 bench.access(kOne, "again").body["set_up"].asBool())); // a session alone gives nobody its place
        bench.s.enrol(bench.admin);
        UPDRAFT_COMPARE(bench.access(kOne, "again").status, 200); // set up anew: an admin says so
        UPDRAFT_COMPARE(bench.join(&thief, bench.code()).status, 200);
        UPDRAFT_COMPARE(bench.send(&real, "/v1/report", facts(kOne)).status, 401);
    }

    // What a stolen machine can't do, though it has a good key.
    void aStolenMachineSpeaksForItselfOnly()
    {
        MachineRegisterBench bench;
        Hand stolen = bench.joined(kOne);
        Hand other = bench.joined(kTwo);
        REQUIRE(bench.send(&other, "/v1/report", facts(kTwo)).status == 200);

        UPDRAFT_COMPARE(bench.send(&stolen, "/v1/report", facts(kTwo)).body["accepted"].asInt(),
                        std::int64_t(0)); // reports as another
        const auto asks =
            bench.send(&stolen, "/v1/report", Json().set("machine", kTwo).set("reports", Json(Json::Array{})));
        UPDRAFT_COMPARE(asks.status, 200);
        REQUIRE(!asks.body.contains("commands")); // or reads what is for it
        stolen.machine = kTwo;
        UPDRAFT_COMPARE(bench.send(&stolen, "/v1/report", facts(kTwo)).body["code"].asString(),
                        std::string("wrong-key"));
        stolen.machine = kOne;
        const Json another =
            Json().set("statement", MachineKey::make(kTwo, Crypto::generateKeyPair().secretKey, stolen.key.secretKey));
        UPDRAFT_COMPARE(bench.send(&stolen, "/v1/renew", another).status, 400); // renews another's key

        for (const char* path : { "/admin/machines", "/admin/enrolment", "/admin/commands" }) // is no person
        {
            UPDRAFT_COMPARE(test::Fetch::run(
                                [&]
                                {
                                    io::HttpRequest request;
                                    request.method = "GET";
                                    request.url = bench.s.base() + path;
                                    request.setHeader("Authorization", stolen.header(path, {}, "GET"));
                                    return request;
                                }())
                                .status,
                            401);
        }
    }

    void whatWasSignedCountsOnceAndHereOnly()
    {
        MachineRegisterBench bench;
        MachineRegisterBench elsewhere;
        Hand hand = bench.joined(kOne);
        const std::string body = facts(kOne).dump();
        const std::string header = hand.header("/v1/report", body);
        UPDRAFT_COMPARE(bench.post("/v1/report", body, header).status, 200);
        UPDRAFT_COMPARE(bench.post("/v1/report", body, header).body["code"].asString(), std::string("seen"));
        UPDRAFT_COMPARE(bench.post("/v1/report", body + " ", hand.header("/v1/report", body)).status,
                        401); // changed on the way
        UPDRAFT_COMPARE(bench.post("/v1/live", body, hand.header("/v1/report", body)).status,
                        401); // meant for something else
        Hand there = elsewhere.joined(kOne);
        there.key = hand.key;
        UPDRAFT_COMPARE(elsewhere.post("/v1/report", body, hand.header("/v1/report", body)).status, 401);
        UPDRAFT_COMPARE(bench.post("/v1/report", body, {}).body["code"].asString(), std::string("not-enrolled"));
        REQUIRE(
            Text::contains(bench.s.call("GET", "/admin/audit?after=0&limit=100", "shared").text, "machine-enrolled"));
    }

    void shuttingOutWorksAtOnce()
    {
        MachineRegisterBench bench;
        Hand hand = bench.joined(kOne);
        REQUIRE(bench.send(&hand, "/v1/report", facts(kOne)).status == 200);
        UPDRAFT_COMPARE(bench.access(kOne, "shut").status, 200);
        UPDRAFT_COMPARE(bench.send(&hand, "/v1/report", facts(kOne)).body["code"].asString(), std::string("shut-out"));
        UPDRAFT_COMPARE(bench
                            .send(&hand, "/v1/renew",
                                  Json().set("statement", MachineKey::make(kOne, Crypto::generateKeyPair().secretKey,
                                                                           hand.key.secretKey)))
                            .status,
                        403);

        Hand again
        {
            kOne,
            {}
        };

        UPDRAFT_COMPARE(bench.join(&again, bench.code()).status, 409); // a code alone does not bring it back
        UPDRAFT_COMPARE(bench.access(kOne, "open").status, 200);
        UPDRAFT_COMPARE(bench.send(&hand, "/v1/report", facts(kOne)).status, 200);
        UPDRAFT_COMPARE(bench.access(kTwo, "shut").status, 404);
        UPDRAFT_COMPARE(bench.access(kOne, "whatever").status, 400);
    }

    // Two disks with one key take turns; both are shut out until someone has looked.
    void twoCopiesAreFoundOut()
    {
        MachineRegisterBench bench;
        Hand hand = bench.joined(kOne);
        Hand copy = hand;
        REQUIRE(bench.send(&hand, "/v1/report", facts(kOne)).status == 200);
        copy.run = "00000000000000b2";
        copy.counter = hand.counter + 100;
        REQUIRE(bench.send(&copy, "/v1/report", facts(kOne)).status == 200); // could be the same machine, started again
        hand.counter = copy.counter + 100;
        UPDRAFT_COMPARE(bench.send(&hand, "/v1/report", facts(kOne)).body["code"].asString(), std::string("copied"));
        UPDRAFT_COMPARE(bench.send(&copy, "/v1/report", facts(kOne)).body["code"].asString(), std::string("copied"));
        UPDRAFT_COMPARE(bench.listed(kOne)["access"].asString(), std::string("copied"));
        UPDRAFT_COMPARE(bench.access(kOne, "open").status, 409);
    }

    // A VM set back to a snapshot: its next number was used already, and the server says where to go on.
    void aMachineSetBackGoesOn()
    {
        MachineRegisterBench bench;
        Hand hand = bench.joined(kOne);
        hand.counter += 5000;
        REQUIRE(bench.send(&hand, "/v1/report", facts(kOne)).status == 200);
        hand.run = "00000000000000b9";
        hand.counter -= 4000;
        const auto answer = bench.send(&hand, "/v1/report", facts(kOne));
        UPDRAFT_COMPARE(answer.body["code"].asString(), std::string("behind"));
        hand.counter = *answer.body["next"].integer() - 1;
        UPDRAFT_COMPARE(bench.send(&hand, "/v1/report", facts(kOne)).status, 200);
    }

    void aKeyIsRenewedAndTheChainKept()
    {
        MachineRegisterBench bench;
        Hand hand = bench.joined(kOne);
        const std::string first = hand.key.publicKey;
        const Hand before = hand;
        const auto next = Crypto::generateKeyPair();
        const Json asks = Json().set("statement", MachineKey::make(kOne, next.secretKey, hand.key.secretKey));
        UPDRAFT_COMPARE(
            bench.send(&hand, "/v1/renew", Json().set("statement", MachineKey::make(kOne, next.secretKey))).status,
            403); // the old key has to say so
        UPDRAFT_COMPARE(bench.send(&hand, "/v1/renew", asks).status, 200);
        UPDRAFT_COMPARE(bench.send(&hand, "/v1/renew", asks).status,
                        200); // the answer got lost: the old key still opens
        // it stopped before it saved that one, and makes another
        const auto instead = Crypto::generateKeyPair();
        UPDRAFT_COMPARE(
            bench
                .send(&hand, "/v1/renew",
                      Json().set("statement", MachineKey::make(kOne, instead.secretKey, hand.key.secretKey)))
                .status,
            200);
        Hand old = hand;
        hand.key = instead;
        UPDRAFT_COMPARE(bench.send(&hand, "/v1/report", facts(kOne)).status, 200);
        old.counter = hand.counter + 1;
        UPDRAFT_COMPARE(bench.send(&old, "/v1/report", facts(kOne)).status,
                        401); // the new one was used, so the old one is over
        std::vector<MachineKey> chain;

        const Json seen = bench.listed(kOne);
        for (const Json& one : seen["chain"].array())
        {
            chain.push_back(*MachineKey::parse(one.asString(), nullptr));
        }

        UPDRAFT_COMPARE(chain.size(), std::size_t(2));
        REQUIRE(MachineKey::latest(first, kOne, chain) == hand.key.publicKey);
    }

    // The agent's own half: lost answers, a renewal, a damaged file.
    void theAgentKeepsItsKey()
    {
        MachineRegisterBench bench;
        test::TempDir dir;
        std::string why;
        agent::MachineIdentity id(dir.path());
        REQUIRE((id.load(&why) && !id.joined()));
        UPDRAFT_COMPARE(id.authorization("POST", bench.s.base() + "/v1/report", "{}"), std::string());
        const EnrolCode code = bench.code();
        const auto body = id.join(code, kOne, &why);
        REQUIRE_MESSAGE(body, why);
        REQUIRE(bench.post("/v1/enrol", body->dump(), {}).status == 200); // and it stops before it reads the answer

        agent::MachineIdentity later(dir.path());
        REQUIRE((later.load(&why) && !later.joined()));
        const auto again = later.join(code, kOne, &why);
        const auto answer = bench.post("/v1/enrol", again->dump(), {});
        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        REQUIRE((later.accepted(answer.body, kOne, &why) && later.joined()));
        const auto send = [&](agent::MachineIdentity& who)
        {
            const std::string otherText = facts(kOne).dump();
            return bench
                .post("/v1/report", otherText, who.authorization("POST", bench.s.base() + "/v1/report", otherText))
                .status;
        };

        UPDRAFT_COMPARE(send(later), 200);

        REQUIRE(!later.renewal(Time::now() + 59 * MachineRegisterBench::kDay, &why));
        const auto renewal = later.renewal(Time::now() + 61 * MachineRegisterBench::kDay, &why);
        REQUIRE_MESSAGE(renewal, why);
        const std::string key = later.key();
        const std::string text = renewal->dump();
        const auto otherAnswer =
            bench.post("/v1/renew", text, later.authorization("POST", bench.s.base() + "/v1/renew", text));
        REQUIRE((otherAnswer.status == 200 && later.renewed(otherAnswer.body, &why) && later.key() != key));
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

    // What a console believes: the person who made the code sees that the key is the machine's own, vouches, and
    // everybody can check that.
    void aPersonVouchesAndEverybodyCanCheck()
    {
        using certs::EnrolledMachine;
        using certs::MachineVouch;
        using Standing = EnrolledMachine::Standing;
        test::TestFleet fleet;
        const std::string alex = fleet.person("alex", { "enrol" });
        const std::string sam = fleet.person("sam", { "release" });
        const auto certificate = [&](const char* id)
        {
            return *certs::Certificate::parse(fleet.account(id).certificates.front().x509, nullptr);
        };

        const auto read = [&](const Json& entry, const std::vector<std::string>& mine)
        {
            return *EnrolledMachine::read(entry, fleet.trust(), fleet.root, mine);
        };

        MachineRegisterBench bench;
        bench.maker.secretKey = alex;
        Hand hand = bench.joined(kOne);
        REQUIRE(read(bench.listed(kOne), { alex }).standing == Standing::Fits);
        REQUIRE(read(bench.listed(kOne), { sam }).standing == Standing::Open);
        // a server that puts a key of its own in the machine's place
        const auto servers = Crypto::generateKeyPair();
        Json lie = bench.listed(kOne);
        lie.set("key", Crypto::toBase64(servers.publicKey))
            .set("chain", Json::Array{ Json(MachineKey::make(kOne, servers.secretKey)) });
        REQUIRE(read(lie, { alex }).standing == Standing::Open);

        const auto vouch = [&](const std::string& text)
        {
            return bench.s.call("POST", "/admin/machines/" + kOne + "/vouch", "shared", Json().set("vouch", text))
                .status;
        };

        UPDRAFT_COMPARE(MachineVouch::make(kOne, hand.key.publicKey, "", certificate("alex"), sam, Time::now()),
                        std::string());
        UPDRAFT_COMPARE(vouch(MachineVouch::make(kOne, hand.key.publicKey, "", certificate("sam"), sam, Time::now())),
                        200);
        const auto notHers = read(bench.listed(kOne), { alex });
        REQUIRE((notHers.standing == Standing::Fits && Text::contains(notHers.note, "may not vouch")));
        REQUIRE(!notHers.called("Lobby")); // whoever made the code knows the key by it, not the name
        REQUIRE(MachineVouch::make(kOne, hand.key.publicKey, "Lobby\n", certificate("alex"), alex, Time::now())
                    .empty()); // not as it is shown
        UPDRAFT_COMPARE(
            vouch(MachineVouch::make(kOne, hand.key.publicKey, "Lobby", certificate("alex"), alex, Time::now())), 200);
        const auto seen = read(bench.listed(kOne), { sam });
        REQUIRE((seen.name == "Lobby" && seen.called("Lobby") && seen.called("") && !seen.called("Hall")));
        REQUIRE(seen.standing == Standing::Vouched);
        UPDRAFT_COMPARE(seen.by, std::string("alex"));

        const auto next = Crypto::generateKeyPair(); // the machine renews by itself: nobody has to vouch again
        REQUIRE(bench
                    .send(&hand, "/v1/renew",
                          Json().set("statement", MachineKey::make(kOne, next.secretKey, hand.key.secretKey)))
                    .status == 200);
        const Json renewed = bench.listed(kOne);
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
        MachineRegisterBench bench;

        for (const auto& [name, role] : std::vector<std::pair<std::string, Role>>
        {
            { "vera", Role::Viewer },
            { "otto", Role::Operator },
            { "ada", Role::Admin }
        })
        {
            bench.s.add(name, role);
        }

        const std::string viewer = bench.s.token("vera");
        const std::string op = bench.s.token("otto");
        const std::string admin = bench.s.token("ada");
        (void)bench.joined(kOne);
        UPDRAFT_COMPARE(bench.s.call("GET", "/admin/enrolment", viewer).status, 403);
        UPDRAFT_COMPARE(bench.s.call("GET", "/admin/enrolment", op).status, 200);
        UPDRAFT_COMPARE(
            bench.s.call("POST", "/admin/machines/" + kOne + "/access", op, Json().set("access", "shut")).status, 403);
        UPDRAFT_COMPARE(
            bench.s.call("POST", "/admin/machines/" + kOne + "/access", admin, Json().set("access", "shut")).status,
            200);
        UPDRAFT_COMPARE(
            bench.s.call("POST", "/admin/machines/" + kOne + "/vouch", op, Json().set("vouch", "junk")).status, 400);

        for (const Json& bad :
        {
            Json(Json::Object{}),
            Json()
                .set("hash", std::string(64, 'a'))
                .set("uses", 0)
                .set("until", Time::toIso(Time::now() + MachineRegisterBench::kDay)),
            Json()
                .set("hash", std::string(64, 'a'))
                .set("uses", 1)
                .set("until", Time::toIso(Time::now() + 400 * MachineRegisterBench::kDay)),
            Json()
                .set("hash", std::string(64, 'a'))
                .set("uses", 5)
                .set("old", true)
                .set("until", Time::toIso(Time::now() + MachineRegisterBench::kDay))
        })
        {
            UPDRAFT_COMPARE(bench.s.call("POST", "/admin/enrolment/codes", op, bad).status, 400);
        }
    }

    void theLedgerSurvivesWhatItIsGiven()
    {
        using V = ProofLedger::Verdict;
        ProofLedger ledger;
        REQUIRE(ledger.take("a", 100) == V::Fresh);
        REQUIRE(ledger.take("a", 102) == V::Fresh);
        REQUIRE(ledger.take("a", 101) == V::Fresh); // sent together, came in another order
        REQUIRE(ledger.take("a", 101) == V::Seen);
        ledger = ProofLedger::fromJson(ledger.toJson());
        REQUIRE(ledger.take("a", 102) == V::Seen);

        for (int i = 0; i < 100; ++i)
        {
            REQUIRE(ledger.take("a", 200 + i) == V::Fresh);
        }

        REQUIRE(ledger.take("a", 103) != V::Fresh);
        REQUIRE(ledger.take("b", 150) == V::Behind);
        REQUIRE(ledger.take("b", ledger.next()) == V::Fresh);
        REQUIRE(ledger.take("a", ledger.next()) == V::Copied);
        REQUIRE(ProofLedger::fromJson(Json("junk")).next() >= 0);

        // Old clients: each answer offers the next run.
        const auto both = [](ProofLedger* l, const std::string& run, std::int64_t n, const std::string& offer)
        {
            const V taken = l->take(run, n);

            if (taken == V::Fresh)
            {
                l->offer(offer);
            }

            *l = ProofLedger::fromJson(l->toJson());
            return taken;
        };

        ProofLedger proofLedger;
        REQUIRE((both(&proofLedger, "r0", 1, "r1") == V::Fresh && both(&proofLedger, "r1", 2, "r2") == V::Fresh));
        REQUIRE(
            (proofLedger.take("r1", 2) == V::Seen && proofLedger.take("r0", 1) == V::Seen)); // recorded and sent again
        REQUIRE(both(&proofLedger, "r1", 3, "r3") == V::Fresh);                              // the answer got lost
        REQUIRE((both(&proofLedger, "r3", 4, "r4") == V::Fresh && both(&proofLedger, "r4", 5, "r5") == V::Fresh));
        REQUIRE((both(&proofLedger, "r1", 6, "r6") == V::Fresh &&
                 both(&proofLedger, "r6", 7, "r7") == V::Fresh)); // restored from a backup
        REQUIRE((proofLedger.take("r5", 7) == V::Seen &&
                 proofLedger.take("r5", 8) == V::Copied)); // the other one goes on too
        ProofLedger same;                                  // copied before the next request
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
