#include "NetbootRig.h"

#include "support/TestLoop.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/BootServer.h"

#include <string>

using namespace updraft;
using namespace updraft::agent;

NetbootConfig NetbootRig::lab()
{
    NetbootConfig c;
    c.enabled = true;
    c.dhcp = NetbootConfig::Dhcp::None;
    c.interfaceName = kLoopback;
    c.address = "127.0.0.1";
    c.serveAs = "10.0.2.2";
    c.httpPort = 0;
    return c;
}

BootServer& NetbootRig::make(NetbootConfig c)
{
    c.workDir = state.filePath("netboot");
    BootServer::Options o;
    o.scope = base::AppPaths::Scope::User;
    o.downloadsDir = downloads.path();
    o.runDnsmasq = false;
    BootServer::Host h;
    h.chunk = [this](const std::string&, const ScriptChunk& ch)
    {
        lines.push_back(ch.data);
        lastSeq = ch.seq;
    };

    h.result = [this](const std::string&, const std::string& o_, const std::string& c_, const std::string&)
    {
        outcome = o_;
        code = c_;
    };

    h.save = [this](const std::string& p)
    {
        saved = p;
    };

    server = std::make_unique<BootServer>(test::TestLoop::loop(), c, o, h);
    return *server;
}

fleet::BootProfile NetbootRig::profile(const std::string& mac, const std::string& host) const
{
    fleet::BootProfile b;
    b.mac = mac;
    b.hostname = host;
    b.kind = fleet::BootProfile::Kind::Debian;
    b.kernel = { "vmlinuz", sha(kernel) };
    b.initrd = { "initrd.gz", sha(initrd) };
    b.config =
        "d-i netcfg/get_hostname string {{hostname}}\nd-i preseed/late_command string wget -q -O- {{done_url}}\n";
    return b;
}

std::string NetbootRig::output() const
{
    std::string s;

    for (const auto& l : lines)
    {
        s += l;
    }

    return s;
}
