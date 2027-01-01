// The fleet server's settings file: every key read, anything else refused with a reason, paths beside the file, and a
// first file made private with fresh tokens and never overwritten.
#include "../../libs/fleet_server/src/ServerConfig.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"

#include <string>

using updraft::base::Fs;

class TstServerConfig
{
    ::updraft::test::TempDir m_dir;

public:
    void readsEveryKeyAndResolvesPathsBesideTheFile()
    {
        FleetServer::Options options;
        std::string why;
        const std::string text = R"({"bind":"0.0.0.0","port":9443,"data":"fleet.sqlite","db_url":"",)"
                                 R"("tls":"/etc/c.pem","tls_key":"k.pem"})";

        REQUIRE_MESSAGE(ServerConfig::parse(text, "/srv/fleet", &options, &why), why.c_str());
        UPDRAFT_COMPARE(options.http.bindAddress, std::string("0.0.0.0"));
        UPDRAFT_COMPARE(int(options.http.port), 9443);
        UPDRAFT_COMPARE(options.dataFile, std::string("/srv/fleet/fleet.sqlite"));
        UPDRAFT_COMPARE(options.http.tlsCert, std::string("/etc/c.pem"));
        UPDRAFT_COMPARE(options.http.tlsKey, std::string("/srv/fleet/k.pem"));
    }

    void readsWhatItApprovesAs()
    {
        FleetServer::Options options;
        std::string why;

        REQUIRE_MESSAGE(ServerConfig::parse(R"({"approver":{"account":"server-berlin","keys":"signer"}})", "/srv/fleet",
                                            &options, &why),
                        why.c_str());
        UPDRAFT_COMPARE(options.approver.account, std::string("server-berlin"));
        UPDRAFT_COMPARE(options.approver.keys, std::string("/srv/fleet/signer"));

        for (const char* bad :
        {
            R"({"approver":"server-berlin"})", R"({"approver":{"account":"server-berlin"}})",
            R"({"approver":{"account":1,"keys":"k"}})", R"({"approver":{"account":"a","keys":"k","may":["release"]}})"
        })
        {
            FleetServer::Options fresh;

            REQUIRE_MESSAGE(!ServerConfig::parse(bad, "/d", &fresh, &why), bad);
            REQUIRE_MESSAGE(::updraft::base::Text::contains(why, "'approver' takes"), why.c_str());
        }
    }

    void readsHowItIsFound()
    {
        FleetServer::Options options;
        std::string why;

        REQUIRE_MESSAGE(ServerConfig::parse(R"({"find":true,"find_port":9000,"find_url":"https://fleet.example.com"})",
                                            "/d", &options, &why),
                        why);
        REQUIRE((options.find.on && options.find.port == 9000 && options.find.url == "https://fleet.example.com"));
        REQUIRE((ServerConfig::parse(R"({"find":false})", "/d", &options, &why) && !options.find.on));

        for (const char* bad : { R"({"find":"yes"})", R"({"find_port":70000})", R"({"find_url":1})" })
        {
            REQUIRE_MESSAGE(!ServerConfig::parse(bad, "/d", &options, &why), bad);
        }
    }

    // Ageing out and the record take the command line's names and limits, the 30 days staged rollouts need included.
    void readsTheHousekeepingKeys()
    {
        FleetServer::Options options;
        std::string why;

        REQUIRE_MESSAGE(
            ServerConfig::parse(
                R"({"keep_output_days":30,"max_output_mib":"10","keep_reports_days":0,"keep_commands_days":90,"syslog":true,)"
                R"("webhook":"https://hooks.example.com/x"})",
                "/d", &options, &why),
            why.c_str());
        UPDRAFT_COMPARE(*options.retention.outputDays, 30);
        UPDRAFT_COMPARE(*options.retention.outputCapBytes, std::int64_t(10) * 1024 * 1024);
        UPDRAFT_COMPARE(*options.retention.reportsDays, 0);
        UPDRAFT_COMPARE(*options.retention.commandsDays, 90);
        REQUIRE(options.auditExport.syslog);

        const std::pair<const char*, const char*> bad[] =
        {
            {
                R"({"keep_commands_days":7})",
                "staged rollout"
            },
            {
                R"({"keep-output-days":7})",
                "unknown key"
            },
            {
                R"({"keep_output_days":1.5})",
                "'keep_output_days'"
            },
            {
                R"({"syslog":"yes"})",
                "true or false"
            },
            {
                R"({"webhook_secret_file":"missing"})",
                "cannot read"
            },
            {
                R"({"metrics_token_file":"missing"})",
                "metrics-token-file"
            }
        };

        for (const auto& [text, reason] : bad)
        {
            FleetServer::Options fresh;

            why.clear();
            REQUIRE_MESSAGE(!ServerConfig::parse(text, "/d", &fresh, &why), text);
            REQUIRE_MESSAGE(::updraft::base::Text::contains(why, reason), why.c_str());
        }
    }

    // 0.28.0 and 0.29.0 wrote it into every file: an update must not stop a server because of it.
    void aRetiredKeyIsNoReasonNotToStart()
    {
        FleetServer::Options options;
        std::string why;

        REQUIRE_MESSAGE(ServerConfig::parse(R"({"admin_token":"A","port":8449})", "/d", &options, &why), why);
        UPDRAFT_COMPARE(int(options.http.port), 8449);
    }

    void refusesTheWholeFileWithAReason()
    {
        const std::pair<const char*, const char*> bad[] =
        {
            {
                "[]",
                "JSON object"
            },
            {
                "{",
                "not JSON"
            },
            {
                R"({"github_api":7})",
                "github_api"
            },
            {
                R"({"admin_tokens":"A"})",
                "unknown key 'admin_tokens'"
            },
            {
                R"({"port":"8444"})",
                "'port'"
            },
            {
                R"({"port":70000})",
                "'port'"
            },
            {
                R"({"port":1.5})",
                "'port'"
            },
            {
                R"({"tls":"c.pem"})",
                "tls and tls_key go together"
            },
        };

        for (const auto& [text, reason] : bad)
        {
            FleetServer::Options options;
            options.dataFile = "kept";
            std::string why;

            REQUIRE_MESSAGE(!ServerConfig::parse(text, "/d", &options, &why), text);
            REQUIRE_MESSAGE(::updraft::base::Text::contains(why, reason), why.c_str());
            UPDRAFT_COMPARE(options.dataFile, std::string("kept")); // nothing applied from a refused file
        }
    }

    void firstConfigIsPrivateAndIsKept()
    {
        const std::string dir = m_dir.path() + "/Updraft Fleet Server";
        const std::string file = dir + "/server.json";
        std::string why;

        REQUIRE_MESSAGE(ServerConfig::createIfMissing(file, &why), why.c_str());
        REQUIRE(::updraft::base::TrustedPath::isPrivate(dir));

        FleetServer::Options options;

        REQUIRE_MESSAGE(ServerConfig::load(file, &options, &why), why.c_str());
        UPDRAFT_COMPARE(options.http.bindAddress, std::string("127.0.0.1")); // nothing reachable from the network yet
        UPDRAFT_COMPARE(options.dataFile, Fs::cleanPath(Fs::absolutePath(dir) + "/fleet.sqlite"));

        const auto before = Fs::readFile(file, 1 << 16);

        REQUIRE(!::updraft::base::Text::contains(*before, "token")); // people sign in with an account

        REQUIRE_MESSAGE(ServerConfig::createIfMissing(file, &why), why.c_str());
        UPDRAFT_COMPARE(*Fs::readFile(file, 1 << 16), *before); // an existing file is never replaced
    }
};

UPDRAFT_CASE(TstServerConfig, readsEveryKeyAndResolvesPathsBesideTheFile)
UPDRAFT_CASE(TstServerConfig, readsWhatItApprovesAs)
UPDRAFT_CASE(TstServerConfig, readsHowItIsFound)
UPDRAFT_CASE(TstServerConfig, readsTheHousekeepingKeys)
UPDRAFT_CASE(TstServerConfig, aRetiredKeyIsNoReasonNotToStart)
UPDRAFT_CASE(TstServerConfig, refusesTheWholeFileWithAReason)
UPDRAFT_CASE(TstServerConfig, firstConfigIsPrivateAndIsKept)
