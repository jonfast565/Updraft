// The fleet server's admin API with accounts, over HTTP: signing in, the second factor, sessions and how they end,
// every endpoint against every role, a token nobody has, guessing, plain HTTP, upgrading a database, and what must
// never leak.
#include "../../libs/fleet_server/src/AccountsApi.h"
#include "AccountsServer.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "updraft/accounts/Access.h"
#include "updraft/accounts/Endpoint.h"
#include "updraft/accounts/EndpointTable.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"

#include <chrono>
#include <map>
#include <regex>
#include <thread>
#include <tuple>

using namespace updraft;
using accounts::Access;
using accounts::Role;
using base::Json;
using base::Text;
using test::AccountsServer;

class TstAccountsApi
{
    static std::string concrete(std::string_view pattern) // a path the pattern matches
    {
        std::string text(pattern);
        const std::string id = text.find("/machines/") != std::string::npos ? AccountsServer::kMachine : "none";

        return Text::replaceAll(text, "*", id);
    }

public:
    void signsInAndOut()
    {
        AccountsServer server;

        server.start();
        server.add("alice", Role::Operator);

        const auto in = server.signIn("Alice");

        UPDRAFT_COMPARE(in.status, 200);
        UPDRAFT_COMPARE(in.body["user"].asString(), std::string("alice"));
        UPDRAFT_COMPARE(in.body["role"].asString(), std::string("operator"));

        const std::string token = in.body["token"].asString();

        UPDRAFT_COMPARE(token.size(), std::size_t(64));
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 200);

        const auto me = server.call("GET", "/admin/session", token);

        UPDRAFT_COMPARE(me.body["user"].asString(), std::string("alice"));
        REQUIRE(!me.body.contains("token"));
        UPDRAFT_COMPARE(server.call("DELETE", "/admin/session", token).status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 401);
        REQUIRE(server.happened("sign-in", "password"));
        REQUIRE(server.happened("sign-out", "password"));
        UPDRAFT_COMPARE(server.call("GET", "/admin/sign-in", "").body["password"].asBool(), true);

        for (const char* bad : { "", "[]", "{", "{\"user\":1}", "{\"user\":\"alice\"}" })
        {
            UPDRAFT_COMPARE(test::Fetch::run("POST", server.base() + "/admin/session", "", bad).status, 400);
        }
    }

    // The same answer, and the same work, for a name that does not exist, a wrong password and a disabled account.
    void doesNotSayWhichPartWasWrong()
    {
        AccountsServer server;

        const base::PasswordHash::Cost slow
        {
            2,
            32 * 1024 * 1024
        }; // slow enough to tell the runs apart from the noise

        server.options().accounts.passwordCost = slow;
        server.start();

        const std::string hash = base::PasswordHash::make(AccountsServer::kPassword, slow);
        for (const char* name : { "alice", "off" })
        {
            const auto method = [&](accounts::AccountAdmin& a)
            {
                return a.create({ name, "", hash, Role::Viewer, false }, {});
            };

            REQUIRE(server.admin(method).empty());
        }

        const auto disableAccount = [&](accounts::AccountAdmin& a)
        {
            return a.setEnabled(server.server().accounts().store().byName("off")->id, false, {});
        };

        REQUIRE(server.admin(disableAccount).empty());

        std::map<std::string, double> took;

        std::string first;
        for (int round = 0; round < 3; ++round)
        {
            for (const auto& [user, password] :
                 { std::pair{ "alice", "wrong" }, { "nobody", "wrong" }, { "off", AccountsServer::kPassword } })
            {
                const auto t0 = std::chrono::steady_clock::now();
                const auto answer = server.signIn(user, password);
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

                UPDRAFT_COMPARE(answer.status, 401);

                if (first.empty())
                {
                    first = answer.text;
                }

                UPDRAFT_COMPARE(answer.text, first);
                took[user] = took.contains(user) ? std::min(took[user], ms) : ms;
            }
        }

        const double floor = took["alice"] * 0.5;

        REQUIRE_MESSAGE(took["nobody"] > floor, took["nobody"]);
        REQUIRE_MESSAGE(took["off"] > floor, took["off"]);

        for (const auto& e : server.events())
        {
            REQUIRE(e.subject != "nobody"); // what was typed is not recorded: it may be a password
        }
    }

    void secondFactorAndRecoveryCodes()
    {
        AccountsServer server;

        server.start();
        server.add("alice", Role::Admin);

        const std::string first = server.token("alice");
        const std::string other = server.token("alice");

        UPDRAFT_COMPARE(server.call("POST", "/admin/session/two-factor", first, Json().set("password", "wrong")).status,
                        403);

        std::vector<std::string> recovery;
        const std::string secret = server.enroll(first, &recovery);

        UPDRAFT_COMPARE(recovery.size(), std::size_t(10));
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", first).status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", other).status, 401); // the other sessions ended

        const auto half = [&]
        {
            const auto answer = server.signIn("alice");

            REQUIRE(answer.body["code_required"].asBool());
            REQUIRE(!answer.body.contains("token"));
            return answer.body["challenge"].asString();
        };

        const auto finish = [&](const std::string& challenge, const std::string& code)
        {
            return server.call("POST", "/admin/session/code", "", Json().set("challenge", challenge).set("code", code));
        };

        std::string text = half();

        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", text).status, 401); // the challenge opens nothing
        UPDRAFT_COMPARE(finish(text, server.code(secret)).status, 401); // used while setting it up: a code works once
        server.clock += 30;

        const std::string code = server.code(secret);

        UPDRAFT_COMPARE(finish(text, code.substr(0, 3) + " " + code.substr(3)).status, 200); // as apps show it
        UPDRAFT_COMPARE(finish(text, server.code(secret, 1)).status, 401);                   // the challenge is spent
        UPDRAFT_COMPARE(finish(half(), code).status, 401);                                   // and so is the code
        text = half();
        UPDRAFT_COMPARE(finish(text, Text::upperUnicode(recovery[0])).status, 200);
        UPDRAFT_COMPARE(finish(half(), recovery[0]).status, 401); // once
        UPDRAFT_COMPARE(server.server().accounts().store().recoveryCodesLeft(
                            server.server().accounts().store().byName("alice")->id),
                        9);

        // five wrong codes end the attempt
        server.clock += 24 * 3600;
        text = half();

        for (int i = 0; i < 4; ++i)
        {
            REQUIRE(!finish(text, "000000").body["restart"].asBool());
        }

        REQUIRE(finish(text, "000000").body["restart"].asBool());
        server.clock += 30;
        UPDRAFT_COMPARE(finish(text, server.code(secret)).status, 401);
        text = half();
        server.clock += 301; // and so do five minutes
        UPDRAFT_COMPARE(finish(text, server.code(secret)).status, 401);

        // guessing codes with the right password is slowed over attempts, too
        server.clock += 24 * 3600;

        int judged = 0;

        for (int i = 0; i < 8; ++i)
        {
            text = half();

            for (int k = 0; k < 5; ++k)
            {
                judged += finish(text, "000000").status == 401;
            }
        }

        REQUIRE_MESSAGE(judged <= 10, judged);
    }

    // Someone with a password of their own cannot use up the room everybody's code step needs.
    void onePersonCannotFillTheCodeSteps()
    {
        AccountsServer server;

        server.start();
        server.add("mallory", Role::Viewer);
        server.add("alice", Role::Admin);
        server.enroll(server.token("mallory"));

        const std::string secret = server.enroll(server.token("alice"));

        server.clock += 30;

        std::vector<std::string> steps;

        for (int i = 0; i < 520; ++i)
        {
            steps.push_back(server.signIn("mallory").body["challenge"].asString());
        }

        const auto finish = [&](const std::string& challenge, const std::string& code)
        {
            return server.call("POST", "/admin/session/code", "", Json().set("challenge", challenge).set("code", code));
        };

        REQUIRE(finish(steps[514], "000000").body["restart"].asBool());  // dropped: the sixth from the end
        REQUIRE(!finish(steps[515], "000000").body["restart"].asBool()); // the last five are there

        const auto alice = server.signIn("alice");

        UPDRAFT_COMPARE(alice.status, 200);
        UPDRAFT_COMPARE(finish(alice.body["challenge"].asString(), server.code(secret)).status, 200);
        REQUIRE(server.happened("sign-in-failed", "the oldest was dropped"));
        REQUIRE(server.events().size() < 40);
    }

    // What ends an account's sessions ends a sign-in that waits for its code, also when another process did it.
    void aCodeStepDoesNotOutliveAChange()
    {
        AccountsServer server;

        server.start();
        server.add("root", Role::Admin);

        const std::string bob = server.add("bob", Role::Operator);
        const std::string secret = server.enroll(server.token("bob"));

        const std::vector<std::function<std::string(accounts::AccountAdmin&)>> changes =
        {
            [&](auto& a)
            {
                return a.setPassword(
                    bob, base::PasswordHash::make(AccountsServer::kPassword, base::PasswordHash::cheapest()), false,
                    {});
            },
            [&](auto& a)
            {
                return a.setRole(bob, Role::Viewer, {});
            },
            [&](auto& a)
            {
                const std::string enabled = a.setEnabled(bob, false, {});

                return enabled.empty() ? a.setEnabled(bob, true, {}) : enabled;
            }
        };

        for (const auto& change : changes)
        {
            const std::string challenge = server.signIn("bob").body["challenge"].asString();

            UPDRAFT_COMPARE(server.call("GET", "/admin/session", challenge).status, 401); // it opens nothing itself
            REQUIRE(server.admin(change).empty());
            server.clock += 30;

            const auto answer = server.call("POST", "/admin/session/code", "",
                                            Json().set("challenge", challenge).set("code", server.code(secret)));

            UPDRAFT_COMPARE(answer.status, 401);
            REQUIRE(answer.body["restart"].asBool());
        }

        UPDRAFT_COMPARE(
            server.call("GET", "/admin/accounts/" + bob + "/sessions", server.token("root")).body["sessions"].size(),
            std::size_t(0));
    }

    void refusedTriesAreCountedAndBodiesAreSmall()
    {
        AccountsServer server;
        server.options().http.maxRequest = 4 * 1024 * 1024; // as main() sets it

        server.start();
        server.add("alice", Role::Viewer);

        for (int i = 0; i < 200; ++i)
        {
            server.signIn("alice", "wrong " + std::to_string(i));
        }

        REQUIRE(server.events().size() <= 20);
        server.clock += 601;
        server.call("GET", "/admin/sign-in", "");
        REQUIRE(server.happened("sign-in-failed", "more refused tries"));

        const std::string big = R"({"user":"alice","password":")" + std::string(70 * 1024, 'x') + "\"}";

        UPDRAFT_COMPARE(test::Fetch::run("POST", server.base() + "/admin/session", "", big).status, 413);
        UPDRAFT_COMPARE(test::Fetch::run("POST", server.base() + "/admin/session/sso/finish", "", big).status, 413);
        UPDRAFT_COMPARE(test::Fetch::run("POST", server.base() + "/admin/commands", server.anAdmin(), big).status,
                        400); // others may be larger
    }

    void turningTheSecondFactorOffTakesAPasswordAndACode()
    {
        AccountsServer server;

        server.start();
        server.add("alice", Role::Admin);

        const std::string token = server.token("alice");
        const std::string secret = server.enroll(token);

        server.clock += 30;

        const auto off = [&](const std::string& pw, const std::string& code)
        {
            return server.call("POST", "/admin/session/two-factor/remove", token,
                               Json().set("password", pw).set("code", code));
        };

        UPDRAFT_COMPARE(off(AccountsServer::kPassword, "000000").status, 400);
        UPDRAFT_COMPARE(off("wrong", server.code(secret)).status, 403);

        const auto method = [](accounts::AccountAdmin& a)
        {
            return a.setSettings({ { "require_2fa_admin", true } }, {});
        };

        REQUIRE(server.admin(method).empty());
        UPDRAFT_COMPARE(off(AccountsServer::kPassword, server.code(secret)).status, 409);

        const auto relaxSettings = [](accounts::AccountAdmin& a)
        {
            return a.setSettings({ { "require_2fa_admin", false } }, {});
        };

        REQUIRE(server.admin(relaxSettings).empty());

        const auto done = off(AccountsServer::kPassword, server.code(secret));

        UPDRAFT_COMPARE(done.status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", token).status, 401);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", done.body["token"].asString()).status, 200);
        REQUIRE(server.signIn("alice").body.contains("token"));
    }

    void whatIsOwedComesFirst()
    {
        AccountsServer server;

        server.start();
        server.add("new", Role::Admin, true);

        const auto method = [](accounts::AccountAdmin& a)
        {
            return a.setSettings({ { "require_2fa_admin", true } }, {});
        };

        REQUIRE(server.admin(method).empty());

        const auto in = server.signIn("new");

        UPDRAFT_COMPARE(in.body["owes"].asString(), std::string("password"));

        std::string token = in.body["token"].asString();

        for (const char* path : { "/admin/machines", "/admin/accounts", "/admin/session/all" })
        {
            UPDRAFT_COMPARE(server.call("GET", path, token).status, 403);
        }

        const auto change = [&](const std::string& now, const std::string& next)
        {
            return server.call("POST", "/admin/session/password", token, Json().set("current", now).set("new", next));
        };

        UPDRAFT_COMPARE(change("wrong", "another made up one").status, 403);
        UPDRAFT_COMPARE(change(AccountsServer::kPassword, "short").status, 400);
        UPDRAFT_COMPARE(change(AccountsServer::kPassword, AccountsServer::kPassword).status, 400);

        const auto changed = change(AccountsServer::kPassword, "another made up one");

        UPDRAFT_COMPARE(changed.status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", token).status, 401);
        token = changed.body["token"].asString();
        UPDRAFT_COMPARE(changed.body["owes"].asString(), std::string("two-factor"));
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).body["owes"].asString(),
                        std::string("two-factor"));

        const auto begun =
            server.call("POST", "/admin/session/two-factor", token, Json().set("password", "another made up one"));

        UPDRAFT_COMPARE(begun.status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 403); // started is not done
        UPDRAFT_COMPARE(
            server
                .call("POST", "/admin/session/two-factor/confirm", token,
                      Json().set("code", server.code(*base::Base32::decode(begun.body["secret"].asString()))))
                .status,
            200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 200);
    }

    void sessionsEnd()
    {
        AccountsServer server;

        server.start();

        const std::string alice = server.add("alice", Role::Viewer);

        server.add("root", Role::Admin);

        // idle: only what a person does counts, not the console's polling
        std::string token = server.token("alice");

        server.clock += 11 * 3600;
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 200);
        server.clock += 11 * 3600;

        io::HttpRequest poll;
        poll.url = server.base() + "/admin/machines";

        poll.setHeader("Authorization", "Bearer " + token);
        poll.setHeader("X-Updraft-Background", "1");
        UPDRAFT_COMPARE(test::Fetch::run(poll).status, 200);
        server.clock += 2 * 3600;
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 401);

        // the absolute limit, however busy
        token = server.token("alice");

        for (int h = 0; h < 7 * 24 - 6; h += 6)
        {
            server.clock += 6 * 3600;
            UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 200);
        }

        server.clock += 6 * 3600;
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 401);

        // revoked one by one, by the person and by an admin
        const std::string text = server.token("alice");
        const std::string otherToken = server.token("alice");
        const std::string root = server.token("root");
        const auto listed = server.call("GET", "/admin/session/all", text).body["sessions"];

        UPDRAFT_COMPARE(listed.size(), std::size_t(2));

        for (const Json& x : listed.array())
        {
            REQUIRE(x.dump().find(text) == std::string::npos);

            if (x["current"].asBool())
            {
                continue;
            }

            UPDRAFT_COMPARE(server.call("DELETE", "/admin/session/all/" + x["id"].asString(), root).status,
                            404); // not root's
            UPDRAFT_COMPARE(server.call("DELETE", "/admin/session/all/" + x["id"].asString(), text).status, 200);
        }

        UPDRAFT_COMPARE(server.call("GET", "/admin/session", otherToken).status, 401);

        const std::string last = server.call("GET", "/admin/accounts/" + alice + "/sessions", root)
                                     .body["sessions"][std::size_t(0)]["id"]
                                     .asString();

        UPDRAFT_COMPARE(server.call("DELETE", "/admin/accounts/" + alice + "/sessions/" + last, root).status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", text).status, 401);

        // all of them: on a role change, on disable, on a password reset
        for (const Json& change : { Json().set("role", "operator"), Json().set("enabled", false) })
        {
            if (!server.server().accounts().store().byId(alice)->enabled)
            {
                const auto method = [&](accounts::AccountAdmin& x)
                {
                    return x.setEnabled(alice, true, {});
                };

                server.admin(method);
            }

            const std::string t1 = server.token("alice");
            const std::string t2 = server.token("alice");

            UPDRAFT_COMPARE(server.call("PUT", "/admin/accounts/" + alice, root, change).status, 200);
            UPDRAFT_COMPARE(server.call("GET", "/admin/session", t1).status, 401);
            UPDRAFT_COMPARE(server.call("GET", "/admin/session", t2).status, 401);
        }

        UPDRAFT_COMPARE(server.signIn("alice").status, 401);
        UPDRAFT_COMPARE(server.call("PUT", "/admin/accounts/" + alice, root, Json().set("enabled", true)).status, 200);

        const std::string nextToken = server.token("alice");

        UPDRAFT_COMPARE(server
                            .call("POST", "/admin/accounts/" + alice + "/password", root,
                                  Json().set("password", "handed over in person"))
                            .status,
                        200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", nextToken).status, 401);
        UPDRAFT_COMPARE(server.signIn("alice", "handed over in person").body["owes"].asString(),
                        std::string("password"));
    }

    // What makes the server sign, or lets somebody else sign, takes a code of the last 15 minutes. A stolen session has
    // none.
    void signingTakesAFreshCode()
    {
        AccountsServer server;

        server.start();

        const std::string olga = server.add("olga", Role::Operator);
        const std::string ada = server.add("ada", Role::Admin);

        server.add("root", Role::Admin);

        const std::string root = server.token("root");

        const auto account = [](const char* name, const char* role)
        {
            return Json().set("user", name).set("role", role).set("password", "another made up one");
        };

        const std::vector<std::tuple<std::string, std::string, Json>> takes =
        {
            {
                "POST",
                "/admin/policy",
                Json()
            },
            {
                "POST",
                "/admin/accounts",
                account("eve", "admin")
            },
            {
                "PUT",
                "/admin/accounts/" + olga,
                Json().set("role", "admin")
            },
            {
                "POST",
                "/admin/accounts/" + ada + "/password",
                Json().set("password", "another made up one")
            },
            {
                "POST",
                "/admin/accounts/" + ada + "/reset-two-factor",
                Json()
            },
            {
                "POST",
                "/admin/accounts/" + ada + "/link",
                Json().set("from", olga)
            },
            {
                "POST",
                "/admin/accounts/" + olga + "/link",
                Json().set("from", ada)
            },
            {
                "PUT",
                "/admin/accounts/" + ada,
                Json().set("role", "operator")
            }, // or a password set then stays when the role comes back
            {
                "PUT",
                "/admin/settings",
                Json().set("access_keys", true)
            },
            {
                "PUT",
                "/admin/accounts/" + ada,
                Json().set("enabled", true)
            },
            {
                "POST",
                "/admin/access-keys",
                Json()
                    .set("password", AccountsServer::kPassword)
                    .set("name", "k")
                    .set("scopes", *Json::parse(R"(["read","approve"])"))
                    .set("days", 1)
            },
            {
                "POST",
                "/admin/access-keys",
                Json()
                    .set("password", AccountsServer::kPassword)
                    .set("name", "k")
                    .set("scopes", *Json::parse(R"(["read","run"])"))
                    .set("days", 1)
            }
        };

        UPDRAFT_COMPARE(server.call("PUT", "/admin/settings", root, Json().set("access_keys", false)).status,
                        200); // closing something takes none

        const auto refused = [&](const char* hint)
        {
            for (const auto& [method, path, body] : takes)
            {
                const auto answer = server.call(method, path, root, body);

                REQUIRE_MESSAGE((answer.status == 403 && answer.body[hint].asBool()),
                                (method + " " + path + ": " + answer.text));
            }
        };

        refused("set_up");
        UPDRAFT_COMPARE(server.call("POST", "/admin/session/confirm", root, Json().set("code", "000000")).status, 409);
        server.enroll(root);
        UPDRAFT_COMPARE(server.call("POST", "/admin/policy", root).status,
                        409); // setting it up showed a code; this server has no signer
        server.clock += AccountsApi::kFresh - 1;
        UPDRAFT_COMPARE(server.call("POST", "/admin/policy", root).status, 409);
        server.clock += 1;
        refused("confirm");
        REQUIRE(server
                    .call("POST", "/admin/session/two-factor/recovery-codes", root,
                          Json().set("password", AccountsServer::kPassword))
                    .body["confirm"]
                    .asBool()); // or the password alone would make a code
        UPDRAFT_COMPARE(server.call("POST", "/admin/accounts", root, account("vic", "viewer")).status,
                        200); // signs nothing, so it takes none
        UPDRAFT_COMPARE(server.call("PUT", "/admin/accounts/" + ada, root, Json().set("enabled", false)).status,
                        200); // taking somebody's rights away never waits
        UPDRAFT_COMPARE(server.call("POST", "/admin/session/confirm", root, Json().set("code", "000000")).status, 400);
        refused("confirm");

        const std::string code = server.freshCode("root");

        UPDRAFT_COMPARE(server.call("POST", "/admin/session/confirm", root, Json().set("code", code)).status, 200);
        UPDRAFT_COMPARE(server.call("POST", "/admin/policy", root).status, 409);
        REQUIRE(server.happened("confirmed", "authenticator code"));
        UPDRAFT_COMPARE(server.call("POST", "/admin/session/confirm", root, Json().set("code", code)).status,
                        400); // once

        const std::string other = server.token("root"); // signing in took a code itself

        UPDRAFT_COMPARE(server.call("POST", "/admin/policy", other).status, 409);
        server.clock += AccountsApi::kFresh;
        REQUIRE(server.confirm(other).status == 200);
        refused("confirm"); // each session for itself

        // a stolen session is not for guessing: it ends, and the owner's other one can still confirm
        REQUIRE(server.confirm(root).status == 200);

        for (int i = 1; i < AccountsApi::kWrongCodes; ++i)
        {
            UPDRAFT_COMPARE(server.call("POST", "/admin/session/confirm", root, Json().set("code", "000000")).status,
                            400);
        }

        UPDRAFT_COMPARE(server.call("POST", "/admin/session/confirm", root, Json().set("code", "000000")).status, 401);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", root).status, 401);
        UPDRAFT_COMPARE(server.confirm(other).status, 200);
    }

    // Every row of the table against every kind of caller, and nothing that is not in the table.
    // Each sign-in costs a password check, which is slow on purpose: the table goes in four parts, which run side by
    // side.
    static void endpointsAgainstEveryRole(std::size_t part)
    {
        AccountsServer server;

        server.start();

        for (const Role r : { Role::Viewer, Role::Operator, Role::Admin })
        {
            server.add(accounts::Roles::name(r), r);
        }

        server.enroll(server.token("admin"));

        std::size_t at = 0;
        for (const accounts::Endpoint& e : accounts::EndpointTable::all())
        {
            if (at++ % 4 != part)
            {
                continue;
            }

            const std::string method(e.method);
            const std::string path = concrete(e.pattern);
            const std::string name = method + " " + path;

            const auto reach = [&](const std::string& token)
            {
                const auto answer = server.call(method, path, token);
                const bool asked = answer.text.find("current password is wrong") !=
                                   std::string::npos; // the handler ran and wants the password

                return asked || (answer.status != 401 && answer.status != 403 &&
                                 answer.status != 405); // it may well say 400 or 404
            };

            server.clock += 3600; // the tries this makes are given back

            // a refused sign-in is a 401 of its own; what matters is that these answer without a session
            if (e.access == Access::Open)
            {
                if (method == "GET")
                {
                    REQUIRE_MESSAGE(reach(""), name.c_str());
                }

                continue;
            }

            REQUIRE_MESSAGE(server.call(method, path, "").status == 401, name.c_str());
            REQUIRE_MESSAGE(server.call(method, path, std::string(64, 'a')).status == 401, name.c_str());

            for (const Role r : { Role::Viewer, Role::Operator, Role::Admin })
            {
                const std::string token =
                    server.token(accounts::Roles::name(r));       // fresh: some of these end the session
                const bool may = e.access != Access::Automatic && // for programs only: no session, whatever its role
                                 (e.access < Access::Viewer ||
                                  int(r) >= std::min(int(e.access) - int(Access::Viewer), int(Role::Admin)));

                if (e.access == Access::Approving && may)
                {
                    // not with a session alone, however good it is
                    server.clock += AccountsApi::kFresh;
                    REQUIRE_MESSAGE(server.call(method, path, token).body["confirm"].asBool(), name);
                    REQUIRE(server.confirm(token).status == 200);
                }

                REQUIRE_MESSAGE(reach(token) == may, (name + " as " + accounts::Roles::name(r)).c_str());
            }
        }

        const std::string admin = server.token("admin");

        for (const char* path :
             { "/admin/", "/admin/nope", "/admin/accounts/x/nope", "/admin/machines/x/y/z", "/admin/commands/x" })
        {
            UPDRAFT_COMPARE(server.call("GET", path, admin).status, 404);
            UPDRAFT_COMPARE(server.call("GET", path, "").status, 401);
        }

        UPDRAFT_COMPARE(server.call("DELETE", "/admin/rules", admin).status, 405);
    }

    void everyEndpointAgainstEveryRole() { endpointsAgainstEveryRole(0); }

    void everySecondEndpoint() { endpointsAgainstEveryRole(1); }

    void everyThirdEndpoint() { endpointsAgainstEveryRole(2); }

    void everyFourthEndpoint() { endpointsAgainstEveryRole(3); }

    // The server's sources name no /admin/ path that the table does not know.
    void everyPathInTheSourcesIsInTheTable()
    {
        const std::string dir = FLEET_SERVER_SRC;
        const std::regex literal("\"(/admin/[^\" ?]*)\"");
        int seen = 0;

        for (const auto& f : std::filesystem::directory_iterator(dir))
        {
            if (f.path().extension() != ".cpp" || f.path().filename() == "AccountsApi.cpp")
            {
                continue;
            }

            const std::string text = base::Fs::readFile(f.path().string(), 1 << 22, nullptr).value();
            for (std::sregex_iterator it(text.begin(), text.end(), literal), end; it != end; ++it)
            {
                const std::string path = (*it)[1];
                bool known = path == "/admin/" ||
                             path == "/admin/..."; // the latter is what the record calls a path it does not know

                for (const auto& e : accounts::EndpointTable::all())
                {
                    known = known || e.pattern == path || (path.ends_with('/') && e.pattern.starts_with(path));
                }

                REQUIRE_MESSAGE(known, (f.path().filename().string() + ": " + path).c_str());
                ++seen;
            }
        }

        REQUIRE(seen > 5);
    }

    // Nobody gets in without a session of an account: not with a made-up token, nor on a server that has no accounts.
    void aTokenWithoutASessionIsRefused()
    {
        AccountsServer server;

        server.start();

        const auto refused = [&]
        {
            for (const std::string& token : { std::string("admin"), std::string(64, 'a'), std::string(4096, 'a') })
            {
                http::Request request;
                request.peer = http::Peer::v4({ 127, 0, 0, 1 });
                request.headers["authorization"] = "Bearer " + token;

                const auto who = [&]
                {
                    REQUIRE(server.server().accounts().whoIs(request).kind == Caller::Kind::Nobody);
                };

                server.server().exclusively(who);
                UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).status, 401);
                UPDRAFT_COMPARE(server.call("PUT", "/admin/rules", token, Json().set("rules", Json::Array{})).status,
                                401);
            }
        };

        const auto nobody = [&]
        {
            REQUIRE(!server.server().accounts().stillAllowed(Role::Viewer, "", ""));
        };

        refused();
        server.server().exclusively(nobody);
        server.add("root", Role::Admin);
        refused();
        server.server().exclusively(nobody);
    }

    void theLastAdminWithAPasswordStays()
    {
        AccountsServer server;

        server.start();
        server.add("root", Role::Admin);

        const std::string root = server.token("root");
        const std::string id = server.server().accounts().store().byName("root")->id;

        server.enroll(root);
        UPDRAFT_COMPARE(server.call("PUT", "/admin/accounts/" + id, root, Json().set("role", "viewer")).status, 409);
        UPDRAFT_COMPARE(server.call("PUT", "/admin/accounts/" + id, root, Json().set("enabled", false)).status, 409);
        UPDRAFT_COMPARE(server.call("PUT", "/admin/settings", root, Json().set("sso_only", true)).status,
                        409); // no provider is set up
        UPDRAFT_COMPARE(server.call("PUT", "/admin/settings", root, Json().set("access_keys", "no")).status, 400);
        UPDRAFT_COMPARE(server.call("PUT", "/admin/settings", root, Json().set("shared_token", true)).status,
                        409); // there is no such switch
    }

    // When the database cannot say how a switch is set, the strict side counts.
    void switchesFailClosed()
    {
        AccountsServer server;

        server.start();
        server.add("root", Role::Admin);
        server.add("vera", Role::Viewer);

        const std::string token = server.token("root");

        const auto dropSettings = [&]
        {
            REQUIRE(server.server().accounts().store().db().execute("DROP TABLE auth_settings"));
        };

        server.server().exclusively(dropSettings);
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", token).body["owes"].asString(),
                        std::string("two-factor"));         // as if her role needed one
        UPDRAFT_COMPARE(server.signIn("vera").status, 403); // as if only the company's way were allowed
    }

    void aGuesserIsSlowedAndTheOwnerIsNot()
    {
        AccountsServer server;

        server.start();
        server.add("owner", Role::Admin);

        const auto good = server.signIn("owner");
        const std::string device = good.body["device"].asString();

        UPDRAFT_COMPARE(device.size(), std::size_t(64));

        int judged = 0;

        for (int i = 0; i < 60; ++i)
        {
            judged += server.signIn("owner", "guess number " + std::to_string(i)).status == 401;
        }

        REQUIRE_MESSAGE(judged <= 20, judged);
        UPDRAFT_COMPARE(server.signIn("owner").status, 429); // the attacker's address, even with the right password

        const auto owner = server.signIn("owner", AccountsServer::kPassword,
                                         device); // the owner behind the same address, on a known device

        UPDRAFT_COMPARE(owner.status, 200);
        REQUIRE(!owner.body.contains("device"));
        UPDRAFT_COMPARE(server.signIn("owner", AccountsServer::kPassword, std::string(64, 'a')).status, 429);
        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", good.body["token"].asString()).status,
                        200); // sessions go on
        server.clock += 3600;
        UPDRAFT_COMPARE(server.signIn("owner").status, 200);
    }

    // Behind a proxy that is named, whoever guesses is slowed, and nobody else behind it. A header from anybody else
    // counts for nothing.
    void behindAProxyEachHasTheirOwnLimit()
    {
        const auto as =
            [](AccountsServer& s, const std::string& from, const std::string& password, const std::string& proto = {})
        {
            io::HttpRequest request;
            request.method = "POST";
            request.url = s.base() + "/admin/session";
            request.body = Json().set("user", "owner").set("password", password).set("client", "tests").dump();

            request.setHeader("Content-Type", "application/json");
            request.setHeader("X-Forwarded-For", from);

            if (!proto.empty())
            {
                request.setHeader("X-Forwarded-Proto", proto);
            }

            return test::Fetch::run(request).status;
        };

        for (const bool named : { true, false })
        {
            AccountsServer server;

            if (named)
            {
                server.options().http.proxies = *http::TrustedProxies::parse({ "127.0.0.1" }, nullptr);
            }

            server.start();
            server.add("owner", Role::Admin);

            for (int i = 0; i < 30; ++i)
            {
                as(server, "203.0.113.9", "guess number " + std::to_string(i));
            }

            UPDRAFT_COMPARE(as(server, "203.0.113.9", AccountsServer::kPassword), 429);
            UPDRAFT_COMPARE(as(server, "198.51.100.7, 203.0.113.9", AccountsServer::kPassword),
                            429); // what the client wrote itself
            UPDRAFT_COMPARE(as(server, "198.51.100.7", AccountsServer::kPassword, "https"), named ? 200 : 429);

            if (named)
            {
                UPDRAFT_COMPARE(as(server, "198.51.100.7", AccountsServer::kPassword, "http"),
                                403); // the way to the proxy was open
            }
        }
    }

    // Hashing happens off the server's thread: other requests are answered while sign-ins wait.
    void signInsDoNotHoldUpOthers()
    {
        AccountsServer server;
        server.options().accounts.passwordCost = { 6, 64 * 1024 * 1024 };

        server.start();

        const std::string admin = server.anAdmin();
        std::vector<std::thread> crowd;
        std::atomic<int> busy{ 0 };
        std::atomic<int> refused{ 0 };

        for (int i = 0; i < 8; ++i)
        {
            const auto signInWrongly = [&]
            {
                const int status = server.signIn("nobody", "whatever it is").status;

                (status == 503 ? busy : refused)++;
            };

            crowd.emplace_back(signInWrongly);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        const auto t0 = std::chrono::steady_clock::now();

        UPDRAFT_COMPARE(server.call("GET", "/admin/machines", admin).status, 200);

        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        for (auto& t : crowd)
        {
            t.join();
        }

        REQUIRE(refused >= 1);
        REQUIRE_MESSAGE(busy >= 1, busy.load()); // one address may have four waiting
        REQUIRE_MESSAGE(ms < 1500, ms);
    }

    void plainHttpIsForThisMachineOnly()
    {
        AccountsServer server;

        server.start();
        server.add("root", Role::Admin);

        const std::string token = server.token("root");

        // the same requests as if they came from elsewhere, straight into the door (a test cannot dial in from outside)
        struct Sink final : http::Responder::Connection
        {
            std::string out;

            void write(std::string b) override { out += b; }

            void abort() override {}

            bool open() const override { return true; }
        };

        const auto ask =
            [&](const std::string& method, const std::string& path, const std::string& auth, const http::Peer& peer)
        {
            auto sink = std::make_shared<Sink>();
            auto responder = std::make_shared<http::Responder>(sink);
            http::Request request;
            request.method = method;
            request.path = path;
            request.peer = peer;
            request.body = R"({"user":"root","password":"made up for tests"})";
            request.headers["x-forwarded-for"] = "127.0.0.1"; // a header proves nothing

            if (!auth.empty())
            {
                request.headers["authorization"] = "Bearer " + auth;
            }

            bool through = false;

            const auto admitRequest = [&]
            {
                through = server.server().accounts().admit(responder, request);
            };

            server.server().exclusively(admitRequest);
            return through ? std::string("through") : sink->out.substr(9, 3);
        };

        io::HttpRequest page; // a web page open on this machine
        page.method = "POST";
        page.url = server.base() + "/admin/session";
        page.body = R"({"user":"root","password":"made up for tests"})";

        page.setHeader("Origin", "https://evil.example");
        page.setHeader("Content-Type", "text/plain");
        UPDRAFT_COMPARE(test::Fetch::run(page).status, 403);

        const http::Peer outside = http::Peer::v4({ 192, 0, 2, 5 });

        for (const char* path :
             { "/admin/session", "/admin/session/code", "/admin/session/sso/start", "/admin/session/sso/finish" })
        {
            UPDRAFT_COMPARE(ask("POST", path, "", outside), std::string("403"));
        }

        UPDRAFT_COMPARE(ask("GET", "/admin/machines", token, outside),
                        std::string("401")); // nor does a session cross in the clear
        UPDRAFT_COMPARE(ask("GET", "/admin/machines", token, http::Peer::v4({ 127, 0, 0, 1 })), std::string("through"));
        UPDRAFT_COMPARE(ask("GET", "/admin/machines", token, http::Peer{}),
                        std::string("401")); // a transport that does not say is not trusted
    }

    void anExistingDatabaseIsUpgradedInPlace()
    {
        test::TempDir dir;
        const std::string file = dir.filePath("fleet.sqlite");

        {
            // what a server from before accounts leaves behind, with data in it
            std::string err;
            const auto database = db::Database::open("sqlite://" + file, &err);

            REQUIRE(database);
            REQUIRE(database->execute("CREATE TABLE compliance_rules_old_probe (id TEXT)"));

            MachineStore machines(*database);
            CommandQueue commands(*database);

            REQUIRE(ReportStore(*database, machines, commands).createTables(&err));
            REQUIRE(machines.createTables(&err));
            REQUIRE(commands.createTables(&err));
            REQUIRE(database->execute("INSERT INTO compliance_rules_old_probe(id) VALUES ('kept')"));

            const Json rules = *Json::parse(R"([{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"present"}])");

            REQUIRE_MESSAGE(machines.rules().set(rules, &err), err.c_str());
        }

        AccountsServer server(file);

        server.start();
        UPDRAFT_COMPARE(server.call("GET", "/admin/rules", server.anAdmin()).body["rules"].size(), std::size_t(1));
        server.add("root", Role::Admin);

        const std::string token = server.token("root");

        server.stop();

        AccountsServer again(file);

        again.start();
        UPDRAFT_COMPARE(again.call("GET", "/admin/session", token).status, 200); // sessions outlive a restart

        std::string err;
        const auto database = db::Database::open("sqlite://" + file, &err);

        UPDRAFT_COMPARE(database->queryRow("SELECT id FROM compliance_rules_old_probe")->text(0), std::string("kept"));
#ifndef _WIN32
        UPDRAFT_COMPARE(int(std::filesystem::status(file).permissions()) & 077, 0); // it holds hashes now
#endif
    }

    void nothingSecretIsStoredLoggedOrAnswered()
    {
        test::TempDir dir;
        const std::string file = dir.filePath("fleet.sqlite");
        AccountsServer server(file);

        server.start();

        const std::string id = server.add("root", Role::Admin);
        std::string token = server.token("root");
        std::vector<std::string> recovery;

        server.enroll(token, &recovery);
        server.signIn("root", "a wrong one, though");
        server.signIn("typed-my-password-here", "x y z x y z");
        server.call("POST", "/admin/session/password", token,
                    Json().set("current", "a wrong one, though").set("new", "brand new and made up"));

        std::string answers;

        for (const char* p :
             { "/admin/session", "/admin/session/all", "/admin/accounts", "/admin/settings", "/admin/sign-in" })
        {
            answers += server.call("GET", p, token).text;
        }

        answers += server.call("GET", "/admin/accounts/" + id + "/sessions", token).text;

        std::string log;

        for (const auto& e : server.events())
        {
            log += e.kind + "|" + e.actor + "|" + e.subject + "|" + e.address + "|" + e.detail + "\n";
        }

        server.stop();

        std::string stored;

        for (const char* part : { "", "-wal" })
        {
            stored += base::Fs::readFile(file + part, 1 << 26, nullptr).value_or("");
        }

        for (const std::string& secret :
             {
                 token, std::string(AccountsServer::kPassword), std::string("a wrong one, though"),
                 std::string("typed-my-password-here"), recovery[0], Text::replaceAll(recovery[0], "-", "")
             })
        {
            REQUIRE(answers.find(secret) == std::string::npos);
            REQUIRE(log.find(secret) == std::string::npos);
            REQUIRE(stored.find(secret) == std::string::npos);
        }

        REQUIRE(answers.find("argon2") == std::string::npos);
        REQUIRE(!stored.empty());
    }

    void onlyOperatorsReadAFixScript()
    {
        AccountsServer server;

        server.start();
        server.add("olga", Role::Operator);
        server.add("vic", Role::Viewer);

        const std::string olga = server.token("olga");
        const std::string vic = server.token("vic");
        const Json rules = *Json::parse(
            R"({"rules":[{"id":"r","title":"T","fact":"disk.free_gb","op":"present","fix":{"interpreter":"sh","script":"echo sesame"}}]})");

        UPDRAFT_COMPARE(server.call("PUT", "/admin/rules", olga, rules).status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/rules", olga).body["rules"][0]["fix"]["script"].asString(),
                        std::string("echo sesame"));

        for (const char* p : { "/admin/rules", "/admin/compliance", "/admin/machines" })
        {
            const auto answer = server.call("GET", p, vic);

            UPDRAFT_COMPARE(answer.status, 200);
            REQUIRE_MESSAGE(answer.text.find("sesame") == std::string::npos, p);
        }

        const Json seen = server.call("GET", "/admin/rules", vic).body;

        UPDRAFT_COMPARE(seen["rules"][0]["fix"]["interpreter"].asString(), std::string("sh"));
        UPDRAFT_COMPARE(server.call("PUT", "/admin/rules", vic, rules).status, 403);

        // a copy without the script is refused, so it can't wipe the script
        UPDRAFT_COMPARE(server.call("PUT", "/admin/rules", olga, Json().set("rules", seen["rules"])).status, 400);
        UPDRAFT_COMPARE(server.call("GET", "/admin/rules", olga).body["rules"][0]["fix"]["script"].asString(),
                        std::string("echo sesame"));
    }

    void adminsManageAccounts()
    {
        AccountsServer server;

        server.start();

        const std::string rootId = server.add("root", Role::Admin);
        const std::string root = server.token("root");

        const auto create = [&](const Json& b)
        {
            return server.call("POST", "/admin/accounts", root, b);
        };

        const Json bob = Json()
                             .set("user", "Bob")
                             .set("display_name", "Bob B")
                             .set("role", "viewer")
                             .set("password", "handed over in person");
        const auto made = create(bob);

        UPDRAFT_COMPARE(made.status, 200);

        const std::string id = made.body["id"].asString();

        UPDRAFT_COMPARE(create(bob).status, 409);
        UPDRAFT_COMPARE(create(Json(bob).set("user", "x y")).status, 400);
        UPDRAFT_COMPARE(create(Json(bob).set("user", "carl").set("role", "god")).status, 400);
        UPDRAFT_COMPARE(create(Json(bob).set("user", "carl").set("password", "123456789012")).status, 400);

        const auto change = [&](const std::string& who, const Json& b)
        {
            return server.call("PUT", "/admin/accounts/" + who, root, b).status;
        };

        UPDRAFT_COMPARE(change(id, Json().set("role", "operator")), 200);
        UPDRAFT_COMPARE(change(id, Json().set("display_name", "Robert")), 200);
        UPDRAFT_COMPARE(change(id, Json().set("operator_key", std::string(64, 'a'))), 200);
        UPDRAFT_COMPARE(change(id, Json().set("operator_key", "nope")), 409);
        UPDRAFT_COMPARE(change(id, Json().set("role", "admin").set("enabled", true)), 400); // one at a time
        UPDRAFT_COMPARE(change("none", Json().set("enabled", true)), 404);

        const Json list = server.call("GET", "/admin/accounts", root).body["accounts"];

        UPDRAFT_COMPARE(list.size(), std::size_t(2));
        UPDRAFT_COMPARE(list[std::size_t(0)]["display_name"].asString(), std::string("Robert"));
        UPDRAFT_COMPARE(list[std::size_t(0)]["must_change"].asBool(), true);

        // one's own password and second factor go through My account, which asks for the current one
        UPDRAFT_COMPARE(server
                            .call("POST", "/admin/accounts/" + rootId + "/password", root,
                                  Json().set("password", "a new made up one"))
                            .status,
                        409);
        UPDRAFT_COMPARE(server.call("POST", "/admin/accounts/" + rootId + "/reset-two-factor", root).status, 409);
        REQUIRE(server.happened("account-created", "role viewer"));
        REQUIRE(server.happened("account-changed", "role operator"));

        for (const auto& e : server.events())
        {
            if (e.kind == "account-changed")
            {
                UPDRAFT_COMPARE(e.actor, std::string("root"));
            }
        }
    }

    void anOldHashIsReplacedAtTheNextSignIn()
    {
        AccountsServer server;
        server.options().accounts.passwordCost.operations = base::PasswordHash::cheapest().operations + 1;
        server.options().accounts.passwordCost.memoryBytes = base::PasswordHash::cheapest().memoryBytes;

        server.start();

        const std::string id = server.add("alice", Role::Viewer);
        const std::string before = server.server().accounts().store().byId(id)->password;

        UPDRAFT_COMPARE(server.signIn("alice", "not it at all").status, 401);
        UPDRAFT_COMPARE(server.server().accounts().store().byId(id)->password, before);

        const std::string token = server.token("alice");
        const std::string after = server.server().accounts().store().byId(id)->password;

        REQUIRE(after != before);
        REQUIRE(!base::PasswordHash::outdated(after, server.options().accounts.passwordCost));
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", token).status, 200);
        server.token("alice");
        UPDRAFT_COMPARE(server.server().accounts().store().byId(id)->password, after);
    }

    // The local command, as a separate process on a running server's database.
    void theLocalCommand()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("pipes a password through sh");
#else
        test::TempDir dir;
        const std::string file = dir.filePath("fleet.sqlite");
        std::string out;

        const auto user = [&](const std::string& args, const std::string& input = {})
        {
            test::Process process;

            process.setProcessChannelMode(test::Process::MergedChannels);
            process.start("/bin/sh", { "-c", "printf '%s\\n' \"$2\" | \"$0\" user $1", FLEET_SERVER_BIN, args, input });
            REQUIRE(process.waitForFinished(60000));
            out = process.readAll();
            return process.exitCode();
        };

        UPDRAFT_COMPARE(user("list --data " + file), 2); // a path that is not there makes no database
        REQUIRE(!std::filesystem::exists(file));
        UPDRAFT_COMPARE(user("list --config " + dir.filePath("nope.json")), 2);
        REQUIRE(!std::filesystem::exists(dir.filePath("nope.json")));

        AccountsServer server(file);

        server.start();
        UPDRAFT_COMPARE(user("add root --role admin --data " + file, "short"), 1);
        UPDRAFT_COMPARE(user("add root --role admin --data " + file, AccountsServer::kPassword), 0);
        REQUIRE(out.find(AccountsServer::kPassword) == std::string::npos);
        REQUIRE_MESSAGE(out.find("account-created by local command account root: role admin") != std::string::npos,
                        out.c_str());
        UPDRAFT_COMPARE(user("add root --role admin --data " + file, AccountsServer::kPassword), 1);
        UPDRAFT_COMPARE(user("add x --data " + file, AccountsServer::kPassword), 1); // no role
        UPDRAFT_COMPARE(user("add x --role admin --password y --data " + file), 2);  // never from an argument

        const std::string token = server.token("root");

        UPDRAFT_COMPARE(user("disable root --data " + file), 1);
        REQUIRE(out.find("last enabled admin") != std::string::npos);
        UPDRAFT_COMPARE(user("add bob --role viewer --data " + file, AccountsServer::kPassword), 0);

        const std::string bob = server.token("bob");

        UPDRAFT_COMPARE(user("disable bob --data " + file), 0);
        UPDRAFT_COMPARE(server.call("GET", "/admin/session", bob).status, 401); // at the server's next request
        UPDRAFT_COMPARE(user("enable bob --data " + file), 0);
        UPDRAFT_COMPARE(user("reset-password bob --data " + file, "yet another made up one"), 0);
        UPDRAFT_COMPARE(server.signIn("bob").status, 401);
        UPDRAFT_COMPARE(server.signIn("bob", "yet another made up one").status, 200);
        server.enroll(token);
        REQUIRE(server.signIn("root").body["code_required"].asBool());
        UPDRAFT_COMPARE(user("reset-2fa root --data " + file), 0);
        REQUIRE(server.signIn("root").body.contains("token"));
        UPDRAFT_COMPARE(user("shared-token off --data " + file), 2);
        UPDRAFT_COMPARE(user("list --data " + file), 0);
        REQUIRE(out.find("root  admin") != std::string::npos);
        REQUIRE(out.find("argon2") == std::string::npos);
        UPDRAFT_COMPARE(user("explode root --data " + file), 2);
#endif
    }
};

UPDRAFT_CASE(TstAccountsApi, signsInAndOut)
UPDRAFT_CASE(TstAccountsApi, doesNotSayWhichPartWasWrong)
UPDRAFT_CASE(TstAccountsApi, secondFactorAndRecoveryCodes)
UPDRAFT_CASE(TstAccountsApi, onePersonCannotFillTheCodeSteps)
UPDRAFT_CASE(TstAccountsApi, aCodeStepDoesNotOutliveAChange)
UPDRAFT_CASE(TstAccountsApi, refusedTriesAreCountedAndBodiesAreSmall)
UPDRAFT_CASE(TstAccountsApi, turningTheSecondFactorOffTakesAPasswordAndACode)
UPDRAFT_CASE(TstAccountsApi, whatIsOwedComesFirst)
UPDRAFT_CASE(TstAccountsApi, sessionsEnd)
UPDRAFT_CASE(TstAccountsApi, signingTakesAFreshCode)
UPDRAFT_CASE(TstAccountsApi, everyEndpointAgainstEveryRole)
UPDRAFT_CASE(TstAccountsApi, everySecondEndpoint)
UPDRAFT_CASE(TstAccountsApi, everyThirdEndpoint)
UPDRAFT_CASE(TstAccountsApi, everyFourthEndpoint)
UPDRAFT_CASE(TstAccountsApi, everyPathInTheSourcesIsInTheTable)
UPDRAFT_CASE(TstAccountsApi, aTokenWithoutASessionIsRefused)
UPDRAFT_CASE(TstAccountsApi, theLastAdminWithAPasswordStays)
UPDRAFT_CASE(TstAccountsApi, switchesFailClosed)
UPDRAFT_CASE(TstAccountsApi, aGuesserIsSlowedAndTheOwnerIsNot)
UPDRAFT_CASE(TstAccountsApi, behindAProxyEachHasTheirOwnLimit)
UPDRAFT_CASE(TstAccountsApi, signInsDoNotHoldUpOthers)
UPDRAFT_CASE(TstAccountsApi, plainHttpIsForThisMachineOnly)
UPDRAFT_CASE(TstAccountsApi, anExistingDatabaseIsUpgradedInPlace)
UPDRAFT_CASE(TstAccountsApi, nothingSecretIsStoredLoggedOrAnswered)
UPDRAFT_CASE(TstAccountsApi, onlyOperatorsReadAFixScript)
UPDRAFT_CASE(TstAccountsApi, adminsManageAccounts)
UPDRAFT_CASE(TstAccountsApi, anOldHashIsReplacedAtTheNextSignIn)
UPDRAFT_CASE(TstAccountsApi, theLocalCommand)
