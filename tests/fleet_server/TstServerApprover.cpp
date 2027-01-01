// The fleet server's own account: whom it signs for, what it never signs, and that its key is renewed and replaced
// without losing its place.
#include "ApprovalBench.h"
#include "CertificateWatch.h"
#include "support/CtlSession.h"
#include "support/TempDir.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/Policy.h"
#include "updraft/model/StepBack.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/publish/TrustFiles.h"
#include "updraft/secret_store/FileStore.h"

#include <filesystem>

using namespace updraft;
using accounts::Role;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using certs::Issuer;
using certs::Renewal;
using certs::RenewalRound;
using certs::TrustEditor;

class TstServerApprover
{
    static constexpr std::chrono::hours kDay{ 24 };

    using Bench = test::ApprovalBench;

public:
    void approvesForAnAdminAndNobodyElse()
    {
        Bench bench;
        const Json waiting = bench.approver();

        UPDRAFT_COMPARE(waiting["account"].asString(), std::string("server-berlin"));
        UPDRAFT_COMPARE(waiting["problem"].asString(), std::string("it waits for its certificate"));
        UPDRAFT_COMPARE(bench.change(Bench::promote("1.0.0")).status, 409);
        REQUIRE(bench.policy().json.empty());
        bench.admit();
        UPDRAFT_COMPARE(bench.approver()["problem"].asString(), std::string());

        bench.s->add("olga", Role::Operator);
        bench.s->add("arne", Role::Admin);

        const std::string op = bench.s->token("olga");
        const std::string plain = bench.s->token("arne");

        bench.s->enroll(op);

        const Json one = Json().set("base", "").set("changes", Bench::promote("1.0.0"));
        const auto bare = bench.s->call("POST", "/admin/policy", plain, one);

        REQUIRE_MESSAGE((bare.status == 403 && bare.body["set_up"].asBool()), bare.text); // a password is not enough
        bench.s->enroll(plain);

        for (const std::string& who : { op, std::string() })
        {
            for (const char* path : { "/admin/policy", "/admin/catalog", "/admin/trust", "/admin/signer" })
            {
                REQUIRE_MESSAGE(bench.s->call("POST", path, who, one).status == (who.empty() ? 401 : 403), path);
            }
        }

        REQUIRE(bench.policy().json.empty());

        const auto answer = bench.post("/admin/policy", one);

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        UPDRAFT_COMPARE(bench.machineSays(), std::string());
        UPDRAFT_COMPARE(answer.body["file"].asString(), bench.policy().json);
        REQUIRE(bench.recorded("policy-signed", "ada"));
        REQUIRE(bench.recorded("policy-signed", "promote app 1.0.0"));

        // two people at once: the second one looks again
        UPDRAFT_COMPARE(bench.s->call("POST", "/admin/policy", plain, one).status, 409);
        REQUIRE(bench.recorded("signing-refused", "Review it again"));
    }

    void approvesOnlyWhatItMadeItself()
    {
        Bench bench;

        bench.admit();
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);

        const std::string before = bench.policy().json;

        for (const char* bad :
             {
                 R"([{"do":"sign","text":"{}"}])",
                 R"([{"do":"promote","product":"app","channel":"stable","version":"2.0.0","packages":["evil"]}])",
                 R"({"serial":99})", "[]", R"([{"do":"rollout","product":"nope","channel":"stable","rollout":5}])"
             })
        {
            REQUIRE_MESSAGE(bench.change(*Json::parse(bad)).status == 400, bad);
        }

        UPDRAFT_COMPARE(bench.policy().json, before);

        // Somebody at the folder changed it: not signed over, but an admin who looked through it can say so.
        REQUIRE(Fs::writeFileAtomic(bench.updates + "/channels.json", Text::replaceAll(before, "1.0.0", "1.0.1")));
        UPDRAFT_COMPARE(bench.change(Bench::promote("2.0.0")).status, 409);
        REQUIRE(!bench.machineSays().empty());
        UPDRAFT_COMPARE(bench.change(Json(Json::Array{ Json().set("do", "resign") })).status, 200);
        UPDRAFT_COMPARE(bench.machineSays(), std::string());

        // too many at once
        int refused = 0;

        for (int i = 0; i < 30; ++i)
        {
            refused += bench.change(Bench::promote("2.0." + std::to_string(i))).status == 429;
        }

        REQUIRE(refused > 5);
        bench.s->clock += 3600;
        UPDRAFT_COMPARE(bench.change(Bench::promote("3.0.0")).status, 200);
    }

    // Machines take a person's word for going back, so the server passes on nothing else; and it keeps it when it signs
    // again.
    void passesOnAPersonsWordForGoingBack()
    {
        Bench bench;

        bench.admit();
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);
        REQUIRE(bench.change(Bench::promote("2.0.0")).status == 200);

        const auto now = std::chrono::floor<std::chrono::seconds>(Time::now());

        const auto word = [&](const std::string& key, int days)
        {
            std::string why;
            const auto signature =
                StepBack::sign({ "app", "2.0.0", "1.0.0", now - kDay, now - kDay + days * kDay }, key, &why);

            REQUIRE_MESSAGE(signature, why);
            return Json(Json::Array
            {
                Json()
                    .set("do", "step-back")
                    .set("document", signature->document)
                    .set("signatures", signature->signatures)
            });
        };

        std::string why;
        keys::KeyRing ring(secret_store::FileStore::open(bench.keys, &why), bench.keys + "/keys.json");
        const auto own = bench.change(word(ring.approvalKey().key, 10));

        UPDRAFT_COMPARE(own.status, 400);
        REQUIRE_MESSAGE(Text::contains(own.text, "No machine would go back"), own.text);
        UPDRAFT_COMPARE(bench.change(word(Crypto::generateKeyPair().secretKey, 10)).status, 400);

        const auto result = bench.change(word(bench.alex, 10));

        REQUIRE_MESSAGE(result.status == 200, result.text);
        REQUIRE(bench.recorded("policy-signed", "step-back app 2.0.0 -> 1.0.0"));
        REQUIRE(bench.change(word(bench.alex, 11)).status == 200); // in place of the one before
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);

        const auto policy = Policy::fromJson(bench.policy().json);

        REQUIRE(policy->stepBacks.size() == 1);
        UPDRAFT_COMPARE(bench.machineSays(), std::string());

        const auto taken = bench.policy();
        auto parsed = publish::PolicyEditor::parse(taken.json); // an ended one goes with the next signature

        REQUIRE(Policy::fromJson(parsed->finish(bench.alex, &why, now + 12 * kDay)->json)->stepBacks.empty());
    }

    // `policy recall --server`: the person's key signs in the same step that machines go back; without one it says that
    // they stay.
    void recallsWithAPersonsKey()
    {
        Bench bench;

        bench.admit();

        for (const char* v : { "1.0.0", "2.0.0", "3.0.0" })
        {
            REQUIRE(bench.change(Bench::promote(v)).status == 200);
        }

        const std::string key = bench.dir.path() + "/alex.key";
        const std::string own = bench.dir.path() + "/server.key";
        std::string why;
        std::string said;
        keys::KeyRing ring(secret_store::FileStore::open(bench.keys, &why), bench.keys + "/keys.json");

        REQUIRE((Fs::writeFileAtomic(key, Crypto::toBase64(bench.alex), Fs::Access::Private, nullptr) &&
                 Fs::writeFileAtomic(own, Crypto::toBase64(ring.approvalKey().key), Fs::Access::Private, nullptr)));

        const auto recall = [&](const std::string& version, const std::vector<std::string>& more)
        {
            test::CtlSession::use(bench.admin);

            std::vector<std::string> args
            {
                "policy", "recall", "app", version, "--server", bench.s->base(), "--root", bench.rootFile
            };

            args.insert(args.end(), more.begin(), more.end());

            const auto result = base::Process::run(UPDRAFTCTL_EXE, args);

            said = result.output + result.errorOutput;
            REQUIRE_MESSAGE(result.exitCode == 0, said);
            return Policy::fromJson(bench.policy().json)->stepBacks.size();
        };

        UPDRAFT_COMPARE(recall("3.0.0", { "--key", own, "--yes" }), std::size_t(0)); // the recall is made all the same
        REQUIRE_MESSAGE(Text::contains(said, "policy step-back app 3.0.0 2.0.0"), said);
        REQUIRE(bench.change(Bench::promote("2.0.0")).status == 200);
        UPDRAFT_COMPARE(recall("v2.0.0", { "--key", key, "--yes", "--to", "1.0.0" }), std::size_t(1));
        REQUIRE_MESSAGE(Text::contains(said, "go back to 1.0.0"), said);
        UPDRAFT_COMPARE(
            StepBack::parse(Policy::fromJson(bench.policy().json)->stepBacks.front().document, nullptr)->from,
            std::string("2.0.0")); // as the policy writes it
        UPDRAFT_COMPARE(bench.machineSays(), std::string());
    }

    // With the server's key, its database and its folder.
    void aStolenServerCanDoNoMore()
    {
        Bench bench;

        bench.admit();
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);

        std::string why;
        auto store = secret_store::FileStore::open(bench.keys, &why);
        keys::KeyRing ring(std::move(store), bench.keys + "/keys.json");
        const std::string stolen = ring.approvalKey().key;

        REQUIRE(!stolen.empty());

        Trust trust = certs::Certificate::trustIn(bench.fleet.root.front());
        const std::string json = *Fs::readFile(bench.updates + "/trust.json", 1 << 20);
        const std::string sig = *Fs::readFile(bench.updates + "/trust.json.sig", 1 << 20);

        REQUIRE(trust.take(json, sig, &why) == Trust::Taken::Changed);

        const std::string me = keys::ApprovalKey::publicKeyOf(stolen);
        for (const char* right :
        {
            "release", "command:run-script", "command:terminal", "command:desktop", "protected-settings", "enroll",
            "grant"
        })
        {
            REQUIRE_MESSAGE(!trust.approvalProblem(right, me, Time::now()).empty(), right);
        }

        REQUIRE(!trust
                     .verifyRelease("{}", Signatures::file(DocumentKind::Release, "{}", stolen), std::string(32, 'a'),
                                    Time::now())
                     .empty());

        // Itself with every right, signed by itself; and the file of the root from before it was admitted
        TrustFile more = *trust.file();
        more.serial += 5;

        for (Account& a : more.accounts)
        {
            a.may = { "release" };
        }

        const std::string mine = more.dump();
        Trust later = trust;

        REQUIRE(later.take(mine, Signatures::file(DocumentKind::Trust, mine, stolen), &why) == Trust::Taken::Refused);
        REQUIRE(later.take(bench.fleet.json(), bench.fleet.sig(), &why) != Trust::Taken::Changed);

        // A renewal in somebody else's name is not one it can prove; whoever has the root sees that, and an old trust
        // file too.
        RenewalRound round = bench.round();
        const std::string forged = Renewal::make("alex", Crypto::generateKeyPair().secretKey, stolen);
        round.requests = { *Renewal::parse(forged, &why) };
        auto edited = round.edit(bench.root(), trust, &why);

        REQUIRE_MESSAGE(edited, why);
        REQUIRE(round.renewAll(&*edited, Bench::days(90)).renewed.empty());
        round.json = bench.fleet.json();
        round.signature = bench.fleet.sig();
        REQUIRE(!round.edit(bench.root(), trust, &why));
        REQUIRE(Text::contains(why, "older"));
    }

    // From the request to the new key's signature, the server is started afresh after each step.
    void renewsItsKeyAndApprovesThePolicyAgain()
    {
        Bench bench;

        bench.admit(20); // near its end from the start
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);

        const std::string old = bench.approver()["fingerprint"].asString();

        bench.open();

        const RenewalRound round = bench.round();

        REQUIRE((round.requests.size() == 1 && round.requests[0].hasProof()));

        const std::string next = round.requests[0].fingerprint();

        UPDRAFT_COMPARE(bench.approver()["next"]["fingerprint"].asString(), next);
        UPDRAFT_COMPARE(bench.round().requests[0].fingerprint(), next); // the same key, however often it is asked
        bench.open();
        UPDRAFT_COMPARE(bench.round().requests[0].fingerprint(), next);
        REQUIRE(bench.change(Bench::promote("1.1.0")).status == 200); // the old key signs meanwhile

        const auto products = [&]
        {
            return (*Json::parse(bench.policy().json))["products"].dump();
        };

        const std::string same = products();
        const std::string before = bench.policy().json;

        // The new trust file is put into the folder by hand while the server is off.
        std::string why;
        auto edited = bench.round().edit(bench.root(), certs::Certificate::trustIn(bench.fleet.root.front()), &why);
        const auto done = bench.round().renewAll(&*edited, Bench::days(90));

        REQUIRE((done.renewed == std::vector<std::string>{ "server-berlin" } && done.refused.empty()));

        const auto file = edited->finish(Time::now(), &why);

        bench.s.reset();
        REQUIRE(Fs::writeFileAtomic(bench.updates + "/trust.json", file->json));
        REQUIRE(Fs::writeFileAtomic(bench.updates + "/trust.json.sig", file->signature));
        bench.open();
        UPDRAFT_COMPARE(bench.approver()["fingerprint"].asString(), next);
        REQUIRE(old != next);
        REQUIRE(bench.round().requests.empty());
        REQUIRE(bench.policy().json != before);
        UPDRAFT_COMPARE(products(), same);
        REQUIRE(Text::contains(bench.policy().signature, next));
        UPDRAFT_COMPARE(bench.machineSays(), std::string());

        const std::string settled = bench.policy().json;

        bench.open();
        UPDRAFT_COMPARE(bench.policy().json, settled); // once is enough
    }

    // Machines get certificates from the server's own, and new ones when that one is renewed.
    void machinesGetCertificates()
    {
        Bench bench;
        const std::string id(32, 'c');

        const auto entry = [&]
        {
            test::TestMachines::authorization("POST", bench.s->base() + "/v1/report",
                                              Json().set("machine", id).dump()); // it joins
            return Json(bench.s->call("GET", "/admin/enrollment", bench.admin).body["machines"][0]);
        };

        const auto certificate = [](const Json& m)
        {
            return certs::Certificate::parse(*Crypto::fromBase64Up(m["certificate"].asString(), 8192), nullptr);
        };

        const auto report = [&]
        {
            return test::TestMachines::report(bench.s->server(), id,
                                              Json().set("machine", id).set("reports", Json::Array{}))["certificate"]
                .asString();
        };

        UPDRAFT_COMPARE(entry()["certificate"].asString(),
                        std::string()); // this server has none itself, and lets machines in all the same
        REQUIRE(report().empty());
        bench.admit(20);
        REQUIRE(!report().empty());
        REQUIRE(report().empty()); // once

        const auto first = certificate(entry());

        REQUIRE((first && first->kind() == certs::Certificate::Kind::Machine && first->name() == id));
        UPDRAFT_COMPARE(Crypto::toBase64(first->key()), entry()["key"].asString());
        REQUIRE(first->until() <= Time::now() + 20 * kDay); // never longer than the server's

        // It says who the machine is and signs nothing: no account has that key, and nobody can put it in the trust
        // file.
        REQUIRE(!bench.now().approvalProblem(Right::kSettings, first->key(), Time::now()).empty());

        bench.open(); // its own ends soon, so it asked for the next one

        const auto renewKey = [&](const RenewalRound& r, TrustEditor& e)
        {
            UPDRAFT_COMPARE(r.renewAll(&e, Bench::days(90)).renewed.size(), std::size_t(1));
        };

        const auto one = bench.atTheRoot(renewKey);

        REQUIRE_MESSAGE(one.status == 200, one.text);
        REQUIRE(!report().empty());

        const auto second = certificate(entry());

        REQUIRE((second && second->key() == first->key() && second->until() > Time::now() + 80 * kDay));
    }

    void aPersonsRequestTravelsThroughTheServer()
    {
        Bench bench;

        bench.admit();

        const std::string manifest = R"({"format":1,"product":"app"})";
        for (const auto& [tag, key] :
             { std::pair{ "v1", bench.alex }, std::pair{ "v2", Crypto::generateKeyPair().secretKey } })
        {
            const std::string at = bench.updates + "/releases/app/" + tag;
            const std::string text = manifest + tag;

            REQUIRE(
                (Fs::makeDirs(at) && Fs::writeFileAtomic(at + "/manifest.json", text) &&
                 Fs::writeFileAtomic(at + "/manifest.json.sig", Signatures::file(DocumentKind::Release, text, key))));
        }

        bench.s->add("olga", Role::Operator);

        const std::string op = bench.s->token("olga");
        const std::string fresh = Crypto::generateKeyPair().secretKey;

        const auto ask = [&](const std::string& text)
        {
            return bench.s->call("POST", "/admin/requests", op, Json().set("request", text));
        };

        const auto answer = ask(Renewal::make("alex", fresh, bench.alex));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        UPDRAFT_COMPARE(ask(Renewal::make("alex", fresh, bench.alex)).status, 200); // the same one again
        UPDRAFT_COMPARE(ask("nonsense").status, 400);
        UPDRAFT_COMPARE(bench.s->call("GET", "/admin/requests", op).status, 403);
        REQUIRE((bench.round().requests.size() == 1 && bench.round().releases.size() == 1));

        // another key in the same name: a person has to look, and takes one away
        const std::string rival =
            ask(Renewal::make("alex", Crypto::generateKeyPair().secretKey, "")).body["fingerprint"].asString();
        const auto now = Trust(bench.fleet.trust()).file();

        REQUIRE(Renewal::states(bench.round().requests, *now)[0] == Renewal::State::Rival);
        UPDRAFT_COMPARE(bench.s->call("DELETE", "/admin/requests/" + rival, op).status, 403);
        UPDRAFT_COMPARE(bench.s->call("DELETE", "/admin/requests/" + rival, bench.admin).status, 200);

        const auto renewKeys = [](const RenewalRound& r, TrustEditor& e)
        {
            const auto renewed = r.renewAll(&e, Bench::days(90));

            REQUIRE((renewed.renewed == std::vector<std::string>{ "alex" } && renewed.kept == 1));
        };

        const auto done = bench.atTheRoot(renewKeys);

        REQUIRE_MESSAGE(done.status == 200, done.text);
        REQUIRE(bench.round().requests.empty());
        REQUIRE(bench.recorded("trust-published", "ada"));

        for (int i = 0; i < 10; ++i)
        {
            REQUIRE(ask(Renewal::make("p" + std::to_string(i), Crypto::generateKeyPair().secretKey, "")).status == 200);
        }

        UPDRAFT_COMPARE(ask(Renewal::make("p10", Crypto::generateKeyPair().secretKey, "")).status, 429);
    }

    void aStaleTrustFileIsNotTaken()
    {
        Bench bench;
        const RenewalRound first = bench.round();

        bench.admit();

        std::string why;
        auto edited = first.edit(bench.root(), certs::Certificate::trustIn(bench.fleet.root.front()), &why);

        REQUIRE(edited->revoke("alex").empty());

        auto next = edited->finish(Time::now(), &why);

        UPDRAFT_COMPARE(bench.post("/admin/trust", first.answer(*next, "")).status, 409);

        RenewalRound lie = bench.round();

        UPDRAFT_COMPARE(bench.post("/admin/trust", lie.answer(*next, "")).status,
                        400); // the right base, but no newer file
        next->signature = Signatures::file(DocumentKind::Trust, next->json, bench.alex);
        UPDRAFT_COMPARE(bench.post("/admin/trust", lie.answer(*next, "")).status, 400);
        REQUIRE(bench.recorded("signing-refused", "trust file"));
    }

    void aStolenKeyIsReplaced()
    {
        Bench bench;

        bench.admit();
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);
        UPDRAFT_COMPARE(bench.post("/admin/signer", Json().set("replace", "alex")).status, 400);
        UPDRAFT_COMPARE(bench.post("/admin/signer", Json().set("replace", "server-berlin-2")).status, 200);
        bench.open();
        REQUIRE((bench.round().requests.size() == 1 && !bench.round().requests[0].hasProof()));

        const std::string said = OwnKey::toCompare(bench.round().texts[0]);

        REQUIRE(
            (Text::contains(said, "server-berlin-2") && Text::contains(said, bench.round().requests[0].fingerprint())));
        REQUIRE(OwnKey::toCompare("").empty());

        const auto renewWithoutProof = [](const RenewalRound& r, TrustEditor& e)
        {
            REQUIRE(r.renewAll(&e, Bench::days(90)).renewed.empty()); // nobody proves it: one at a time
            UPDRAFT_COMPARE(e.replace("server-berlin", r.requests[0].request(), Bench::days(90)), std::string());
        };

        const auto done = bench.atTheRoot(renewWithoutProof);

        REQUIRE_MESSAGE(done.status == 200, done.text);
        UPDRAFT_COMPARE(bench.approver()["account"].asString(), std::string("server-berlin-2"));

        // What the stolen key signed counts no longer, and is not signed again unasked: a thief may have written it.
        REQUIRE(!bench.machineSays().empty());
        UPDRAFT_COMPARE(bench.change(Bench::promote("2.0.0")).status, 409);
        UPDRAFT_COMPARE(bench.change(Json(Json::Array{ Json().set("do", "resign") })).status, 200);
        UPDRAFT_COMPARE(bench.machineSays(), std::string());
        bench.open();
        UPDRAFT_COMPARE(bench.approver()["account"].asString(),
                        std::string("server-berlin-2")); // still started with the first name
        UPDRAFT_COMPARE(bench.change(Bench::promote("2.0.0")).status, 200);

        // Revoked without a word: it asks for nothing, until it is given another name, and then with another key.
        const std::string gone = bench.approver()["fingerprint"].asString();

        const auto revokeKey = [](const RenewalRound&, TrustEditor& e)
        {
            REQUIRE(e.revoke("server-berlin-2").empty());
        };

        REQUIRE(bench.atTheRoot(revokeKey).status == 200);
        REQUIRE(bench.round().requests.empty());
        REQUIRE(Text::contains(bench.approver()["problem"].asString(), "revoked"));
        bench.approveAs = "server-berlin-3";
        bench.open();
        REQUIRE((bench.round().requests.size() == 1 && bench.round().requests[0].account() == "server-berlin-3" &&
                 bench.round().requests[0].fingerprint() != gone));
    }

    void followsAnotherRoot()
    {
        Bench bench;

        bench.admit();
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);

        const auto next = Crypto::generateKeyPair();
        std::string why;
        const auto root = Issuer::makeRoot("Second root", next.secretKey, Bench::days(3650), &why);
        const RenewalRound round = bench.round();
        auto edited = round.edit(bench.root(), certs::Certificate::trustIn(bench.fleet.root.front()), &why);
        RootChain chain;

        UPDRAFT_COMPARE(edited->changeRoot(*Issuer::with(*root, next.secretKey, &why), &chain), std::string());

        const auto file = edited->finish(Time::now(), &why);
        const auto answer = bench.post("/admin/trust", round.answer(*file, chain.dump()));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        UPDRAFT_COMPARE(bench.machineSays(), std::string());
        bench.open(); // still with the first root's file
        UPDRAFT_COMPARE(bench.change(Bench::promote("2.0.0")).status, 200);
        UPDRAFT_COMPARE(bench.machineSays(), std::string());
    }

    // The same from the command line: beside the server, and with the root on a computer of its own.
    void fromTheCommandLine()
    {
        Bench bench;

        const auto at = [&](const std::string& name)
        {
            return bench.dir.path() + "/" + name;
        };

        REQUIRE(Fs::writeFileAtomic(at("root.key"), Crypto::toBase64(bench.fleet.rootPair.secretKey),
                                    Fs::Access::Private, nullptr));

        std::string said;

        const auto run = [&](std::vector<std::string> args)
        {
            const auto result = base::Process::run(UPDRAFTCTL_EXE, args);

            said = result.output + result.errorOutput;
            return result.exitCode;
        };

        test::CtlSession::use(bench.admin);

        const std::vector<std::string> server{ "--server", bench.s->base() };

        const std::vector<std::string> root{ "--root", bench.rootFile, "--root-key", at("root.key") };

        const auto cert = [&](std::vector<std::string> args, const std::vector<std::vector<std::string>>& more)
        {
            args.insert(args.begin(), "cert");

            for (const auto& m : more)
            {
                args.insert(args.end(), m.begin(), m.end());
            }

            return run(args);
        };

        const auto policy = [&](std::vector<std::string> args, const std::string& token)
        {
            test::CtlSession::use(token);
            args.insert(args.begin(), "policy");
            args.insert(args.end(), { "--server", bench.s->base() + "/" });
            return run(args);
        };

        REQUIRE_MESSAGE(cert({ "status" }, { server }) == 0, said);

        const std::string key = bench.round().requests[0].fingerprint();

        REQUIRE((Text::contains(said, "waits: server-berlin") && !Text::contains(said, key.substr(0, 8)) &&
                 Text::contains(said, "new account")));
        CHECK_EQ(cert({ "renew" }, { server, root }), 0);
        CHECK(Text::contains(said, "needs a review first"));

        const std::vector<std::string> issue
        {
            "issue", "server-berlin", "--service", "--may", "policy,settings,software", "--days", "20"
        };

        CHECK_EQ(cert(issue, { server, root }), 1);
        CHECK((Text::contains(said, "--fingerprint") && !Text::contains(said, key.substr(0, 8))));

        std::string late = key.substr(0, 9);
        late[8] = late[8] == '0' ? '1' : '0';

        for (const std::string& wrong : { std::string("0123456789abcdef"), key.substr(0, 7), late })
        {
            CHECK_EQ(cert(issue, { { "--fingerprint", wrong }, server, root }), 1);
            CHECK((!Text::contains(said, key.substr(0, 8)) && bench.round().requests.size() == 1));
        }

        REQUIRE_MESSAGE(cert(
        {
            "issue", "server-berlin", "--fingerprint", key.substr(0, 8), "--service", "--may",
            "policy,settings,software", "--days", "20"
        },
                             { server, root }) == 0,
                        said);
        REQUIRE_MESSAGE(policy({ "promote", "app", "1.0.0", "--rollout", "5" }, bench.admin) == 0, said);
        CHECK(Text::contains(said, "approved and published by"));
        CHECK_EQ(bench.machineSays(), std::string());
        CHECK_EQ(policy({ "promote", "app", "1.0.1" }, std::string(64, 'a')), 1);
        CHECK_EQ(policy({ "rollout", "nope", "50" }, bench.admin), 1);

        // Its certificate ends soon, so it has asked again. Carried away, granted, and carried back.
        bench.open();

        const std::vector<std::string> again{ "--server", bench.s->base() };

        const std::vector<std::string> carried{ "--round", at("round.json"), "--out", at("answer.json") };

        REQUIRE_MESSAGE(cert({ "status", "--out", at("round.json") }, { again }) == 0, said);

        const std::string before = bench.approver()["fingerprint"].asString();

        CHECK_EQ(cert({ "renew", "--round", at("round.json") }, { root }), 1); // nowhere to put it
        REQUIRE_MESSAGE(cert({ "renew" }, { carried, root }) == 0, said);
        CHECK(Text::contains(said, "renewed until"));
        CHECK_EQ(bench.approver()["fingerprint"].asString(), before);
        CHECK_EQ(cert({ "publish", at("answer.json") }, { again }),
                 1); // the server started anew, and nobody is there to ask for the code
        CHECK(Text::contains(said, "updraftctl fleet login"));
        REQUIRE(bench.s->confirm(bench.admin).status == 200);
        REQUIRE_MESSAGE(cert({ "publish", at("answer.json") }, { again }) == 0, said);
        CHECK(bench.approver()["fingerprint"].asString() != before);
        CHECK_EQ(cert({ "publish", at("answer.json") }, { again }), 0); // again: it is there
        CHECK_EQ(bench.machineSays(), std::string());

        // People only, and back
        REQUIRE_MESSAGE(cert({ "mode", "people" }, { again, root }) == 0, said);
        CHECK(Text::contains(said, "server-berlin may now: nothing"));
        CHECK_EQ(bench.change(Bench::promote("2.0.0")).status, 409);
        REQUIRE_MESSAGE(cert({ "mode", "two-people" }, { again, root }) == 0, said);
        CHECK((Text::contains(said, "run-script") &&
               Text::contains(said, "warning: "))); // nobody there could sign one yet
        REQUIRE_MESSAGE(cert({ "mode", "central" }, { again, root }) == 0, said);

        // Another root. The machines were told nothing.
        REQUIRE(run({ "cert", "root", "Second root", "--out", at("new.pem"), "--key-out", at("new.key") }) == 0);
        REQUIRE_MESSAGE(
            cert({ "change-root", "--new-root", at("new.pem"), "--new-root-key", at("new.key") }, { again, root }) == 0,
            said);
        CHECK_EQ(bench.machineSays(), std::string()); // the server has its right back, so what it signed counts
        CHECK_EQ(bench.change(Bench::promote("2.0.0")).status, 200);
        CHECK_EQ(bench.machineSays(), std::string());
        CHECK_EQ(cert({ "revoke", "alex" }, { again, root }), 1); // the old root decides nothing any more
        CHECK_EQ(cert({ "revoke", "alex", "--root", at("new.pem"), "--root-key", at("new.key") }, { again }), 0);
        CHECK_EQ(run({ "verify", bench.updates + "/channels.json", "--root", bench.rootFile }), 0);
    }

    // The software a fleet offers: a person lets a package in, the server signs what is said about it.
    void theCatalogue()
    {
        Bench bench;

        bench.admit(20);

        test::TempDir dir;

        const auto at = [&](const std::string& name)
        {
            return dir.path() + "/" + name;
        };

        const std::string pat = bench.fleet.person("pat", { "grant" });
        const std::string pam = bench.fleet.person("pam", { "software" });

        bench.publishFleet();
        bench.open();

        for (const auto& [file, key] : { std::pair{ "pat.key", pat }, std::pair{ "pam.key", pam } })
        {
            REQUIRE(Fs::writeFileAtomic(at(file), Crypto::toBase64(key), Fs::Access::Private, nullptr));
        }

        std::string said;

        const auto run = [&](std::vector<std::string> args, const std::vector<std::string>& where)
        {
            args.insert(args.begin(), "catalog");
            args.insert(args.end(), where.begin(), where.end());
            args.insert(args.end(), { "--root", bench.rootFile });

            const auto result = base::Process::run(UPDRAFTCTL_EXE, args);

            said = result.output + result.errorOutput;
            return result.exitCode;
        };

        test::CtlSession::use(bench.admin);

        const std::vector<std::string> server{ "--server", bench.s->base() + "/" };

        const std::vector<std::string> folder{ "--folder", bench.updates, "--key", at("pam.key") };

        const auto file = [&]
        {
            return Fs::readFile(bench.updates + "/catalog.json", 1 << 20).value_or("");
        };

        const auto counts = [&]
        {
            return bench.now().vouched(DocumentKind::Catalog, Right::kSoftware, file(),
                                       Fs::readFile(bench.updates + "/catalog.json.sig", 4096).value_or(""),
                                       Time::now());
        };

        REQUIRE(bench.s->confirm(bench.admin).status == 200);
        REQUIRE_MESSAGE(run({ "category", "browsers", "Browsers" }, server) == 0, said);
        CHECK_EQ(run({ "grant", "firefox", "--key", at("pam.key") }, server), 1);
        CHECK(Text::contains(said, "needs the right 'grant'"));
        CHECK(!Text::contains(file(), "firefox"));
        REQUIRE_MESSAGE(
            run(
            {
                "grant", "firefox", "--key", at("pat.key"), "--vendor-installer", "--vendor-host",
                "download.example.org", "--license", "MPL-2.0", "--name", "Firefox", "--category", "browsers"
            },
                server) == 0,
            said);
        CHECK(Text::contains(said, "names no version of firefox"));
        CHECK_EQ(counts(), std::string());

        std::string why;
        const auto catalog = Catalog::parse(file(), &why);

        REQUIRE_MESSAGE(catalog, why);

        const auto grant = Catalog::grantOf(*catalog->find("firefox"), bench.now(), "aabb", Time::now(), &why);

        REQUIRE_MESSAGE((grant && grant->vendor &&
                         grant->vendor->hosts == std::vector<std::string>{ "download.example.org" } &&
                         catalog->find("firefox")->name == "Firefox"),
                        why);

        // The server refuses a grant nobody who may signed, whoever asks.
        const std::string base = Crypto::sha256Hex(file());
        const std::string text = Grant{ "evil", 9, bench.fleet.start, Grant::Kind::Release, {}, {}, {} }.dump();

        const auto let = [&](const std::string& secret)
        {
            return bench.post(
                "/admin/catalog",
                Json()
                    .set("base", Crypto::sha256Hex(file()))
                    .set("changes", Json(Json::Array
                    {
                        Json()
                            .set("do", "grant")
                            .set("text", text)
                            .set("signatures", Signatures::file(DocumentKind::Grant, text,
                                                                secret))
                    })));
        };

        CHECK_EQ(let(pam).status, 400);
        CHECK_EQ(let(bench.fleet.rootPair.secretKey).status, 400);
        CHECK_EQ(bench.post("/admin/catalog", Json().set("base", "old").set("changes", Json(Json::Array{}))).status,
                 409);
        CHECK_EQ(Crypto::sha256Hex(file()), base);

        // Its key is renewed: the catalogue is signed again. The person's certificate is dropped: what they let in
        // stays.
        const auto renewOne = [](const RenewalRound& r, TrustEditor& e)
        {
            REQUIRE(r.renewAll(&e, Bench::days(90)).renewed.size() == 1);
        };

        const auto done = bench.atTheRoot(renewOne);

        REQUIRE_MESSAGE(done.status == 200, done.text);
        CHECK_EQ(counts(), std::string());
        CHECK(Crypto::sha256Hex(file()) != base);
        REQUIRE_MESSAGE(run({ "withdraw", "firefox", "--key", at("pat.key") }, server) == 0, said);
        CHECK(Catalog::parse(file(), &why)->find("firefox"));

        // A person who may signs it without a server, but lets nothing in.
        REQUIRE_MESSAGE(run({ "set", "firefox", "--summary", "Web browser", "--approval", "on" }, folder) == 0, said);
        CHECK_EQ(counts(), std::string());
        CHECK(Catalog::parse(file(), &why)->find("firefox")->approval);
        CHECK_EQ(run({ "grant", "tool" }, folder), 1);
        CHECK_EQ(run({ "set", "firefox", "--approval", "maybe" }, folder), 1);
        CHECK(Text::contains(said, "approval must be true or false"));
        REQUIRE_MESSAGE(run({ "show" }, folder) == 0, said);
        CHECK_EQ(
            base::Process::run(UPDRAFTCTL_EXE, { "verify", bench.updates + "/catalog.json", "--root", bench.rootFile })
                .exitCode,
            0);
    }

    void keepsItsKeyToItself()
    {
        test::TempDir dir;
        const std::string updates = dir.path() + "/updates";

        REQUIRE(Fs::makeDirs(updates + "/in"));

        const auto problem = [&](const std::string& keys)
        {
            return ServerApprover::problem({ "berlin", keys }, updates, "root.pem");
        };

        REQUIRE(!problem(updates).empty());
        REQUIRE(!problem(updates + "/in/keys").empty());
        REQUIRE(!problem(dir.path()).empty());
        REQUIRE(!problem(dir.path() + "/x/../updates/keys").empty());
        UPDRAFT_COMPARE(problem(dir.path() + "/updates-keys"), std::string());
        REQUIRE(!ServerApprover::problem({ "berlin", "" }, updates, "root.pem").empty());
        REQUIRE(!ServerApprover::problem({ "berlin", dir.path() + "/k" }, "", "root.pem").empty());

#ifndef _WIN32
        std::error_code ec;

        std::filesystem::create_directory_symlink(updates, dir.path() + "/elsewhere", ec);
        REQUIRE(!problem(dir.path() + "/elsewhere/keys").empty());
#endif

        std::string why;
        const std::string folder = dir.path() + "/k";

        {
            auto store = secret_store::FileStore::open(folder, &why);

            REQUIRE(store);
            REQUIRE(store->keep("a", std::string("\0x", 2), ""));
        }

        auto store = secret_store::FileStore::open(folder, &why);

        REQUIRE(store->read("a").secret == std::string("\0x", 2));
        REQUIRE(base::TrustedPath::isPrivate(folder + "/secrets.json"));
        REQUIRE((store->remove("a") && !store->read("a").secret && !store->read("a").refused));
        REQUIRE(Fs::writeFileAtomic(folder + "/secrets.json", "{", Fs::Access::Private, &why));
        REQUIRE((!secret_store::FileStore::open(folder, &why) && Text::contains(why, "damaged")));
        REQUIRE((!store->keep("b", "x", "") && store->read("b").refused)); // never written over
#ifndef _WIN32
        std::filesystem::permissions(folder + "/secrets.json", std::filesystem::perms(0644));
        REQUIRE((!secret_store::FileStore::open(folder, &why) && Text::contains(why, "read by others")));
#endif
    }

    // Nobody is asked to renew what the server signs, so it does that itself, in time.
    void itsPolicyDoesNotEnd()
    {
        Bench bench;

        bench.admit();
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);
        bench.s.reset();

        std::string why;
        std::string key;

        {
            keys::KeyRing ring(secret_store::FileStore::open(bench.keys, &why), bench.keys + "/keys.json");

            key = ring.approvalKey().key;
        }

        const auto put = [&](int days, const std::string& secret)
        {
            Json parsed = *Json::parse(bench.policy().json);
            const std::string json =
                parsed.set("expires", Time::toIso(Time::now() + days * std::chrono::hours(24))).dump(4) + "\n";

            REQUIRE(Fs::writeFileAtomic(bench.updates + "/channels.json", json));
            REQUIRE(Fs::writeFileAtomic(bench.updates + "/channels.json.sig",
                                        Signatures::file(DocumentKind::Policy, json, secret)));
            return json;
        };

        const auto left = [&]
        {
            return *Time::parseIso((*Json::parse(bench.policy().json))["expires"].asString()) - Time::now();
        };

        const std::string near = put(5, key);

        bench.open();
        REQUIRE(left() > std::chrono::hours(24 * 60));
        UPDRAFT_COMPARE((*Json::parse(bench.policy().json))["products"].dump(),
                        (*Json::parse(near))["products"].dump());
        UPDRAFT_COMPARE(bench.machineSays(), std::string());

        const std::string renewed = bench.policy().json;

        bench.open();
        UPDRAFT_COMPARE(bench.policy().json, renewed); // once is enough
        bench.s.reset();

        const std::string persons = put(5, bench.alex); // what a person signed is that person's to renew

        bench.open();
        UPDRAFT_COMPARE(bench.policy().json, persons);
    }

    void saysThatItsCertificateEnds()
    {
        test::ApprovalBench bench;

        const auto said = [&bench](int day)
        {
            std::vector<AlertEvent> all;

            const auto l1 = [&]
            {
                all = CertificateWatch(test::TestMachines::approverOf(bench.s->server()))
                          .events(Time::now() + day * kDay);
            };

            bench.s->server().exclusively(l1);

            return all.empty() ? std::string() : all.front().evidence;
        };

        REQUIRE(said(0).empty()); // it never had one: the console asks for that
        bench.admit(90);
        REQUIRE((said(0).empty() && said(60).empty()));
        REQUIRE_MESSAGE(Text::contains(said(75), "it ends on "), said(75));
        REQUIRE_MESSAGE(Text::contains(said(95), "it ended on "), said(95));
    }
};

UPDRAFT_CASE(TstServerApprover, itsPolicyDoesNotEnd)
UPDRAFT_CASE(TstServerApprover, approvesForAnAdminAndNobodyElse)
UPDRAFT_CASE(TstServerApprover, approvesOnlyWhatItMadeItself)
UPDRAFT_CASE(TstServerApprover, aStolenServerCanDoNoMore)
UPDRAFT_CASE(TstServerApprover, renewsItsKeyAndApprovesThePolicyAgain)
UPDRAFT_CASE(TstServerApprover, saysThatItsCertificateEnds)
UPDRAFT_CASE(TstServerApprover, machinesGetCertificates)
UPDRAFT_CASE(TstServerApprover, aPersonsRequestTravelsThroughTheServer)
UPDRAFT_CASE(TstServerApprover, aStaleTrustFileIsNotTaken)
UPDRAFT_CASE(TstServerApprover, aStolenKeyIsReplaced)
UPDRAFT_CASE(TstServerApprover, followsAnotherRoot)
UPDRAFT_CASE(TstServerApprover, fromTheCommandLine)
UPDRAFT_CASE(TstServerApprover, theCatalogue)
UPDRAFT_CASE(TstServerApprover, keepsItsKeyToItself)
UPDRAFT_CASE(TstServerApprover, passesOnAPersonsWordForGoingBack)
UPDRAFT_CASE(TstServerApprover, recallsWithAPersonsKey)
