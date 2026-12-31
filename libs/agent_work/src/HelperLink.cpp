#include "updraft/agent_work/HelperLink.h"

#include "updraft/boot_net/HelperWire.h"

#include <algorithm>

namespace updraft::agent
{

using boot_net::HelperWire;
using boot_net::Problem;

namespace
{

constexpr const char* kCode = "boot-helper";
constexpr std::chrono::milliseconds kSoon =
    std::chrono::seconds(3); // after a line that was up: the helper is most likely starting again

} // namespace

HelperLink::HelperLink(io::Reactor& reactor, std::string socket, std::chrono::milliseconds retry, Events events)
    : m_reactor(reactor),
      m_socket(std::move(socket)),
      m_every(retry),
      m_events(std::move(events)),
      m_retry(reactor)
{
    const auto callback = [this]
    {
        connect();
    };

    m_retry.setCallback(callback);
}

void HelperLink::setHosts(std::vector<boot_net::BootHost> hosts)
{
    m_hosts = std::move(hosts);

    if (m_known)
    {
        serve();
    }
}

void HelperLink::connect()
{
    m_client = std::make_unique<ipc::AsyncClient>(m_reactor);

    const auto onClosed = [this]
    {
        failed({ kCode, "the boot helper hung up: it has stopped, or was set up for another account" });
    };

    m_client->onClosed(onClosed);

    const auto onHelperEvent = [this](const std::string& name, const base::Json& params)
    {
        onEvent(name, params);
    };

    m_client->onEvent(onHelperEvent);

    std::string why;
    if (!m_client->connect(m_socket, &why))
    {
        return failed({ kCode, "no boot helper (sudo updraft-boot-helper install): " + why });
    }

    const auto body = [this](const ipc::Reply& r)
    {
        onNetwork(r);
    };

    m_client->call("network", base::Json::Object(), body);
}

void HelperLink::onNetwork(const ipc::Reply& reply)
{
    if (!m_client->connected())
    {
        return; // onClosed says so
    }

    boot_net::BootNetwork network;

    std::string why = reply.error;
    if (reply.failed() || !HelperWire::readNetwork(reply.result, &network, &why))
    {
        return failed({ kCode, why });
    }

    if (const Problem problem = m_events.network(network))
    {
        return failed(problem);
    }

    m_known = true;
    serve();
}

void HelperLink::serve()
{
    const auto body = [this](const ipc::Reply& r)
    {
        onServed(r);
    };

    m_client->call("serve", HelperWire::hosts(m_hosts), body);
}

void HelperLink::onServed(const ipc::Reply& reply)
{
    if (!m_client->connected())
    {
        return;
    }

    if (reply.failed())
    {
        return failed({ kCode, reply.error });
    }

    if (const Problem problem = problemIn(reply.result))
    {
        return failed(problem);
    }

    if (!std::exchange(m_running, true))
    {
        m_events.running();
    }
}

void HelperLink::onEvent(const std::string& name, const base::Json& params)
{
    if (name == "stopped")
    {
        m_running = false; // it was given up, not just interrupted: no hurry to try again
        return failed(problemIn(params));
    }

    if (name != "lease")
    {
        return;
    }

    if (const auto lease = HelperWire::readLease(params))
    {
        m_events.lease(*lease);
    }
}

// Also hangs up, so that the next try starts from nothing.
void HelperLink::failed(const Problem& problem)
{
    const bool wasRunning = std::exchange(m_running, false);

    m_known = false;
    m_client.reset();
    m_retry.start(wasRunning ? std::min(kSoon, m_every) : m_every);
    m_events.problem(problem ? problem : Problem{ kCode, "the boot helper stopped dnsmasq" });
}

// Its code goes into the command's result, so only those that can be meant are taken.
Problem HelperLink::problemIn(const base::Json& answer)
{
    if (!answer["problem"].isString())
    {
        return {};
    }

    const std::string code = answer["problem"].asString();
    const bool known = code == "interface" || code == "dnsmasq" || code == "file" || code == "io";

    return { known ? code : kCode, "the boot helper: " + answer["detail"].asString() };
}

} // namespace updraft::agent
