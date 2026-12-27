#include "BootHelperAgent.h"

#include "Rig.h"
#include "support/Net.h"
#include "updraft/agent/BootServer.h"

using namespace updraft;
using namespace updraft::agent;

BootHelperAgent::BootHelperAgent(const std::string& socket, bool withReactor)
{
    test::write(downloads.filePath("vmlinuz"), "kernel");
    test::write(downloads.filePath("initrd.gz"), "initrd");
    NetbootConfig c;
    std::string why;
    REQUIRE_MESSAGE(
        NetbootConfig::read(*base::Json::parse(R"({"enabled":true,"dhcp":"helper"})"), "/nowhere", &c, &why), why);
    BootServer::Options o;
    o.scope = base::AppPaths::Scope::User;
    o.downloadsDir = downloads.path();
    o.retry = std::chrono::milliseconds(100);
    o.reactor = withReactor ? &test::TestLoop::loop() : nullptr;
    o.helperSocket = socket;
    BootServer::Host h;
    h.log = [this](const std::string&, const std::string& m)
    {
        log.push_back(m);
    };

    h.chunk = [this](const std::string&, const ScriptChunk& ch)
    {
        lines.push_back(ch.data);
    };

    h.result = [this](const std::string&, const std::string&, const std::string& c_, const std::string&)
    {
        code = c_;
    };

    h.network = [this](const boot_net::BootNetwork& n)
    {
        named = n;
    };

    server = std::make_unique<BootServer>(test::TestLoop::loop(), c, o, h);
}

fleet::Netboot BootHelperAgent::plan(const std::string& host)
{
    fleet::BootProfile b;
    b.mac = "52:54:00:aa:bb:cc";
    b.hostname = host;
    b.kind = fleet::BootProfile::Kind::Debian;
    b.kernel = { "vmlinuz", base::Crypto::sha256Hex("kernel") };
    b.initrd = { "initrd.gz", base::Crypto::sha256Hex("initrd") };
    b.config = "d-i {{hostname}} {{done_url}}\n";
    fleet::Netboot n;
    n.profiles = { b };
    return n;
}

bool BootHelperAgent::answers() const
{
    std::string error;
    const auto fd = test::Net::connect("127.0.0.1", server->port(), &error);

    if (fd == test::Net::invalid)
    {
        return false;
    }

    test::Net::close(fd);
    return true;
}
