#include "Common.h"

#include "updraft/legacy/KeeperMark.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/LocalTime.h"
#include "updraft/legacy/SignerCheck.h"
#include "updraft/model/MachineKey.h"

#include <utility>

namespace updraft::legacy
{

using base::Version;

Common::Common(Host& computer, Config settings, std::string where)
    : host(computer),
      config(std::move(settings)),
      folder(std::move(where)),
      file(host, folder)
{}

std::string Common::machineId() const
{
    if (!config.machineId.empty())
    {
        return config.machineId;
    }

    return state.machine.empty() ? base::Crypto::sha256Hex(host.machineName()).substr(0, 32) : state.machine;
}

// All computers without a name would share one ID and be in the same part of a staged rollout. This one only has to
// differ.
bool Common::nameMachine(std::string* why)
{
    if (!config.machineId.empty() || !state.machine.empty() || !host.machineName().empty())
    {
        return true;
    }

    state.machine = base::Crypto::sha256Hex(base::Time::toIso(host.now()) + "/" + std::to_string(host.uptimeSeconds()))
                        .substr(0, 32);
    return file.save(state, why);
}

bool Common::canCheck(const InstallerSpec::Signer& signer, const std::string& extension) const
{
    const SignerCheck* signers = host.signers();

    return signers && signers->checks(signer, extension);
}

std::string Common::fell() const
{
    return KeeperMark(host, folder).whyItFell();
}

std::string Common::when(base::TimePoint t)
{
    return base::LocalTime::text(t);
}

bool Common::save(State next, std::string* why)
{
    if (!file.save(next, why))
    {
        return false;
    }

    state = std::move(next);
    return true;
}

const base::Version& Common::version()
{
    static const Version kVersion =
        *Version::parse(base::BuildVersion::text()); // what a manifest's min_agent is compared with

    return kVersion;
}

std::string Common::scopeId() const
{
    return MachineKey::idFor(config.rootKey, machineId());
}

// Of one package, fetching it is a bit less than half of the way, and installing it the other.
void Common::say(const std::string& what, const Product& product, const Offer& offer) const
{
    constexpr int kFetched = 45;
    constexpr int kChecked = 55;
    Step now = step;

    if (what == "Installing")
    {
        now.from = kChecked;
    }
    else if (what == "Checking")
    {
        now.from = kFetched, now.to = kChecked;
    }
    else
    {
        now.to = kFetched;
    }

    host.step(now);
    host.working(what + " " + product.name + " " + offer.version->toString());
}

bool Common::fleetPublishes() const
{
    const auto& fleet = config.report.server;

    return fleet && config.updates.web() && config.updates.server() == fleet->server() &&
           config.updates.port() == fleet->port();
}

} // namespace updraft::legacy
