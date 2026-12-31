#include "NetbootRig.h"

#include "support/TestLoop.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_work/BootServer.h"

#include <string>

using namespace updraft;
using namespace updraft::agent;

NetbootConfig NetbootRig::lab()
{
    NetbootConfig config;
    config.enabled = true;
    config.dhcp = NetbootConfig::Dhcp::None;
    config.interfaceName = kLoopback;
    config.address = "127.0.0.1";
    config.serveAs = "10.0.2.2";
    config.httpPort = 0;

    return config;
}

BootServer& NetbootRig::make(NetbootConfig c)
{
    c.workDir = state.filePath("netboot");

    BootServer::Options options;
    options.scope = base::AppPaths::Scope::User;
    options.downloadsDir = downloads.path();
    options.runDnsmasq = false;
    BootServer::Host host;

    host.chunk = [this](const std::string&, const ScriptChunk& ch)
    {
        lines.push_back(ch.data);
        lastSeq = ch.seq;
    };

    host.result = [this](const std::string&, const std::string& o_, const std::string& c_, const std::string&)
    {
        outcome = o_;
        code = c_;
    };

    host.save = [this](const std::string& p)
    {
        saved = p;
    };

    server = std::make_unique<BootServer>(test::TestLoop::loop(), c, options, host);
    return *server;
}

fleet::BootProfile NetbootRig::profile(const std::string& mac, const std::string& host) const
{
    fleet::BootProfile profile;
    profile.mac = mac;
    profile.hostname = host;
    profile.kind = fleet::BootProfile::Kind::Debian;
    profile.kernel = { "vmlinuz", sha(kernel) };
    profile.initrd = { "initrd.gz", sha(initrd) };
    profile.config =
        "d-i netcfg/get_hostname string {{hostname}}\nd-i preseed/late_command string wget -q -O- {{done_url}}\n";

    return profile;
}

std::string NetbootRig::output() const
{
    std::string text;

    for (const auto& l : lines)
    {
        text += l;
    }

    return text;
}
