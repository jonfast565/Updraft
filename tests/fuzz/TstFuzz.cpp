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
#include "updraft/agent/FetchQueue.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_work/BootFiles.h"
#include "updraft/agent_work/VmRunner.h"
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
#include "updraft/day_rules/DayRule.h"
#include "updraft/fleet/AlertSettings.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/AuditPage.h"
#include "updraft/fleet/AuditQuery.h"
#include "updraft/fleet/BootPlaceholders.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/ProfilesFile.h"
#include "updraft/fleet/RuleException.h"
#include "updraft/fleet/TaskBook.h"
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
#include "updraft/machine_care/LinuxAccounts.h"
#include "updraft/machine_facts/DiskCollector.h"
#include "updraft/machine_facts/OsUpdates.h"
#include "updraft/machine_facts/OwnedVm.h"
#include "updraft/machine_facts/PostureFact.h"
#include "updraft/machine_facts/PostureParser.h"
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
#include "updraft/rule_lang/MachineTags.h"
#include "updraft/rule_lang/PackageVersion.h"
#include "updraft/rule_lang/RuleEngine.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleParser.h"
#include "updraft/rule_lang/Verdict.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/tls_openssl/OpenSsl.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/Target.h"
#include "updraft/vm_hosts/DiskImage.h"
#include "updraft/vm_hosts/FusionHost.h"
#include "updraft/vm_hosts/ProxmoxConfig.h"
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/QemuHost.h"
#include "updraft/vm_hosts/VirtualBoxHost.h"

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
                const auto verified = accounts::IdToken::verify(bent, *set, expect);

                REQUIRE((bent == token || !verified.claims));
                REQUIRE((verified.claims || !verified.why.empty()));
            }

            // valid signatures over claims that are not what they should be
            for (int i = 0; i < kBinaryIters; ++i)
            {
                const std::string body = mutate(rng, claims.dump());
                const std::string head =
                    base::Base64Url::encode(base::Json().set("alg", key.algorithm()).set("kid", "k1").dump()) + "." +
                    base::Base64Url::encode(body);
                const auto verified =
                    accounts::IdToken::verify(head + "." + base::Base64Url::encode(key.sign(head)), *set, expect);

                if (!verified.claims)
                {
                    continue;
                }

                UPDRAFT_COMPARE((*verified.claims)["iss"].asString(), std::string("https://idp.example"));
                REQUIRE(!(*verified.claims)["sub"].asString().empty());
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
            if (const auto set = accounts::KeySet::parse(mutate(rng, keys), &why))
            {
                REQUIRE((set->size() >= 1 && set->size() <= 2));
            }

            const auto parsedDiscovery =
                accounts::OidcDiscovery::parse(mutate(rng, discovery), "https://idp.example", false, &why);

            if (!parsedDiscovery)
            {
                continue;
            }

            for (const std::string& u : { parsedDiscovery->authorize, parsedDiscovery->token, parsedDiscovery->keys })
            {
                UPDRAFT_COMPARE(base::Url::parse(u)->scheme(), std::string("https")); // "Https" is the same
            }

            REQUIRE((parsedDiscovery->endSession.empty() ||
                     base::Url::parse(parsedDiscovery->endSession)->scheme() == "https"));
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
            accounts::SsoConfig config;
            std::string why;
            const auto parsed = base::Json::parse(mutate(rng, settings));
            if (parsed && accounts::SsoConfig::parse(*parsed, &config, &why))
            {
                REQUIRE((base::Url::parse(config.issuer)->scheme() == "https" && !config.allowLoopbackHttp &&
                         config.defaultRole != accounts::Role::Admin));
                config.decide(*parsed);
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
        http::HttpServer::Options options;
        options.tlsCert = dir.filePath("c.pem");
        options.tlsKey = dir.filePath("k.pem");
        std::string err;

        REQUIRE_MESSAGE(tls::OpenSsl::writeSelfSigned(options.tlsCert, options.tlsKey, &err), err.c_str());

        std::atomic<int> asked{ 0 };

        const auto countRequest = [&](const http::ResponderPtr& r, const http::Request&)
        {
            ++asked;
            r->send(200, "ok");
        };

        http::HttpServer server(options, countRequest);

        REQUIRE_MESSAGE(server.start(&err), err.c_str());

        ::updraft::test::Random rng(0x7151);

        // the start of a TLS 1.2 ClientHello record: handshake (0x16), version 3.1, a length, ClientHello (0x01)
        const std::string seed =
            ::updraft::test::TextOps::fromHex("160301004a010000460303") + std::string(32, '\x11') +
            ::updraft::test::TextOps::fromHex("000004c02bc02f0100001900000014000f000000000a000400020017");
        std::deque<::updraft::test::TcpSocket> open;
        for (int i = 0; i < 400; ++i)
        {
            const std::string text = mutate(rng, i % 8 == 0 ? std::string("GET / HTTP/1.1\r\nHost: h\r\n\r\n") : seed);
            auto& result = open.emplace_back();

            result.connectToHost(std::string("127.0.0.1"), server.port());
            REQUIRE(result.waitForConnected(5000));
            result.write(text.substr(0, text.size() / 2));
            result.write(text.substr(text.size() / 2));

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
        http::Request nextRequest;

        UPDRAFT_COMPARE(P::parse(seed, 1024, &nextRequest), P::State::Complete);

        int complete = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string text = mutate(rng, seed);
            http::Request request;
            http::Request otherRequest;

            if (P::parse(text, 1024, &request) != P::State::Complete)
            {
                continue;
            }

            ++complete;
            UPDRAFT_COMPARE(request.body.size(),
                            std::size_t(std::stoull(
                                request.header("content-length").empty() ? "0" : request.header("content-length"))));
            REQUIRE(request.header("transfer-encoding").empty());
            UPDRAFT_COMPARE(P::parse(text + "trailing bytes", 1024, &otherRequest), P::State::Complete);
            UPDRAFT_COMPARE(otherRequest.body, request.body);
            UPDRAFT_COMPARE(otherRequest.path, request.path);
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
            const std::string text = mutate(rng, seed);
            const auto checked =
                base::Redirect::check("https://api.example/o", "https://api.example/repos/o/r/x", text);

            if (!checked.allowed)
            {
                REQUIRE(!checked.reason.empty());
                continue;
            }

            ++allowed;

            const auto again = base::Url::parse(checked.target);

            REQUIRE_MESSAGE(again, checked.target.c_str());
            UPDRAFT_COMPARE(again->toString(), checked.target);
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
            const std::string text = mutate(rng, seed);
            const auto req = ipc::Protocol::parseRequest(text);

            ipc::Protocol::parseIncoming(text);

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
            const auto procStat = base::SystemStats::parseProcStat(mutate(rng, stat));

            if (procStat.valid)
            {
                REQUIRE(procStat.busy <= procStat.total);
                REQUIRE(procStat.total > 0);
            }
            else
            {
                ++refused;
            }

            const auto otherMeminfo = base::SystemStats::parseMeminfo(mutate(rng, meminfo));
            if (otherMeminfo.valid())
            {
                REQUIRE(otherMeminfo.usedBytes <= otherMeminfo.totalBytes);
                REQUIRE(otherMeminfo.totalBytes > 0);
            }
            else
            {
                ++refused;
            }

            const double pct =
                base::SystemStats::cpuPercent(base::SystemStats::parseProcStat(mutate(rng, stat)), procStat);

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
            const auto parsed = base::Json::parse(mutate(rng, seed));
            const auto report = parsed ? DiskReport::read(*parsed) : std::nullopt;

            refused += !report;

            if (report)
            {
                REQUIRE(DiskReport::read(report->toJson()));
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

        fleet::Command command;
        command.account = "alex";
        command.id = "c9";
        command.serial = 5;
        command.action = fleet::CommandAction::LocalAccount;
        command.allMachines = true;
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);
        command.localAccount = { fleet::AccountChange::Op::Admin, "anna", 90 };
        const std::string encoded = fleet::CommandCodec::encode(command);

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
            const auto parsed = base::Json::parse(mutate(rng, seed));
            const auto report = parsed ? AccountReport::read(*parsed) : std::nullopt;

            refused += !report;

            if (report)
            {
                REQUIRE(AccountReport::read(report->toJson()));
            }

            (void)agent::SudoRules::parse(mutate(rng, sudoers)).user("anna");

            const auto decoded = fleet::CommandCodec::decode(mutate(rng, encoded));
            if (decoded && decoded->action == fleet::CommandAction::LocalAccount)
            {
                REQUIRE(AccountReport::validName(decoded->localAccount.name));
                REQUIRE(decoded->localAccount.minutes.has_value() ==
                        (decoded->localAccount.op ==
                         fleet::AccountChange::Op::Admin)); // never "for good" by leaving it out
            }

            const auto otherParsed = base::Json::parse(mutate(rng, term));
            if (const auto all = otherParsed ? AdminTerm::readAll(*otherParsed) : std::nullopt)
            {
                for (const AdminTerm& one : *all)
                {
                    REQUIRE(AdminTerm::read(one.toJson()) == one);
                }
            }

            const auto nextParsed = base::Json::parse(mutate(rng, asked));
            if (const auto r2 = nextParsed ? HelpRequest::read(*nextParsed) : std::nullopt)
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
            const auto parsed = base::Json::parse(mutate(rng, seed));
            std::string why;
            const auto settings = parsed ? AlertSettings::read(*parsed, &why) : std::nullopt;

            if (parsed && !settings)
            {
                REQUIRE(!why.empty());
            }

            ++(settings ? taken : refused);

            if (!settings)
            {
                continue;
            }

            REQUIRE(AlertSettings::read(settings->toJson(true), &why) == settings);
            (void)settings->problem();
            (void)settings->quietAt(int(rng.bounded(1440u)));

            if (!settings->mail.on || !settings->problem().empty())
            {
                continue;
            }

            for (const std::string& a : settings->mail.to)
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
                const agent::PostureFact fact = read(mutate(rng, seed));

                unknown += !fact.known();

                if (!fact.known())
                {
                    REQUIRE(!fact.reason.empty());
                    continue;
                }

                const std::string value = fact.value.asString();

                REQUIRE((fact.value.isNumber() ? fact.value.asNumber() >= 0
                                               : value == "on" || value == "off" || value == "yes" || value == "no"));
            }

            REQUIRE(unknown > 0);
        }

        const std::string mounts = "29 1 253:0 / / rw,relatime shared:1 - ext4 /dev/mapper/root rw\n";
        const std::string stat = "cpu 1 2 3\nbtime 1700000000\n";
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto rootMount = P::rootMount(mutate(rng, mounts)))
            {
                REQUIRE((!rootMount->device.empty() && !rootMount->type.empty() && !rootMount->source.empty()));
            }

            if (const auto bootSeconds = P::bootSeconds(mutate(rng, stat)))
            {
                REQUIRE(*bootSeconds > 0);
            }

            P::ufwEnabled(mutate(rng, "ENABLED=yes\nLOGLEVEL=low\n"));
        }
    }

    void fleetCommandsAndRulesParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xF1EE7);
        const auto somebody = ::updraft::test::Operator::everything();
        fleet::Command command;
        command.account = somebody.id();
        command.id = "c1";
        command.serial = 3;
        command.action = fleet::CommandAction::Install;
        command.product = "acme";
        command.version = "1.2.3";
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);
        command.allMachines = true;
        const std::string envelope = ::updraft::test::Operators::sign(command, somebody);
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

        const std::string encoded = std::string(fleet::CommandCodec::encode(command));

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
            const auto verified = verify(mutate(rng, envelope));
            if (verified.command)
            {
                UPDRAFT_COMPARE(std::string(fleet::CommandCodec::encode(*verified.command)), encoded);
            }

            fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (const auto parsed = base::Json::parse(std::string_view(mutate(rng, rule)));
                parsed && fleet::RuleParser::fromJson(*parsed))
            {
                ++accepted;
            }

            const auto parsed = base::Json::parse(std::string_view(mutate(rng, packagesRule)));
            const auto read = parsed ? fleet::RuleParser::fromJson(*parsed) : std::nullopt;
            if (read && read->fix && read->fix->packages)
            {
                for (const auto& p : read->fix->packages->packages)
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

            if (const auto windowsResult = agent::OsUpdates::windowsResult(mutate(rng, windows)))
            {
                REQUIRE((windowsResult->installed >= 0 && windowsResult->failed >= 0 && windowsResult->left >= 0));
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

                const auto decoded = rollout::PlanCodec::decode(mutate(rng, seed), &why);

                if (!decoded)
                {
                    ++refused;
                    REQUIRE(!why.empty());
                    continue;
                }

                REQUIRE(decoded->problem().empty());
                REQUIRE(decoded->approvedRings.size() <= decoded->rings.size());

                const std::string again = rollout::PlanCodec::encode(*decoded);
                const auto back = rollout::PlanCodec::decode(again, &why);

                REQUIRE_MESSAGE(back, why.c_str());
                UPDRAFT_COMPARE(rollout::PlanCodec::encode(*back), again);
                rollout::Judge::evaluate(*decoded, {}); // nothing it reads can lead the state machine astray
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
            const auto parsed = base::Json::parse(std::string_view(mutate(rng, seed)));
            const auto page = parsed ? fleet::AuditPage::fromJson(*parsed) : std::nullopt;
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

            const auto query = fleet::AuditQuery::parse(mutate(rng, "123456"), mutate(rng, "200"), nullptr);
            if (query)
            {
                REQUIRE((query->after.value_or(0) >= 0 && query->limit >= 1 &&
                         query->limit <= fleet::AuditQuery::kMaxLimit));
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
        fleet::Command command;
        command.account = "alex";
        command.id = "c2";
        command.serial = 4;
        command.action = fleet::CommandAction::RunScript;
        command.allMachines = true;
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);
        command.script.interpreter = "bash";
        command.script.body = "#!/bin/bash\nset -e\necho \"€ $1\"\n";
        command.script.args = { "one", "two words" };

        command.script.checks =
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

        const std::string encoded = std::string(fleet::CommandCodec::encode(command));

        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));
            if (decoded)
            {
                REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*decoded))));
            }
        }
    }

    void fetchCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xF37C);
        fleet::Command command;
        command.account = "alex";
        command.id = "c3";
        command.serial = 5;
        command.action = fleet::CommandAction::Fetch;
        command.hostGroups = { "lab" };
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);

        command.fetch =
        {
            "debian-12.7.0-amd64-netinst.iso",
            "https://cdimage.example.org/debian-cd/12.7.0/amd64/iso-cd/debian-12.7.0-amd64-netinst.iso",
            std::string(64, '0'), 661'651'456
        };

        const std::string encoded = std::string(fleet::CommandCodec::encode(command));

        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!decoded || decoded->action != fleet::CommandAction::Fetch)
            {
                continue;
            }

            REQUIRE(fleet::Fetch::validName(
                decoded->fetch.name)); // whatever survives is still a bare name on an allowed address
            REQUIRE(fleet::Fetch::validUrl(decoded->fetch.url));
            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*decoded))));
        }
    }

    // A rule made from any record parses, and never has a line of the record's own.
    void vulnerabilityRecordsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x05F);
        const std::string seed =
            R"({"id":"DSA-1","modified":"2026-12-01T00:00:00Z","affected":[{"package":{"ecosystem":"Debian:13","name":"openssl"},"ranges":[{"type":"ECOSYSTEM","events":[{"introduced":"0"},{"fixed":"3.5.1-1"},{"introduced":"3.6~rc1-1"},{"last_affected":"1:3.6-2"}]}],"versions":["3.5.0-1","4-1"]}]})";

        const osv::VulnRule::Subject subject
        {
            "Debian:13",
            "openssl",
            "libssl3t64"
        };

        REQUIRE(osv::VulnRule::make(subject, *osv::Record::parse(seed, nullptr)).ok());

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto record = osv::Record::parse(mutate(rng, seed), nullptr);

            if (!record)
            {
                continue;
            }

            const auto made = osv::VulnRule::make(subject, *record);
            if (made.ok() && !made.text.empty())
            {
                UPDRAFT_COMPARE(fleet::RuleLanguage::parse(made.text).rules.size(), std::size_t(1));
            }
        }

        const std::string version = "1:1.0~rc1+git-1ubuntu0.1^2_3";
        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string text = mutate(rng, version);
            const std::string currentMutate = mutate(rng, version);
            for (const auto scheme : { fleet::PackageVersion::Scheme::Debian, fleet::PackageVersion::Scheme::Rpm })
            {
                const auto ab = fleet::PackageVersion::compare(scheme, text, currentMutate);
                const auto ba = fleet::PackageVersion::compare(scheme, currentMutate, text);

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
            const auto condition = fleet::RuleLanguage::parseCondition(mutate(rng, seed));

            UPDRAFT_COMPARE(condition.ok(), !condition.expr.isNull());
            UPDRAFT_COMPARE(condition.ok(), condition.problem().empty());

            if (condition.ok())
            {
                REQUIRE(fleet::RuleEngine::evaluateExpr(condition.expr, facts).verdict !=
                        fleet::Verdict::NotApplicable);
            }
        }
    }

    void tagListsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x7A65);
        const std::string seed = R"(["lab","build-mac","floor.2","a_b"])";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto parsed = base::Json::parse(mutate(rng, seed));
            std::vector<std::string> tags;

            std::string why;
            if (!parsed || parsed->isNull() || !fleet::MachineTags::read(*parsed, &tags, &why))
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
            const auto parsed = base::Json::parse(mutate(rng, seed));
            fleet::RuleException exception;

            std::string why;
            if (!parsed || !fleet::RuleException::read(*parsed, now, &exception, &why))
            {
                continue;
            }

            REQUIRE((exception.inForce(now) && !exception.reason.empty() &&
                     fleet::RuleException::dayStart(exception.until)));
        }
    }

    void wakeCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x3A4E);
        fleet::Command command;
        command.account = "alex";
        command.id = "w9";
        command.serial = 5;
        command.action = fleet::CommandAction::Wake;
        command.machines = { "0123456789abcdef" };
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);
        command.wake.macs = { "a4:83:e7:01:02:03", "00:1b:63:aa:bb:cc" };
        const std::string encoded = fleet::CommandCodec::encode(command);

        REQUIRE(fleet::CommandCodec::decode(encoded));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(mutate(rng, encoded));

            if (!decoded || decoded->action != fleet::CommandAction::Wake)
            {
                continue;
            }

            REQUIRE((!decoded->wake.macs.empty() && decoded->wake.macs.size() <= fleet::Wake::kMaxAddresses));

            for (const std::string& m : decoded->wake.macs)
            {
                REQUIRE(fleet::Wake::validMac(m));
            }
        }

        const std::string answer =
            R"({"machines":[{"id":"ab","name":"A","presence":"Offline","network":"n","macs":["a4:83:e7:01:02:03"],"sender":{"id":"cd","name":"B"}}]})";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto parsed = base::Json::parse(mutate(rng, answer));
            fleet::WakePlan plan;

            if (!parsed || !fleet::WakePlan::read(*parsed, &plan))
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
            const fleet::DayRule rule = fleet::DayRule::parse(text);

            REQUIRE_MESSAGE(rule.valid() == rule.error().empty(), text);

            for (const auto& p : rule.parts())
            {
                REQUIRE(!p.times.empty());

                for (const auto d : rule.days(p, start, start, start + std::chrono::days(400)))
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
        fleet::Command command;
        command.account = "alex";
        command.id = "t9";
        command.serial = 5;
        command.action = fleet::CommandAction::RunScript;
        command.machines = { "0123456789abcdef" };
        command.issued = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        command.expires = command.issued + std::chrono::hours(1);
        command.script.interpreter = "sh";
        command.script.body = "true";
        fleet::TaskSchedule schedule;
        schedule.name = "Clean up";
        schedule.days = { 1, 7 };
        schedule.until = command.issued + std::chrono::hours(24 * 30);
        command.schedule = schedule;
        const std::string task = fleet::CommandCodec::encode(command);

        REQUIRE(fleet::CommandCodec::decode(task));

        fleet::ApprovedBy by;

        by.approvers.push_back({ "alex", {}, {} });

        fleet::TaskBook book;

        REQUIRE(book.add(command, by).empty());

        const std::string kept = book.dump();
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto decoded = fleet::CommandCodec::decode(mutate(rng, task)); decoded && decoded->schedule)
            {
                REQUIRE(decoded->schedule->problem(decoded->issued).empty());

                const auto next = decoded->schedule->next(decoded->issued, decoded->issued);

                REQUIRE((!next || *next >= decoded->issued));
            }

            fleet::TaskBook other;
            if (!other.restore(mutate(rng, kept)))
            {
                REQUIRE(other.all().empty());
            }
        }

        command.schedule->kind = fleet::TaskSchedule::Kind::Rule;
        command.schedule->rule =
            fleet::RuleTimes::make("every other weekday at 09:00 and 5pm", fleet::RuleTimes::dayOf(command.issued),
                                   command.issued, schedule.until);

        const std::string inWords = fleet::CommandCodec::encode(command);

        REQUIRE(fleet::CommandCodec::decode(inWords));

        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto decoded = fleet::CommandCodec::decode(mutate(rng, inWords)); decoded && decoded->schedule)
            {
                for (const auto at : decoded->schedule->upcoming(decoded->issued, decoded->issued, 3))
                {
                    REQUIRE((at > decoded->issued && at < decoded->schedule->until));
                }
            }
        }

        command.action = fleet::CommandAction::Message;
        command.schedule.reset();
        command.message = { "Printer moved", "2nd floor\nAsk", true };

        const std::string message = fleet::CommandCodec::encode(command);
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(mutate(rng, message));
            if (decoded && decoded->action == fleet::CommandAction::Message)
            {
                REQUIRE((fleet::UserMessage::titleProblem(decoded->message.title).empty() &&
                         fleet::UserMessage::textProblem(decoded->message.text).empty()));
            }
        }
    }

    void collectCommandsAndArchivesParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xC011);
        fleet::Command command;
        command.account = "alex";
        command.id = "c9";
        command.serial = 5;
        command.action = fleet::CommandAction::Collect;
        command.allMachines = true;
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);

        command.collect =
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

        const std::string encoded = fleet::CommandCodec::encode(command);

        REQUIRE(fleet::CommandCodec::decode(encoded));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(mutate(rng, encoded));

            if (!decoded || decoded->action != fleet::CommandAction::Collect)
            {
                continue;
            }

            for (const std::string& n : decoded->collect.names)
            {
                REQUIRE(fleet::Collect::validName(n));
            }

            for (const std::string& n : decoded->collect.vms)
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

        pkg::TarWriter writer(sink);

        for (const auto& [path, data] : std::vector<std::pair<std::string, std::string>>
        {
            {
                "bundle.json",
                R"({"v":1,"command":"c9","machine":"ab","entries":[{"name":"web","files":[{"name":"a.log"}]}]})"
            },
            { "web/a.log", "line" }
        })
        {
            pkg::TarEntry entry;
            entry.path = path;
            entry.data = data;

            REQUIRE(writer.addEntry(entry, &why));
        }

        writer.finish();
        REQUIRE(bundle::BundleReader::read(pkg::ZstdCompressor::compress(tar), "c9", "ab").ok());

        for (int i = 0; i < kBinaryIters; ++i)
        {
            // inside the compression, or nearly every mutation would end there
            const auto content =
                bundle::BundleReader::read(pkg::ZstdCompressor::compress(mutate(rng, tar)), "c9", "ab");
            if (content.ok())
            {
                UPDRAFT_COMPARE(content.files, (std::vector<std::string>{ "web/a.log" }));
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
            agent::FetchQueue queue = agent::FetchQueue::fromJson(mutate(rng, seed));
            while (auto next = queue.next())
            {
                REQUIRE(fleet::Fetch::validName(next->fetch.name));
                REQUIRE(fleet::Fetch::validUrl(next->fetch.url));
                REQUIRE((next->fetch.size > 0 && next->fetch.sha256.size() == 64 && !next->command.empty()));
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
            const auto policy = Policy::fromJson(std::string_view(mutate(rng, kPolicy)));

            if (!policy)
            {
                continue;
            }

            for (const auto& [name, package] : policy->packages)
            {
                REQUIRE(!policy->products.contains(name));
                haveValidVersions(package.channels);

                for (const auto& [target, version] : package.pins)
                {
                    REQUIRE((PackagePolicy::validVersion(version) && version != "latest"));
                }

                for (const auto& [platform, channels] : package.platformOverrides)
                {
                    haveValidVersions(channels);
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
        vm_hosts::DiskImage::Size size;

        REQUIRE(vm_hosts::DiskImage::read(whole, "/i/d.vmdk", "vmdk", &size).empty());

        for (int i = 0; i < kTextIters; ++i)
        {
            vm_hosts::DiskImage::Size got;
            if (vm_hosts::DiskImage::read(mutate(rng, whole), "/i/d.vmdk", "vmdk", &got).empty())
            {
                REQUIRE((got.disk > 0 && got.file >= 0));
            }
        }

        std::string deep = "1";

        for (int i = 0; i < 40; ++i)
        {
            deep = "[" + deep + "]";
        }

        REQUIRE(!vm_hosts::DiskImage::read(R"({"virtual-size":1,"filename":"/i/d","format":"raw","x":)" + deep + "}",
                                           "/i/d", "raw", &size)
                     .empty());
    }

    void vmCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x7E55);
        fleet::Command command;
        command.account = "alex";
        command.id = "c6";
        command.serial = 8;
        command.action = fleet::CommandAction::Vm;
        command.allMachines = true;
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);
        fleet::VmEntry entry;
        entry.name = "lab01";
        entry.hypervisor = "fusion";
        entry.mac = "00:50:56:00:12:34";
        entry.network = "lab";
        entry.spec = fleet::VmSpec{};
        fleet::VmEntry vmEntry = entry;
        vmEntry.name = "lab02";
        vmEntry.hypervisor = "utm";
        vmEntry.mac = "52:54:00:00:00:02";

        vmEntry.spec.reset();
        vmEntry.templateName = "debian-base";
        vmEntry.boot = "disk";

        fleet::VmEntry otherEntry;
        otherEntry.op = fleet::VmEntry::Op::Delete;
        otherEntry.name = "lab03";
        fleet::VmEntry nextEntry = otherEntry;
        fleet::VmEntry thirdEntry = otherEntry;
        nextEntry.op = fleet::VmEntry::Op::Suspend;
        nextEntry.name = "lab04";
        thirdEntry.op = fleet::VmEntry::Op::Resume;
        thirdEntry.name = "lab05";
        fleet::VmEntry shot = otherEntry;
        fleet::VmEntry back = otherEntry;
        fleet::VmEntry drop = otherEntry;
        shot.op = fleet::VmEntry::Op::Snapshot;
        shot.name = "lab06";
        shot.snapshot = "before-2-1-0";
        back.op = fleet::VmEntry::Op::Revert;
        back.name = "lab07";
        back.snapshot = "before-2-1-0";
        drop.op = fleet::VmEntry::Op::DeleteSnapshot;
        drop.name = "lab08";
        drop.snapshot = "s1";
        fleet::VmEntry copy = vmEntry;
        copy.name = "lab09";
        copy.mac = "52:54:00:00:00:09";

        copy.templateName.clear();
        copy.copyOf = "lab02";

        fleet::VmEntry image = entry;
        image.name = "lab10";
        image.mac = "00:50:56:00:12:35";
        image.image = "debian-13";
        image.boot = "disk";
        fleet::VmEntry any = copy;
        any.name = "lab11";
        any.mac = "52:54:00:00:00:11";

        any.copyOf.clear();
        any.fromVm = "Windows 11";
        command.vms.vms = { entry, vmEntry, otherEntry, nextEntry, thirdEntry, shot, back, drop, copy, image, any };

        const std::string encoded = std::string(fleet::CommandCodec::encode(command));

        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!decoded || decoded->action != fleet::CommandAction::Vm)
            {
                continue;
            }

            for (const fleet::VmEntry& v : decoded->vms.vms)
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

            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*decoded))));
        }

        const std::string description = vm_hosts::QemuHost::write(
            { "0c0c0c0c-1111-4222-8333-444444444444", "52:54:00:00:00:01", "arm64", "debian", 2, 2048, 20, true });
        const std::string status = R"({"return":{"status":"running","singlestep":false},"id":1})";
        const std::string refusal = R"({"error":{"class":"GenericError","desc":"no such device"}})";
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto vm = vm_hosts::QemuHost::read(mutate(rng, description)))
            {
                REQUIRE((vm->uuid.size() == 36 && fleet::Vms::validMac("qemu", vm->mac) && vm->cpus > 0));
            }

            vm_hosts::QmpClient::Answer out;
            if (vm_hosts::QmpClient::read(mutate(rng, i % 2 ? status : refusal), &out))
            {
                REQUIRE((out.state == vm_hosts::QmpClient::Answer::Said));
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

                for (const vm_hosts::VmSnapshot& k :
                     v.snapshots ? v.snapshots->taken : std::vector<vm_hosts::VmSnapshot>{})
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
            const auto names = vm_hosts::FusionHost::countedLines(text, "Total snapshots");

            if (names)
            {
                REQUIRE(text.starts_with("Total snapshots: "));
            }

            if (names)
            {
                REQUIRE(names->size() <= std::size_t(std::ranges::count(text, '\n')));
            }

            (void)vm_hosts::FusionHost::isSnapshotFile("lab01", text);
            (void)vm_hosts::FusionHost::vmxValue(text, "memsize");
        }

        const std::string shown =
            "name=\"lab01\"\nCfgFile=\"C:\\\\VMs\\\\lab01\\\\lab01.vbox\"\nVMState=\"poweroff\"\nmacaddress1=\"080027123456\"\n\"SATA-0-0\"=\"/v/lab01/disk.vdi\"\n";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto info = vm_hosts::VirtualBoxHost::infoFrom(mutate(rng, shown));

            for (const auto& [key, value] : info)
            {
                REQUIRE(!key.empty());

                const std::string mac = vm_hosts::VirtualBoxHost::macFrom(value);

                REQUIRE((mac.empty() || fleet::Vms::validMac("virtualbox", mac)));
            }

            (void)vm_hosts::VirtualBoxHost::foreignDisk(info, "/v/lab01");
        }

        const std::string answered =
            R"({"data":{"status":"stopped","lock":"suspended","smbios1":"uuid=0c0c0c0c-1111-2222-3333-444444444444","net0":"virtio=BC:24:11:00:00:01,bridge=vmbr0"},"message":"m","errors":{"a":"b"}})";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto reply = vm_hosts::ProxmoxApi::read("x", { i % 2 ? 200 : 500, mutate(rng, answered), {} });

            REQUIRE((i % 2 || !reply.ok()));
            (void)vm_hosts::ProxmoxHost::powerFrom(reply.data);

            const std::string uuid = vm_hosts::ProxmoxConfig::uuidFrom(reply.data["smbios1"].asString());
            const std::string mac = vm_hosts::ProxmoxConfig::macFrom(reply.data["net0"].asString());

            REQUIRE((uuid.empty() || vm_hosts::ProxmoxHost::idFrom(vm_hosts::ProxmoxHost::idText(105, uuid))));
            REQUIRE((mac.empty() || fleet::Vms::validMac("proxmox", mac)));
            (void)vm_hosts::ProxmoxHost::idFrom(mutate(rng, "105/0c0c0c0c-1111-2222-3333-444444444444"));
        }
    }

    // A mangled job command still names one op and one command id the codec allows, or is refused.
    void jobCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x10B5);
        fleet::Command command;
        command.account = "alex";
        command.id = "c9";
        command.serial = 11;
        command.action = fleet::CommandAction::Job;
        command.allMachines = true;
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);
        command.job = { fleet::JobControl::Op::Pause, "cmd-0123456789abcdef" };
        const std::string encoded = std::string(fleet::CommandCodec::encode(command));

        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!decoded)
            {
                continue;
            }

            if (decoded->action != fleet::CommandAction::Job)
            {
                REQUIRE(decoded->job.command.empty());
                continue;
            }

            REQUIRE(!decoded->job.command.empty());
            REQUIRE(decoded->job.command.size() <= 64);
            REQUIRE(decoded->job.command.find_first_of(" ;/\\\"'") == std::string::npos);
            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*decoded))));
        }
    }

    void packagesCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0x9AC6);
        fleet::Command command;
        command.account = "alex";
        command.id = "c5";
        command.serial = 7;
        command.action = fleet::CommandAction::Packages;
        command.allMachines = true;
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);

        command.packages =
        {
            fleet::Packages::Op::Install,
            {
                { "open-vm-tools", "2:12.5.0-1~deb13u1" },
                { "htop", "" },
                { "Git.Git", "2.47.0" }
            }
        };

        std::vector<std::string> seeds{ std::string(fleet::CommandCodec::encode(command)) };

        command.packages =
        {
            fleet::Packages::Op::HoldUpdates,
            {
                { "KB5127648", "" },
                { "KB5127690", "" }
            },
            "2027-01-31"
        };

        seeds.push_back(std::string(fleet::CommandCodec::encode(command)));

        for (const std::string& seed : seeds)
        {
            REQUIRE(fleet::CommandCodec::decode(std::string_view(seed)));
        }

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(std::string_view(mutate(rng, seeds[i % seeds.size()])));

            if (!decoded || decoded->action != fleet::CommandAction::Packages)
            {
                continue;
            }

            REQUIRE(decoded->packages.packages.size() <= fleet::Packages::kMaxPackages);

            for (const fleet::PackageRef& r : decoded->packages.packages)
            {
                REQUIRE(fleet::Packages::validName(r.name));
                REQUIRE((r.version.empty() || fleet::Packages::validVersion(r.version)));
                REQUIRE(r.name.front() != '-');
                REQUIRE(r.name.back() != '-');

                if (fleet::Packages::takesKbs(decoded->packages.op))
                {
                    REQUIRE(fleet::Packages::validKb(r.name));
                }
            }

            REQUIRE((decoded->packages.op == fleet::Packages::Op::HoldUpdates) == !decoded->packages.until.empty());
            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*decoded))));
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
            const auto example = fleet::ProfilesFile::example(fleet::Netboot::kindName(kind), "amd64", "qemu");

            files.push_back(base::Text::replaceAll(example.profiles, "@" + example.configName, "{{done_url}} {{x}}"));
        }

        for (int i = 0; i < kTextIters; ++i)
        {
            fleet::Netboot netboot;

            if (!fleet::ProfilesFile::parse(mutate(rng, files[std::size_t(i) % files.size()]), "/nonexistent", &netboot,
                                            &why))
            {
                continue;
            }

            for (std::size_t k = 0; k < netboot.profiles.size(); ++k)
            {
                REQUIRE(fleet::Netboot::check(netboot, k).empty());
                (void)fleet::BootPlaceholders::unknown(netboot.profiles[k].kind, netboot.profiles[k].config);
            }

            fleet::Netboot back;

            REQUIRE_MESSAGE(fleet::ProfilesFile::parse(fleet::ProfilesFile::text(netboot), "/nonexistent", &back, &why),
                            why);
            UPDRAFT_COMPARE(fleet::ProfilesFile::text(back), fleet::ProfilesFile::text(netboot));
        }

        const std::string vms =
            R"({"vms":[{"op":"create","name":"a","hypervisor":"proxmox","mac":"52:54:00:00:00:01","network":"lab","boot":"disk","spec":{"guest":"windows","arch":"amd64","cpus":2,"memory_mib":4096,"disk_gib":64}},{"op":"revert","name":"b","snapshot":"s1"}]})";

        REQUIRE(fleet::VmsFile::parse(vms, std::make_unique<fleet::Vms>().get(), &why));

        for (int i = 0; i < kTextIters; ++i)
        {
            fleet::Vms otherVms;
            fleet::Vms back;

            if (!fleet::VmsFile::parse(mutate(rng, vms), &otherVms, &why))
            {
                continue;
            }

            for (std::size_t k = 0; k < otherVms.vms.size(); ++k)
            {
                REQUIRE(fleet::Vms::check(otherVms, k).empty());
            }

            REQUIRE_MESSAGE(fleet::VmsFile::parse(fleet::VmsFile::text(otherVms), &back, &why), why);
        }
    }

    void netbootCommandsParseOrRefuseCleanly()
    {
        ::updraft::test::Random rng(0xB007);
        fleet::Command command;
        command.account = "alex";
        command.id = "c4";
        command.serial = 6;
        command.action = fleet::CommandAction::Netboot;
        command.allMachines = true;
        command.issued = base::Time::now() - std::chrono::seconds(10);
        command.expires = command.issued + std::chrono::hours(1);
        fleet::BootProfile profile;
        profile.mac = "52:54:00:12:34:56";
        profile.hostname = "lab01";
        profile.kind = fleet::BootProfile::Kind::Ubuntu;
        profile.kernel = { "vmlinuz", std::string(64, '1') };
        profile.initrd = { "initrd", std::string(64, '2') };
        profile.iso = { "live.iso", std::string(64, '3') };
        profile.cmdline = "console=ttyS0";
        profile.config = "#cloud-config\nautoinstall:\n  version: 1\n";
        fleet::BootProfile bootProfile;
        bootProfile.mac = "52:54:00:12:34:57";
        bootProfile.hostname = "win01";
        bootProfile.kind = fleet::BootProfile::Kind::Windows;
        bootProfile.hypervisor = fleet::BootProfile::Hypervisor::Qemu;
        bootProfile.bcd = { "bcd", std::string(64, '4') };
        bootProfile.bootSdi = { "boot.sdi", std::string(64, '5') };
        bootProfile.bootWim = { "boot.wim", std::string(64, '6') };

        bootProfile.drivers =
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

        bootProfile.tools = { "tools.zip", std::string(64, '9') };
        bootProfile.config = "<unattend><DiskID>{{disk}}</DiskID></unattend>";

        fleet::BootProfile otherProfile = profile;
        otherProfile.mac = "52:54:00:12:34:58";
        otherProfile.hostname = "pve01";
        otherProfile.kind = fleet::BootProfile::Kind::Proxmox;
        otherProfile.iso = { "pve.iso", std::string(64, 'a') };
        otherProfile.agent = { "updraft-agent.deb", std::string(64, 'b') };
        otherProfile.config = "[global]\nfqdn = \"{{hostname}}.lan\"\n[first-boot]\nurl = \"{{first_boot_url}}\"\n";

        command.netboot.profiles = { profile, bootProfile, otherProfile };

        const std::string encoded = std::string(fleet::CommandCodec::encode(command));

        REQUIRE(fleet::CommandCodec::decode(std::string_view(encoded)));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(std::string_view(mutate(rng, encoded)));

            if (!decoded || decoded->action != fleet::CommandAction::Netboot)
            {
                continue;
            }

            for (const fleet::BootProfile& p : decoded->netboot.profiles)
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

            REQUIRE(fleet::CommandCodec::decode(std::string_view(fleet::CommandCodec::encode(*decoded))));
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
                http::ByteRange range;
                const auto kind = http::ByteRange::parse(mutate(rng, seed), size, &range);

                if (kind == http::ByteRange::Kind::Unsatisfiable)
                {
                    continue;
                }

                REQUIRE(range.length >= 1);
                REQUIRE(range.first + range.length <= size);

                if (kind == http::ByteRange::Kind::Whole)
                {
                    REQUIRE((range.first == 0 && range.length == size));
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
            const auto back = StepBack::parse(mutate(rng, good), &why);

            REQUIRE(bool(back) == why.empty());

            if (!back)
            {
                continue;
            }

            REQUIRE((PackagePolicy::validVersion(back->from) && PackagePolicy::validVersion(back->to) &&
                     back->from != back->to && !back->product.empty()));
            REQUIRE((back->issued < back->until &&
                     back->until - back->issued <= std::chrono::hours(24 * StepBack::kMaxDays)));
            REQUIRE(StepBack::parse(back->dump(), nullptr));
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
            const std::string text = mutate(rng, doc);
            if (text != doc)
            {
                REQUIRE_MESSAGE(!genuine(text, sig, kp.publicKey), "a mutated document must never verify");
            }
        }

        // Only the signature itself is judged here: a changed file that still holds the same one is still genuine.
        std::string why;
        const std::string good = Signatures::parse(sig, &why)->list.front().signature;
        for (int i = 0; i < 1500; ++i)
        {
            const std::string bad = mutate(rng, sig);
            const auto signatures = Signatures::parse(bad, &why);
            if (!signatures || signatures->list.empty() || signatures->list.front().signature != good)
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

                const auto otherCompiled = uds::compileSource(name, mutate(rng, seed), co);

                REQUIRE_MESSAGE(t.elapsed() < 2000, "compiler took >2s on a small input (algorithmic blow-up?)");

                if (otherCompiled.ok())
                {
                    ++compiled;
                }
                else
                {
                    ++refused;
                    REQUIRE(!otherCompiled.diagnostics.empty());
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
            const auto compiled = uds::compileFile(golden.filePath(name), co);

            if (name == "errors.uds")
            {
                continue;
            }

            REQUIRE_MESSAGE(compiled.ok(), (name).c_str());

            const std::string seed = compiled.program->dump();

            REQUIRE(uds::Program::parse(seed));

            for (int i = 0; i < 2000; ++i)
            {
                std::string why;
                const auto program = uds::Program::parse(mutate(rng, seed), &why);

                if (!program)
                {
                    ++refused;
                    REQUIRE(!why.empty());
                    continue;
                }

                ++accepted;

                const std::string text = program->dump();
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

            const auto result =
                pkg::Delta::apply(std::string(root + "/old"), std::string(root + "/m"), std::string(root + "/out"));
            if (result.ok())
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
            const std::string text = root + "/m.upkg";

            REQUIRE(writeFile(text, mutate(rng, seed)));

            std::string before; // sentinel files outside the destination must be untouched
            const std::string sandbox = root + "/out" + std::to_string(i);

            ::updraft::test::Dir().mkpath(sandbox);
            REQUIRE(writeFile(sandbox + "/../sentinel.txt", "safe"));
            pkg::Package::inspect((text));

            const auto ex = pkg::Package::extract((text), (sandbox + "/dest"));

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
            const std::string text = root + "/fake.exe";

            REQUIRE(writeFile(text, exe));
            pkg::Sfx::find(std::string(text));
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

            const auto options = setup::SetupOptions::parse(args);

            (void)(options);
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
            const auto parsed = base::Json::parse(mutate(rng, seed));
            const auto advice = parsed ? FleetAdvice::read(*parsed) : std::nullopt;

            refused += !advice;

            if (advice)
            {
                REQUIRE(FleetAdvice::read(advice->toJson()) == advice);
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
            const auto parsed = base::Json::parse(mutate(rng, ask));
            const auto request = parsed ? HelpRequest::read(*parsed) : std::nullopt;

            refused += !request;

            if (request)
            {
                REQUIRE((request->problem().empty() && HelpRequest::read(request->toJson()) == request));
            }

            const auto otherParsed = base::Json::parse(mutate(rng, states));
            if (const auto state = otherParsed ? HelpState::read(*otherParsed) : std::nullopt; state)
            {
                REQUIRE(state->size() <= HelpState::kMost);
            }

            HelpRequest made = *HelpRequest::read(*base::Json::parse(ask));
            made.problems = { HelpRequest::problemLine("2026-12-25T09:00:00Z", "x" + mutate(rng, ask)) };

            REQUIRE_MESSAGE(HelpRequest::read(made.toJson()), made.toJson().dump());
        }

        REQUIRE(refused > 0);
    }

private:
    static void haveValidVersions(const std::map<std::string, std::string>& channels)
    {
        for (const auto& [channel, version] : channels)
        {
            REQUIRE(PackagePolicy::validVersion(version));
        }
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
