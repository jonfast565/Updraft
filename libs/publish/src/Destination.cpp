#include "updraft/publish/Destination.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

namespace updraft::publish
{

using base::Json;

// A path below the folder or repository: no way out of it, and nothing hidden.
bool Destination::goodPath(const std::string& path)
{
    if (path.empty() || path.size() > 500)
    {
        return false;
    }

    for (const std::string& part : base::Text::split(path, '/'))
    {
        if (part.empty() || part.front() == '.' || part.find('\\') != std::string::npos)
        {
            return false;
        }
    }

    return true;
}

std::string Destination::problem() const
{
    if (kind == Kind::None)
    {
        return "Choose where to publish.";
    }

    if (!goodPath(path))
    {
        return "The policy's path is not usable.";
    }

    if (kind == Kind::Folder)
    {
        return folder.empty() ? "Choose the folder." : std::string();
    }

    if (kind == Kind::Server)
    {
        return server.empty() ? "Connect to the fleet server first." : std::string();
    }

    const auto parts = base::Text::split(repo, '/');
    if (parts.size() != 2 || parts[0].empty() || parts[1].empty())
    {
        return "Give the repository as owner/repo.";
    }

    if (branch.empty())
    {
        return "Give the branch.";
    }

    const auto url = base::Url::parse(api);
    if (!url || (url->scheme() != "https" && url->host() != "127.0.0.1" && url->host() != "localhost"))
    {
        return "The GitHub address must start with https://";
    }

    return {};
}

std::string Destination::name() const
{
    return kind == Kind::GitHub ? repo + " on GitHub" : kind == Kind::Server ? "the fleet server" : folder;
}

Json Destination::toJson() const
{
    if (kind == Kind::None)
    {
        return Json().set("kind", "none");
    }

    if (kind == Kind::Server)
    {
        return Json().set("kind", "server");
    }

    if (kind == Kind::Folder)
    {
        return Json().set("kind", "folder").set("folder", folder).set("path", path);
    }

    return Json().set("kind", "github").set("repo", repo).set("branch", branch).set("api", api).set("path", path);
}

std::optional<Destination> Destination::fromJson(const Json& o)
{
    Destination destination;
    const std::string kind = o["kind"].asString();

    if (kind == "none")
    {
        return destination;
    }

    if (kind == "server")
    {
        destination.kind = Kind::Server;
        return destination;
    }

    if (kind != "folder" && kind != "github")
    {
        return std::nullopt;
    }

    destination.kind = kind == "folder" ? Kind::Folder : Kind::GitHub;
    destination.folder = o["folder"].asString();
    destination.repo = o["repo"].asString();

    if (o["branch"].isString())
    {
        destination.branch = o["branch"].asString();
    }

    if (o["api"].isString())
    {
        destination.api = o["api"].asString();
    }

    if (o["path"].isString())
    {
        destination.path = o["path"].asString();
    }

    return destination.problem().empty() ? std::optional(destination) : std::nullopt;
}

} // namespace updraft::publish
