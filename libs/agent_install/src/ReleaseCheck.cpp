#include "updraft/agent_install/ReleaseCheck.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/base/Time.h"
#include "updraft/model/Policy.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/model/UndoRule.h"

namespace updraft::agent
{

using base::Version;

std::string ReleaseCheck::manifest(const InstallJob& job, const Manifest& manifest) const
{
    // The tag chooses the release, the signed manifest decides what it is: they must agree.
    if (manifest.product != job.spec.product || manifest.version != job.target)
    {
        return "manifest describes " + manifest.product + " " + manifest.version.toString() + ", expected " +
               job.spec.product + " " + job.spec.version;
    }

    if (manifest.minAgent && *manifest.minAgent > OwnUpdate::running())
    {
        return "requires agent " + manifest.minAgent->toString() + " or newer";
    }

    if (job.spec.product == OwnParts::kConsole && !m_host.consoleLacks().empty())
    {
        return SoftwareOffer::text(m_host.consoleLacks());
    }

    const std::string platform = m_host.platformFor(job.spec.product);
    const Artifact* artifact = manifest.artifactFor(platform);

    if (!artifact)
    {
        return "no artifact for " + platform;
    }

    if (std::string why = version(job, manifest); !why.empty())
    {
        return why;
    }

    if (std::string why = m_host.grantRefusal(job.spec.product, *artifact, job.spec.kind == "rollback"); !why.empty())
    {
        return why;
    }

    if (artifact->external() && artifact->installer->attended && m_config.scope == Scope::System &&
        m_host.chosen(job.spec.product))
    {
        return "its installer needs an administrator at the machine: this agent runs in the background";
    }

    return {};
}

std::string ReleaseCheck::version(const InstallJob& j, const Manifest& m) const
{
    if (j.from.empty())
    {
        return {};
    }

    const auto cur = Version::parse(j.from);

    if (!cur)
    {
        return {};
    }

    if (*cur < j.target && !m.upgradeFrom.contains(*cur))
    {
        return j.spec.version + " cannot be installed over " + j.from + " (upgrade_from " + m.upgradeFrom.toString() +
               ")";
    }

    // A manual downgrade needs the target release's consent. Downgrades the signed policy decided (recall -> previous,
    // pins) and the automatic rollback after a failed health check do not. One exception: undoing a recent update,
    // i.e. going back to the version installed just before (see undo() for the exact conditions).
    if (!(j.target < *cur) || m.downgradeAllowed || j.spec.automatic)
    {
        return {};
    }

    if (const std::string notUndo = undo(j.spec.product, *cur, j.target); !notUndo.empty())
    {
        return j.spec.version +
               " does not allow manual downgrades (its release was not published with --allow-downgrade), and this is not an undo "
               "of a recent update: " +
               notUndo + ". To go back to it anyway, pin it in the policy (updraftctl policy pin)";
    }

    m_host.record("info", j.spec.product,
                  "going back from " + j.from + " to " + j.spec.version + ": allowed as an undo of a recent update");
    return {};
}

std::string ReleaseCheck::undo(const std::string& product, const Version& from, const Version& to) const
{
    const auto rec = m_db.product(product);
    const bool here = rec && Version::parse(rec->installedVersion) == from;
    const auto previous = here ? Version::parse(rec->previousVersion) : std::nullopt;
    const auto at = here ? m_db.lastInstalled(product, rec->installedVersion) : std::nullopt;

    return UndoRule::refusal(
        { from, to, previous, m_db.setting("undo.allowed." + product) == "1", at, m_config.undoWindowHours },
        base::Time::now());
}

std::string ReleaseCheck::recalled(const std::string& product, const Version& v) const
{
    const auto policy =
        Policy::fromJson(m_db.currentPolicyJson()); // also one whose signer has gone since: a recall only ever forbids

    if (!policy)
    {
        return {};
    }

    const ProductPolicy* pp = policy->product(product);
    if (pp && pp->isRecalled(v))
    {
        return product + " " + v.toString() + " was recalled by the policy";
    }

    return {};
}

std::string ReleaseCheck::mode(const std::string& from, const Version& target)
{
    if (from.empty())
    {
        return "install";
    }

    const auto cur = Version::parse(from);

    if (cur && target < *cur)
    {
        return "downgrade";
    }

    return cur && *cur == target ? "repair" : "upgrade";
}

} // namespace updraft::agent
