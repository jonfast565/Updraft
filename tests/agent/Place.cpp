#include "Place.h"

#include "Fixture.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/ExternalResult.h"

#include <string>
#include <vector>
#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#endif
#include <array>
#include <deque>
#include <regex>

ExternalInstaller::Host Place::host()
{
    ExternalInstaller::Host host;
    host.apps = { root + "/Applications", root + "/area", true };

    host.line = [this](const std::string& l)
    {
        lines.push_back(l);
    };

    return host;
}

ExternalResult Place::install(const std::string& image, const std::string& team)
{
    InstallerSpec spec;
    spec.type = InstallerSpec::Type::Dmg;

    if (!team.empty())
    {
        spec.signer = InstallerSpec::Signer
        {
            {},
            team
        };
    }

    const std::string bytes = readAll(image);

    return ExternalInstaller::run(spec, image, ::updraft::base::Crypto::sha256Hex(bytes), std::ssize(bytes), "macos",
                                  host());
}
