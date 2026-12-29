// +--------------------------------------------------------------------------------------------------+
// | File:        Fleet.h                                                                             |
// | Description: What a fleet server with a repository and a service account of its own needs.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../accounts/AccountsServer.h"
#include "support/TestFleet.h"
#include "support/ThisComputer.h"
#include "updraft/base/Fs.h"

#include <QTemporaryDir>
#include <QtQml/qqmlregistration.h>

namespace updraft::test
{

using base::Fs;

// What a fleet server with a repository and a service account of its own needs.
struct Fleet
{
    QTemporaryDir files;
    TestFleet fleet;
    std::string alex =
        fleet.person("alex", { "grant", "software", "release", "policy", "command:install" }, "Alex from IT");
    ThisComputer here{ fleet };

    explicit Fleet(std::string api = {})
        : githubApi(std::move(api))
    {}

    std::string githubApi; // its API, before the server is made; empty = none that answers

    std::string path(const char* name) const { return files.filePath(name).toStdString(); }

    void serve(AccountsServer& s) const
    {
        REQUIRE((Fs::makeDirs(path("updates")) && Fs::writeFileAtomic(path("root.pem"), fleet.root.front().pem())));
        REQUIRE((Fs::writeFileAtomic(path("updates/trust.json"), fleet.json()) &&
                 Fs::writeFileAtomic(path("updates/trust.json.sig"), fleet.sig())));
        s.options().updates.folder = path("updates");
        s.options().rootFile = path("root.pem");
        s.options().approver = { "server-berlin", path("signer") };
        s.options().repository.on = true;

        if (!githubApi.empty())
        {
            s.options().follower.api = githubApi;
        }
    }
};

} // namespace updraft::test
