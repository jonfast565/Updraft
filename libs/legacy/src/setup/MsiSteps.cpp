#include "updraft/legacy/MsiSteps.h"

#include "../OwnInstaller.h"
#include "ClientFolder.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/settings/SettingsEdit.h"

namespace updraft::legacy
{

std::string MsiSteps::in(Host& host, const std::string& folder, const std::string& package, const std::string& config)
{
    const base::Version version = *base::Version::parse(base::BuildVersion::text());
    const OwnInstaller installer(host, folder);

    // when the client updates itself, that is where the package runs from
    if (base::Text::lower(package) != base::Text::lower(installer.file(version)) &&
        !installer.keep(package, version).empty())
    {
        installer.drop(version); // half a copy. Without one it runs, and only an update by itself is refused
    }

    if (config.empty() || Files::exists(host, CentralSettings::fileOf(host, folder)))
    {
        return {};
    }

    std::string why;
    const auto text = Files::read(host, config, settings::SettingsEdit::kMaxBytes, &why);

    return text ? OwnFile::join(host, folder, config, base::Crypto::sha256Hex(*text)) : why;
}

void MsiSteps::out(Host& host, const std::string& folder)
{
    ClientFolder(host, *host.computer(), folder).clear(false);
}

} // namespace updraft::legacy
