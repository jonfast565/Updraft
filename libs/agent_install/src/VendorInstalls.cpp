#include "updraft/agent_install/VendorInstalls.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_install/Removal.h"
#include "updraft/base/Fs.h"
#include "updraft/model/InstallerSpec.h"

#include <cstdint>

namespace updraft::agent
{

base::Json VendorInstalls::record(const std::string& product) const
{
    base::Json::ParseOptions opt;
    opt.refuseDuplicateKeys = false; // as QJsonDocument read it: the last one wins
    const auto parsed = base::Json::parse(m_db.setting("external." + product), nullptr, opt);

    return parsed && parsed->isObject() ? *parsed : base::Json();
}

void VendorInstalls::note(const std::string& product, const InstallJob* job) const
{
    m_db.setSetting("delivery." + product, job ? "vendor" : "");
    m_db.setSetting("external." + product, job ? recordOf(*job).dump() : std::string());
}

base::Json VendorInstalls::recordOf(const InstallJob& job)
{
    base::Json json;

    if (!job.application.empty())
    {
        json.set("application", job.application).set("identifier", job.identifier);
    }

    json.set("version", job.spec.version)
        .set("installer", job.artifact.installer->toJson())
        .set("sha256", job.artifact.sha256)
        .set("size", double(job.artifact.size))
        .set("file", job.pkgPath);
    return json;
}

void VendorInstalls::forget(const std::string& product) const
{
    note(product, nullptr);

    ProductRecord rec = m_db.productOrNew(product);

    m_db.setSetting(Removal::hadKey(product), rec.installedVersion);
    rec.installedVersion.clear();
    m_db.upsertProduct(rec);
}

std::string VendorInstalls::rollbackRefusal(const std::string& product) const
{
    const base::Json rec = record(product);

    if (rec.size() == 0)
    {
        return {};
    }

    const auto spec = InstallerSpec::fromJson(rec["installer"]);

    if (spec && spec->type == InstallerSpec::Type::Dmg)
    {
        return {}; // the older image takes its place
    }

    if (!spec || !spec->uninstall)
    {
        return product + " " + rec["version"].asString() +
               " was installed by a vendor installer whose manifest gives no way to uninstall it, so "
               "Updraft cannot roll it back; remove it by hand and install the older version";
    }

    return spec->attended ? "attended installers are removed by hand" : "";
}

ExternalInstaller::Applications VendorInstalls::applications(const std::string& product,
                                                             const ProductConfig* config) const
{
    ExternalInstaller::Applications applications;
    applications.folder = config && !config->installDir.empty() ? config->installDir
                          : m_config.scope == Scope::System     ? std::string("/Applications")
                                                                : m_config.system.home + "/Applications";
    applications.area = m_config.stateDir + "/applications/" + product;
    applications.keepReplaced = record(product).size() == 0; // what this agent installed can be installed again

    return applications;
}

ExternalResult VendorInstalls::remove(const base::Json& record, const std::string& os,
                                      const ExternalInstaller::Host& host)
{
    ExternalResult res;
    std::string why;
    const auto spec = InstallerSpec::fromJson(record["installer"], &why);

    if (!spec)
    {
        res.error = "the recorded installer description is invalid: " + why;
        return res;
    }

    const std::string& file = record["file"].asString();

    res = ExternalInstaller::uninstall(*spec, file, record["sha256"].asString(),
                                       std::int64_t(record["size"].asNumber()), os, host);

    if (!res.ok)
    {
        res.error = "could not uninstall " + record["version"].asString() + ": " + res.error;
    }
    else if (!file.empty())
    {
        base::Fs::remove(file);
    }

    return res;
}

} // namespace updraft::agent
