// A machine finds its fleet server with nothing but a code, and again after the server has got another address.
#include "../agent/TestEngine.h"
#include "MovingAgent.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/FleetByCode.h"
#include "updraft/base/Text.h"
#include "updraft/io/Detours.h"
#include "updraft/io/ScopedHttpClient.h"

using namespace updraft;
using base::Crypto;
using base::Text;

class TstMovedServer
{
public:
    void aCodeIsEnough()
    {
        MovingAgent bench;

        REQUIRE(!bench.find("nonsense"));
        UPDRAFT_COMPARE(bench.searches.load(), 0);
        REQUIRE(!bench.find(EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), bench.sam)->text()));
        REQUIRE(Text::contains(bench.why, "no fleet server"));

        // whoever made the code meant another fleet
        REQUIRE(!bench.find(bench.codeFor("another root").text()));
        REQUIRE_MESSAGE(Text::contains(bench.why, "another fleet"), bench.why);
        bench.join();
    }

    void aMovedServerIsFoundAndRemembered()
    {
        MovingAgent bench;
        const AgentConfig config = bench.join();
        const std::string before = bench.kept();

        REQUIRE(!before.empty());
        bench.searches = 0;
        bench.move();

        {
            agenttest::TestEngine engine(config);

            engine.machine().seek = bench.seek();

            REQUIRE_MESSAGE(engine.start(&bench.why), bench.why);
            UPDRAFT_TRY_COMPARE(bench.kept() != before, true, 8000);
            REQUIRE(bench.searches > 0);
            REQUIRE(io::Detours::forUrl(config.report.url));
            UPDRAFT_COMPARE(io::Detours::forUrl(config.report.url)->url, bench.s->base() + "/v1/report");
        }

        REQUIRE(!io::Detours::forUrl(config.report.url));

        // The next time it goes there without asking anybody.
        bench.searches = 0;

        agenttest::TestEngine engine(config);

        engine.machine().seek = bench.seek();

        REQUIRE_MESSAGE(engine.start(&bench.why), bench.why);
        REQUIRE(io::Detours::forUrl(config.report.url));
        test::Wait::wait(800);
        UPDRAFT_COMPARE(bench.searches.load(), 0);
    }

    void theOwnerCanSwitchItOff()
    {
        MovingAgent bench;
        AgentConfig config = bench.join();
        const std::string before = bench.kept();

        bench.move();
        bench.searches = 0;
        config.report.find = false;

        agenttest::TestEngine engine(config);

        engine.machine().seek = bench.seek();

        REQUIRE_MESSAGE(engine.start(&bench.why), bench.why);
        test::Wait::wait(1000);
        UPDRAFT_COMPARE(bench.searches.load(), 0);
        UPDRAFT_COMPARE(bench.kept(), before);
    }
};

UPDRAFT_CASE(TstMovedServer, aCodeIsEnough)
UPDRAFT_CASE(TstMovedServer, aMovedServerIsFoundAndRemembered)
UPDRAFT_CASE(TstMovedServer, theOwnerCanSwitchItOff)
