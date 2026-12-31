#include "BootHelperAgent.h"

#include "Rig.h"
#include "support/Net.h"
#include "updraft/agent_work/BootServer.h"

using namespace updraft;
using namespace updraft::agent;

BootHelperAgent::BootHelperAgent(const std::string& socket, bool withReactor)
{
    test::write(downloads.filePath("vmlinuz"), "kernel");
    test::write(downloads.filePath("initrd.gz"), "initrd");

    NetbootConfig config;
    std::string why;

    REQUIRE_MESSAGE(
        NetbootConfig::read(*base::Json::parse(R"({"enabled":true,"dhcp":"helper"})"), "/nowhere", &config, &why), why);

    BootServer::Options options;
    options.scope = base::AppPaths::Scope::User;
    options.downloadsDir = downloads.path();
    options.retry = std::chrono::milliseconds(100);
    options.reactor = withReactor ? &test::TestLoop::loop() : nullptr;
    options.helperSocket = socket;
    BootServer::Host host;

    host.log = [this](const std::string&, const std::string& m)
    {
        log.push_back(m);
    };

    host.chunk = [this](const std::string&, const ScriptChunk& ch)
    {
        lines.push_back(ch.data);
    };

    host.result = [this](const std::string&, const std::string&, const std::string& c_, const std::string&)
    {
        code = c_;
    };

    host.network = [this](const boot_net::BootNetwork& n)
    {
        named = n;
    };

    server = std::make_unique<BootServer>(test::TestLoop::loop(), config, options, host);
}

fleet::Netboot BootHelperAgent::plan(const std::string& host)
{
    fleet::BootProfile profile;
    profile.mac = "52:54:00:aa:bb:cc";
    profile.hostname = host;
    profile.kind = fleet::BootProfile::Kind::Debian;
    profile.kernel = { "vmlinuz", base::Crypto::sha256Hex("kernel") };
    profile.initrd = { "initrd.gz", base::Crypto::sha256Hex("initrd") };
    profile.config = "d-i {{hostname}} {{done_url}}\n";
    fleet::Netboot netboot;
    netboot.profiles = { profile };

    return netboot;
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
