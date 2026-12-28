#include "updraft/boot_helper/BootHelper.h"

#include "updraft/boot_net/HelperWire.h"
#include "updraft/boot_net/Ipv4.h"

#include <utility>

namespace updraft::boot_helper
{

using base::Json;
using boot_net::HelperWire;
using boot_net::Problem;
using ipc::Reply;

Json BootHelper::worded(const Problem& p)
{
    Json object = Json::Object();

    return p ? object.set("problem", p.code).set("detail", p.detail) : object;
}

BootHelper::BootHelper(io::Reactor& reactor, Options options, Log log)
    : m_reactor(reactor),
      m_o(std::move(options)),
      m_log(
          [log = std::move(log), last = std::string()](const std::string& line) mutable
          {
              if (std::exchange(last, line) != line)
              {
                  log(line);
              }
          }),
      m_server(reactor,
               [this](const std::string& method, const Json& params)
               {
                   return answer(method, params);
               })
{
    if (m_o.peers)
    {
        m_server.setPeerLookup(m_o.peers);
    }

    // Nobody but the config's account can reach the socket, and who connects is asked of the system once more.
    m_server.setOwner(m_o.config.uid);

    auto admission = [uid = m_o.config.uid](const ipc::Peer& p)
    {
        return p.known && p.uid == uid ? std::string() : std::string("not this account's");
    };

    m_server.setAdmission(std::move(admission), 1, 1);

    const auto gone = [this]
    {
        end("its agent is gone");
    };

    m_server.setGone(gone);
}

BootHelper::~BootHelper()
{
    *m_alive = false;
}

bool BootHelper::start(std::string* why)
{
    if (!m_server.listen(m_o.places.socket, false, why))
    {
        return false;
    }

    m_log("ready on " + m_o.config.network.interfaceName + " for " + m_o.config.user);
    return true;
}

Reply BootHelper::answer(const std::string& method, const Json& params)
{
    if (method == "serve")
    {
        return serve(params);
    }

    if (params.isObject() && !params.object().empty())
    {
        return Reply::fail(method + " takes nothing");
    }

    if (method == "network")
    {
        return Reply::ok(HelperWire::network(m_o.config.network));
    }

    if (method != "stop")
    {
        return Reply::fail("unknown method");
    }

    end("its agent asked for that");
    return Reply::ok();
}

Reply BootHelper::serve(const Json& params)
{
    std::vector<boot_net::BootHost> hosts;

    std::string why;
    if (!HelperWire::readHosts(params, &hosts, &why))
    {
        return Reply::fail(why);
    }

    if (m_runner)
    {
        m_runner->setHosts(hosts);
        return Reply::ok();
    }

    const Problem problem = begin(hosts);

    if (problem)
    {
        m_runner.reset();
    }

    m_log(problem ? "dnsmasq does not run: " + problem.detail : "dnsmasq runs on " + m_o.config.network.interfaceName);
    return Reply::ok(worded(problem));
}

Problem BootHelper::begin(const std::vector<boot_net::BootHost>& hosts)
{
    const boot_net::BootNetwork& network = m_o.config.network;

    if (!boot_net::Ipv4::onInterface(network.interfaceName, network.address))
    {
        return { "interface", network.interfaceName + " does not carry " + network.address };
    }

    ++m_run;

    // No program is named here: a named one would run even when other people can change it.
    m_runner = std::make_unique<boot_net::DnsmasqRunner>(
        boot_net::DnsmasqRunner::Options
        {
            network,
            m_o.places.work,
            m_o.places.files(),
            {},
            m_o.programs,
            m_o.pause,
            m_o.settle
        },
        events());

    const Problem problem = m_runner->prepare(hosts);

    return problem ? problem : m_runner->run();
}

// They come on a thread of the runner's: here they are said on the reactor's, unless that dnsmasq has been ended since.
boot_net::DnsmasqRunner::Events BootHelper::events()
{
    const auto post = [this, alive = m_alive, run = m_run](std::function<void()> what)
    {
        auto path = [this, alive, run, what = std::move(what)]
        {
            if (*alive && m_runner && run == m_run)
            {
                what();
            }
        };

        m_reactor.post(std::move(path));
    };

    boot_net::DnsmasqRunner::Events events;

    events.lease = [this, post](const boot_net::DhcpLease& l)
    {
        auto path = [this, l]
        {
            m_server.broadcast("lease", HelperWire::lease(l));
        };

        post(std::move(path));
    };

    events.gaveUp = [this, post](const Problem& p)
    {
        auto path = [this, p]
        {
            end(p.detail);
            m_server.broadcast("stopped", worded(p));
        };

        post(std::move(path));
    };

    return events;
}

void BootHelper::end(const std::string& why)
{
    if (!m_runner)
    {
        return;
    }

    m_runner.reset();
    m_log("dnsmasq ended: " + why);
}

} // namespace updraft::boot_helper
