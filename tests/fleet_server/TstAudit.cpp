// The fleet server's own record: what goes in (and what never does), paging, the refusal limit, and its export to a
// webhook (a receiver on 127.0.0.1 only) and to syslog (a stand-in: nothing is written to this machine's log).
#include "../../apps/updraft-fleet-server/AuditExport.h"
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "../../apps/updraft-fleet-server/HousekeepingOptions.h"
#include "FleetFolder.h"
#include "Receiver.h"
#include "Store.h"
#include "StoreFixture.h"
#include "support/DeadlineTimer.h"
#include "support/Fetch.h"
#include "support/Process.h"
#include "support/SealedScripts.h"
#include "support/TempDir.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "updraft/base/Text.h"

#include <mutex>
#include <tuple>

using namespace updraft;
using base::Json;
using base::Text;
using fleet::AuditEntry;
using fleet::AuditPage;
using fleet::AuditQuery;
using fleet::CommandAction;
using test::limits;
using test::Operator;
using test::Operators;
using test::Store;

namespace
{

const std::string kSecret = "a-secret-of-enough-bytes";

std::vector<AuditEntry> all(const AuditLog& log)
{
    const auto page = log.page(*AuditQuery::parse("0", "500", nullptr));

    REQUIRE(page);
    return page->entries;
}

int countOf(const std::vector<AuditEntry>& entries, const std::string& event)
{
    const auto hasEvent = [&](const AuditEntry& e)
    {
        return e.event == event;
    };

    return int(std::ranges::count_if(entries, hasEvent));
}

AuditExport::Options quick(const std::string& url)
{
    AuditExport::Options options;
    options.webhookUrl = url;
    options.webhookSecret = kSecret;
    options.webhook.firstPause = std::chrono::milliseconds(5);
    options.webhook.longestPause = std::chrono::milliseconds(20);
    options.webhook.attempts = 4;
    options.webhook.timeout = std::chrono::milliseconds(300);

    return options;
}

AuditEntry entry(std::int64_t id)
{
    AuditEntry auditEntry;
    auditEntry.id = id;
    auditEntry.ts = "2026-12-21T12:00:00Z";
    auditEntry.event = "rules-changed";
    auditEntry.outcome = "ok";

    return auditEntry;
}

}

class TstAudit
{
public:
    void pushesNameTheActionTheTargetsAndTheKey()
    {
        for (const std::string& url : Store::urls())
        {
            const Operator known("Alex", { "run-script" });
            const Operator stranger("", { "install" });
            const FleetFolder folder(Operators::fleet({ &known }));
            Store store(url, {}, &folder.trust());
            store.now = base::Time::now();
            fleet::Command command = Store::command("cmd-1", 41, CommandAction::RunScript, store.now);

            command.machines.clear();

            for (int i = 0; i < 25; ++i)
            {
                command.machines.push_back("00112233aabbcc" + std::to_string(10 + i));
            }

            store.audit->commandPushed(Operators::sign(command, known), store.now);
            store.audit->commandPushed(
                Operators::sign(Store::command("cmd-2", 42, CommandAction::Install, store.now), stranger), store.now);

            const auto currentAll = all(*store.audit);

            UPDRAFT_COMPARE(currentAll.size(), std::size_t(2));
            UPDRAFT_COMPARE(currentAll[0].event, std::string("command-pushed"));
            UPDRAFT_COMPARE(currentAll[0].subject, std::string("cmd-1"));
            UPDRAFT_COMPARE(currentAll[0].detail["serial"].asInt(), std::int64_t(41));
            UPDRAFT_COMPARE(currentAll[0].detail["account"].asString(), known.id());
            UPDRAFT_COMPARE(currentAll[0].detail["keys"][0].asString(), known.fingerprint());
            REQUIRE(currentAll[0].detail["verified"].asBool());
            UPDRAFT_COMPARE(currentAll[0].detail["targets"]["machine_count"].asInt(), std::int64_t(25));
            UPDRAFT_COMPARE(currentAll[0].detail["targets"]["machines"].size(), AuditLog::kMaxNames);
            REQUIRE(!Text::contains(currentAll[0].toJson().dump(), "SCRIPT-BODY"));
            REQUIRE(Text::contains(currentAll[0].details(),
                                   "run-script to 25 machines, serial 41 for " + known.id() + ", key "));
            REQUIRE(!currentAll[1]
                         .detail["verified"]
                         .asBool()); // the server knows nobody by that key: what it says of itself is a claim
            REQUIRE(currentAll[1].details().ends_with("(not checked here)"));
        }
    }

    void ruleChangesNameTheRules()
    {
        Store store("sqlite::memory:");

        const auto rules = [](const std::vector<std::pair<std::string, int>>& list)
        {
            Json out = Json::Array{};

            for (const auto& [id, value] : list)
            {
                out.push(Json().set("id", id).set("value", value));
            }

            return Json().set("rules", std::move(out));
        };

        store.audit->rulesChanged(rules({ { "a", 1 }, { "b", 1 }, { "c", 1 } }),
                                  rules({ { "b", 2 }, { "c", 1 }, { "d", 1 } }), store.now);

        const auto currentAll = all(*store.audit);

        UPDRAFT_COMPARE(currentAll.at(0).details(), std::string("added d; changed b; removed a; 3 rules now"));
    }

    // The console polls output every few seconds: one entry per thing read and ten minutes.
    void readsAreRecordedOncePerWindow()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url);

            for (int i = 0; i < 100; ++i)
            {
                store.audit->read("output-read", "cmd-1", Store::kMachine, store.now + std::chrono::seconds(5 * i));
            }

            UPDRAFT_COMPARE(all(*store.audit).size(), std::size_t(1));
            store.audit->read("output-read", "cmd-1", Store::kOther,
                              store.now); // another machine's output is another read
            store.audit->read("script-read", "cmd-1", {}, store.now);
            store.audit->read("output-read", "cmd-1", Store::kMachine, store.now + std::chrono::minutes(10));
            UPDRAFT_COMPARE(all(*store.audit).size(), std::size_t(4));
        }
    }

    // A stranger with a loop cannot fill the disk, nor hide that it tried, nor write its own text into the record.
    void refusalsAreLimitedAndCounted()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url);

            for (int i = 0; i < 500; ++i)
            {
                store.audit->requestRefused(AuditLog::Refusal::Token,
                                            "/admin/machines/<b>stranger</b>\n" + std::to_string(i),
                                            "wrong or missing token", store.now + std::chrono::milliseconds(i));
            }

            auto currentAll = all(*store.audit);

            UPDRAFT_COMPARE(currentAll.size(), std::size_t(AuditLog::kRefusalsPerWindow));
            UPDRAFT_COMPARE(currentAll[0].detail["route"].asString(), std::string("/admin/machines"));
            REQUIRE(!Text::contains(currentAll[0].toJson().dump(), "stranger"));
            store.audit->flush(store.now + std::chrono::seconds(30)); // the window is still open
            UPDRAFT_COMPARE(all(*store.audit).size(), std::size_t(AuditLog::kRefusalsPerWindow));
            store.audit->flush(store.now + std::chrono::seconds(61));
            currentAll = all(*store.audit);
            UPDRAFT_COMPARE(currentAll.back().event, std::string("requests-refused"));
            UPDRAFT_COMPARE(currentAll.back().detail["count"].asInt(),
                            std::int64_t(500 - AuditLog::kRefusalsPerWindow));
            REQUIRE(Text::contains(currentAll.back().details(), "without a valid sign-in or token"));
            store.audit->requestRefused(AuditLog::Refusal::Token, "/nowhere/at/all", "x",
                                        store.now + std::chrono::seconds(62));
            UPDRAFT_COMPARE(all(*store.audit).back().detail["route"].asString(), std::string("other"));
        }
    }

    // An agent with a wrong token, or a stranger, cannot crowd out what happens to a real admin.
    void strangersDoNotHideAdmins()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url);

            for (int i = 0; i < 500; ++i)
            {
                store.audit->requestRefused(AuditLog::Refusal::Machine, "/v1/report", "wrong key", store.now);
            }

            store.audit->requestRefused(AuditLog::Refusal::Token, "/admin/rules", "wrong or missing token", store.now);
            store.audit->commandRefused("command already expired", store.now);

            const auto currentAll = all(*store.audit);

            UPDRAFT_COMPARE(currentAll.size(), std::size_t(AuditLog::kRefusalsPerWindow + 2));
            UPDRAFT_COMPARE(currentAll.back().event, std::string("command-refused"));
            UPDRAFT_COMPARE(currentAll[currentAll.size() - 2].detail["route"].asString(), std::string("/admin/rules"));
            store.audit->flush(store.now, true);
            UPDRAFT_COMPARE(all(*store.audit).back().detail["group"].asString(), std::string("machine"));
        }
    }

    void pagesWalkForwardAndStartAtTheNewest()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits({}, {}, {}, 10));

            for (int i = 0; i < 25; ++i)
            {
                store.audit->read("script-read", "cmd-" + std::to_string(i), {}, store.daysAgo(i < 5 ? 20 : 1));
            }

            const auto page = [&](const char* after, const char* limit)
            {
                return *store.audit->page(*AuditQuery::parse(after, limit, nullptr));
            };

            const AuditPage newest = page("", "10");

            UPDRAFT_COMPARE(newest.entries.size(), std::size_t(10));
            UPDRAFT_COMPARE(newest.entries.back().id, std::int64_t(25)); // the newest ones, oldest first
            UPDRAFT_COMPARE(newest.next, std::int64_t(25));
            REQUIRE(!newest.more);

            std::int64_t after = 0;
            std::vector<std::int64_t> ids;

            for (bool more = true; more;)
            {
                const AuditPage auditPage = page(std::to_string(after).c_str(), "10");

                for (const AuditEntry& e : auditPage.entries)
                {
                    ids.push_back(e.id);
                }

                after = auditPage.next;
                more = auditPage.more;
            }

            UPDRAFT_COMPARE(ids.size(), std::size_t(25));
            REQUIRE(std::ranges::is_sorted(ids));
            REQUIRE(!page("15", "10").more);                          // exactly full is not "more"
            UPDRAFT_COMPARE(page("25", "10").next, std::int64_t(25)); // nothing new: ask again from the same place
            store.sweep();
            UPDRAFT_COMPARE(page("0", "10").first, std::int64_t(6)); // a reader sees that 1 to 5 are gone
        }
    }

    // Entries are numbered on from the newest even when everything in the record is old.
    void numbersAreNeverUsedTwice()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits({}, {}, {}, 1));

            for (int i = 0; i < 3; ++i)
            {
                store.audit->read("script-read", "cmd-" + std::to_string(i), {}, store.daysAgo(30));
            }

            store.sweep();
            UPDRAFT_COMPARE(all(*store.audit).size(), std::size_t(1));
            store.audit->read("script-read", "new", {}, store.now);
            UPDRAFT_COMPARE(all(*store.audit).back().id, std::int64_t(4));
        }
    }

    void theQueryIsStrict()
    {
        std::string why;

        UPDRAFT_COMPARE(AuditQuery::parse("", "", &why)->limit, AuditQuery::kDefaultLimit);
        REQUIRE(!AuditQuery::parse("", "", &why)->after);
        UPDRAFT_COMPARE(*AuditQuery::parse("7", "500", &why)->after, std::int64_t(7));

        for (const char* bad :
             { "-1", "+1", " 1", "1 ", "1x", "0x10", "1e3", "99999999999999999999", "9999999999999999" })
        {
            REQUIRE_MESSAGE(!AuditQuery::parse(bad, "", &why), bad);
        }

        for (const char* bad : { "0", "501", "-5", "x" })
        {
            REQUIRE_MESSAGE(!AuditQuery::parse("", bad, &why), bad);
        }
    }

    void thePageParserTakesAllOrNothing()
    {
        AuditPage page;
        page.entries = { entry(3), entry(5) };
        page.next = 5;
        page.first = 2;
        page.keptDays = 30;
        std::string why;
        const auto back = AuditPage::fromJson(page.toJson(), &why);

        REQUIRE_MESSAGE(back, why.c_str());
        REQUIRE(back->toJson() == page.toJson());

        const auto refused = [&](const std::string& from, const std::string& to)
        {
            const std::string text = Text::replaceAll(page.toJson().dump(), from, to);

            REQUIRE_MESSAGE(text != page.toJson().dump(), from.c_str());

            const auto parsed = Json::parse(text);

            REQUIRE_MESSAGE(parsed, text.c_str());
            REQUIRE_MESSAGE(!AuditPage::fromJson(*parsed, &why), text.c_str());
        };

        refused("\"id\":5", "\"id\":3"); // out of order
        refused("\"id\":5", "\"id\":-5");
        refused("\"next\":5", "\"next\":4"); // would loop
        refused("rules-changed", "Rules changed");
        refused("\"outcome\":\"ok\"", "\"outcome\":\"fine\"");
        refused("\"subject\":\"\"", "\"subject\":\"\\u001b[2J\""); // terminal control
        refused("\"detail\":{}", "\"detail\":{\"a\":[{\"b\":\"x\\u009by\"}]}");
        refused("\"detail\":{}", "\"detail\":[]");
        refused("2026-12-21T12:00:00Z", "yesterday");
        REQUIRE(!AuditPage::fromJson(Json(), &why));
    }

    // Commands for two people: waiting, approved and declined are each recorded, with the keys that signed.
    void theServerRecordsSecondSignatures()
    {
        const Operator alex("Alex", { "run-script" });
        const Operator sam("Sam", { "run-script" });
        const Operator kim("Kim", { "install" });
        const Operator stranger("", { "run-script" });
        const FleetFolder folder(Operators::fleet({ &alex, &sam, &kim }, { "run-script" }));
        FleetServer::Options options;

        folder.addTo(&options);

        FleetServer server(options);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        updraft::test::TestMachines::of(server);
        updraft::test::TestAdmin::of(server);

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());

        const auto call = [&](const std::string& path, const Json& body)
        {
            return test::Fetch::run("POST", base + path, ::updraft::test::TestAdmin::kToken, body.dump()).status;
        };

        const auto waiting = [&](const Operator& by, const std::string& id, int serial)
        {
            fleet::Command command = Store::command(id, serial, CommandAction::RunScript, base::Time::now());
            command.account = by.id();

            return Operators::envelope(test::SealedScripts::unread(command, by.pair.secretKey), { &by });
        };

        const auto push = [&](const std::string& id, int serial)
        {
            const std::string first = waiting(alex, id, serial);

            UPDRAFT_COMPARE(call("/admin/pending", Json().set("envelope", *Json::parse(first))), 200);
            return *fleet::CommandEnvelope::parse(first);
        };

        const auto env = push("cmd-two", 1);

        const auto approve = [&](const Operator& by, const std::string& payload)
        {
            const auto signature = fleet::CommandSigner::signPayload(payload, by.pair.secretKey);

            return call(
                "/admin/pending/cmd-two/cosign",
                Json().set("key", signature->key).set("signature", base::Crypto::toBase64(signature->signature)));
        };

        // junk never takes the second person's place
        for (const Operator* by : { &alex, &kim, &stranger })
        {
            UPDRAFT_COMPARE(approve(*by, env.payload), 400);
        }

        UPDRAFT_COMPARE(approve(sam, env.payload + " "), 400);
        UPDRAFT_COMPARE(approve(sam, env.payload), 200);
        UPDRAFT_COMPARE(approve(sam, env.payload), 400);

        for (const Operator* by : { &kim, &stranger })
        {
            UPDRAFT_COMPARE(call("/admin/pending", Json().set("envelope", *Json::parse(waiting(*by, "cmd-bad", 9)))),
                            400);
        }

        push("cmd-no", 2);
        UPDRAFT_COMPARE(call("/admin/pending/cmd-no/decline", Json().set("x", 1)), 200);
        UPDRAFT_COMPARE(call("/admin/pending/cmd-no/decline", Json().set("x", 1)), 404);

        const auto answer =
            test::Fetch::run("GET", base + "/admin/audit?after=0&limit=500", ::updraft::test::TestAdmin::kToken);
        const auto page = AuditPage::fromJson(Json::parse(answer.body).value_or(Json()));

        REQUIRE_MESSAGE(page, answer.body.c_str());
        UPDRAFT_COMPARE(countOf(page->entries, "command-waiting"), 2);
        UPDRAFT_COMPARE(countOf(page->entries, "command-cosigned"), 1);
        UPDRAFT_COMPARE(countOf(page->entries, "command-declined"), 1);

        const std::string a16 = alex.fingerprint().substr(0, 16);
        const std::string s16 = sam.fingerprint().substr(0, 16);
        for (const auto& e : page->entries)
        {
            if (e.event == "command-cosigned")
            {
                REQUIRE_MESSAGE(Text::contains(e.details(), "keys " + a16 + " and " + s16), e.details().c_str());
            }
        }

        REQUIRE(!Text::contains(answer.body, "SCRIPT-BODY"));
    }

    // Through the API: the entries admins leave, no secrets in them, tokens checked, and updraftctl reading it back.
    void theServerRecordsWhatAdminsDo()
    {
        FleetServer::Options options;
        FleetServer server(options);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        updraft::test::TestMachines::of(server);
        updraft::test::TestAdmin::of(server);

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());

        const auto call = [&](const std::string& method, const std::string& path, const std::string& body = {},
                              const std::string& token = ::updraft::test::TestAdmin::kToken)
        {
            return test::Fetch::run(method, base + path, token, body).status;
        };

        const Operator me("", {});
        const auto command = Store::command("cmd-1", 1, CommandAction::RunScript, base::Time::now());
        const std::string sent = test::SealedScripts::sign(command, me);

        UPDRAFT_COMPARE(call("POST", "/admin/commands", sent), 200);
        UPDRAFT_COMPARE(call("POST", "/admin/commands", sent), 400);
        UPDRAFT_COMPARE(
            call("PUT", "/admin/rules", R"({"rules":[{"id":"r1","title":"t","fact":"os.version","op":"present"}]})"),
            200);
        UPDRAFT_COMPARE(call("PUT", "/admin/rules", R"({"rules":[{"id":"r1"}]})"), 400);

        const std::string chunk =
            R"({"reports":[{"type":"command_output","machine":"00112233aabbccdd","command":"cmd-1","seq":1,"stream":"out","data":"PRINTED-TEXT"}]})";

        UPDRAFT_COMPARE(call("POST", "/v1/report", chunk, {}), 200);

        for (int i = 0; i < 3; ++i)
        {
            UPDRAFT_COMPARE(
                call("GET", "/admin/commands/cmd-1/output?machine=00112233aabbccdd&after=" + std::to_string(i)), 200);
        }

        UPDRAFT_COMPARE(call("GET", "/admin/commands/cmd-1/script"), 200);
        UPDRAFT_COMPARE(call("GET", "/admin/commands/unknown/script"), 404);
        UPDRAFT_COMPARE(call("GET", "/admin/machines", {}, "WRONG-TOKEN"), 401);
        UPDRAFT_COMPARE(call("POST", "/v1/report", chunk, "WRONG-TOKEN"), 401);
        UPDRAFT_COMPARE(call("GET", "/admin/audit", {}, "WRONG-TOKEN"), 401);
        UPDRAFT_COMPARE(call("DELETE", "/admin/audit"), 405); // it cannot be changed from outside
        UPDRAFT_COMPARE(call("GET", "/admin/audit?limit=0"), 400);
        UPDRAFT_COMPARE(call("GET", "/admin/audit?after=x"), 400);

        const auto answer =
            test::Fetch::run("GET", base + "/admin/audit?after=0&limit=500", ::updraft::test::TestAdmin::kToken);
        std::string why;
        const auto page = AuditPage::fromJson(Json::parse(answer.body).value_or(Json()), &why);

        REQUIRE_MESSAGE(page, why.c_str());

        const std::vector<std::pair<std::string, int>> expected =
        {
            {
                "command-pushed",
                1
            },
            {
                "command-refused",
                1
            },
            {
                "rules-changed",
                1
            },
            {
                "rules-refused",
                1
            },
            {
                "output-read",
                1
            },
            {
                "script-read",
                1
            },
            {
                "request-refused",
                3
            }
        };

        for (const auto& [event, n] : expected)
        {
            REQUIRE_MESSAGE(countOf(page->entries, event) == n, (event + " " + answer.body).c_str());
        }

        for (const char* secret : { "TOKEN", "SCRIPT-BODY", "PRINTED-TEXT", "127.0.0.1" })
        {
            REQUIRE_MESSAGE(!Text::contains(answer.body, secret), secret);
        }

        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "audit", "--server", base });

            test::Process process;

            process.start(UPDRAFTCTL_EXE, args);
            REQUIRE(process.waitForFinished(60000));
            return std::tuple(process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError());
        };

        const auto [code, out, note] = ctl({});

        UPDRAFT_COMPARE(code, 0);
        REQUIRE_MESSAGE(Text::contains(out, "Command sent cmd-1: run-script to 1 machine, serial 1"), out.c_str());
        REQUIRE(Text::contains(note, "it can be wrong"));

        const auto [code2, out2, note2] = ctl({ "--after", "2", "--limit", "1", "--json" });

        UPDRAFT_COMPARE(code2, 0);
        UPDRAFT_COMPARE(Json::parse(out2).value_or(Json())["entries"][0]["id"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(std::get<0>(ctl({ "--limit", "x" })), 2);
    }

    void postsAreSignedOverTheExactBody()
    {
        // the vector of RFC 4231's test case 2, in the header's form
        UPDRAFT_COMPARE(Webhook::signature("what do ya want for nothing?", "Jefe"),
                        std::string("sha256=5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));

        Receiver receiver({ 204 });
        AuditExport x(quick(receiver.url()));

        x.start();
        x.offer(entry(1));
        x.offer(entry(2));
        UPDRAFT_TRY(receiver.got().size() == 2, 10000);

        for (std::size_t i = 0; i < 2; ++i)
        {
            const auto got = receiver.got()[i];

            UPDRAFT_COMPARE(got.method, std::string("POST"));
            UPDRAFT_COMPARE(got.body, entry(std::int64_t(i) + 1).toJson().dump());
            UPDRAFT_COMPARE(got.header("x-updraft-signature"), Webhook::signature(got.body, kSecret));
            REQUIRE(Webhook::signature(got.body + " ", kSecret) != got.header("x-updraft-signature"));
            REQUIRE(!Text::contains(got.body, kSecret));
        }
    }

    // Unavailable, busy, silent or gone: tried again, in order, and delivered once it answers.
    void failuresAreRetriedInOrder()
    {
        Receiver receiver({ 503, 429, 0, 200 });
        AuditExport x(quick(receiver.url()));

        x.start();
        x.offer(entry(1));
        x.offer(entry(2));
        UPDRAFT_TRY(receiver.got().size() == 5, 10000);

        for (int i = 0; i < 4; ++i)
        {
            REQUIRE(Text::contains(receiver.got()[std::size_t(i)].body, "\"id\":1"));
        }

        REQUIRE(Text::contains(receiver.got()[4].body, "\"id\":2"));
        test::Wait::wait(100);
        UPDRAFT_COMPARE(receiver.got().size(), std::size_t(5)); // delivered once

        std::string why;

        UPDRAFT_COMPARE(x.takeDropped(&why), std::int64_t(0));
    }

    void redirectsAndRefusalsAreNotFollowedOrRepeated()
    {
        Receiver elsewhere({ 200 });
        Receiver receiver({ 302, 200 }, elsewhere.url());
        AuditExport x(quick(receiver.url()));

        x.start();
        x.offer(entry(1));
        x.offer(entry(2));
        UPDRAFT_TRY(receiver.got().size() == 2, 10000);
        REQUIRE(Text::contains(receiver.got()[1].body, "\"id\":2")); // the first was dropped, not sent again

        std::int64_t dropped = 0;
        std::string why;

        UPDRAFT_TRY((dropped += x.takeDropped(&why)) == 1, 10000);
        REQUIRE_MESSAGE(Text::contains(why, "redirects are not followed"), why.c_str());
        UPDRAFT_COMPARE(elsewhere.got().size(), std::size_t(0));
    }

    void aDeadReceiverCostsBoundedMemoryAndNoTime()
    {
        AuditExport::Options options = quick("http://127.0.0.1:1/hook"); // nothing listens there
        options.webhook.queue = 5;
        options.webhook.attempts = 1000000;
        AuditExport x(options);

        x.start();

        test::DeadlineTimer limit(2000);

        for (int i = 1; i <= 2000; ++i)
        {
            x.offer(entry(i));
        }

        REQUIRE(!limit.hasExpired());

        std::int64_t dropped = 0;
        std::string why;

        UPDRAFT_TRY((dropped += x.takeDropped(&why)) == 1995, 10000);
        UPDRAFT_COMPARE(why, std::string("the queue is full"));
    }

    // With a receiver that never answers, requests are answered as fast as without one.
    void aSilentReceiverDoesNotSlowTheServer()
    {
        Receiver receiver({ 0 });
        FleetServer::Options options;
        options.auditExport = quick(receiver.url());
        options.auditExport.webhook.timeout = std::chrono::seconds(30);
        FleetServer server(options);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        updraft::test::TestMachines::of(server);
        updraft::test::TestAdmin::of(server);

        const std::string url = "http://127.0.0.1:" + std::to_string(server.port()) + "/admin/machines";

        UPDRAFT_COMPARE(test::Fetch::run("GET", url, "nope").status, 401);
        UPDRAFT_TRY(receiver.got().size() == 1, 10000); // now the exporter waits for an answer that will not come

        test::DeadlineTimer limit(10000);

        for (int i = 0; i < 5; ++i)
        {
            UPDRAFT_COMPARE(test::Fetch::run("GET", url, "nope").status, 401);
        }

        REQUIRE(!limit.hasExpired());
        UPDRAFT_COMPARE(receiver.got().size(), std::size_t(1));
    }

    // What could not be delivered is in the record, also when the server stops first, and is not itself sent.
    void theServerRecordsWhatItLost()
    {
        Receiver receiver({ 400 });
        FleetServer::Options options;
        options.auditExport = quick(receiver.url());
        test::TempDir dir;
        options.dataFile = dir.filePath("fleet.sqlite");

        {
            FleetServer server(options);
            std::string err;

            REQUIRE_MESSAGE(server.start(&err), err.c_str());
            updraft::test::TestMachines::of(server);
            updraft::test::TestAdmin::of(server);

            const std::string url = "http://127.0.0.1:" + std::to_string(server.port()) + "/admin/machines";
            for (int i = 0; i < 2; ++i)
            {
                UPDRAFT_COMPARE(test::Fetch::run("GET", url, "nope").status, 401);
            }

            UPDRAFT_TRY(receiver.got().size() == 2, 10000); // the second is sent once the first was given up
        }

        std::string err;
        const auto db = db::Database::open("sqlite://" + options.dataFile, &err);

        REQUIRE(db);

        FleetTrust nobody;
        const auto entries = all(AuditLog(*db, nobody));

        UPDRAFT_COMPARE(countOf(entries, "request-refused"), 2);
        UPDRAFT_COMPARE(countOf(entries, "export-failed"), 1); // counted once a minute, and when the server stops
        REQUIRE(entries.back().detail["dropped"].asInt() >= 1);
        UPDRAFT_COMPARE(receiver.got().size(), std::size_t(2));
    }

    void failedExportsAreNotExported()
    {
        Store store("sqlite::memory:");
        int sent = 0;

        const auto sink = [&](const AuditEntry&)
        {
            ++sent;
        };

        store.audit->setSink(sink);
        store.audit->exportFailed(3, "the receiver answered HTTP 500", store.now);
        UPDRAFT_COMPARE(sent, 0);
        UPDRAFT_COMPARE(all(*store.audit).at(0).details(),
                        std::string("3 entries not delivered: the receiver answered HTTP 500"));
        store.audit->swept(Json(Json::Object{}), {}, store.now);
        UPDRAFT_COMPARE(sent, 1);
    }

    void webhookSettingsAreChecked()
    {
        for (const char* ok :
             { "https://hooks.example.com/a?b=c", "http://127.0.0.1:9/x", "http://localhost/x", "http://[::1]:9/x" })
        {
            REQUIRE_MESSAGE(Webhook::problem(ok, kSecret).empty(), ok);
        }

        for (const char* bad :
        {
            "http://hooks.example.com/", "http://localhost.example.com/",
            "http://127.0.0.1.example.com/", "https://user:pw@example.com/", "ftp://example.com/",
            "example.com", "", "https://", "https://example.com/#x"
        })
        {
            const std::string why = Webhook::problem(bad, kSecret);

            REQUIRE_MESSAGE(!why.empty(), bad);
            REQUIRE(!Text::contains(why, "example.com")); // an address may hold a token
        }

        REQUIRE(!Webhook::problem("https://example.com/", "").empty());
        REQUIRE(!Webhook::problem("https://example.com/", "short").empty());

        FleetServer::Options options;
        options.auditExport.webhookUrl = "https://example.com/";
        FleetServer server(options);
        std::string err;

        REQUIRE(!server.start(&err)); // no secret, no server
        REQUIRE(Text::contains(err, "secret"));

        test::TempDir dir;
        const std::string file = dir.filePath("secret");

        REQUIRE(base::Fs::writeFileAtomic(file, kSecret + "\n"));

        FleetServer::Options read;

        REQUIRE_MESSAGE(HousekeepingOptions::set("webhook-secret-file", file, &read, &err), err.c_str());
        UPDRAFT_COMPARE(read.auditExport.webhookSecret, kSecret);
        REQUIRE(!HousekeepingOptions::set("webhook-secret-file", dir.filePath("none"), &read, &err));
    }

    void syslogGetsTheSameEntry()
    {
        std::mutex lock;
        std::vector<std::string> lines;
        AuditExport::Options options;
        options.syslog = true;

        options.syslogWrite = [&](const std::string& line)
        {
            std::lock_guard guard(lock);

            lines.push_back(line);
        };

        REQUIRE(options.on());
        UPDRAFT_COMPARE(AuditExport::problem(options), std::string());

        AuditExport x(options);

        x.start();
        x.offer(entry(7));
        UPDRAFT_TRY(
            [&]
            {
                std::lock_guard guard(lock);

                return lines.size() == 1;
            }(),
            10000);

        std::lock_guard guard(lock);

        UPDRAFT_COMPARE(lines[0], entry(7).toJson().dump());
    }
};

UPDRAFT_CASE(TstAudit, pushesNameTheActionTheTargetsAndTheKey)
UPDRAFT_CASE(TstAudit, ruleChangesNameTheRules)
UPDRAFT_CASE(TstAudit, readsAreRecordedOncePerWindow)
UPDRAFT_CASE(TstAudit, refusalsAreLimitedAndCounted)
UPDRAFT_CASE(TstAudit, strangersDoNotHideAdmins)
UPDRAFT_CASE(TstAudit, pagesWalkForwardAndStartAtTheNewest)
UPDRAFT_CASE(TstAudit, numbersAreNeverUsedTwice)
UPDRAFT_CASE(TstAudit, theQueryIsStrict)
UPDRAFT_CASE(TstAudit, thePageParserTakesAllOrNothing)
UPDRAFT_CASE(TstAudit, theServerRecordsWhatAdminsDo)
UPDRAFT_CASE(TstAudit, theServerRecordsSecondSignatures)
UPDRAFT_CASE(TstAudit, postsAreSignedOverTheExactBody)
UPDRAFT_CASE(TstAudit, failuresAreRetriedInOrder)
UPDRAFT_CASE(TstAudit, redirectsAndRefusalsAreNotFollowedOrRepeated)
UPDRAFT_CASE(TstAudit, aDeadReceiverCostsBoundedMemoryAndNoTime)
UPDRAFT_CASE(TstAudit, aSilentReceiverDoesNotSlowTheServer)
UPDRAFT_CASE(TstAudit, theServerRecordsWhatItLost)
UPDRAFT_CASE(TstAudit, failedExportsAreNotExported)
UPDRAFT_CASE(TstAudit, webhookSettingsAreChecked)
UPDRAFT_CASE(TstAudit, syslogGetsTheSameEntry)
