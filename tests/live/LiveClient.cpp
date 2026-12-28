#include "LiveClient.h"

#include "updraft/live/Line.h"

#include <cmath>
#include <cstring>

using namespace updraft;
using namespace updraft::live;
using namespace std::chrono_literals;

LiveClient::LiveClient(const std::string& url, std::vector<Transport> transports, std::string token,
                       std::string machine)
{
    options.url = url;
    options.token = std::move(token);
    options.transports = std::move(transports);
    options.greeting = 500ms;
    options.retry = 30ms;
    options.longestRetry = 200ms;
    options.healthy = 100ms;
    about = std::move(machine);
}

void LiveClient::start(std::vector<std::string> topics)
{
    Line::Hooks hooks;

    hooks.about = [this]
    {
        base::Json::Object object;

        if (!about.empty())
        {
            object["machine"] = about;
        }

        return object;
    };

    hooks.news = [this](const Topics& t, Line::Ms after)
    {
        for (const auto& [topic, version] : t)
        {
            got[topic] = version;
            ++heard;
        }

        waits.push_back(int(after.count()));
    };

    hooks.changed = [this](bool up)
    {
        if (!up)
        {
            ++breaks;
        }
    };

    hooks.refused = [this](int s)
    {
        refused = s;
    };

    line = std::make_unique<Line>(loop, http, options, std::move(hooks));
    line->watch(topics);
    line->start();
}

bool LiveClient::until(const std::function<bool()>& f, std::chrono::milliseconds most)
{
    const auto end = std::chrono::steady_clock::now() + most;
    while (!f() && std::chrono::steady_clock::now() < end)
    {
        run(5ms);
    }

    return f();
}

void LiveClient::run(std::chrono::milliseconds time)
{
    const auto callback = [this]
    {
        loop.stop();
    };

    loop.after(time, callback);
    loop.run();
}
