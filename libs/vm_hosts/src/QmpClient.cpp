#include "updraft/vm_hosts/QmpClient.h"

#include "Wire.h"

#ifndef _WIN32
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace updraft::vm_hosts
{

using base::Json;

bool QmpClient::read(std::string_view line, Answer* out)
{
    const auto said = Json::parse(line);

    if (!said || !said->isObject())
    {
        return false;
    }

    if (said->contains("return"))
    {
        *out =
        {
            Answer::Said,
            (*said)["return"],
            {}
        };

        return true;
    }

    if (!said->contains("error"))
    {
        return false;
    }

    const std::string why = (*said)["error"]["desc"].asString();
    *out =
    {
        Answer::Said,
        {},
        why.empty() ? "QEMU refused" : why
    };

    return true;
}

#ifdef _WIN32
bool QmpClient::fits(const std::string&)
{
    return false;
}

QmpClient::Answer QmpClient::ask(const std::string&, const std::string&, const Json&)
{
    return { Answer::Silent, {}, "not on Windows" };
}

#else
bool QmpClient::fits(const std::string& socket)
{
    return socket.size() < sizeof(sockaddr_un{}.sun_path);
}

QmpClient::Answer QmpClient::ask(const std::string& socket, const std::string& command, const Json& arguments)
{
    if (!fits(socket))
    {
        return { Answer::Silent, {}, "the control socket's path is too long" };
    }

    Wire wire;

    if (const int why = wire.open(socket); why != 0)
    {
        return { why == ENOENT || why == ECONNREFUSED ? Answer::Gone : Answer::Silent, {}, std::strerror(why) };
    }

    Answer hello;
    Answer out;

    if (!wire.send("{\"execute\":\"qmp_capabilities\"}\n") || !wire.answer(&hello) || !hello.error.empty())
    {
        return { Answer::Silent, {}, "QEMU did not answer" };
    }

    Json ask = Json().set("execute", command);

    if (arguments.isObject())
    {
        ask.set("arguments", arguments);
    }

    if (!wire.send(ask.dump() + "\n") || !wire.answer(&out))
    {
        return { Answer::Silent, {}, "QEMU did not answer" };
    }

    return out;
}

#endif

} // namespace updraft::vm_hosts
