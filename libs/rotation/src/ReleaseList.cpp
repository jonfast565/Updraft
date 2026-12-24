#include "updraft/rotation/ReleaseList.h"

#include "updraft/base/Fs.h"
#include "updraft/github/Release.h"
#include "updraft/publish/GitHubPublisher.h"

#include <algorithm>
#include <filesystem>

namespace updraft::rotation {

using base::Fs;
using Kind = publish::Destination::Kind;
using Entries = std::vector<ReleaseList::Entry>;

base::Result<Entries> ReleaseList::inFolder(const std::string &root)
{
    Entries out;
    const std::string top = root + "/releases";
    if (!Fs::existsAny(top)) return out;
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(Fs::path(top), ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        if (it->path().filename() != "manifest.json") continue;
        const std::string file = Fs::utf8(it->path());
        std::string why;
        const auto manifest = Fs::readFile(file, 4 * 1024 * 1024, &why), signature = Fs::readFile(file + ".sig", 4096, &why);
        if (!manifest || !signature) return base::Error{base::Error::Kind::Io, why};
        out.push_back({*manifest, *signature});
    }
    if (ec) return base::Error{base::Error::Kind::Io, "The releases in " + top + " can't be read: " + ec.message()};
    return out;
}

base::Result<Entries> ReleaseList::all(const publish::Destination &to, const std::vector<std::string> &repos, const std::string &token)
{
    auto out = to.kind == Kind::Folder ? inFolder(to.folder) : base::Result<Entries>(Entries{});
    if (!out) return out;
    std::vector<std::string> from = repos;
    if (to.kind == Kind::GitHub && std::find(from.begin(), from.end(), to.repo) == from.end()) from.push_back(to.repo);
    publish::GitHubPublisher::Config c;
    c.apiBase = to.api;
    c.token = token;
    const publish::GitHubPublisher gh(std::move(c));
    for (const std::string &name : from) {
        const RepoRef repo = RepoRef::parse(name);
        const auto found = gh.manifests({repo.owner, repo.repo});
        if (!found) return found.error();
        for (const auto &m : *found) out->push_back({m.manifest, m.signature});
    }
    return out;
}

} // namespace updraft::rotation
