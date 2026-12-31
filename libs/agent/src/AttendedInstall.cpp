#include "AttendedInstall.h"

#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_install/InstallDesk.h"

#include "InstallGrants.h"
#include "software/ProductList.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_config/Scope.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Json.h"
#include "updraft/base/Version.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/InstallerSpec.h"

#include <algorithm>

namespace updraft::agent
{

// Starts a held attended installer in the signed-in user's session. It is verified again first; Updraft cannot see how
// the vendor's installer ends, so nothing is recorded as installed.
bool AttendedInstall::launch(const std::string& product, const std::string& version, std::string* err)
{
    const PendingRelease release = m_releases->pending(product);

    const auto fail = [&](std::string m)
    {
        if (err)
        {
            *err = std::move(m);
        }

        return false;
    };

    if (release.reason() != "attended" || (!version.empty() && release.version() != version))
    {
        return fail("no attended installer of " + product + " is waiting");
    }

    if (m_config.scope != Scope::User)
    {
        return fail("an installer with a window can only be started by the per-user agent, not a system service");
    }

    const ProductConfig* pc = m_products.find(product);
    const auto parsedVersion = base::Version::parse(release.version());

    if (!pc || !parsedVersion)
    {
        return fail("unknown product");
    }

    const std::string file = m_installs->cache().path(product, parsedVersion->toString());

    // the signed manifest's description of the file was saved with the hold; it is parsed as strictly as the manifest
    // itself
    const base::Json& ext = release.member("external");
    std::string perr;
    const auto spec = InstallerSpec::fromJson(ext["installer"], &perr);

    if (!spec)
    {
        return fail("the held installer description is invalid: " + perr);
    }

    Artifact art;
    art.sha256 = ext["sha256"].asString();
    art.size = std::int64_t(ext["size"].asNumber());
    art.url = ext["url"].asString();
    art.installer = *spec;

    if (const std::string why = m_grants.refusal(product, art); !why.empty())
    {
        return fail(why);
    }

    const ExternalResult result = ExternalInstaller::launch(*spec, file, art.sha256, art.size,
                                                            m_config.platform.substr(0, m_config.platform.find('-')));
    if (!result.ok)
    {
        return fail(result.error);
    }

    PendingRelease np = release;

    np.setTime("launchedAt", m_voice.now());
    m_releases->hold(product, np);
    m_voice.record("info", product,
                   ("started the " + parsedVersion->toString() + " installer; Updraft cannot see how it ends"));
    return true;
}

} // namespace updraft::agent
