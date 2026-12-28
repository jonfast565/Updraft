#include "updraft/packager_ui/Maker.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/github/RepoRef.h"
#include "updraft/publish/Destination.h"

#include <filesystem>

namespace updraft::packager_ui
{

using base::Fs;
using packager::Packager;
using publish::GitHubPublisher;

Packager::Made Maker::run(const Order& o) const
{
    const Packager otherPackager(m_host.work);

    if (!o.release)
    {
        return otherPackager.build(o.found, o.recipe, o.folder, o.replace);
    }

    if (o.server)
    {
        return otherPackager.toServer(o.found, o.recipe, o.at, o.key,
                                      o.notes); // stopped half way, the next try goes on from there
    }

    if (!o.github)
    {
        return otherPackager.release(o.found, o.recipe, o.folder, o.key, o.notes);
    }

    const base::ScratchDir work;
    auto release = otherPackager.release(o.found, o.recipe, work.path(), o.key, o.notes);

    if (release.ok())
    {
        release.error =
            m_host.commit() ? upload(release.folder, o) : "cancelled"; // half a release on GitHub helps nobody
    }

    release.folder = o.to.apiBase == publish::Destination::kGitHubApi
                         ? "https://github.com/" + o.repo + "/releases/tag/v" + o.recipe.version
                         : std::string();
    return release;
}

std::string Maker::upload(const std::string& folder, const Order& o) const
{
    GitHubPublisher::Upload upload;
    upload.tag = "v" + o.recipe.version;
    upload.title = o.recipe.name + " " + o.recipe.version;
    upload.notes = o.notes;

    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(Fs::path(folder), ec))
    {
        const std::string file = Fs::utf8(e.path());
        const std::string name = Fs::utf8(e.path().filename());
        if (name == "manifest.json")
        {
            upload.manifest = Fs::readFile(file, 16 * 1024 * 1024).value_or(std::string());
        }
        else if (name == "manifest.json.sig")
        {
            upload.signature = Fs::readFile(file, 4096).value_or(std::string());
        }
        else if (name != "index.json")
        {
            upload.files.push_back(file); // that one is for folders
        }
    }

    if (upload.manifest.empty() || upload.signature.empty() || upload.files.empty())
    {
        return "The release could not be read back.";
    }

    const auto repo = RepoRef::parse(o.repo);
    const auto done = GitHubPublisher(o.to).publishRelease({ repo.owner, repo.repo }, upload, m_host.work.step);

    return done ? std::string() : done.error().message;
}

} // namespace updraft::packager_ui
