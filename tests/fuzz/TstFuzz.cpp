// Deterministic mutation fuzzing of every parser that consumes untrusted bytes: signed documents (manifest, policy),
// the agent config, UDS source, the .upkg archive reader/extractor, the SFX trailer, the setup command line and the
// servers' HTTP request parser.
// Fixed seeds keep failures reproducible; the properties are "never crash, never hang, never escape the sandbox,
// and any change to a signed document invalidates its signature".
#include "../accounts/ApprovalKey.h"
#include "../accounts/FakeProvider.h"
#include "FuzzSupport.h"
#include "support/Dir.h"
#include "support/ElapsedTimer.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Random.h"
#include "support/SignedWith.h"
#include "support/TcpSocket.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "support/TlsSocket.h"
#include "support/Wait.h"
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/IdToken.h"
#include "updraft/accounts/KeySet.h"
#include "updraft/accounts/OidcDiscovery.h"
#include "updraft/accounts/SsoConfig.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/BootFiles.h"
#include "updraft/agent/DiskCollector.h"
#include "updraft/agent/DiskImage.h"
#include "updraft/agent/FetchQueue.h"
#include "updraft/agent/FusionHost.h"
#include "updraft/agent/LinuxAccounts.h"
#include "updraft/agent/OsUpdates.h"
#include "updraft/agent/OwnedVm.h"
#include "updraft/agent/PostureFact.h"
#include "updraft/agent/PostureParser.h"
#include "updraft/agent/ProxmoxHost.h"
#include "updraft/agent/QemuHost.h"
#include "updraft/agent/VirtualBoxHost.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Redirect.h"
#include "updraft/base/Secret.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/fleet/AlertSettings.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/AuditPage.h"
#include "updraft/fleet/AuditQuery.h"
#include "updraft/fleet/BootPlaceholders.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/DayRule.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet/PackageVersion.h"
#include "updraft/fleet/ProfilesFile.h"
#include "updraft/fleet/RuleEngine.h"
#include "updraft/fleet/RuleException.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleParser.h"
#include "updraft/fleet/TaskBook.h"
#include "updraft/fleet/Verdict.h"
#include "updraft/fleet/VmsFile.h"
#include "updraft/fleet/WakePlan.h"
#include "updraft/github/Release.h"
#include "updraft/httpserver/ByteRange.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/RequestParser.h"
#include "updraft/ipc/LineSplitter.h"
#include "updraft/ipc/Protocol.h"
#include "updraft/ipc/Reply.h"
#include "updraft/ipc/Request.h"
#include "updraft/model/AdminTerm.h"
#include "updraft/model/FleetAdvice.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/model/HelpState.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/PackagePolicy.h"
#include "updraft/model/Policy.h"
#include "updraft/model/StepBack.h"
#include "updraft/osv/VulnRule.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/package/Sfx.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarWriter.h"
#include "updraft/package/ZstdCompressor.h"
#include "updraft/rollout/Judge.h"
#include "updraft/rollout/PlanCodec.h"
#include "updraft/rollout/Verdict.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/tls_openssl/OpenSsl.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/Target.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

using namespace updraft;
using updraft::test::readAll;
using updraft::test::writeFile;

class TstFuzz
{
public:
    // Any change to a signed ID token, and any other key set, must be refused; nothing may crash.
    void idTokensAreRefusedOnceChanged()
    {
        ::updraft::test::Random rng(2101);
        for (const auto kind : { test::ApprovalKey::Kind::Rsa, test::ApprovalKey::Kind::Ec })
        {
            const test::ApprovalKey key(kind, "k1");
            base::Json list = base::Json::Array{};
            list.push(key.jwk());
            std::string why;
            const auto set = accounts::KeySet::parse(base::Json().set("keys", list).dump(), &why);
            REQUIRE(set);
            const auto claims = *base::Json::parse(
                R"({"iss":"https://idp.example","aud":"updraft","sub":"s","nonce":"n","iat":1000,"exp":2000,"groups":["it"]})");
            const std::string token =
                test::FakeProvider::token(claims, key, base::Json().set("alg", key.algorithm()).set("kid", "k1"));

            const accounts::IdToken::Expect expect
            {
                "https://idp.example",
                "updraft",
                "n",
                1500
            };

            REQUIRE(accounts::IdToken::verify(token, *set, expect).claims);

            for (int i = 0; i < kTextIters; ++i)
            {
                const std::string bent = mutate(rng, token);
                const auto r = accounts::IdToken::verify(bent, *set, expect);
                REQUIRE((bent == token || !r.claims));
                REQUIRE((r.claims || !r.why.empty()));
            }

            // valid signatures over claims that are not what they should be
            for (int i = 0; i < kBinaryIters; ++i)
            {
                const std::string body = mutate(rng, claims.dump());
                const std::string head =
                    base::Base64Url::encode(base::Json().set("alg", key.algorithm()).set("kid", "k1").dump()) + "." +
                    base::Base64Url::encode(body);
                const auto r =
                    accounts::IdToken::verify(head + "." + base::Base64Url::encode(key.sign(head)), *set, expect);

                if (!r.claims)
                {
                    continue;
                }

                UPDRAFT_COMPARE((*r.claims)["iss"].asString(), std::string("https://idp.example"));
                REQUIRE(!(*r.claims)["sub"].asString().empty());
            }
        }
    }

    void keySetsAndDiscoveryParseOrRefuse()
    {
        ::updraft::test::Random rng(2102);
        const test::ApprovalKey rsa(test::ApprovalKey::Kind::Rsa, "r");
        const test::ApprovalKey ec(test::ApprovalKey::Kind::Ec, "e");
        base::Json list = base::Json::Array{};
        list.push(rsa.jwk()).push(ec.jwk());
        const std::string keys = base::Json().set("keys", list).dump();
        const std::string discovery =
            R"({"issuer":"https://idp.example","authorization_endpoint":"https://idp.example/a","token_endpoint":"https://idp.example/t","jwks_uri":"https://idp.example/k",
            "end_session_endpoint":"https://idp.example/o","response_types_supported":["code"],"code_challenge_methods_supported":["S256"],"scopes_supported":["openid","offline_access"]})";
        std::string why;
        REQUIRE(accounts::OidcDiscovery::parse(discovery, "https://idp.example", false, &why));

        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto s = accounts::KeySet::parse(mutate(rng, keys), &why))
            {
                REQUIRE((s->size() >= 1 && s->size() <= 2));
            }

            const auto d = accounts::OidcDiscovery::parse(mutate(rng, discovery), "https://idp.example", false, &why);

            if (!d)
            {
                continue;
            }

            for (const std::string& u : { d->authorize, d->token, d->keys })
            {
                UPDRAFT_COMPARE(base::Url::parse(u)->scheme(), std::string("https")); // "Https" is the same
            }

            REQUIRE((d->endSession.empty() || base::Url::parse(d->endSession)->scheme() == "https"));
        }
    }

    void ssoSettingsAndSecretTextParseOrRefuse()
    {
        ::updraft::test::Random rng(2103);
        const std::string settings =
            R"({"name":"X","public_url":"https://fleet.example","issuer":"https://idp.example","client_id":"u","client_secret":"made-up","group_roles":{"it":"admin"},"email_domains":["example.com"],
            "default_role":"viewer","redirect_ports":[8765],"scopes":["openid"],"session_minutes":15,"second_factor_values":["mfa"]})";
        const std::string code = "abcd-efgh-ijkl-mnop";
        const std::string key = base::Secret::deriveKey("k", "p");
        const std::string sealed = base::Secret::seal("refresh", key, "c");
        for (int i = 0; i < kTextIters; ++i)
        {
            accounts::SsoConfig c;
            std::string why;
            const auto j = base::Json::parse(mutate(rng, settings));
            if (j && accounts::SsoConfig::parse(*j, &c, &why))
            {
                REQUIRE((base::Url::parse(c.issuer)->scheme() == "https" && !c.allowLoopbackHttp &&
                         c.defaultRole != accounts::Role::Admin));
                c.decide(*j);
            }

            const std::string plain = accounts::AccountAdmin::plainRecoveryCode(mutate(rng, code));
            REQUIRE((plain.empty() || plain.size() == 16));
            const std::string bent = mutate(rng, sealed);
            REQUIRE((bent == sealed || !base::Secret::open(bent, key, "c")));

            const std::string text = mutate(rng, base::Base64Url::encode(sealed));
            if (const auto raw = base::Base64Url::decode(text, 4096))
            {
                UPDRAFT_COMPARE(base::Base64Url::encode(*raw), text); // one spelling per value
            }
        }
    }

    // Garbage and mutated TLS records never reach the handler as a request, and the server goes on serving.
    void tlsServerRefusesGarbage()
    {
        ::updraft::test::TempDir dir;
        http::HttpServer::Options o;
        o.tlsCert = dir.filePath("c.pem");
        o.tlsKey = dir.filePath("k.pem");
        std::string err;
        REQUIRE_MESSAGE(tls::OpenSsl::writeSelfSigned(o.tlsCert, o.tlsKey, &err), err.c_str());
        std::atomic<int> asked{ 0 };
        const auto countRequest = [&](const http::ResponderPtr& r, const http::Request&)
        {
            ++asked;
            r->send(200, "ok");
        };

        http::HttpServer server(o, countRequest);
        REQUIRE_MESSAGE(server.start(&err), err.c_str());

        ::updraft::test::Random rng(0x7151);
        // the start of a TLS 1.2 ClientHello record: handshake (0x16), version 3.1, a length, ClientHello (0x01)
        const std::string seed =
            ::updraft::test::TextOps::fromHex("160301004a010000460303") + std::string(32, '\x11') +
            ::updraft::test::TextOps::fromHex("000004c02bc02f0100001900000014000f000000000a000400020017");
        std::deque<::updraft::test::TcpSocket> open;
        for (int i = 0; i < 400; ++i)
        {
            const std::string m = mutate(rng, i % 8 == 0 ? std::string("GET / HTTP/1.1\r\nHost: h\r\n\r\n") : seed);
            auto& s = open.emplace_back();
            s.connectToHost(std::string("127.0.0.1"), server.port());
            REQUIRE(s.waitForConnected(5000));
            s.write(m.substr(0, m.size() / 2));
            s.write(m.substr(m.size() / 2));

            if (open.size() > 16)
            {
                open.pop_front();
            }
        }

        UPDRAFT_COMPARE(asked.load(), 0);
        ::updraft::test::TlsSocket good;
        good.setPeerVerifyMode(::updraft::test::TlsSocket::VerifyNone);
        good.connectToHostEncrypted(std::string("127.0.0.1"), server.port());
        ::updraft::test::ElapsedTimer t;
        t.start();

        while (!good.isEncrypted() && t.elapsed() < 5000)
        {
            ::updraft::test::Wait::pump(std::chrono::milliseconds(10));
        }

        REQUIRE(good.isEncrypted());
        good.write("GET / HTTP/1.1\r\nHost: h\r\n\r\n");
        const auto done = [&]
        {
            return asked.load() == 1;
        };

        REQUIRE(::updraft::test::Wait::until(done));
    }

    // A request is complete only with its whole declared body; bytes after it never change it; nothing else crashes.
    void httpRequestParserRefusesOrParsesWhole()
    {
        using P = http::RequestParser;
        ::updraft::test::Random rng(0x477D);
        const std::string seed = "POST /v1/report?product=a%20b HTTP/1.1\r\nHost: x\r\nAuthorization: Bearer t\r\n"
                                 "Content-Length: 11\r\n\r\n{\"ok\":true}";
        http::Request r;
        UPDRAFT_COMPARE(P::parse(seed, 1024, &r), P::State::Complete);
        int complete = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string m = mutate(rng, seed);
            http::Request a;
            http::Request b;

            if (P::parse(m, 1024, &a) != P::State::Complete)
            {
                continue;
            }

            ++complete;
            UPDRAFT_COMPARE(a.body.size(), std::size_t(std::stoull(
                                               a.header("content-length").empty() ? "0" : a.header("content-length"))));
            REQUIRE(a.header("transfer-encoding").empty());
            UPDRAFT_COMPARE(P::parse(m + "trailing bytes", 1024, &b), P::State::Complete);
            UPDRAFT_COMPARE(b.body, a.body);
            UPDRAFT_COMPARE(b.path, a.path);
        }

        REQUIRE(complete > 0);
    }

    // A mutated Location either is refused or names a canonical http(s) URL: parsing it again gives the same text.
    void redirectTargetsAreCanonicalOrRefused()
    {
        ::updraft::test::Random rng(0x2ED1);
        const std::string seed = "../assets/a%20b.zip?sig=1&x=y#frag";
        int allowed = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string m = mutate(rng, seed);
            const auto d = base::Redirect::check("https://api.example/o", "https://api.example/repos/o/r/x", m);

            if (!d.allowed)
            {
                REQUIRE(!d.reason.empty());
                continue;
            }

            ++allowed;
            const auto again = base::Url::parse(d.target);
            REQUIRE_MESSAGE(again, d.target.c_str());
            UPDRAFT_COMPARE(again->toString(), d.target);
            UPDRAFT_COMPARE(again->scheme(), std::string("https")); // never downgraded
        }

        REQUIRE(allowed > 0);
    }

    // Mutated IPC lines: a request either parses whole (string method, object params) or is refused, and what the
    // server writes back always reads as one line the client can take apart.
    void ipcLinesParseOrRefuse()
    {
        ::updraft::test::Random rng(0x1C0);
        const std::string seed = R"({"id":7,"method":"install","params":{"product":"acme","version":"1.0.0"}})";
        int parsed = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string m = mutate(rng, seed);
            const auto req = ipc::Protocol::parseRequest(m);
            ipc::Protocol::parseIncoming(m);

            if (!req)
            {
                continue;
            }

            ++parsed;
            REQUIRE(req->params.isObject());
            const std::string back = ipc::Protocol::response(req->id, ipc::Reply::ok(req->params));
            UPDRAFT_COMPARE(std::ranges::count(back, '\n'), 1);
            std::vector<std::string> lines;
            ipc::LineSplitter split;
            REQUIRE(split.feed(back, &lines));
            UPDRAFT_COMPARE(lines.size(), std::size_t(1));
        }

        REQUIRE(parsed > 0);
    }

    // The /proc readers behind the load facts: whatever the text, a reading is either refused or consistent (never more
    // used than there is).
    void loadFigureParsersRefuseOrStayConsistent()
    {
        ::updraft::test::Random rng(0x10AD);
        const std::string stat =
            "cpu  4705 150 1120 16250 520 30 45 0 0 0\ncpu0 1175 37 280 4062 130 7 11 0 0 0\nintr 123456 1 2 3\n";
        const std::string meminfo =
            "MemTotal:       16384000 kB\nMemFree:         1024000 kB\nMemAvailable:    8192000 kB\nBuffers:          102400 kB\n";
        REQUIRE(base::SystemStats::parseProcStat(stat).valid);
        REQUIRE(base::SystemStats::parseMeminfo(meminfo).valid());
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto t = base::SystemStats::parseProcStat(mutate(rng, stat));

            if (t.valid)
            {
                REQUIRE(t.busy <= t.total);
                REQUIRE(t.total > 0);
            }
            else
            {
                ++refused;
            }

            const auto m = base::SystemStats::parseMeminfo(mutate(rng, meminfo));
            if (m.valid())
            {
                REQUIRE(m.usedBytes <= m.totalBytes);
                REQUIRE(m.totalBytes > 0);
            }
            else
            {
                ++refused;
            }

            const double pct = base::SystemStats::cpuPercent(base::SystemStats::parseProcStat(mutate(rng, stat)), t);
            REQUIRE((pct == -1 || (pct >= 0 && pct <= 100)));
        }

        REQUIRE(refused > 0);
    }

    // A damaged report of disks is refused whole, or what was read is a report again; what damaged tools say never
    // makes one that is refused.
    void disksAreReadWholeOrNotAtAll()
    {
        const std::string seed =
            R"({"volumes":[{"name":"system","shown":"/","total_gb":100,"used_gb":40.5},{"name":"home","shown":"/home","total_gb":10,"used_gb":1}],"disks":[{"name":"sda","size_gb":931,"health":"unknown","reason":"no-tool","model":"One"}]})";
        const std::string mounts =
            "22 1 254:1 / / rw shared:1 - ext4 /dev/vda1 rw\n25 22 8:17 / /srv/big\\040data rw - xfs /dev/sdb1 rw\n";
        const std::string smart =
            R"({"smart_status":{"passed":true},"smartctl":{"messages":[{"string":"Permission denied"}]}})";
        const std::string plist =
            "<plist version=\"1.0\"><dict><key>MediaName</key><string>A</string><key>SMARTStatus</key><string>Verified</string><key>TotalSize</key><integer>99</integer></dict></plist>";
        ::updraft::test::Random rng(0xd15c);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, seed));
            const auto r = j ? DiskReport::read(*j) : std::nullopt;
            refused += !r;

            if (r)
            {
                REQUIRE(DiskReport::read(r->toJson()));
            }

            DiskReport made;

            for (const auto& m : agent::DiskCollector::localMounts(mutate(rng, mounts)))
            {
                made.add(m.at, m.at == "/", 10, 5);
            }

            made.disks =
            {
                agent::DiskCollector::macDisk("disk0", mutate(rng, plist)),
                {
                    "sda",
                    mutate(rng, "Model"),
                    10,
                    DiskReport::Health::Unknown,
                    {}
                }
            };

            agent::DiskCollector::smart(int(rng.bounded(256u)), mutate(rng, smart), &made.disks[1]);
            const auto sent = base::Json::parse(made.toJson().dump());
            REQUIRE_MESSAGE((sent && DiskReport::read(*sent)), made.toJson().dump().c_str());
        }

        REQUIRE(refused > 0);
    }

    // The same for accounts: a damaged report, damaged system files, and a damaged command that must never name
    // something else than an account.
    void accountsAreReadWholeOrNotAtAll()
    {
        const std::string seed =
            R"({"accounts":[{"name":"root","enabled":"no","admin":"yes","fixed":"system"},{"name":"anna","enabled":"yes","admin":"unknown","last":"2026-12-01T10:00:00Z"}],"more":true,"reason":"failed"})";
        const std::string sudoers =
            "Defaults env_reset\nroot ALL=(ALL:ALL) ALL\n%sudo ALL=(ALL:ALL) \\\n ALL\nanna ALL=(ALL) NOPASSWD: /usr/bin/apt, !/bin/sh # x\n#includedir /etc/sudoers.d\n";

        const std::string files[] =
        {
            "root:x:0:0:root:/root:/bin/bash\nanna:x:1000:1000:Anna,,,:/home/anna:/bin/bash\n",
            "sudo:x:27:anna\nanna:x:1000:\n", "root:*:19000:0:99999:7:::\nanna:!$y$x:19000:0:99999:7::20000:\n"
        };

        const char* names[] = { "/etc/passwd", "/etc/group", "/etc/shadow" };
        test::TempDir root;
        std::filesystem::create_directories(root.path() + "/etc");
        fleet::Command c;
        c.account = "alex";
        c.id = "c9";
        c.serial = 5;
        c.action = fleet::CommandAction::LocalAccount;
        c.allMachines = true;
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);
        c.localAccount = { fleet::AccountChange::Op::Admin, "anna", 90 };
        const std::string encoded = fleet::CommandCodec::encode(c);
        REQUIRE(fleet::CommandCodec::decode(encoded));
        const std::string term =
            R"([{"id":"0011223344556677","account":"anna","since":"2026-12-25T10:00:00Z","until":"2026-12-25T11:00:00Z","minutes":60,"how":"command","by":"Alex","state":"ended","ended":"2026-12-25T11:00:00Z","end":"time","added":["bob"]}])";
        const std::string asked =
            R"({"id":"0011223344556677","at":"2026-12-25T09:00:00Z","subject":"rights","note":"A driver","problems":[],"rights":{"account":"anna","minutes":60}})";
        REQUIRE((AdminTerm::readAll(*base::Json::parse(term)) && HelpRequest::read(*base::Json::parse(asked))));
        ::updraft::test::Random rng(0xACC);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, seed));
            const auto r = j ? AccountReport::read(*j) : std::nullopt;
            refused += !r;

            if (r)
            {
                REQUIRE(AccountReport::read(r->toJson()));
            }

            (void)agent::SudoRules::parse(mutate(rng, sudoers)).user("anna");
            const auto d = fleet::CommandCodec::decode(mutate(rng, encoded));

            if (d && d->action == fleet::CommandAction::LocalAccount)
            {
                REQUIRE(AccountReport::validName(d->localAccount.name));
                REQUIRE(d->localAccount.minutes.has_value() ==
                        (d->localAccount.op == fleet::AccountChange::Op::Admin)); // never "for good" by leaving it out
            }

            const auto t = base::Json::parse(mutate(rng, term));

            if (const auto all = t ? AdminTerm::readAll(*t) : std::nullopt)
            {
                for (const AdminTerm& one : *all)
                {
                    REQUIRE(AdminTerm::read(one.toJson()) == one);
                }
            }

            const auto h = base::Json::parse(mutate(rng, asked));

            if (const auto r2 = h ? HelpRequest::read(*h) : std::nullopt)
            {
                REQUIRE((r2->problem().empty() && HelpRequest::read(r2->toJson()) == r2));
            }

            if (i % 20)
            {
                continue; // these are written to the disk
            }

#ifndef _WIN32 // and never read there: a home that fits no Windows name is no path at all
            for (int f = 0; f < 3; ++f)
            {
                REQUIRE(writeFile(root.path() + names[f], mutate(rng, files[f])));
            }

            const AccountReport made = agent::LinuxAccounts(root.path(), {}, 1).read();
            const auto sent = base::Json::parse(made.toJson().dump());
            REQUIRE_MESSAGE((sent && AccountReport::read(*sent)), made.toJson().dump().c_str());
#endif
        }

        REQUIRE(refused > 0);
    }

    // Alert settings are read whole or refused with a reason, and what was read is read the same again. Every field can
    // be judged.
    void alertSettingsAreReadWholeOrRefused()
    {
        using fleet::AlertSettings;
        const std::string seed =
            R"({"contact":{"on":true,"minutes":30,"tag":"server"},"rules":[{"rule":"disk","minutes":15}],"quiet":{"on":true,"from":"22:00","to":"07:00"},)"
            R"("mail":{"on":true,"server":"smtp.example.com","port":587,"security":"starttls","user":"ann","password":"x","from":"u@example.com","to":["a@example.com"]},)"
            R"("webhook":{"on":true,"url":"https://hook.example.com/x","secret":"0123456789abcdef"}})";
        ::updraft::test::Random rng(77);
        int refused = 0;
        int taken = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, seed));
            std::string why;
            const auto s = j ? AlertSettings::read(*j, &why) : std::nullopt;

            if (j && !s)
            {
                REQUIRE(!why.empty());
            }

            ++(s ? taken : refused);

            if (!s)
            {
                continue;
            }

            REQUIRE(AlertSettings::read(s->toJson(true), &why) == s);
            (void)s->problem();
            (void)s->quietAt(int(rng.bounded(1440u)));

            if (!s->mail.on || !s->problem().empty())
            {
                continue;
            }

            for (const std::string& a : s->mail.to)
            {
                REQUIRE(a.find_first_of("\r\n<> ") == std::string::npos);
            }
        }

        REQUIRE((refused > 0 && taken > 0));
    }

    // Damaged tool output is unknown with a reason, or one of the fact's own answers; never a crash, never anything
    // else.
    void postureParsersAnswerOrSayUnknown()
    {
        using P = agent::PostureParser;
        using Read = std::function<agent::PostureFact(const std::string&)>;

        const std::vector<std::pair<std::string, Read>> parsers =
        {
            {
                "FileVault is On.\nEncryption in progress: Percent completed = 41.2\n",
                &P::fileVault
            },
            {
                "Firewall is enabled. (State = 1)\n",
                &P::macFirewall
            },
            {
                "System Integrity Protection status: enabled.\n",
                &P::sip
            },
            {
                "assessments enabled\ndeveloper id enabled\n",
                &P::gatekeeper
            },
            {
                std::string("\x06\0\0\0\x01", 5),
                &P::secureBootVariable
            },
            {
                "table inet f {\n\tset s {\n\t\telements = { 1, 2 }\n\t}\n\tchain input {\n\t\ttype filter hook input priority 0; policy accept;\n\t\ttcp dport { 22 } accept\n\t\tcounter packets 1 bytes 2 drop\n\t}\n}\n",
                &P::nftRuleset
            },
            {
                "1 upgraded, 1 newly installed, 0 to remove and 0 not upgraded.\nInst a [1] (2 x)\nInst b (1 x)\n",
                &P::aptSimulation
            },
            {
                "Reboot is required to fully utilize these updates.\n",
                [](const std::string& t)
                {
                    return P::needsRestarting(1, t);
                }
            },
            {
                "Last metadata expiration check: now.\nkernel.x86_64 6.1 updates\nObsoleting Packages\nx.y 1 z\n",
                [](const std::string& t)
                {
                    return P::dnfCheckUpdate(100, t);
                }
            },
        };

        ::updraft::test::Random rng(0x9057);

        for (const auto& [seed, read] : parsers)
        {
            REQUIRE(read(seed).known());
            int unknown = 0;

            for (int i = 0; i < kTextIters; ++i)
            {
                const agent::PostureFact f = read(mutate(rng, seed));
                unknown += !f.known();

                if (!f.known())
                {
                    REQUIRE(!f.reason.empty());
                    continue;
                }

                const std::string v = f.value.asString();
                REQUIRE((f.value.isNumber() ? f.value.asNumber() >= 0
                                            : v == "on" || v == "off" || v == "yes" || v == "no"));
            }

            REQUIRE(unknown > 0);
        }

        const std::string mounts = "29 1 253:0 / / rw,relatime shared:1 - ext4 /dev/mapper/root rw\n";
        const std::string stat = "cpu 1 2 3\nbtime 1700000000\n";
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto m = P::rootMount(mutate(rng, mounts)))
            {
                REQUIRE((!m->device.empty() && !m->type.empty() && !m->source.empty()));
            }

            if (const auto b = P::bootSeconds(mutate(rng, stat)))
            {
                REQUIRE(*b > 0);
            }

            P::ufwEnabled(mutate(rng, "ENABLED=yes\nLOGLEVEL=low\n"));
        }
    }

    void fleetCommandsAndRulesParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xF1EE7);
        const auto somebody = ::updraft::test::Operator::everything();
        fleet::Command c;
        c.account = somebody.id();
        c.id = "c1";
        c.serial = 3;
        c.action = fleet::CommandAction::Install;
        c.product = "acme";
        c.version = "1.2.3";
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);
        c.allMachines = true;
        const std::string envelope = ::updraft::test::Operators::sign(c, somebody);
        const Trust trust = ::updraft::test::Operators::trust({ &somebody });

        const fleet::CommandContext ctx
        {
            "abcdef0123456789",
            {},
            base::Time::now(),
            {},
            {}
        };

        const auto verify = [&](const std::string& env)
        {
            return fleet::CommandVerifier::verify(std::string_view(env), trust, ctx);
        };

        const std::string encoded = std::string(fleet::CommandCodec::encode(c));
        REQUIRE(verify(envelope).command); // the seed is valid
        const std::string rule =
            R"({"id":"r","title":"t","fact":"agent.version","op":"version_ge","value":"1.0.0","host_group":"lab","fix":{"interpreter":"sh","script":"echo hi"}})";
        const std::string packagesRule =
            R"({"id":"r","title":"t","fact":"agent.version","op":"version_ge","value":"1.0.0","fix":{"packages":{"op":"install","packages":[{"name":"htop","version":"1-2"}]}}})";
        const std::string softwareupdate =
            "Finding available software\n* Label: Safari-27\n\tTitle: Safari, Version: 27, Size: 1KiB, Recommended: YES, Action: restart, \n";
        const std::string windows = "installed: KB1\r\nupdraft-updates installed=1 failed=0 left=2 restart=1\r\n";
        int accepted = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            // A mutated envelope may still verify (JSON whitespace, a non-canonical base64 tail), but only when the
            // signed bytes are unchanged, so what comes out is always exactly the command that was signed.
            const auto v = verify(mutate(rng, envelope));
            if (v.command)
            {
                UPDRAFT_COMPARE(std::string(fleet::CommandCodec::encode(*v.command)), encoded);
            }

            fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (const auto j = base::Json::parse(std::string_view(mutate(rng, rule)));
                j && fleet::RuleParser::fromJson(*j))
            {
                ++accepted;
            }

            const auto j = base::Json::parse(std::string_view(mutate(rng, packagesRule)));
            const auto r = j ? fleet::RuleParser::fromJson(*j) : std::nullopt;
            if (r && r->fix && r->fix->packages)
            {
                for (const auto& p : r->fix->packages->packages)
                {
                    REQUIRE(fleet::Packages::validName(p.name));
                }
            }

            // what a tool printed: read whole or not at all, and a label never reads as an option
            if (const auto items = agent::OsUpdates::macList(mutate(rng, softwareupdate)))
            {
                for (const auto& it : *items)
                {
                    REQUIRE((!it.label.empty() && it.label[0] != '-'));
                }
            }

            if (const auto w = agent::OsUpdates::windowsResult(mutate(rng, windows)))
            {
                REQUIRE((w->installed >= 0 && w->failed >= 0 && w->left >= 0));
            }
        }

        REQUIRE(accepted < kTextIters);
    }

    // A saved rollout plan, mutated: read whole or refused with a reason, and what is read keeps the plan's own rules.
    void rolloutPlansParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x5749E);
        const std::string version =
            R"({"format":1,"id":"rollout-0123456789abcdef","name":"acme","server":"https://fleet.example.com","revision":3,"created":"2026-12-20T10:00:00Z",
 "change":{"type":"version","product":"acme","version":"2.1.0","channel":"stable","policy_file":"/srv/channels.json"},
 "rings":[{"host_groups":["lab"],"soak_minutes":60,"max_failure_percent":0,"min_results":1},{"percent":25,"soak_minutes":240,"max_failure_percent":10,"min_results":3},
          {"percent":100,"soak_minutes":0,"max_failure_percent":10,"min_results":3}],
 "signed":[{"at":"2026-12-20T10:00:00Z","mark":4,"policy_serial":8},
           {"at":"2026-12-20T12:00:00Z","mark":9,"policy_serial":9,"override":{"reason":"looked at it","phase":"halted","accepted_failures":[1]}}],
 "halt":{"at":"2026-12-20T13:00:00Z","ring":2,"reason":"too many"},"events":[{"at":"2026-12-20T10:00:00Z","text":"Signed ring 1"}]})";
        const std::string command =
            R"({"format":1,"id":"rollout-0123456789abcdef","name":"script","server":"https://fleet.example.com","revision":1,"created":"2026-12-20T10:00:00Z",
 "change":{"type":"command","action":"run-script","script":{"interpreter":"sh","body":"echo hi\n","timeout_sec":60},"valid_for_minutes":60},
 "rings":[{"percent":5,"soak_minutes":1,"max_failure_percent":10,"min_results":3},{"percent":100,"soak_minutes":1,"max_failure_percent":10,"min_results":3}],
 "signed":[{"at":"2026-12-20T10:00:00Z","sends":[{"command":"cmd-1","machines":["00112233aabbccdd","ff112233aabbccdd"],"confirmed":true}]}],"events":[]})";
        int refused = 0;

        for (const std::string& seed : { version, command })
        {
            std::string why;
            REQUIRE_MESSAGE(rollout::PlanCodec::decode(seed, &why), why.c_str());

            for (int i = 0; i < kTextIters; ++i)
            {
                why.clear();
                const auto p = rollout::PlanCodec::decode(mutate(rng, seed), &why);

                if (!p)
                {
                    ++refused;
                    REQUIRE(!why.empty());
                    continue;
                }

                REQUIRE(p->problem().empty());
                REQUIRE(p->approvedRings.size() <= p->rings.size());
                const std::string again = rollout::PlanCodec::encode(*p);
                const auto back = rollout::PlanCodec::decode(again, &why);
                REQUIRE_MESSAGE(back, why.c_str());
                UPDRAFT_COMPARE(rollout::PlanCodec::encode(*back), again);
                rollout::Judge::evaluate(*p, {}); // nothing it reads can lead the state machine astray
            }

            for (int i = 0; i < kTextIters; ++i)
            {
                rollout::PlanCodec::ringFromText(mutate(rng, "group:lab+qa,soak=4h,max-failures=10%,min-results=3"));
            }
        }

        REQUIRE(refused > kTextIters);
    }

    // The server's record as a client reads it, and the query a server reads: taken whole or refused; what is taken is
    // plain text in order, and reads back the same.
    void auditPagesAndQueriesParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xA0D17);
        const std::string seed =
            R"({"entries":[{"id":7,"ts":"2026-12-21T12:00:00Z","event":"command-pushed","outcome":"ok","subject":"cmd-1","detail":{"action":"install",
 "product":"acme","version":"1.2.3","serial":9,"key":"","targets":{"all":false,"host_groups":["lab"],"machines":[],"machine_count":0}}},
 {"id":8,"ts":"2026-12-21T12:00:01Z","event":"sweep","outcome":"ok","subject":"","detail":{"outputs":2,"output_bytes":10}},
 {"id":9,"ts":"2026-12-21T12:00:02Z","event":"rules-changed","outcome":"ok","subject":"","detail":{"rules":1,"added":{"count":1,"ids":["r"]}}}],"next":9,"first":3,"more":true,"kept_days":30})";
        REQUIRE(fleet::AuditPage::fromJson(*base::Json::parse(seed)));
        int accepted = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(std::string_view(mutate(rng, seed)));
            const auto page = j ? fleet::AuditPage::fromJson(*j) : std::nullopt;
            if (page)
            {
                ++accepted;
                std::int64_t last = 0;

                for (const fleet::AuditEntry& e : page->entries)
                {
                    REQUIRE(e.id > last);
                    last = e.id;
                    REQUIRE((fleet::AuditEntry::isPlain(e.title()) && fleet::AuditEntry::isPlain(e.details()) &&
                             fleet::AuditEntry::isPlain(e.subject)));
                }

                REQUIRE(page->next >= last);
                REQUIRE(fleet::AuditPage::fromJson(page->toJson())->toJson() == page->toJson());
            }

            const auto q = fleet::AuditQuery::parse(mutate(rng, "123456"), mutate(rng, "200"), nullptr);
            if (q)
            {
                REQUIRE((q->after.value_or(0) >= 0 && q->limit >= 1 && q->limit <= fleet::AuditQuery::kMaxLimit));
            }

            REQUIRE(
                fleet::AuditEntry::isPlain(fleet::AuditEntry::clean(mutate(rng, "a\tb\x1b[31m \xc2\x9b text"), 40)));
        }

        REQUIRE((accepted > 0 && accepted < kTextIters));
    }

    // A run-script payload, mutated: the codec takes it whole or refuses it, and what it takes encodes back to itself.
    void runScriptCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x5C21);
        fleet::Command c;
        c.account = "alex";
        c.id = "c2";
        c.serial = 4;
        c.action = fleet::CommandAction::RunScript;
        c.allMachines = true;
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);
        c.script.interpreter = "bash";
        c.script.body = "#!/bin/bash\nset -e\necho \"€ $1\"\n";
        c.script.args = { "one", "two words" };

        c.script.checks =
        {
            {
                "ok",
                fleet::ScriptCheck::Kind::ExitCode,
                "0",
                {}
            },
            {
                "f",
                fleet::ScriptCheck::Kind::FileExists,
                "/etc/hosts",
                {}
            },
            {
                "p",
                fleet::ScriptCheck::Kind::Program,
                "/bin/test",
                { "-d", "/" }
            }
        };

        const std::string encoded = std::string(fleet::CommandCodec::encode(c));
        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));
            if (d)
            {
                REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*d))));
            }
        }
    }

    void fetchCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xF37C);
        fleet::Command c;
        c.account = "alex";
        c.id = "c3";
        c.serial = 5;
        c.action = fleet::CommandAction::Fetch;
        c.hostGroups = { "lab" };
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);

        c.fetch =
        {
            "debian-12.7.0-amd64-netinst.iso",
            "https://cdimage.example.org/debian-cd/12.7.0/amd64/iso-cd/debian-12.7.0-amd64-netinst.iso",
            std::string(64, '0'), 661'651'456
        };

        const std::string encoded = std::string(fleet::CommandCodec::encode(c));
        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!d || d->action != fleet::CommandAction::Fetch)
            {
                continue;
            }

            REQUIRE(
                fleet::Fetch::validName(d->fetch.name)); // whatever survives is still a bare name on an allowed address
            REQUIRE(fleet::Fetch::validUrl(d->fetch.url));
            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*d))));
        }
    }

    // A rule made from any record parses, and never has a line of the record's own.
    void vulnerabilityRecordsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x05F);
        const std::string seed =
            R"({"id":"DSA-1","modified":"2026-12-01T00:00:00Z","affected":[{"package":{"ecosystem":"Debian:13","name":"openssl"},"ranges":[{"type":"ECOSYSTEM","events":[{"introduced":"0"},{"fixed":"3.5.1-1"},{"introduced":"3.6~rc1-1"},{"last_affected":"1:3.6-2"}]}],"versions":["3.5.0-1","4-1"]}]})";

        const osv::VulnRule::Subject s
        {
            "Debian:13",
            "openssl",
            "libssl3t64"
        };

        REQUIRE(osv::VulnRule::make(s, *osv::Record::parse(seed, nullptr)).ok());

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto r = osv::Record::parse(mutate(rng, seed), nullptr);

            if (!r)
            {
                continue;
            }

            const auto made = osv::VulnRule::make(s, *r);
            if (made.ok() && !made.text.empty())
            {
                UPDRAFT_COMPARE(fleet::RuleLanguage::parse(made.text).rules.size(), std::size_t(1));
            }
        }

        const std::string version = "1:1.0~rc1+git-1ubuntu0.1^2_3";
        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string a = mutate(rng, version);
            const std::string b = mutate(rng, version);
            for (const auto scheme : { fleet::PackageVersion::Scheme::Debian, fleet::PackageVersion::Scheme::Rpm })
            {
                const auto ab = fleet::PackageVersion::compare(scheme, a, b);
                const auto ba = fleet::PackageVersion::compare(scheme, b, a);
                UPDRAFT_COMPARE(ab.has_value(), ba.has_value());

                if (ab)
                {
                    UPDRAFT_COMPARE(*ab, -*ba);
                }
            }
        }
    }

    // A search condition is either refused with a place, or one the engine can judge.
    void searchConditionsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xF1D);
        const std::string seed =
            R"((disk.free < 10 GB or not agent.version >= 1.2.0) and os.reboot_pending == "yes" and package.openssl.state exists)";
        REQUIRE(fleet::RuleLanguage::parseCondition(seed).ok());

        const base::Json facts =
            *base::Json::parse(R"({"disk.free_gb":4.5,"agent.version":"1.1.0","os.reboot_pending":"yes"})");
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto c = fleet::RuleLanguage::parseCondition(mutate(rng, seed));
            UPDRAFT_COMPARE(c.ok(), !c.expr.isNull());
            UPDRAFT_COMPARE(c.ok(), c.problem().empty());

            if (c.ok())
            {
                REQUIRE(fleet::RuleEngine::evaluateExpr(c.expr, facts).verdict != fleet::Verdict::NotApplicable);
            }
        }
    }

    void tagListsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x7A65);
        const std::string seed = R"(["lab","build-mac","floor.2","a_b"])";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, seed));
            std::vector<std::string> tags;

            std::string why;
            if (!j || j->isNull() || !fleet::MachineTags::read(*j, &tags, &why))
            {
                continue;
            }

            for (const std::string& t : tags)
            {
                REQUIRE_MESSAGE(fleet::RuleLanguage::parseCondition(fleet::MachineTags::condition({ t })).ok(),
                                t.c_str());
            }
        }
    }

    void exceptionsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xE8C);
        const auto now = *base::Time::parseIso("2026-12-22T12:00:00Z");
        const std::string seed = R"({"reason":"Waits for a new disk","until":"2027-03-01"})";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, seed));
            fleet::RuleException e;

            std::string why;
            if (!j || !fleet::RuleException::read(*j, now, &e, &why))
            {
                continue;
            }

            REQUIRE((e.inForce(now) && !e.reason.empty() && fleet::RuleException::dayStart(e.until)));
        }
    }

    void wakeCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x3A4E);
        fleet::Command c;
        c.account = "alex";
        c.id = "w9";
        c.serial = 5;
        c.action = fleet::CommandAction::Wake;
        c.machines = { "0123456789abcdef" };
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);
        c.wake.macs = { "a4:83:e7:01:02:03", "00:1b:63:aa:bb:cc" };
        const std::string encoded = fleet::CommandCodec::encode(c);
        REQUIRE(fleet::CommandCodec::decode(encoded));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(mutate(rng, encoded));

            if (!d || d->action != fleet::CommandAction::Wake)
            {
                continue;
            }

            REQUIRE((!d->wake.macs.empty() && d->wake.macs.size() <= fleet::Wake::kMaxAddresses));

            for (const std::string& m : d->wake.macs)
            {
                REQUIRE(fleet::Wake::validMac(m));
            }
        }

        const std::string answer =
            R"({"machines":[{"id":"ab","name":"A","presence":"Offline","network":"n","macs":["a4:83:e7:01:02:03"],"sender":{"id":"cd","name":"B"}}]})";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, answer));
            fleet::WakePlan plan;

            if (!j || !fleet::WakePlan::read(*j, &plan))
            {
                continue;
            }

            for (const auto& s : plan.sends)
            {
                for (const std::string& m : s.wake.macs)
                {
                    REQUIRE(fleet::Wake::validMac(m));
                }
            }
        }
    }

    // Any words in any order: a rule reads or says why not, at once, and its days are in the range asked for.
    void dayRulesReadOrSayWhyNot()
    {
        static const char* const words[] =
        {
            "the", "7th", "31st", "first", "last", "second", "to", "Friday", "mondays", "weekday", "business", "day",
            "days", "every", "other", "3", "366", "0", "99999999999", "week", "weeks", "fortnight", "month", "months",
            "year", "quarterly", "daily", "a", "later", "after", "and", ",", ";", "&", "plus", "but", "not", "except",
            "in", "on", "of", "December", "may", "or", "before", "if", "it", "falls", "weekend", "weekends", "skipping",
            "nearest", "at", "09:00", "9am", "5", "pm", "noon", "midnight", "end", "twenty", "-", ".", "'",
            "\xE2\x80\x99", "\n", "24:00"
        };

        ::updraft::test::Random rng(0xDA15);
        const auto start = std::chrono::sys_days(std::chrono::year(2026) / 12 / 20);
        const auto check = [&](const std::string& text)
        {
            const fleet::DayRule r = fleet::DayRule::parse(text);
            REQUIRE_MESSAGE(r.valid() == r.error().empty(), text);

            for (const auto& p : r.parts())
            {
                REQUIRE(!p.times.empty());

                for (const auto d : r.days(p, start, start, start + std::chrono::days(400)))
                {
                    REQUIRE((d >= start && d <= start + std::chrono::days(400)));
                }
            }
        };

        const auto began = std::chrono::steady_clock::now();

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string text;

            for (int n = 1 + int(rng.bounded(14u)); n > 0; --n)
            {
                text += std::string(words[rng.bounded(std::uint32_t(std::size(words)))]) + " ";
            }

            check(text);
            check("every " + text + "at 09:00");
            check(mutate(
                rng,
                "the 7th and 21st, but the last Friday and a fortnight later in December, or the Friday before if it falls on a weekend, at 09:00 and 5pm"));
        }

        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(60));
    }

    void messagesAndSchedulesParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x7A5C);
        fleet::Command c;
        c.account = "alex";
        c.id = "t9";
        c.serial = 5;
        c.action = fleet::CommandAction::RunScript;
        c.machines = { "0123456789abcdef" };
        c.issued = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        c.expires = c.issued + std::chrono::hours(1);
        c.script.interpreter = "sh";
        c.script.body = "true";
        fleet::TaskSchedule s;
        s.name = "Clean up";
        s.days = { 1, 7 };
        s.until = c.issued + std::chrono::hours(24 * 30);
        c.schedule = s;
        const std::string task = fleet::CommandCodec::encode(c);
        REQUIRE(fleet::CommandCodec::decode(task));
        fleet::ApprovedBy by;
        by.approvers.push_back({ "alex", {}, {} });
        fleet::TaskBook book;
        REQUIRE(book.add(c, by).empty());

        const std::string kept = book.dump();
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto d = fleet::CommandCodec::decode(mutate(rng, task)); d && d->schedule)
            {
                REQUIRE(d->schedule->problem(d->issued).empty());
                const auto next = d->schedule->next(d->issued, d->issued);
                REQUIRE((!next || *next >= d->issued));
            }

            fleet::TaskBook other;
            if (!other.restore(mutate(rng, kept)))
            {
                REQUIRE(other.all().empty());
            }
        }

        c.schedule->kind = fleet::TaskSchedule::Kind::Rule;
        c.schedule->rule = fleet::RuleTimes::make("every other weekday at 09:00 and 5pm",
                                                  fleet::RuleTimes::dayOf(c.issued), c.issued, s.until);
        const std::string inWords = fleet::CommandCodec::encode(c);
        REQUIRE(fleet::CommandCodec::decode(inWords));

        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto d = fleet::CommandCodec::decode(mutate(rng, inWords)); d && d->schedule)
            {
                for (const auto at : d->schedule->upcoming(d->issued, d->issued, 3))
                {
                    REQUIRE((at > d->issued && at < d->schedule->until));
                }
            }
        }

        c.action = fleet::CommandAction::Message;
        c.schedule.reset();
        c.message = { "Printer moved", "2nd floor\nAsk", true };

        const std::string message = fleet::CommandCodec::encode(c);
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(mutate(rng, message));
            if (d && d->action == fleet::CommandAction::Message)
            {
                REQUIRE((fleet::UserMessage::titleProblem(d->message.title).empty() &&
                         fleet::UserMessage::textProblem(d->message.text).empty()));
            }
        }
    }

    void collectCommandsAndArchivesParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xC011);
        fleet::Command c;
        c.account = "alex";
        c.id = "c9";
        c.serial = 5;
        c.action = fleet::CommandAction::Collect;
        c.allMachines = true;
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);

        c.collect =
        {
            {
                "web",
                "system-log"
            },
            {
                "lab01",
                "lab02"
            }
        };

        const std::string encoded = fleet::CommandCodec::encode(c);
        REQUIRE(fleet::CommandCodec::decode(encoded));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(mutate(rng, encoded));

            if (!d || d->action != fleet::CommandAction::Collect)
            {
                continue;
            }

            for (const std::string& n : d->collect.names)
            {
                REQUIRE(fleet::Collect::validName(n));
            }

            for (const std::string& n : d->collect.vms)
            {
                REQUIRE(fleet::Vms::validName(n));
            }
        }

        std::string tar;
        std::string why;
        const auto sink = [&](const char* d, std::int64_t n)
        {
            tar.append(d, std::size_t(n));
            return true;
        };

        pkg::TarWriter w(sink);

        for (const auto& [path, data] : std::vector<std::pair<std::string, std::string>>
        {
            {
                "bundle.json",
                R"({"v":1,"command":"c9","machine":"ab","entries":[{"name":"web","files":[{"name":"a.log"}]}]})"
            },
            { "web/a.log", "line" }
        })
        {
            pkg::TarEntry e;
            e.path = path;
            e.data = data;
            REQUIRE(w.addEntry(e, &why));
        }

        w.finish();
        REQUIRE(bundle::BundleReader::read(pkg::ZstdCompressor::compress(tar), "c9", "ab").ok());

        for (int i = 0; i < kBinaryIters; ++i)
        {
            // inside the compression, or nearly every mutation would end there
            const auto b = bundle::BundleReader::read(pkg::ZstdCompressor::compress(mutate(rng, tar)), "c9", "ab");
            if (b.ok())
            {
                UPDRAFT_COMPARE(b.files, (std::vector<std::string>{ "web/a.log" }));
            }

            bundle::BundleReader::read(mutate(rng, pkg::ZstdCompressor::compress(tar)), "c9", "ab");
        }
    }

    // The saved fetch queue is read back at start: whatever survives a mutation is still a valid fetch.
    void savedFetchQueuesReadBackCleanly()
    {
        ::updraft::test::Random rng(0xF37C);
        const std::string seed =
            R"([{"command":"cmd-1","name":"a.iso","url":"https://m.example.com/a.iso","sha256":")" +
            std::string(64, 'a') +
            R"(","size":1000,"seq":1},{"command":"cmd-2","name":"b.img","url":"http://127.0.0.1/b","sha256":")" +
            std::string(64, 'b') + R"(","size":5,"seq":0}])";
        REQUIRE(agent::FetchQueue::fromJson(seed).size() == 2);

        for (int i = 0; i < kTextIters; ++i)
        {
            agent::FetchQueue q = agent::FetchQueue::fromJson(mutate(rng, seed));
            while (auto f = q.next())
            {
                REQUIRE(fleet::Fetch::validName(f->fetch.name));
                REQUIRE(fleet::Fetch::validUrl(f->fetch.url));
                REQUIRE((f->fetch.size > 0 && f->fetch.sha256.size() == 64 && !f->command.empty()));
            }
        }
    }

    // Whatever a mangled packages command still parses to holds only plain names and versions: nothing that a package
    // manager would read as an option.
    // A mangled policy's package targets are still plain version strings (or "latest"), whatever survives.
    void packagePoliciesKeepPlainVersions()
    {
        ::updraft::test::Random rng(0x9A7E);
        REQUIRE(Policy::fromJson(std::string_view(kPolicy))->packages.size() == 1);

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto p = Policy::fromJson(std::string_view(mutate(rng, kPolicy)));

            if (!p)
            {
                continue;
            }

            for (const auto& [name, pp] : p->packages)
            {
                REQUIRE(!p->products.contains(name));

                for (const auto& [c, v] : pp.channels)
                {
                    REQUIRE(PackagePolicy::validVersion(v));
                }

                for (const auto& [k, v] : pp.pins)
                {
                    REQUIRE((PackagePolicy::validVersion(v) && v != "latest"));
                }

                for (const auto& [plat, m] : pp.platformOverrides)
                {
                    for (const auto& [c, v] : m)
                    {
                        REQUIRE(PackagePolicy::validVersion(v));
                    }
                }
            }
        }
    }

    // Whatever a mangled vm command still parses to only has names, MACs and sizes the checks allow; a mangled saved
    // record of the agent's own VMs reads back to valid entries or none.
    // What qemu-img says of an image the agent did not make: nothing that names another file gets through.
    void imageAnswersAreReadStrictly()
    {
        ::updraft::test::Random rng(0xD15C);
        const std::string whole =
            R"({"children":[{"name":"file","info":{"children":[],"filename":"/i/d.vmdk","format":"file"}}],"virtual-size":3221225472,"filename":"/i/d.vmdk","format":"vmdk",)"
            R"("actual-size":353030144,"format-specific":{"type":"vmdk","data":{"extents":[{"filename":"/i/d.vmdk"}]}}})";
        agent::DiskImage::Size size;
        REQUIRE(agent::DiskImage::read(whole, "/i/d.vmdk", "vmdk", &size).empty());

        for (int i = 0; i < kTextIters; ++i)
        {
            agent::DiskImage::Size got;
            if (agent::DiskImage::read(mutate(rng, whole), "/i/d.vmdk", "vmdk", &got).empty())
            {
                REQUIRE((got.disk > 0 && got.file >= 0));
            }
        }

        std::string deep = "1";

        for (int i = 0; i < 40; ++i)
        {
            deep = "[" + deep + "]";
        }

        REQUIRE(!agent::DiskImage::read(R"({"virtual-size":1,"filename":"/i/d","format":"raw","x":)" + deep + "}",
                                        "/i/d", "raw", &size)
                     .empty());
    }

    void vmCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x7E55);
        fleet::Command c;
        c.account = "alex";
        c.id = "c6";
        c.serial = 8;
        c.action = fleet::CommandAction::Vm;
        c.allMachines = true;
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);
        fleet::VmEntry e;
        e.name = "lab01";
        e.hypervisor = "fusion";
        e.mac = "00:50:56:00:12:34";
        e.network = "lab";
        e.spec = fleet::VmSpec{};
        fleet::VmEntry t = e;
        t.name = "lab02";
        t.hypervisor = "utm";
        t.mac = "52:54:00:00:00:02";
        t.spec.reset();
        t.templateName = "debian-base";
        t.boot = "disk";
        fleet::VmEntry d;
        d.op = fleet::VmEntry::Op::Delete;
        d.name = "lab03";
        fleet::VmEntry s = d;
        fleet::VmEntry r = d;
        s.op = fleet::VmEntry::Op::Suspend;
        s.name = "lab04";
        r.op = fleet::VmEntry::Op::Resume;
        r.name = "lab05";
        fleet::VmEntry shot = d;
        fleet::VmEntry back = d;
        fleet::VmEntry drop = d;
        shot.op = fleet::VmEntry::Op::Snapshot;
        shot.name = "lab06";
        shot.snapshot = "before-2-1-0";
        back.op = fleet::VmEntry::Op::Revert;
        back.name = "lab07";
        back.snapshot = "before-2-1-0";
        drop.op = fleet::VmEntry::Op::DeleteSnapshot;
        drop.name = "lab08";
        drop.snapshot = "s1";
        fleet::VmEntry copy = t;
        copy.name = "lab09";
        copy.mac = "52:54:00:00:00:09";
        copy.templateName.clear();
        copy.copyOf = "lab02";
        fleet::VmEntry image = e;
        image.name = "lab10";
        image.mac = "00:50:56:00:12:35";
        image.image = "debian-13";
        image.boot = "disk";
        fleet::VmEntry any = copy;
        any.name = "lab11";
        any.mac = "52:54:00:00:00:11";
        any.copyOf.clear();
        any.fromVm = "Windows 11";
        c.vms.vms = { e, t, d, s, r, shot, back, drop, copy, image, any };
        const std::string encoded = std::string(fleet::CommandCodec::encode(c));
        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto x = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!x || x->action != fleet::CommandAction::Vm)
            {
                continue;
            }

            for (const fleet::VmEntry& v : x->vms.vms)
            {
                REQUIRE(fleet::Vms::validName(v.name));
                REQUIRE(
                    (fleet::Vms::usesSnapshot(v.op) ? fleet::Vms::validSnapshotName(v.snapshot) : v.snapshot.empty()));

                if (v.op != fleet::VmEntry::Op::Create)
                {
                    continue;
                }

                REQUIRE(fleet::Vms::validMac(v.hypervisor, v.mac));
                REQUIRE(fleet::Vms::validName(v.network));
                REQUIRE(int(v.spec.has_value()) + int(!v.templateName.empty()) + int(!v.copyOf.empty()) +
                            int(!v.fromVm.empty()) ==
                        1);
                REQUIRE((v.fromVm.empty() || (fleet::Vms::validOtherName(v.fromVm) && v.boot == "disk")));
                REQUIRE((v.image.empty() || (v.spec && fleet::Vms::validName(v.image) && v.boot == "disk")));
                REQUIRE((v.copyOf.empty() || (fleet::Vms::validName(v.copyOf) && v.boot == "disk")));
            }

            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*x))));
        }

        const std::string description = agent::QemuHost::write(
            { "0c0c0c0c-1111-4222-8333-444444444444", "52:54:00:00:00:01", "arm64", "debian", 2, 2048, 20, true });
        const std::string status = R"({"return":{"status":"running","singlestep":false},"id":1})";
        const std::string refusal = R"({"error":{"class":"GenericError","desc":"no such device"}})";
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto vm = agent::QemuHost::read(mutate(rng, description)))
            {
                REQUIRE((vm->uuid.size() == 36 && fleet::Vms::validMac("qemu", vm->mac) && vm->cpus > 0));
            }

            agent::QmpClient::Answer out;
            if (agent::QmpClient::read(mutate(rng, i % 2 ? status : refusal), &out))
            {
                REQUIRE((out.state == agent::QmpClient::Answer::Said));
            }
        }

        const std::string registry =
            R"([{"name":"lab01","hypervisor":"fusion","id":"/v/lab01.vmwarevm/lab01.vmx","last":"suspended","snapshots":{"total":2,"taken":[{"name":"s1","time":"2026-12-21T10:00:00Z","bytes":12,"memory":"with"}]}},{"name":"lab02","hypervisor":"utm","id":"A1-B2"}])";
        REQUIRE(agent::VmRunner::registryFrom(registry).size() == 2);

        for (int i = 0; i < kTextIters; ++i)
        {
            for (const agent::OwnedVm& v : agent::VmRunner::registryFrom(mutate(rng, registry)))
            {
                REQUIRE(fleet::Vms::validName(v.name));
                REQUIRE(fleet::Vms::knownHypervisor(v.hypervisor));
                REQUIRE(!v.id.empty());
                REQUIRE((v.lastOp.empty() || agent::VmRunner::knownLastOp(v.lastOp)));

                for (const agent::VmSnapshot& k : v.snapshots ? v.snapshots->taken : std::vector<agent::VmSnapshot>{})
                {
                    REQUIRE(fleet::Vms::validSnapshotName(k.name));
                    REQUIRE((k.bytes >= -1 && (k.time.empty() || base::Time::parseIso(k.time))));
                }
            }
        }

        const std::string printed = "Total snapshots: 3\nbefore-2-1-0\nMy own one\ns3\n";
        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string text = mutate(rng, printed);
            const auto names = agent::FusionHost::countedLines(text, "Total snapshots");

            if (names)
            {
                REQUIRE(text.starts_with("Total snapshots: "));
            }

            if (names)
            {
                REQUIRE(names->size() <= std::size_t(std::ranges::count(text, '\n')));
            }

            (void)agent::FusionHost::isSnapshotFile("lab01", text);
            (void)agent::FusionHost::vmxValue(text, "memsize");
        }

        const std::string shown =
            "name=\"lab01\"\nCfgFile=\"C:\\\\VMs\\\\lab01\\\\lab01.vbox\"\nVMState=\"poweroff\"\nmacaddress1=\"080027123456\"\n\"SATA-0-0\"=\"/v/lab01/disk.vdi\"\n";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto info = agent::VirtualBoxHost::infoFrom(mutate(rng, shown));

            for (const auto& [key, value] : info)
            {
                REQUIRE(!key.empty());
                const std::string mac = agent::VirtualBoxHost::macFrom(value);
                REQUIRE((mac.empty() || fleet::Vms::validMac("virtualbox", mac)));
            }

            (void)agent::VirtualBoxHost::foreignDisk(info, "/v/lab01");
        }

        const std::string answered =
            R"({"data":{"status":"stopped","lock":"suspended","smbios1":"uuid=0c0c0c0c-1111-2222-3333-444444444444","net0":"virtio=BC:24:11:00:00:01,bridge=vmbr0"},"message":"m","errors":{"a":"b"}})";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto reply = agent::ProxmoxApi::read("x", { i % 2 ? 200 : 500, mutate(rng, answered), {} });
            REQUIRE((i % 2 || !reply.ok()));
            (void)agent::ProxmoxHost::powerFrom(reply.data);
            const std::string uuid = agent::ProxmoxHost::uuidFrom(reply.data["smbios1"].asString());
            const std::string mac = agent::ProxmoxHost::macFrom(reply.data["net0"].asString());
            REQUIRE((uuid.empty() || agent::ProxmoxHost::idFrom(agent::ProxmoxHost::idText(105, uuid))));
            REQUIRE((mac.empty() || fleet::Vms::validMac("proxmox", mac)));
            (void)agent::ProxmoxHost::idFrom(mutate(rng, "105/0c0c0c0c-1111-2222-3333-444444444444"));
        }
    }

    // A mangled job command still names one op and one command id the codec allows, or is refused.
    void jobCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x10B5);
        fleet::Command c;
        c.account = "alex";
        c.id = "c9";
        c.serial = 11;
        c.action = fleet::CommandAction::Job;
        c.allMachines = true;
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);
        c.job = { fleet::JobControl::Op::Pause, "cmd-0123456789abcdef" };
        const std::string encoded = std::string(fleet::CommandCodec::encode(c));
        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!d)
            {
                continue;
            }

            if (d->action != fleet::CommandAction::Job)
            {
                REQUIRE(d->job.command.empty());
                continue;
            }

            REQUIRE(!d->job.command.empty());
            REQUIRE(d->job.command.size() <= 64);
            REQUIRE(d->job.command.find_first_of(" ;/\\\"'") == std::string::npos);
            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*d))));
        }
    }

    void packagesCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x9AC6);
        fleet::Command c;
        c.account = "alex";
        c.id = "c5";
        c.serial = 7;
        c.action = fleet::CommandAction::Packages;
        c.allMachines = true;
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);

        c.packages =
        {
            fleet::Packages::Op::Install,
            {
                { "open-vm-tools", "2:12.5.0-1~deb13u1" },
                { "htop", "" },
                { "Git.Git", "2.47.0" }
            }
        };

        std::vector<std::string> seeds{ std::string(fleet::CommandCodec::encode(c)) };

        c.packages =
        {
            fleet::Packages::Op::HoldUpdates,
            {
                { "KB5127648", "" },
                { "KB5127690", "" }
            },
            "2027-01-31"
        };

        seeds.push_back(std::string(fleet::CommandCodec::encode(c)));

        for (const std::string& seed : seeds)
        {
            REQUIRE(fleet::CommandCodec::decode(std::string_view(seed)));
        }

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(std::string_view(mutate(rng, seeds[i % seeds.size()])));

            if (!d || d->action != fleet::CommandAction::Packages)
            {
                continue;
            }

            REQUIRE(d->packages.packages.size() <= fleet::Packages::kMaxPackages);

            for (const fleet::PackageRef& r : d->packages.packages)
            {
                REQUIRE(fleet::Packages::validName(r.name));
                REQUIRE((r.version.empty() || fleet::Packages::validVersion(r.version)));
                REQUIRE(r.name.front() != '-');
                REQUIRE(r.name.back() != '-');

                if (fleet::Packages::takesKbs(d->packages.op))
                {
                    REQUIRE(fleet::Packages::validKb(r.name));
                }
            }

            REQUIRE((d->packages.op == fleet::Packages::Op::HoldUpdates) == !d->packages.until.empty());
            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*d))));
        }
    }

    // The files the console's forms open: what is taken is valid field by field, and written it is the same again.
    void formFilesParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xF0F1);
        std::string why;
        std::vector<std::string> files;

        for (const auto kind : fleet::Netboot::kinds())
        {
            const auto e = fleet::ProfilesFile::example(fleet::Netboot::kindName(kind), "amd64", "qemu");
            files.push_back(base::Text::replaceAll(e.profiles, "@" + e.configName, "{{done_url}} {{x}}"));
        }

        for (int i = 0; i < kTextIters; ++i)
        {
            fleet::Netboot n;

            if (!fleet::ProfilesFile::parse(mutate(rng, files[std::size_t(i) % files.size()]), "/nonexistent", &n,
                                            &why))
            {
                continue;
            }

            for (std::size_t k = 0; k < n.profiles.size(); ++k)
            {
                REQUIRE(fleet::Netboot::check(n, k).empty());
                (void)fleet::BootPlaceholders::unknown(n.profiles[k].kind, n.profiles[k].config);
            }

            fleet::Netboot back;
            REQUIRE_MESSAGE(fleet::ProfilesFile::parse(fleet::ProfilesFile::text(n), "/nonexistent", &back, &why), why);
            UPDRAFT_COMPARE(fleet::ProfilesFile::text(back), fleet::ProfilesFile::text(n));
        }

        const std::string vms =
            R"({"vms":[{"op":"create","name":"a","hypervisor":"proxmox","mac":"52:54:00:00:00:01","network":"lab","boot":"disk","spec":{"guest":"windows","arch":"amd64","cpus":2,"memory_mib":4096,"disk_gib":64}},{"op":"revert","name":"b","snapshot":"s1"}]})";
        REQUIRE(fleet::VmsFile::parse(vms, std::make_unique<fleet::Vms>().get(), &why));

        for (int i = 0; i < kTextIters; ++i)
        {
            fleet::Vms v;
            fleet::Vms back;

            if (!fleet::VmsFile::parse(mutate(rng, vms), &v, &why))
            {
                continue;
            }

            for (std::size_t k = 0; k < v.vms.size(); ++k)
            {
                REQUIRE(fleet::Vms::check(v, k).empty());
            }

            REQUIRE_MESSAGE(fleet::VmsFile::parse(fleet::VmsFile::text(v), &back, &why), why);
        }
    }

    void netbootCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xB007);
        fleet::Command c;
        c.account = "alex";
        c.id = "c4";
        c.serial = 6;
        c.action = fleet::CommandAction::Netboot;
        c.allMachines = true;
        c.issued = base::Time::now() - std::chrono::seconds(10);
        c.expires = c.issued + std::chrono::hours(1);
        fleet::BootProfile b;
        b.mac = "52:54:00:12:34:56";
        b.hostname = "lab01";
        b.kind = fleet::BootProfile::Kind::Ubuntu;
        b.kernel = { "vmlinuz", std::string(64, '1') };
        b.initrd = { "initrd", std::string(64, '2') };
        b.iso = { "live.iso", std::string(64, '3') };
        b.cmdline = "console=ttyS0";
        b.config = "#cloud-config\nautoinstall:\n  version: 1\n";
        fleet::BootProfile w;
        w.mac = "52:54:00:12:34:57";
        w.hostname = "win01";
        w.kind = fleet::BootProfile::Kind::Windows;
        w.hypervisor = fleet::BootProfile::Hypervisor::Qemu;
        w.bcd = { "bcd", std::string(64, '4') };
        w.bootSdi = { "boot.sdi", std::string(64, '5') };
        w.bootWim = { "boot.wim", std::string(64, '6') };

        w.drivers =
        {
            {
                "netkvm.inf",
                std::string(64, '7')
            },
            {
                "netkvm.sys",
                std::string(64, '8')
            }
        };

        w.tools = { "tools.zip", std::string(64, '9') };
        w.config = "<unattend><DiskID>{{disk}}</DiskID></unattend>";
        fleet::BootProfile x = b;
        x.mac = "52:54:00:12:34:58";
        x.hostname = "pve01";
        x.kind = fleet::BootProfile::Kind::Proxmox;
        x.iso = { "pve.iso", std::string(64, 'a') };
        x.agent = { "updraft-agent.deb", std::string(64, 'b') };
        x.config = "[global]\nfqdn = \"{{hostname}}.lan\"\n[first-boot]\nurl = \"{{first_boot_url}}\"\n";
        c.netboot.profiles = { b, w, x };
        const std::string encoded = std::string(fleet::CommandCodec::encode(c));
        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!d || d->action != fleet::CommandAction::Netboot)
            {
                continue;
            }

            for (const fleet::BootProfile& p : d->netboot.profiles)
            {
                // whatever survives is still safe to put in a boot script
                REQUIRE(fleet::Netboot::validMac(p.mac));
                REQUIRE(fleet::Netboot::validHostname(p.hostname));
                REQUIRE(fleet::Netboot::validCmdline(p.cmdline));

                if (p.windows())
                {
                    REQUIRE(fleet::Fetch::validName(p.bootWim.name));
                    REQUIRE(p.kernel.empty());
                }
                else
                {
                    REQUIRE(fleet::Fetch::validName(p.kernel.name));
                    REQUIRE(fleet::Fetch::validName(p.initrd.name));
                }

                if (p.proxmox())
                {
                    REQUIRE(fleet::Fetch::validName(p.iso.name));
                    REQUIRE((p.agent.empty() || p.agent.name.ends_with(".deb")));
                }

                for (const fleet::FileRef& f : p.drivers)
                {
                    REQUIRE(fleet::Netboot::driverFile(f.name)); // each goes into a WinPE command line
                }

                REQUIRE(p.drivers.size() <= fleet::Netboot::kMaxDrivers);
            }

            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*d))));
        }
    }

    // What Proxmox's installer posts comes from anyone who can reach a boot server: only real MACs come out.
    void proxmoxRequestsGiveOnlyMacs()
    {
        ::updraft::test::Random rng(0x9B0C);
        const std::string seed =
            R"({"product":{"product":"pve"},"network_interfaces":[{"link":"eno1","mac":"52:54:00:12:34:58"},{"link":"eno2","mac":"AA:BB:CC:DD:EE:FF"}]})";
        REQUIRE(agent::BootFiles::proxmoxMacs(seed) ==
                std::vector<std::string>{ "52:54:00:12:34:58", "aa:bb:cc:dd:ee:ff" });

        for (int i = 0; i < kTextIters; ++i)
        {
            for (const std::string& mac : agent::BootFiles::proxmoxMacs(mutate(rng, seed)))
            {
                REQUIRE(fleet::Netboot::validMac(mac));
            }
        }
    }

    // Range headers come from anyone who can reach a boot server: whatever is accepted stays inside the file.
    void byteRangesStayInsideTheFile()
    {
        ::updraft::test::Random rng(0x5A7E);
        const std::uint64_t size = 1000;
        for (const std::string seed : { "bytes=0-499", "bytes=500-", "bytes=999-999" })
        {
            for (int i = 0; i < kTextIters; ++i)
            {
                http::ByteRange r;
                const auto kind = http::ByteRange::parse(mutate(rng, seed), size, &r);

                if (kind == http::ByteRange::Kind::Unsatisfiable)
                {
                    continue;
                }

                REQUIRE(r.length >= 1);
                REQUIRE(r.first + r.length <= size);

                if (kind == http::ByteRange::Kind::Whole)
                {
                    REQUIRE((r.first == 0 && r.length == size));
                }
            }
        }
    }

    void signedDocumentsParseOrRejectCleanly()
    {
        ::updraft::test::Random rng(0xC0FFEE);
        int manifestAccepted = 0;
        int policyAccepted = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            std::string mwhy;

            if (Manifest::fromJson(std::string_view(mutate(rng, kManifest)), &mwhy))
            {
                ++manifestAccepted;
            }
            else
            {
                REQUIRE(!mwhy.empty());
            }

            mwhy.clear();

            if (Policy::fromJson(std::string_view(mutate(rng, kPolicy)), &mwhy))
            {
                ++policyAccepted;
            }
            else
            {
                REQUIRE(!mwhy.empty());
            }

            mwhy.clear();

            if (!Manifest::fromJson(std::string_view(mutate(rng, kExternalManifest)), &mwhy))
            {
                REQUIRE(!mwhy.empty()); // vendor-installer artifacts, same rules
            }
        }

        REQUIRE((manifestAccepted < kTextIters && policyAccepted < kTextIters)); // the mutator does break things
        REQUIRE((Manifest::fromJson(std::string_view(kManifest)) && Policy::fromJson(std::string_view(kPolicy)) &&
                 Manifest::fromJson(std::string_view(kExternalManifest)))); // ...and the seeds are valid

        // pathological shapes
        for (const std::string& b :
        {
            std::string(), std::string("null"), std::string("[]"), std::string("{}"), std::string(200000, '['),
            std::string("{\"serial\":1e999,\"products\":{}}")
        })
        {
            Manifest::fromJson(std::string_view(b));
            Policy::fromJson(std::string_view(b));
        }
    }

    void stepBacksAreWholeOrRefused()
    {
        ::updraft::test::Random rng(0x57E9);
        const std::string good =
            R"({"format":1,"product":"acme-app","from":"2.0.0","to":"1.0.0","issued":"2026-12-26T10:00:00Z","until":"2027-01-26T10:00:00Z"})";
        int read = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            const auto s = StepBack::parse(mutate(rng, good), &why);
            REQUIRE(bool(s) == why.empty());

            if (!s)
            {
                continue;
            }

            REQUIRE((PackagePolicy::validVersion(s->from) && PackagePolicy::validVersion(s->to) && s->from != s->to &&
                     !s->product.empty()));
            REQUIRE((s->issued < s->until && s->until - s->issued <= std::chrono::hours(24 * StepBack::kMaxDays)));
            REQUIRE(StepBack::parse(s->dump(), nullptr));
            ++read;
        }

        REQUIRE((read > 10 && read < kTextIters));
    }

    void anyChangeToASignedDocumentBreaksTheSignature()
    {
        const auto kp = base::Crypto::generateKeyPair();
        const std::string doc = kManifest;
        const std::string sig = Signatures::file(DocumentKind::Release, doc, kp.secretKey);
        const auto genuine = [&](const std::string& d, const std::string& s, const std::string& key)
        {
            return test::SignedWith::key(key, DocumentKind::Release, d, s);
        };

        REQUIRE(genuine(doc, sig, kp.publicKey));
        ::updraft::test::Random rng(1234);

        for (int i = 0; i < 1500; ++i)
        {
            const std::string m = mutate(rng, doc);
            if (m != doc)
            {
                REQUIRE_MESSAGE(!genuine(m, sig, kp.publicKey), "a mutated document must never verify");
            }
        }

        // Only the signature itself is judged here: a changed file that still holds the same one is still genuine.
        std::string why;
        const std::string good = Signatures::parse(sig, &why)->list.front().signature;
        for (int i = 0; i < 1500; ++i)
        {
            const std::string bad = mutate(rng, sig);
            const auto s = Signatures::parse(bad, &why);
            if (!s || s->list.empty() || s->list.front().signature != good)
            {
                REQUIRE_MESSAGE(!genuine(doc, bad, kp.publicKey), "a mutated signature must never verify");
            }

            (void)genuine(doc, sig, mutate(rng, kp.publicKey)); // must not crash
        }

        REQUIRE(!genuine(doc, sig, base::Crypto::generateKeyPair().publicKey));
    }

    void agentConfigParserSurvivesMutations()
    {
        ::updraft::test::Random rng(42);
        REQUIRE(agent::AgentConfig::fromJson(std::string(kConfig)));
        int accepted = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            if (agent::AgentConfig::fromJson(mutate(rng, kConfig), &why))
            {
                ++accepted;
            }
            else
            {
                REQUIRE(!why.empty());
            }
        }

        REQUIRE(accepted < kTextIters);
    }

    void udsCompilerSurvivesMutatedScripts()
    {
        ::updraft::test::Dir golden(UDS_TEST_DATA_DIR "/golden");
        const std::vector<std::string> scripts = golden.entryList({ "*.uds" }, ::updraft::test::Dir::Files);
        REQUIRE(!scripts.empty());
        ::updraft::test::Random rng(777);
        ::updraft::test::ElapsedTimer total;
        total.start();
        int compiled = 0;
        int refused = 0;

        for (const std::string& name : scripts)
        {
            const std::string seed = readAll(golden.filePath(name));
            REQUIRE(!seed.empty());

            for (int i = 0; i < 600; ++i)
            {
                uds::CompileOptions co;
                co.target =
                    *uds::Target::parse(i % 3 == 0 ? "windows-x64" : (i % 3 == 1 ? "linux-x64" : "macos-arm64"));
                co.payloadDir = golden.path();
                ::updraft::test::ElapsedTimer t;
                t.start();
                const auto r = uds::compileSource(name, mutate(rng, seed), co);
                REQUIRE_MESSAGE(t.elapsed() < 2000, "compiler took >2s on a small input (algorithmic blow-up?)");

                if (r.ok())
                {
                    ++compiled;
                }
                else
                {
                    ++refused;
                    REQUIRE(!r.diagnostics.empty());
                }
            }
        }

        REQUIRE_MESSAGE(
            (refused > 0 && compiled > 0),
            (::updraft::base::Text::qtArg(
                 ::updraft::base::Text::qtArg(std::string("compiled %1, rejected %2"), std::to_string(compiled)),
                 std::to_string(refused)))
                .c_str());
        ::updraft::test::Log::info("compiler fuzz: %d accepted, %d rejected in %lld ms", compiled, refused,
                                   total.elapsed());
        // hostile shapes: deep nesting and huge tokens must be rejected, not overflow the stack
        std::string deep = "Product \"x\"\nName \"x\"\nVersion \"1.0.0\"\n";

        for (int i = 0; i < 5000; ++i)
        {
            deep += "${If} 1 == 1\n";
        }

        uds::CompileOptions co;
        co.target = *uds::Target::parse("linux-x64");
        REQUIRE(!uds::compileSource("deep", deep, co).ok());
        uds::compileSource("long", "Name \"" + std::string(4 * 1024 * 1024, 'a') + "\"\n",
                           co); // must return, not hang or crash
    }

    // The compiled program (".udsc" in packages and install records): mutated text is either rejected with a reason or
    // read into a program that writes itself back unchanged.
    void compiledProgramReaderRefusesOrRoundTrips()
    {
        const ::updraft::test::Dir golden(UDS_TEST_DATA_DIR "/golden");
        uds::CompileOptions co;
        co.target = *uds::Target::parse("linux-x64");
        co.payloadDir = golden.filePath("payload");
        ::updraft::test::Random rng(4711);
        int accepted = 0;
        int refused = 0;

        for (const std::string& name : golden.entryList({ "*.uds" }, ::updraft::test::Dir::Files))
        {
            const auto r = uds::compileFile(golden.filePath(name), co);

            if (name == "errors.uds")
            {
                continue;
            }

            REQUIRE_MESSAGE(r.ok(), (name).c_str());
            const std::string seed = r.program->dump();
            REQUIRE(uds::Program::parse(seed));

            for (int i = 0; i < 2000; ++i)
            {
                std::string why;
                const auto p = uds::Program::parse(mutate(rng, seed), &why);

                if (!p)
                {
                    ++refused;
                    REQUIRE(!why.empty());
                    continue;
                }

                ++accepted;
                const std::string text = p->dump();
                const auto again = uds::Program::parse(text, &why);
                REQUIRE_MESSAGE(again, why.c_str());
                UPDRAFT_COMPARE(again->dump(), text);
            }
        }

        REQUIRE_MESSAGE(
            (accepted > 0 && refused > 0),
            (::updraft::base::Text::qtArg(
                 ::updraft::base::Text::qtArg(std::string("accepted %1, rejected %2"), std::to_string(accepted)),
                 std::to_string(refused)))
                .c_str());
        // hostile shapes: deep nesting is refused, not a stack overflow
        REQUIRE(!uds::Program::parse(std::string(200000, '[')));
        REQUIRE(!uds::Program::parse(
            "{\"format\":1,\"sections\":[{\"code\":[{\"op\":\"__jf\",\"d\":" + std::string(100000, '[') + "}]}]}"));
    }

    void deltaReaderNeverProducesWrongOutput()
    {
        ::updraft::test::TempDir dir;
        REQUIRE(dir.isValid());
        const std::string root = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
        ::updraft::test::Random gen(77);
        std::string base(120'000, '\0');

        for (char& c : base)
        {
            c = char(gen.bounded(256u));
        }

        std::string target = base;
        target.replace(2000, 400, std::string(400, 'x'));
        target += "tail";
        REQUIRE(writeFile(root + "/old", base));
        REQUIRE(writeFile(root + "/new", target));
        REQUIRE(
            pkg::Delta::make(std::string(root + "/old"), std::string(root + "/new"), std::string(root + "/d"), 5).ok());
        const std::string delta = readAll(root + "/d");
        ::updraft::test::Random rng(11);
        int accepted = 0;
        int refused = 0;

        for (int i = 0; i < kBinaryIters; ++i)
        {
            REQUIRE(writeFile(root + "/m", mutate(rng, delta)));

            const auto r =
                pkg::Delta::apply(std::string(root + "/old"), std::string(root + "/m"), std::string(root + "/out"));
            if (r.ok())
            {
                ++accepted;
                UPDRAFT_COMPARE(readAll(root + "/out"), target);
                ::updraft::test::File::remove(root + "/out");
            }
            else
            {
                ++refused;
                REQUIRE(!::updraft::test::FileInfo::exists(root + "/out"));
            }

            REQUIRE(!::updraft::test::FileInfo::exists(root + "/out.part"));
        }

        REQUIRE(refused > accepted);
        ::updraft::test::Log::info() << "delta fuzz: accepted" << accepted << "rejected" << refused;
    }

    void packageReaderNeverEscapesItsDestination()
    {
        ::updraft::test::TempDir dir;
        REQUIRE(dir.isValid());
        const std::string root = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
        REQUIRE(writeFile(root + "/payload/bin/a.txt", "alpha"));
        REQUIRE(writeFile(root + "/payload/bin/sub/b.txt", "beta"));
        const std::string seedPath = root + "/seed.upkg";
        pkg::PackageInfo info{ 1, "acme", "1.0.0", "linux-x64" };
        REQUIRE(pkg::Package::build((seedPath), info, R"({"format":1})", {}, (root + "/payload")));
        const std::string seed = readAll(seedPath);
        REQUIRE(pkg::Package::inspect((seedPath)));

        ::updraft::test::Random rng(2024);
        int ok = 0;
        int bad = 0;

        for (int i = 0; i < kBinaryIters; ++i)
        {
            const std::string p = root + "/m.upkg";
            REQUIRE(writeFile(p, mutate(rng, seed)));
            std::string before; // sentinel files outside the destination must be untouched
            const std::string sandbox = root + "/out" + std::to_string(i);
            ::updraft::test::Dir().mkpath(sandbox);
            REQUIRE(writeFile(sandbox + "/../sentinel.txt", "safe"));
            pkg::Package::inspect((p));
            const auto ex = pkg::Package::extract((p), (sandbox + "/dest"));
            ex ? ++ok : ++bad;
            UPDRAFT_COMPARE(readAll(sandbox + "/../sentinel.txt"), std::string("safe"));
            // nothing may appear next to the destination except the destination itself
            const std::vector<std::string> siblings = ::updraft::test::Dir(sandbox).entryList(
                ::updraft::test::Dir::AllEntries | ::updraft::test::Dir::NoDotAndDotDot | ::updraft::test::Dir::Hidden |
                ::updraft::test::Dir::System);
            REQUIRE_MESSAGE((siblings.empty() || siblings == std::vector<std::string>{ "dest" }),
                            (::updraft::base::Text::join(siblings, ",")).c_str());
            ::updraft::test::Dir(sandbox).removeRecursively();
        }

        REQUIRE_MESSAGE(bad > 0, "mutations should break some archives");
        ::updraft::test::Log::info("package fuzz: %d extracted, %d rejected", ok, bad);

        // the SFX trailer: random garbage appended to arbitrary "executables"
        for (int i = 0; i < 300; ++i)
        {
            std::string exe = mutate(rng, std::string(256, 'M')) + seed;
            exe += mutate(rng, std::string("\x00\x00\x00\x00\x00\x00\x00\x00UDSFX001", 16));
            const std::string p = root + "/fake.exe";
            REQUIRE(writeFile(p, exe));
            pkg::Sfx::find(std::string(p));
        }
    }

    void setupCommandLineParserSurvivesGarbage()
    {
        ::updraft::test::Random rng(99);

        const std::vector<std::string> atoms =
        {
            "/S", "/D=", "/D=C:\\x y", "--silent", "--dir", "--package", "--sections", "--uninstall", "--log",
            "--sandbox", "--elevated", "--dry-run", "--help", "-", "--", "", "x", "/", "\xff", "--dir=",
            "--allow-foreign-target"
        };

        for (int i = 0; i < 4000; ++i)
        {
            std::vector<std::string> args;

            for (int n = int(rng.bounded(8u)); n > 0; --n)
            {
                ::updraft::test::ListOps::append(
                    args,
                    {
                        atoms[int(rng.bounded(std::uint32_t(atoms.size())))] +
                        (rng.bounded(4u) == 0 ? std::to_string(rng.bounded(100u)) : std::string())
                    });
            }

            const auto o = setup::SetupOptions::parse(args);
            (void)(o);
        }
    }

    // What the fleet server says about a computer's rules is shown to people: taken whole and plain, or not at all.
    void adviceIsPlainOrRefused()
    {
        const std::string seed = R"([{"title":"Disk","text":"Empty the bin."},{"title":"Encryption","text":""}])";
        ::updraft::test::Random rng(0xadf1);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, seed));
            const auto a = j ? FleetAdvice::read(*j) : std::nullopt;
            refused += !a;

            if (a)
            {
                REQUIRE(FleetAdvice::read(a->toJson()) == a);
            }

            const std::string line = FleetAdvice::line("x" + mutate(rng, seed));
            REQUIRE(FleetAdvice::read(FleetAdvice{ { { line, "" } } }.toJson()));
        }

        REQUIRE(refused > 0);
    }

    // A request for help and what became of it: taken whole and as it was sent, or not at all.
    void helpRequestsAreWholeOrRefused()
    {
        const std::string ask =
            R"({"id":"00112233445566778899aabb","at":"2026-12-25T10:00:00Z","subject":"device","note":"It beeps\nall day","problems":[{"at":"2026-12-25T09:00:00Z","text":"Acme: no room"}]})";
        const std::string states = R"([{"id":"00112233445566778899aabb","state":"taken","at":"2026-12-25T11:00:00Z"}])";
        REQUIRE((HelpRequest::read(*base::Json::parse(ask)) && HelpState::read(*base::Json::parse(states))));
        ::updraft::test::Random rng(0x4e1b);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto j = base::Json::parse(mutate(rng, ask));
            const auto r = j ? HelpRequest::read(*j) : std::nullopt;
            refused += !r;

            if (r)
            {
                REQUIRE((r->problem().empty() && HelpRequest::read(r->toJson()) == r));
            }

            const auto k = base::Json::parse(mutate(rng, states));
            if (const auto s = k ? HelpState::read(*k) : std::nullopt; s)
            {
                REQUIRE(s->size() <= HelpState::kMost);
            }

            HelpRequest made = *HelpRequest::read(*base::Json::parse(ask));
            made.problems = { HelpRequest::problemLine("2026-12-25T09:00:00Z", "x" + mutate(rng, ask)) };
            REQUIRE_MESSAGE(HelpRequest::read(made.toJson()), made.toJson().dump());
        }

        REQUIRE(refused > 0);
    }
};

UPDRAFT_CASE(TstFuzz, idTokensAreRefusedOnceChanged)
UPDRAFT_CASE(TstFuzz, keySetsAndDiscoveryParseOrRefuse)
UPDRAFT_CASE(TstFuzz, ssoSettingsAndSecretTextParseOrRefuse)
UPDRAFT_CASE(TstFuzz, tlsServerRefusesGarbage)
UPDRAFT_CASE(TstFuzz, httpRequestParserRefusesOrParsesWhole)
UPDRAFT_CASE(TstFuzz, redirectTargetsAreCanonicalOrRefused)
UPDRAFT_CASE(TstFuzz, ipcLinesParseOrRefuse)
UPDRAFT_CASE(TstFuzz, loadFigureParsersRefuseOrStayConsistent)
UPDRAFT_CASE(TstFuzz, disksAreReadWholeOrNotAtAll)
UPDRAFT_CASE(TstFuzz, accountsAreReadWholeOrNotAtAll)
UPDRAFT_CASE(TstFuzz, alertSettingsAreReadWholeOrRefused)
UPDRAFT_CASE(TstFuzz, postureParsersAnswerOrSayUnknown)
UPDRAFT_CASE(TstFuzz, fleetCommandsAndRulesParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, rolloutPlansParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, auditPagesAndQueriesParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, runScriptCommandsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, fetchCommandsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, searchConditionsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, tagListsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, exceptionsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, wakeCommandsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, dayRulesReadOrSayWhyNot)
UPDRAFT_CASE(TstFuzz, messagesAndSchedulesParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, collectCommandsAndArchivesParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, vulnerabilityRecordsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, netbootCommandsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, formFilesParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, proxmoxRequestsGiveOnlyMacs)
UPDRAFT_CASE(TstFuzz, packagesCommandsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, imageAnswersAreReadStrictly)
UPDRAFT_CASE(TstFuzz, vmCommandsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, packagePoliciesKeepPlainVersions)
UPDRAFT_CASE(TstFuzz, savedFetchQueuesReadBackCleanly)
UPDRAFT_CASE(TstFuzz, byteRangesStayInsideTheFile)
UPDRAFT_CASE(TstFuzz, signedDocumentsParseOrRejectCleanly)
UPDRAFT_CASE(TstFuzz, anyChangeToASignedDocumentBreaksTheSignature)
UPDRAFT_CASE(TstFuzz, agentConfigParserSurvivesMutations)
UPDRAFT_CASE(TstFuzz, udsCompilerSurvivesMutatedScripts)
UPDRAFT_CASE(TstFuzz, compiledProgramReaderRefusesOrRoundTrips)
UPDRAFT_CASE(TstFuzz, deltaReaderNeverProducesWrongOutput)
UPDRAFT_CASE(TstFuzz, packageReaderNeverEscapesItsDestination)
UPDRAFT_CASE(TstFuzz, setupCommandLineParserSurvivesGarbage)
UPDRAFT_CASE(TstFuzz, jobCommandsParseOrRefuseCleanly)
UPDRAFT_CASE(TstFuzz, adviceIsPlainOrRefused)
UPDRAFT_CASE(TstFuzz, helpRequestsAreWholeOrRefused)
UPDRAFT_CASE(TstFuzz, stepBacksAreWholeOrRefused)
