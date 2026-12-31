#include "MsiChange.h"

#include "../OwnInstaller.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Files.h"

namespace updraft::legacy
{

using base::Version;

std::string MsiChange::platform() const
{
    return OwnChange::platform() + OwnInstaller::kSuffix;
}

std::string MsiChange::kindRefusal(bool msi) const
{
    if (!msi)
    {
        return "Updraft came by an .msi here: a newer .msi updates it";
    }

    return Files::exists(m_common.host, OwnInstaller(m_common.host, m_common.folder).file(Common::version()))
               ? std::string()
               : "The .msi of this version is not here to go back to. Install a newer .msi by hand";
}

bool MsiChange::handOver(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    if (!m_record.remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false;
    }

    m_common.say("Checking", product, offer);

    const OwnInstaller installer(m_common.host, m_common.folder);
    std::string failed;

    if (!Files::matches(m_common.host, file, offer.artifact.size, offer.artifact.sha256))
    {
        failed = kChanged;
    }

    if (failed.empty())
    {
        failed = installer.copyClient(next());
    }

    if (!failed.empty())
    {
        m_common.host.remove(file);
        return m_record.finished(product, offer, false, failed, why);
    }

    return startNext(product, offer, { "replace", product.name, offer.version->toString() }, why);
}

std::string MsiChange::replace(const Product& product, const Offer& offer, const std::string& file, std::string failed,
                               bool* restart)
{
    const Version& wanted = *offer.version;
    const OwnInstaller installer(m_common.host, m_common.folder);

    if (failed.empty())
    {
        failed = installer.keep(file, wanted);
    }

    if (failed.empty() &&
        !Files::matches(m_common.host, installer.file(wanted), offer.artifact.size, offer.artifact.sha256))
    {
        failed = kChanged;
    }

    m_common.host.remove(file);

    if (failed.empty())
    {
        m_common.say("Installing", product, offer);
        failed = install(wanted, restart);
    }

    if (wanted != Common::version())
    {
        installer.drop(failed.empty() ? Common::version() : wanted);
    }

    return failed;
}

std::string MsiChange::install(const Version& version, bool* restart) const
{
    using Way = OwnInstaller::Way;
    const OwnInstaller installer(m_common.host, m_common.folder);
    std::string failed = installer.run(version, version < Common::version() ? Way::Back : Way::Forward, restart);

    if (failed.empty() && *restart)
    {
        return {}; // the files that were in use change then
    }

    if (failed.empty())
    {
        failed = proof(m_common.folder, version);
    }

    if (failed.empty() || proof(m_common.folder, Common::version()).empty())
    {
        return failed; // it works, or Windows Installer put everything back itself
    }

    bool later = false;
    const std::string left = installer.run(Common::version(), Way::Back, &later);

    return failed + (left.empty() ? ", back to " + Common::version().toString() : ". " + left);
}

} // namespace updraft::legacy
