#include "OwnChange.h"

#include "BesideChange.h"
#include "InPlaceChange.h"
#include "MsiChange.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"

namespace updraft::legacy
{

using base::Version;

OwnChange::OwnChange(Common& common, Record& record)
    : m_common(common),
      m_record(record)
{}

std::unique_ptr<OwnChange> OwnChange::of(Common& common, Record& record)
{
    switch (common.host.ownWay())
    {
    case Host::OwnWay::Beside:
        return std::make_unique<BesideChange>(common, record);
    case Host::OwnWay::Msi:
        return std::make_unique<MsiChange>(common, record);
    case Host::OwnWay::InPlace:
        break;
    }

    return std::make_unique<InPlaceChange>(common, record);
}

bool OwnChange::possible() const
{
    return m_common.host.computer() && !m_common.host.program().empty();
}

std::string OwnChange::platform() const
{
    return m_common.host.platform();
}

std::string OwnChange::refusal(const Artifact& artifact) const
{
    if (artifact.external())
    {
        return "Updraft itself must come as an Updraft package";
    }

    if (m_common.host.program().empty())
    {
        return "This client cannot replace itself";
    }

    return kindRefusal(Paths::extension(artifact.asset) == ".msi");
}

std::string OwnChange::kindRefusal(bool msi) const
{
    return msi ? "This client did not come by an .msi" : "";
}

bool OwnChange::handOver(const Product&, const Offer&, const std::string&, std::string* why)
{
    *why = "This client cannot replace itself";

    return false;
}

std::string OwnChange::replace(const Product&, const Offer&, const std::string&, std::string, bool*)
{
    return "Updraft does this by itself";
}

std::string OwnChange::next() const
{
    return m_common.host.paths().join(m_common.folder, "next");
}

std::string OwnChange::proof(const std::string& folder, const Version& version) const
{
    const Paths paths = m_common.host.paths();
    const std::string program = paths.join(folder, paths.name(m_common.host.program()));

    if (!m_common.host.tellsHowItEnded(program))
    {
        return {}; // Mac OS 9: it shows when it opens
    }

    RunRequest request;
    request.file = program;
    request.folder = paths.join(m_common.folder, "work");
    request.args = { "is-version", version.toString() };
    request.timeoutSeconds = 60;
    const RunResult result = m_common.host.runInstalled(request);

    if (result.end == RunResult::End::Exited && result.exitCode == 0)
    {
        return {};
    }

    return "The new version does not run on this computer" + (result.error.empty() ? "" : ": " + result.error);
}

bool OwnChange::startNext(const Product& product, const Offer& offer, const std::vector<std::string>& args,
                          std::string* why)
{
    const Paths paths = m_common.host.paths();
    RunRequest request;
    request.file = paths.join(next(), paths.name(m_common.host.program()));
    request.folder = next();
    request.args = args;
    request.attended = true; // it waits for this one's end, not the other way round

    if (const RunResult started = m_common.host.runInstalled(request); started.end == RunResult::End::NotStarted)
    {
        return m_record.finished(product, offer, false, started.error, why);
    }

    m_common.handedOver = true;

    m_common.offers[product.name] =
    {
        Offer::Kind::Current,
        {},
        {},
        {}
    };

    return true;
}

} // namespace updraft::legacy
