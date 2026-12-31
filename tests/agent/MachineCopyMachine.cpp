#include "MachineCopyMachine.h"

#include "Fixture.h"
#include "support/Joined.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/certs/Certificate.h"

MachineCopyMachine::MachineCopyMachine(const std::string& more)
{
    REQUIRE(updraft::base::Fs::makeDirs(state));

    const std::string root =
        updraft::base::Json(certs::Certificate::parse(agenttest::Fixture().config().rootCertificate, nullptr)->text())
            .dump();
    const std::string text = R"({"scope":"user","state_dir":")" + state +
                             R"(","source":{"kind":"https","url":"https://u.example/"},"root_certificate":)" + root +
                             R"(,"products":[])" + more + "}";

    REQUIRE(updraft::base::Fs::writeFileAtomic(file, text, updraft::base::Fs::Access::Private));
}

AgentConfig MachineCopyMachine::start(const std::string& hardware, bool starting)
{
    std::string why;

    const auto log = [this](const std::string&, const std::string& m)
    {
        said.push_back(m);
    };

    const auto settings = CentralSettings::load(file, &why, log, starting, hardware);

    REQUIRE_MESSAGE(settings, why);

    if (starting)
    {
        MachineCopy::remember(*settings, hardware);
    }

    return *settings;
}
