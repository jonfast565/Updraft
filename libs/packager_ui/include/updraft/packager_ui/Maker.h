#pragma once
#include "updraft/packager/Packager.h"
#include "updraft/packager_ui/Export.h"
#include "updraft/publish/GitHubPublisher.h"
#include "updraft/publish/ServerPublisher.h"

#include <functional>
#include <string>

namespace updraft::packager_ui {

// What "Make" does, on any thread: a package in a folder, or a signed release in an update folder, on GitHub or on a fleet server.
class UPDRAFT_PACKAGER_UI_EXPORT Maker {
public:
    struct Order {
        packager::Finding found;
        packager::Recipe recipe;
        bool release = false, github = false, server = false, replace = false;
        std::string folder;                        // of packages, or the update folder
        std::string key;                           // the secret key itself, for a release
        std::string notes, repo;
        publish::GitHubPublisher::Config to;
        publish::ServerPublisher::Place at;        // with `server`
    };
    struct Host {
        packager::Packager::Host work;
        std::function<bool()> commit;              // from here on it can't be taken back; false when it was cancelled
    };
    explicit Maker(Host host) : m_host(std::move(host)) {}
    packager::Packager::Made run(const Order &o) const;

private:
    std::string upload(const std::string &folder, const Order &o) const;   // "" or why not
    Host m_host;
};

} // namespace updraft::packager_ui
