// Mutation fuzzing of what a terminal reads from outside: its command and the session's messages. Fixed seeds; nothing
// may crash, hang or half-accept. What a program prints is fuzzed in tst_terminal_screen.
#include "FuzzSupport.h"
#include "support/Random.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/terminal/Messages.h"
#include "updraft/terminal/Wire.h"

using namespace updraft;
using namespace updraft::terminal;

class TstFuzzTerminal
{
public:
    void commandsParseWholeOrNot()
    {
        test::Random rng(0x7E51);
        const std::string seed =
            R"({"v":1,"id":"cmd-1","account":"jon","serial":5,"issued":"2026-12-01T10:00:00Z","expires":"2026-12-02T10:00:00Z","action":"terminal",
            "terminal":{"session":"0123456789abcdef0123456789abcdef","minutes":30,"key":"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAE=","relay":"wss://f.example:8445"},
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

            if (decoded->action != fleet::CommandAction::Terminal)
            {
                continue;
            }

            REQUIRE((decoded->machines.size() == 1 && !decoded->allMachines));
            REQUIRE((fleet::SessionGrant::validSession(decoded->terminal.session) &&
                     fleet::SessionGrant::validRelay(decoded->terminal.relay)));
            REQUIRE((decoded->terminal.minutes >= 1 && decoded->terminal.minutes <= 480 &&
                     decoded->terminal.viewerKey.size() == 32));
        }
    }

    // What is read is what was written, or nothing.
    void messagesReadWholeOrNot()
    {
        test::Random rng(0x7E52);

        const std::vector<Wire::Any> seeds =
        {
            Messages::Ready
            {
                80,
                24
            },
            Messages::Resize
            {
                100,
                30
            },
            Messages::Input
            {
                "ls\r"
            },
            Messages::Ping
            {
                1234
            },
            Messages::Welcome
            {
                1800,
                "root",
                "/bin/bash"
            },
            Messages::Output
            {
                "hello\r\n"
            },
            Messages::Pong
            {
                1234
            },
            Messages::Exit
            {
                -1
            },
            Messages::Ack
            {
                5000
            },
            Messages::Bye
            {
                "expired"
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
    }
};

UPDRAFT_CASE(TstFuzzTerminal, commandsParseWholeOrNot)
UPDRAFT_CASE(TstFuzzTerminal, messagesReadWholeOrNot)
