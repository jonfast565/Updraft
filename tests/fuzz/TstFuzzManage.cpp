// Mutation fuzzing of what services and logs read from outside: the command, the session's messages and what a system's
// tools print. Fixed seeds; nothing may crash, hang or half-accept.
#include "FuzzSupport.h"
#include "support/Random.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/machine_care/LaunchdMachine.h"
#include "updraft/machine_care/SystemdMachine.h"
#include "updraft/manage/Limits.h"
#include "updraft/manage/Messages.h"
#include "updraft/manage/ProcessTable.h"
#include "updraft/manage/Wire.h"

using namespace updraft;
using namespace updraft::manage;

class TstFuzzManage
{
public:
    void commandsParseWholeOrNot()
    {
        test::Random rng(0x3A61);
        const std::string seed =
            R"({"v":1,"id":"cmd-1","account":"jon","serial":5,"issued":"2026-12-01T10:00:00Z","expires":"2026-12-02T10:00:00Z","action":"manage",
            "manage":{"scope":"view","session":"0123456789abcdef0123456789abcdef","minutes":30,"key":"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAE=","relay":"wss://f.example:8445"},
            "machines":["aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"]})";
        std::string why;

        REQUIRE_MESSAGE(fleet::CommandCodec::decode(seed, &why), why);

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(mutate(rng, seed), &why);

            if (!decoded)
            {
                REQUIRE(!why.empty());
                continue;
            }

            if (decoded->action != fleet::CommandAction::Manage)
            {
                continue;
            }

            REQUIRE((decoded->machines.size() == 1 && !decoded->allMachines));
            REQUIRE((fleet::SessionGrant::validSession(decoded->manage.session) &&
                     fleet::SessionGrant::validRelay(decoded->manage.relay)));
            REQUIRE((decoded->manage.minutes >= 1 && decoded->manage.minutes <= 480 &&
                     decoded->manage.viewerKey.size() == 32));
        }
    }

    // What is read is what was written, or nothing.
    void messagesReadWholeOrNot()
    {
        test::Random rng(0x3A62);
        using M = Messages;

        const std::vector<Wire::Any> seeds =
        {
            M::Ready{},
            M::Ping
            {
                1234
            },
            M::List
            {
                1,
                M::What::Processes
            },
            M::Act
            {
                2,
                ServiceOp::Restart,
                "ssh.service"
            },
            M::End
            {
                3,
                42,
                1000,
                true
            },
            M::ReadLog
            {
                4,
                { 60, LogLevel::Warning, "sshd", "failed", 200, true }
            },
            M::StopLog{},
            M::Ack
            {
                5000
            },
            M::Welcome
            {
                1800,
                true,
                "linux"
            },
            M::Services
            {
                1,
                {
                    { "ssh.service", "Secure Shell", ServiceState::Finished, AtStart::Fixed, 89, "own-service" },
                    { "b", "", {}, {}, 0, "" }
                }
            },
            M::Processes
            {
                1,
                99,
                8,
                { { 42, 1, 1000, 5, 4096, "anna", "sh", "sh -c x", "" } }
            },
            M::Sources
            {
                1,
                { "cron", "sshd" }
            },
            M::Lines
            {
                4,
                7,
                { { 5, LogLevel::Debug, "cron", "a line" } }
            },
            M::Done
            {
                4,
                "cut"
            },
            M::Pong
            {
                1
            },
            M::Bye
            {
                "expired"
            },
            M::Progress
            {
                4,
                1798229821214,
                1000
            },
            M::FinishLog
            {
                4
            }
        };

        for (const Wire::Any& m : seeds)
        {
            const std::string bytes = Wire::encode(m);
            const auto same = Wire::decode(bytes);

            REQUIRE(same);
            REQUIRE(Wire::encode(*same) == bytes);

            for (std::size_t n = 0; n < bytes.size(); ++n)
            {
                Wire::decode(bytes.substr(0, n));
            }

            for (int i = 0; i < kTextIters / 4; ++i)
            {
                const std::string changed = mutate(rng, bytes);
                if (const auto wire = Wire::decode(changed))
                {
                    REQUIRE(Wire::encode(*wire) == changed);
                }
            }
        }

        REQUIRE(!Wire::decode(""));
        REQUIRE(!Wire::decode(Wire::encode(M::Progress
        {
            1,
            1,
            1001
        })));
        REQUIRE(!Wire::decode(
            Wire::encode(M::Act
            {
                1,
                ServiceOp::Stop,
                "a\nb"
            }))); // a line break is in nothing that is shown
        REQUIRE(!Wire::decode(Wire::encode(M::ReadLog
        {
            1,
            { 0, LogLevel::Info, "", "", 200, true }
        })));
        REQUIRE(!Wire::decode(
            Wire::encode(M::ReadLog
            {
                1,
                { LogFilter::kMaxMinutes + 1, LogLevel::Info, "", "", 200, true }
            })));
    }

    void whatToolsPrintIsReadOrDropped()
    {
        test::Random rng(0x3A63);
        const std::string journal =
            R"({"PRIORITY":"4","MESSAGE":[104,105,255],"SYSLOG_IDENTIFIER":"cron","_SYSTEMD_UNIT":"cron.service","__REALTIME_TIMESTAMP":"1798229821214528","__CURSOR":"s=1"})";
        const std::string mac =
            R"({"timestamp":"2026-12-25 15:19:59.956007-0500","messageType":"Error","eventMessage":"no","processImagePath":"\/kernel","subsystem":""})";
        const std::string stat =
            "42 (a) b (c)) S 1 42 42 0 -1 4194560 7661 59179 0 1 21 16 57 24 20 0 1 0 3725 23724032 3158 18446744073709551615";

        REQUIRE((agent::SystemdMachine::entry(journal) && agent::LaunchdMachine::entry(mac) &&
                 manage::ProcessTable::fromStat(stat, 100, 4096)));

        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto entry = agent::SystemdMachine::entry(mutate(rng, journal)))
            {
                Limits::tidy(entry->line);
            }

            if (const auto entry = agent::LaunchdMachine::entry(mutate(rng, mac)))
            {
                Limits::tidy(entry->line);
            }

            if (const auto otherStat = manage::ProcessTable::fromStat(mutate(rng, stat), 100, 4096))
            {
                REQUIRE(otherStat->pid != 0);
            }
        }
    }

    // Whatever comes in: what goes out is one valid line of at most that length.
    void whatIsCutIsStillText()
    {
        test::Random rng(0x3A64);
        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string cut =
                Limits::cut(mutate(rng, "gr\xc3\xbc\xc3\x9f dich \xf0\x9f\x99\x82 und \xe2\x82\xac"), 12);

            REQUIRE((cut.size() <= 12 && Limits::cut(cut, 12) == cut));
        }
    }
};

UPDRAFT_CASE(TstFuzzManage, commandsParseWholeOrNot)
UPDRAFT_CASE(TstFuzzManage, messagesReadWholeOrNot)
UPDRAFT_CASE(TstFuzzManage, whatToolsPrintIsReadOrDropped)
UPDRAFT_CASE(TstFuzzManage, whatIsCutIsStillText)
