// +--------------------------------------------------------------------------------------------------+
// | File:        Destination.h                                                                       |
// | Description: Where a signed policy goes for the machines to find: the folder a web server hands  |
// |              out, a file in a GitHub repository, or a fleet server, which signs what it is asked |
// |              for itself (POST /admin/policy), so here it is only read from.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/publish/Export.h"

#include <optional>
#include <string>

namespace updraft::publish
{

// Where a signed policy goes for the machines to find: the folder a web server hands out, a file in a GitHub
// repository, or a fleet server, which signs what it is asked for itself (POST /admin/policy), so here it is only read
// from.
struct UPDRAFT_PUBLISH_EXPORT Destination
{
    enum class Kind
    {
        None,
        Folder,
        GitHub,
        Server
    };
    static constexpr const char* kGitHubApi = "https://api.github.com";
    Kind kind = Kind::None;
    std::string folder;
    std::string server; // its address; not kept, it is the one the console is connected to
    std::string repo;
    std::string branch = "main";
    std::string api = kGitHubApi;
    std::string path = "channels.json"; // in the folder or the repository; its signature lies beside it as <path>.sig

    std::string problem() const; // "" when it is filled in
    std::string name() const;    // for a person: the folder, or "acme/policy on GitHub"
    base::Json toJson() const;
    static std::optional<Destination> fromJson(const base::Json& o);

    static bool goodPath(const std::string& path);
};

} // namespace updraft::publish
