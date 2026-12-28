#include "StandInAgent.h"

#include "Rig.h"
#include "support/Wait.h"
#include "updraft/boot_helper/BootHelper.h"

#include <string>

using namespace updraft;

StandInAgent::StandInAgent(const test::Rig& r)
{
    const auto name = [this](const std::string& n, const base::Json& p)
    {
        events.emplace_back(n, p);
    };

    client.onEvent(name);

    const auto onClosed = [this]
    {
        closed = true;
    };

    client.onClosed(onClosed);

    std::string why;

    REQUIRE_MESSAGE(client.connect(r.o.places.socket, &why), why);
}

ipc::Reply StandInAgent::call(const std::string& method, const base::Json& params)
{
    std::optional<ipc::Reply> reply;

    const auto body = [&](ipc::Reply r)
    {
        reply = std::move(r);
    };

    client.call(method, params, body);

    const auto done = [&]
    {
        return reply.has_value();
    };

    REQUIRE(test::Wait::waitFor(done, 10000));
    return *reply;
}
