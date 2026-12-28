// The parts under accounts: codes against RFC 6238's vectors, the encoders, sealing, the limits, the role table, the
// rules for names and passwords, and the changes that must never leave a server without an admin.
#include "support/Test.h"
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/accounts/Endpoint.h"
#include "updraft/accounts/EndpointTable.h"
#include "updraft/accounts/ServerWord.h"
#include "updraft/accounts/SignInGuard.h"
#include "updraft/accounts/WorkQueue.h"
#include "updraft/base/Base32.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Origin.h"
#include "updraft/base/PasswordHash.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Totp.h"
#include "updraft/httpserver/Peer.h"
#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <algorithm>
#include <cstdlib>
#include <set>

using namespace updraft;
using namespace updraft::accounts;
using namespace std::chrono_literals;
using base::Base32;
using base::Base64Url;
using base::PasswordHash;
using base::Secret;
using base::Totp;

class TstAccounts
{
public:
    void totpMatchesRfc6238()
    {
        const std::string secret = "12345678901234567890"; // appendix B, SHA-1

        const std::pair<std::int64_t, const char*> vectors[] =
        {
            {
                59,
                "94287082"
            },
            {
                1111111109,
                "07081804"
            },
            {
                1111111111,
                "14050471"
            },
            {
                1234567890,
                "89005924"
            },
            {
                2000000000,
                "69279037"
            },
            {
                20000000000,
                "65353130"
            }
        };

        for (const auto& [at, want] : vectors)
        {
            UPDRAFT_COMPARE(Totp::code(secret, Totp::stepAt(at), 8), std::string(want));
            UPDRAFT_COMPARE(Totp::code(secret, Totp::stepAt(at)), std::string(want + 2)); // six digits are the last six
        }

        UPDRAFT_COMPARE(base::Crypto::toHex(Totp::hmacSha1("Jefe", "what do ya want for nothing?")),
                        std::string("effcdf6ae5eb2fa2d27416d5f184df9c259a7c79")); // RFC 2202
        UPDRAFT_COMPARE(base::Crypto::toHex(Totp::hmacSha1(std::string(80, '\xaa'),
                                                           "Test Using Larger Than Block-Size Key - Hash Key First")),
                        std::string("aa4ae5e15272d00e95705637ce8a3b55ed402112"));
    }

    void totpTakesNeighbouringStepsOnceOnly()
    {
        const std::string secret = Totp::newSecret();
        const std::int64_t now = 1'800'000'000;
        const std::int64_t step = Totp::stepAt(now);

        for (const int d : { -1, 0, 1 })
        {
            REQUIRE(Totp::match(secret, Totp::code(secret, step + d), now, 0) == step + d);
        }

        for (const int d : { -2, 2 })
        {
            REQUIRE(!Totp::match(secret, Totp::code(secret, step + d), now, 0));
        }

        REQUIRE(!Totp::match(secret, Totp::code(secret, step), now, step));     // used
        REQUIRE(!Totp::match(secret, Totp::code(secret, step - 1), now, step)); // older than the last one used
        REQUIRE(!Totp::match(secret, "", now, 0));
        REQUIRE(Totp::uri("12345678901234567890", "Updraft Fleet", "a@b.c")
                    .starts_with("otpauth://totp/Updraft%20Fleet:a%40b.c?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&"));
    }

    void encodersAreStrict()
    {
        const std::pair<const char*, const char*> b32[] =
        {
            {
                "",
                ""
            },
            {
                "f",
                "MY"
            },
            {
                "fo",
                "MZXQ"
            },
            {
                "foo",
                "MZXW6"
            },
            {
                "foob",
                "MZXW6YQ"
            },
            {
                "fooba",
                "MZXW6YTB"
            },
            {
                "foobar",
                "MZXW6YTBOI"
            }
        };

        for (const auto& [raw, text] : b32)
        {
            UPDRAFT_COMPARE(Base32::encode(raw), std::string(text));
            REQUIRE(Base32::decode(text) == std::string(raw));
        }

        REQUIRE(Base32::decode("mzxw 6ytb-oi") == std::string("foobar"));

        for (const char* bad : { "MZ", "M", "MZXW61", "MZ==" })
        {
            REQUIRE(!Base32::decode(bad));
        }

        const std::string all = []
        {
            std::string text;

            for (int i = 0; i < 256; ++i)
            {
                text += char(i);
            }

            return text;
        }();
        for (std::size_t n = 0; n < 64; ++n)
        {
            REQUIRE(Base64Url::decode(Base64Url::encode(all.substr(190, n)), 100) == all.substr(190, n));
        }

        UPDRAFT_COMPARE(Base64Url::encode("\xfb\xff"), std::string("-_8"));

        for (const char* bad : { "-_9", "a", "ab==", "a+/b", "ab cd", "YQ\n" })
        {
            REQUIRE(!Base64Url::decode(bad, 100)); // stray bits, padding, other alphabets
        }

        REQUIRE(!Base64Url::decode(Base64Url::encode(std::string(101, 'x')), 100));
    }

    void secretsSealAndHash()
    {
        const std::string key = Secret::deriveKey("token", "a");
        const std::string sealed = Secret::seal("refresh", key, "account");

        REQUIRE(Secret::open(sealed, key, "account") == std::string("refresh"));
        REQUIRE(!Secret::open(sealed, key, "other"));
        REQUIRE(!Secret::open(sealed, Secret::deriveKey("token", "b"), "account"));

        std::string bent = sealed;
        bent.back() = char(bent.back() ^ 1);

        REQUIRE(!Secret::open(bent, key, "account"));
        REQUIRE(!Secret::open("short", key, "account"));
        REQUIRE(Secret::equal("abc", "abc"));
        REQUIRE(!Secret::equal("abc", "abd"));
        REQUIRE(!Secret::equal("abc", "ab"));

        const PasswordHash::Cost cheap = PasswordHash::cheapest();
        const std::string hash = PasswordHash::make("a password", cheap);

        REQUIRE(hash.starts_with("$argon2id$"));
        REQUIRE(PasswordHash::matches(hash, "a password"));
        REQUIRE(!PasswordHash::matches(hash, "another"));
        REQUIRE(!PasswordHash::matches("", ""));
        REQUIRE(!PasswordHash::matches("$argon2id$junk", ""));
        REQUIRE(!PasswordHash::outdated(hash, cheap));
        REQUIRE(PasswordHash::outdated(hash, { cheap.operations + 1, cheap.memoryBytes }));
    }

    void namesAndPasswords()
    {
        UPDRAFT_COMPARE(AccountRules::userName("Alice.B@example.com"), std::string("alice.b@example.com"));

        for (const char* bad : { "", "-x", "a b", "a\nb", "\xc3\xa9mile", "<b>", "a/b" })
        {
            UPDRAFT_COMPARE(AccountRules::userName(bad), std::string());
        }

        REQUIRE(AccountRules::userName(std::string(65, 'a')).empty());
        REQUIRE(!AccountRules::checkPassword("short", "").empty());
        REQUIRE(!AccountRules::checkPassword("elevenchars", "").empty());

        for (const char* common :
             { "Password1234", "123456789012", "aaaaaaaaaaaaaa", "qwertyuiop12", "correct horse battery staple" })
        {
            REQUIRE(!AccountRules::checkPassword(common, "").empty());
        }

        REQUIRE(!AccountRules::checkPassword("alice.smith123", "alice.smith").empty());
        REQUIRE(
            AccountRules::checkPassword("only lower case words", "alice").empty()); // no rules about which characters
        REQUIRE(!AccountRules::checkPassword(std::string(2000, 'x') + "y", "").empty());
        UPDRAFT_COMPARE(AccountRules::normalPassword("e\xcc\x81"),
                        std::string("\xc3\xa9")); // typed on macOS or on Windows: the same
        REQUIRE(AccountRules::checkDisplayName("Zo\xc3\xab M\xc3\xbcller").empty());

        for (const char* bad :
        {
            "a\nb",
            "a\xe2\x80\xae"
            "b",
            "a\xe2\x80\x8b"
            "b",
            "\x1b[31m"
        })
        {
            REQUIRE(!AccountRules::checkDisplayName(bad).empty());
        }

        REQUIRE(AccountRules::checkFingerprint("").empty());
        REQUIRE(AccountRules::checkFingerprint(std::string(64, 'a')).empty());
        REQUIRE(!AccountRules::checkFingerprint(std::string(64, 'A')).empty());
    }

    void limitsRefillAndStayBounded()
    {
        std::chrono::milliseconds now{ 0 };

        const auto clock = [&]
        {
            return now;
        };

        RateLimiter limiter(clock, 100);

        const RateLimiter::Rule rule
        {
            3,
            10s
        };

        for (int i = 0; i < 3; ++i)
        {
            REQUIRE(limiter.take("a", rule));
        }

        REQUIRE(!limiter.take("a", rule));
        REQUIRE(limiter.wait("a", rule) == 10s);
        now += 10s;
        REQUIRE(limiter.take("a", rule));
        REQUIRE(!limiter.take("a", rule));
        limiter.giveBack("a", rule);
        REQUIRE(limiter.take("a", rule));

        for (int i = 0; i < 5000; ++i)
        {
            limiter.take("flood" + std::to_string(i), rule); // a flood of names neither grows it nor clears "a"
        }

        REQUIRE(limiter.size() <= 100);
        REQUIRE(!limiter.take("a", rule));
    }

    void guessingIsSlowAndTheOwnerStillGetsIn()
    {
        std::chrono::milliseconds now{ 0 };

        const auto clock = [&]
        {
            return now;
        };

        SignInGuard guard(clock);

        // one address: soon refused, and for every name
        int through = 0;

        for (int i = 0; i < 1000; ++i)
        {
            through += guard.password({ "owner", "203.0.113.1", {} }).allowed;
        }

        UPDRAFT_COMPARE(through, 20);
        REQUIRE(!guard.password({ "other", "203.0.113.1", {} }).allowed);
        REQUIRE(guard.password({ "owner", "198.51.100.7", {} }).allowed); // the owner elsewhere

        // a crowd: the account's allowance runs out, each address then has three of its own
        through = 0;

        for (int a = 0; a < 20; ++a)
        {
            for (int i = 0; i < 20; ++i)
            {
                through += guard.password({ "owner", "crowd" + std::to_string(a), {} }).allowed;
            }
        }

        REQUIRE(through <= 30 + 20 * 3);
        REQUIRE(
            guard.password({ "owner", "192.0.2.9", {} }).allowed); // the owner, from an address that did not take part

        // the owner behind the attacker's own address, on a device that signed in before
        REQUIRE(!guard.password({ "owner", "203.0.113.1", {} }).allowed);
        REQUIRE(guard.password({ "owner", "203.0.113.1", "device" }).allowed);

        // six-digit codes have a tighter allowance of their own
        through = 0;

        for (int i = 0; i < 100; ++i)
        {
            through += guard.code({ "id", "203.0.113.1", {} }).allowed;
        }

        UPDRAFT_COMPARE(through, 10);
        REQUIRE(guard.code({ "id", "203.0.113.1", "device" }).allowed);

        // a very large crowd, or one customer's /48 with a new /64 each time, gets no further than a fixed number an
        // hour
        through = 0;

        for (int a = 0; a < 5000; ++a)
        {
            through += guard.password({ "boss", "big" + std::to_string(a), {} }).allowed;
        }

        REQUIRE_MESSAGE(through <= 130, through);
        through = 0;

        for (int a = 0; a < 5000; ++a)
        {
            through +=
                guard.password({ "name" + std::to_string(a), "2001:db8:1:" + std::to_string(a), {}, "2001:db8:1::/48" })
                    .allowed;
        }

        REQUIRE_MESSAGE(through <= 60, through);
        REQUIRE(guard.password({ "boss", "big1", "the boss's device", "2001:db8:1::/48" })
                    .allowed); // a known device is outside all of that
        now += 24h;            // nothing is for good
        REQUIRE(guard.password({ "owner", "203.0.113.1", {} }).allowed);
        REQUIRE(guard.code({ "id", "203.0.113.1", {} }).allowed);
    }

    void theQueueTurnsAwayWhatItCannotHold()
    {
        std::mutex hold;
        std::atomic<int> ran{ 0 };

        {
            std::unique_lock uniqueLock(hold);
            WorkQueue queue(
            {
                .threads = 1,
                .queued = 3,
                .perKey = 2
            });

            const auto job = [&]
            {
                std::lock_guard guard(hold);

                ++ran;
            };

            REQUIRE(queue.post({ "a" }, job));
            REQUIRE(queue.post({ "a" }, job));
            REQUIRE(!queue.post({ "a" }, job)); // one address, two at most
            REQUIRE(queue.post({ "b" }, job));

            int more = 0;

            for (int i = 0; i < 10; ++i)
            {
                more += queue.post({ "c" + std::to_string(i) }, job);
            }

            REQUIRE(more <= 1);
            uniqueLock.unlock();
            UPDRAFT_TRY(ran == 3 + more, 5000);
        }

        UPDRAFT_COMPARE(ran >= 3, true);
    }

    void theQueueKeepsPlacesForPeopleItKnows()
    {
        std::mutex hold;
        std::vector<std::string> order;
        std::unique_lock uniqueLock(hold);
        WorkQueue queue(
        {
            .threads = 1,
            .queued = 8,
            .perKey = 4,
            .perSite = 3,
            .reserved = 3
        });

        const auto job = [&](const std::string& who)
        {
            return [&, who]
            {
                std::lock_guard guard(hold);

                order.push_back(who);
            };
        };

        int site = 0;
        int strangers = 0;

        for (int i = 0; i < 10; ++i)
        {
            site += queue.post({ "net" + std::to_string(i), "site" }, job("site"));
        }

        UPDRAFT_COMPARE(site, 3); // a new /64 each time is still one site

        for (int i = 0; i < 20; ++i)
        {
            strangers += queue.post({ "other" + std::to_string(i) }, job("stranger"));
        }

        REQUIRE(site + strangers <= 6); // one may be running
        REQUIRE(queue.post({ "owner's device", {}, true }, job("owner")));
        uniqueLock.unlock();
        UPDRAFT_TRY(
            [&]
            {
                std::lock_guard guard(hold);

                return int(order.size()) == site + strangers + 1;
            }(),
            5000);

        const auto at = std::ranges::find(order, "owner") - order.begin();

        REQUIRE(at <= 1); // ahead of everyone who was only waiting
    }

    void originsAreOnePerServer()
    {
        using base::Origin;
        const std::string want = "https://fleet.example.com:443";

        for (const char* same :
        {
            "https://fleet.example.com", "HTTPS://Fleet.Example.COM/",
            "https://fleet.example.com:443", "https://fleet.example.com./x?y"
        })
        {
            UPDRAFT_COMPARE(Origin::of(same), want);
        }

        std::set<std::string> tags{ Origin::tag(want) };
        std::set<std::string> digests{ Origin::digest(want) };
        for (const char* other :
        {
            "http://fleet.example.com", "https://fleet.example.com:8444",
            "https://fleet.example.com.evil.example", "https://fleet.example.org"
        })
        {
            REQUIRE(tags.insert(Origin::tag(other)).second);
            REQUIRE(digests.insert(Origin::digest(other)).second);
        }

        for (const char* none : { "", "fleet.example.com", "https://", "https://.", "mailto:a@b" })
        {
            UPDRAFT_COMPARE(Origin::digest(none) + Origin::tag(none), std::string());
        }

        UPDRAFT_COMPARE(Origin::digest(want).size(), std::size_t(43));
        UPDRAFT_COMPARE(Origin::tag(want).size(), std::size_t(32));
    }

    void peersAreReadFromTheSocketAddress()
    {
        using http::Peer;

        REQUIRE(Peer::v4({ 127, 0, 0, 1 }).loopback);
        REQUIRE(!Peer::v4({ 10, 0, 0, 1 }).loopback);

        const Peer mapped = Peer::v6({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 127, 0, 0, 1 });

        REQUIRE(mapped.loopback);
        UPDRAFT_COMPARE(mapped.address, std::string("127.0.0.1"));
        REQUIRE(Peer::v6({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }).loopback);

        const Peer peer = Peer::v6({ 0x20, 1, 0xd, 0xb8, 0, 1, 0, 2, 0, 0, 0, 0, 0, 0, 0, 9 });
        const Peer otherPeer = Peer::v6({ 0x20, 1, 0xd, 0xb8, 0, 1, 0, 2, 0xff, 0, 0, 0, 0, 0, 0, 1 });

        REQUIRE(!peer.loopback);
        UPDRAFT_COMPARE(peer.network, std::string("2001:0db8:0001:0002::/64"));
        UPDRAFT_COMPARE(peer.site, std::string("2001:0db8:0001::/48"));
        UPDRAFT_COMPARE(Peer::v4({ 192, 0, 2, 1 }).site, std::string("192.0.2.1"));
        UPDRAFT_COMPARE(peer.network, otherPeer.network); // one customer, one allowance
    }

    void theTableNamesEachEndpointOnce()
    {
        std::set<std::string> seen;
        for (const Endpoint& e : EndpointTable::all())
        {
            REQUIRE(seen.insert(std::string(e.method) + " " + std::string(e.pattern)).second);
            REQUIRE(EndpointTable::find(e.method, e.pattern).endpoint == &e);
        }

        REQUIRE(!EndpointTable::find("GET", "/admin/nope").pathKnown);

        for (const char* odd :
        {
            "/admin/machines/", "/admin//machines", "/admin/machines/a/b", "/admin", "/admin/", "",
            "/", "/admin/machines/a/installs/", "/ADMIN/machines"
        })
        {
            REQUIRE_MESSAGE(!EndpointTable::find("GET", odd).endpoint, odd);
        }

        const auto wrongMethod = EndpointTable::find("DELETE", "/admin/rules");

        REQUIRE((!wrongMethod.endpoint && wrongMethod.pathKnown));
        REQUIRE(!EndpointTable::find("get", "/admin/rules").endpoint);
    }

    // What the console and updraftctl may believe of each answer is written down, for a new endpoint too.
    void everyAnswerHasItsWorth()
    {
        using accounts::ServerWord;
        using Proof = ServerWord::Proof;
        std::set<std::string> seen;

        for (const ServerWord::Line& l : ServerWord::all())
        {
            const std::string at = std::string(l.method) + " " + std::string(l.pattern);

            REQUIRE_MESSAGE(seen.insert(at).second, at);
            REQUIRE_MESSAGE(l.guard.size() > 20, at);
            REQUIRE_MESSAGE(!(l.method == "GET" && l.proof == Proof::Receipt),
                            at); // whoever asks for something believes or doubts it
        }

        for (const Endpoint& e : EndpointTable::all())
        {
            REQUIRE_MESSAGE(ServerWord::find(e.method, e.pattern),
                            (std::string(e.method) + " " + std::string(e.pattern) + " has no line in ServerWord"));
        }

        UPDRAFT_COMPARE(seen.size(), EndpointTable::all().size());

        for (const ServerWord::Line& l : ServerWord::others())
        {
            REQUIRE(l.guard.size() > 20);
        }
    }

    static void adminRulesOn(db::Database& d)
    {
        AccountStore store(d);
        std::string err;

        REQUIRE_MESSAGE(store.createTables(&err), err.c_str());
        REQUIRE(store.createTables(&err)); // again: nothing to do

        std::vector<AccountEvent> events;

        const auto sink = [&](const AccountEvent& e)
        {
            events.push_back(e);
        };

        AccountAdmin admin(store, sink);

        const AccountAdmin::By me
        {
            "tests",
            ""
        };

        std::string first;
        std::string second;
        std::string viewer;

        REQUIRE(!admin.setSettings({ { "shared_token", false } }, me).empty()); // nobody could get in
        REQUIRE(admin.sharedTokenOn());
        REQUIRE(admin.create({ "viewer", "", "hash", Role::Viewer, false }, me, &viewer).empty());
        REQUIRE(!admin.setSettings({ { "shared_token", false } }, me).empty());
        REQUIRE(admin.create({ "First", "", "hash", Role::Admin, false }, me, &first).empty());
        REQUIRE(
            !admin.create({ "first", "", "hash", Role::Viewer, false }, me).empty()); // the name is taken, in any case

        // the last admin stays: disabled, demoted or not, and with the shared token on or off
        for (const bool shared : { true, false })
        {
            REQUIRE(admin.setSettings({ { "shared_token", shared } }, me).empty());
            REQUIRE(!admin.setEnabled(first, false, me).empty());
            REQUIRE(!admin.setRole(first, Role::Operator, me).empty());
            REQUIRE(store.byId(first)->localAdmin());
        }

        REQUIRE(admin.create({ "second", "", "hash", Role::Admin, false }, me, &second).empty());
        REQUIRE(admin.setEnabled(first, false, me).empty());
        REQUIRE(!admin.setRole(second, Role::Viewer, me).empty());
        REQUIRE(admin.setEnabled(first, true, me).empty());
        REQUIRE(!admin.ssoOnly());
        REQUIRE(admin.startSecondFactor(first, "secret").empty());
        REQUIRE(!store.byId(first)->secondFactor()); // started is not confirmed

        const auto codes = AccountAdmin::freshRecoveryCodes();

        REQUIRE(admin.confirmSecondFactor(first, codes, "", me).empty());
        REQUIRE(!admin.startSecondFactor(first, "another").empty());

        // company sign-in only needs an admin with a password, and then keeps one
        REQUIRE(admin.setSettings({ { "sso_only", true } }, me).empty());
        REQUIRE(admin.setEnabled(second, false, me).empty());
        REQUIRE(!admin.setEnabled(first, false, me).empty());
        REQUIRE(!admin.setSettings({ { "nope", true } }, me).empty());
        REQUIRE(!admin.setSettings({ { "sso_only", false }, { "nope", true } }, me).empty()); // all or none
        REQUIRE(admin.ssoOnly());

        // recovery codes: stored as hashes, each works once
        UPDRAFT_COMPARE(store.recoveryCodesLeft(first), 10);

        const std::string plain = AccountAdmin::plainRecoveryCode(codes[3]);

        const auto hashes = d.query("SELECT code_hash FROM auth_recovery_codes");
        for (const auto& r : *hashes)
        {
            REQUIRE(r.text(0).find(plain) == std::string::npos);
        }

        REQUIRE(!store.useRecoveryCode(viewer, plain));
        REQUIRE(store.useRecoveryCode(first, plain));
        REQUIRE(!store.useRecoveryCode(first, plain));
        UPDRAFT_COMPARE(store.recoveryCodesLeft(first), 9);

        // an authenticator step works once
        REQUIRE(store.useStep(first, 60'000'000'000)); // 64 bits, on PostgreSQL too
        REQUIRE(!store.useStep(first, 60'000'000'000));
        REQUIRE(!store.useStep(first, 59'999'999'999));

        // linking moves an identity; it never happens by itself
        Account company;
        company.id = AccountStore::newId();
        company.name = "company-first";
        company.issuer = "https://idp.example";
        company.subject = "s1";

        REQUIRE(store.add(company));

        Account copy = company;
        copy.id = AccountStore::newId();
        copy.name = "copy";

        REQUIRE(!store.add(copy)); // one account per identity
        REQUIRE(!admin.link(company.id, company.id, me).empty());
        REQUIRE(!admin.link(first, viewer, me).empty());
        REQUIRE(admin.link(first, company.id, me).empty());
        UPDRAFT_COMPARE(store.byIdentity("https://idp.example", "s1")->id, first);
        REQUIRE(store.byId(first)->role == Role::Admin);
        REQUIRE(!store.byId(company.id)->enabled);
        REQUIRE(admin.unlink(first, me).empty());
        REQUIRE(!store.byIdentity("https://idp.example", "s1"));

        for (const AccountEvent& e : events)
        {
            REQUIRE(e.detail.find(plain) == std::string::npos);
        }

        // sessions
        const std::string token = AccountStore::newToken();

        Session session
        {
            .account = first,
            .method = "password",
            .created = 5,
            .lastUsed = 5,
            .expires = 5'000'000'000
        };

        const std::string sid = store.addSession(session, token);

        UPDRAFT_COMPARE(store.sessionByToken(token)->id, sid);
        UPDRAFT_COMPARE(store.sessionByToken(token)->expires, std::int64_t(5'000'000'000));
        REQUIRE(!store.sessionByToken(sid));
        REQUIRE(!store.sessionByToken(AccountStore::hashOf(token))); // a copy of the database signs nobody in
        REQUIRE(!store.endSession(viewer, sid));
        REQUIRE(store.endSession(first, sid));
        REQUIRE(!store.sessionByToken(token));

        for (int i = 0; i < 15; ++i)
        {
            store.addDevice(first, i + 100);
        }

        UPDRAFT_COMPARE(d.queryRow("SELECT COUNT(*) FROM auth_devices WHERE account = ?", { first })->integer(0),
                        std::int64_t(10));

        const std::string device = store.addDevice(first, 200);

        REQUIRE(!store.deviceOf(first, device, 200).empty());
        REQUIRE(store.deviceOf(viewer, device, 200).empty());

        // a role from a newer build opens nothing
        d.execute("UPDATE auth_accounts SET role = 'owner' WHERE id = ?", { second });
        REQUIRE(!store.byId(second)->enabled);
        d.execute("UPDATE auth_settings SET value = '2' WHERE name = 'schema'");
        REQUIRE(!store.createTables(&err));
    }

    void changesNeverLeaveTheServerWithoutAnAdmin()
    {
        std::string err;
        const auto database = db::Database::open("sqlite::memory:", &err);

        REQUIRE(database);
        adminRulesOn(*database);
    }

    // UPDRAFT_TEST_PG_URL: an empty PostgreSQL database for the suite to use.
    void theSameOnPostgres()
    {
#ifndef UPDRAFT_HAVE_POSTGRES
        UPDRAFT_SKIP("built without PostgreSQL support");
#else
        const char* url = std::getenv("UPDRAFT_TEST_PG_URL");

        if (!url)
        {
            UPDRAFT_SKIP("set UPDRAFT_TEST_PG_URL to run against PostgreSQL");
        }

        db::PostgresDriver::install();

        std::string err;
        const auto database = db::Database::open(url, &err);

        REQUIRE_MESSAGE(database, err.c_str());

        for (const char* t :
             { "auth_settings", "auth_accounts", "auth_sessions", "auth_recovery_codes", "auth_devices" })
        {
            database->execute(std::string("DROP TABLE IF EXISTS ") + t);
        }

        adminRulesOn(*database);
#endif
    }
};

UPDRAFT_CASE(TstAccounts, totpMatchesRfc6238)
UPDRAFT_CASE(TstAccounts, totpTakesNeighbouringStepsOnceOnly)
UPDRAFT_CASE(TstAccounts, encodersAreStrict)
UPDRAFT_CASE(TstAccounts, secretsSealAndHash)
UPDRAFT_CASE(TstAccounts, namesAndPasswords)
UPDRAFT_CASE(TstAccounts, limitsRefillAndStayBounded)
UPDRAFT_CASE(TstAccounts, guessingIsSlowAndTheOwnerStillGetsIn)
UPDRAFT_CASE(TstAccounts, theQueueTurnsAwayWhatItCannotHold)
UPDRAFT_CASE(TstAccounts, theQueueKeepsPlacesForPeopleItKnows)
UPDRAFT_CASE(TstAccounts, originsAreOnePerServer)
UPDRAFT_CASE(TstAccounts, peersAreReadFromTheSocketAddress)
UPDRAFT_CASE(TstAccounts, theTableNamesEachEndpointOnce)
UPDRAFT_CASE(TstAccounts, everyAnswerHasItsWorth)
UPDRAFT_CASE(TstAccounts, changesNeverLeaveTheServerWithoutAnAdmin)
UPDRAFT_CASE(TstAccounts, theSameOnPostgres)
