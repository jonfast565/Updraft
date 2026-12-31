#include "WakeAgent.h"

#include "updraft/agent_config/WakeLine.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <cmath>

using namespace updraft;
using namespace updraft::agent;

WakeAgent::WakeAgent()
{
    WakeLine::Settings settings
    {
        "http://127.0.0.1/v1/live",
        "test",
        [](const std::string& m, const std::string& u, const std::string& b)
        {
            return m + " " + u + " " + std::to_string(b.size());
        },
        { live::Transport::Poll }
    };

    settings.retry = std::chrono::milliseconds(40);
    settings.longestRetry = std::chrono::milliseconds(400);

    const auto seenSerial = [this]
    {
        base::Json::Object object;
        object["after"] = std::int64_t(serial);

        return object;
    };

    const auto onWake = [this](std::optional<WakeLine::Clock::time_point> check)
    {
        ++wakes;
        checks += check.has_value();
    };

    line = std::make_unique<WakeLine>(loop, std::unique_ptr<io::HttpClient>(http), settings,
                                      WakeLine::Hooks
                                      {
                                          seenSerial,
                                          {},
                                          onWake
                                      });
}

void WakeAgent::run(int ms)
{
    const auto callback = [this]
    {
        loop.stop();
    };

    loop.after(std::chrono::milliseconds(ms), callback);
    loop.run();
}
