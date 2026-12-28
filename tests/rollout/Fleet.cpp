#include "Fleet.h"

#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Publisher.h"
#include "support/Answered.h"
#include "support/Process.h"
#include "support/Test.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "support/Vouching.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"

using namespace updraft;

Fleet::Fleet(const Publisher& pub)
    : m_pub(pub)
{
    FleetServer::Options options;
    options.http.port = 0;
    options.adminToken = "admin";

    m_server = std::make_unique<FleetServer>(options);

    std::string why;

    REQUIRE_MESSAGE(m_server->start(&why), why.c_str());
    updraft::test::TestMachines::of(*m_server);
}

void Fleet::add(int count, const std::vector<std::string>& groups)
{
    for (int i = 0; i < count; ++i)
    {
        const std::string raw = "raw-" + std::to_string(m_machines.size());

        m_machines.push_back({ raw, base::Crypto::sha256Hex(raw).substr(0, 32), "2.0.0", groups, {} });
        state(m_machines.back());
        test::Vouching::by(m_pub.fleet, m_pub.pat, *m_server, m_machines.back().hash);
    }
}

int Fleet::pollPolicy(const std::string& file, const std::string& outcome)
{
    const std::string json = *base::Fs::readFile(file, 1 << 20);
    const std::string sig = *base::Fs::readFile(file + ".sig", 4096);

    REQUIRE(m_pub.trust.verifyPolicy(json, sig, "0", base::Time::now()).empty());

    const auto policy = Policy::fromJson(json);
    int installed = 0;

    for (Machine& m : m_machines)
    {
        ResolveContext context;
        context.product = "acme-app";
        context.machineId = m.raw;
        context.hostGroups = m.groups;
        context.installed = base::Version::parse(m.version);
        const Resolution resolution = policy->resolve(context);

        if (resolution.action != Resolution::Action::Upgrade && resolution.action != Resolution::Action::Downgrade)
        {
            continue;
        }

        const std::string kind = resolution.action == Resolution::Action::Upgrade ? "update" : "rollback";
        const std::string from = m.version;

        if (outcome == "succeeded")
        {
            m.version = resolution.target->toString();
        }

        report(base::Json()
                   .set("machine", m.hash)
                   .set("product", "acme-app")
                   .set("from", from)
                   .set("version", resolution.target->toString())
                   .set("kind", kind)
                   .set("channel", "stable")
                   .set("outcome", outcome)
                   .set("error_code", outcome == "succeeded" ? "" : "health"));
        state(m);
        ++installed;
    }

    return installed;
}

std::vector<std::string> Fleet::pollCommands(const std::string& outcome)
{
    std::vector<std::string> ran;

    for (Machine& m : m_machines)
    {
        base::Json after = base::Json::Object{};

        for (const auto& [account, serial] : m.serials)
        {
            after.set(account, serial);
        }

        const base::Json reply = post(
            base::Json().set("reports", base::Json::Array{}).set("machine", m.hash).set("after", std::move(after)));
        for (const base::Json& envelope : reply["commands"].array())
        {
            const auto verified = fleet::CommandVerifier::verify(
                envelope.dump(), m_pub.trust, { m.hash, m.groups, base::Time::now(), m.serials, {} });

            REQUIRE_MESSAGE(verified.command, verified.error.c_str());
            m.serials[verified.command->account] = verified.command->serial;
            REQUIRE(!verified.command->inClear());

            std::string why;
            const auto script = sealed_script::ScriptSealer::open(
                *verified.command, test::TestMachines::secretOf(*m_server, m.hash), &why);

            REQUIRE_MESSAGE(script, why);
            UPDRAFT_COMPARE(script->body, std::string("echo hi\n"));
            ran.push_back(m.hash);
            report(base::Json()
                       .set("type", "command_result")
                       .set("machine", m.hash)
                       .set("command", verified.command->id)
                       .set("outcome", outcome)
                       .set("code", outcome == "applied" ? "" : "exit")
                       .set("final", true)
                       .set("exit_code", outcome == "applied" ? 0 : 1)
                       .set("timed_out", false)
                       .set("bytes", 0)
                       .set("truncated", false)
                       .set("checks", base::Json::Array{}));
        }
    }

    return ran;
}

std::pair<int, std::string> Fleet::ctl(std::vector<std::string> args, const std::string& dir, bool yes) const
{
    args.insert(args.begin(), { "fleet", "rollout" });
    args.insert(args.end(), { "--dir", dir, "--token-file", ::updraft::test::tokenFile("admin") });

    test::Process process;
    base::Environment env = base::Environment::system();

    m_pub.fleet.tell(dir.substr(0, dir.rfind('/')), &env);
    process.setProcessEnvironment(env);

    const test::Answered::Call call =
        yes ? test::Answered::yes(UPDRAFTCTL_EXE, args) : test::Answered::Call{ UPDRAFTCTL_EXE, args };

    process.start(call.program, call.args);
    REQUIRE(process.waitForFinished(60000));
    return { process.exitCode(), std::string(process.readAllStandardOutput() + process.readAllStandardError()) };
}

void Fleet::state(const Machine& m) const
{
    base::Json groups = base::Json::Array{};
    base::Json products = base::Json::Array{};

    for (const std::string& g : m.groups)
    {
        groups.push(g);
    }

    products.push(base::Json()
                      .set("product", "acme-app")
                      .set("installed", m.version)
                      .set("channel", "stable")
                      .set("install_mode", "auto"));
    report(base::Json()
               .set("type", "state")
               .set("machine", m.hash)
               .set("host_groups", std::move(groups))
               .set("products", std::move(products)));
}
