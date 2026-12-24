#include "updraft/publish/ReleaseFolder.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/model/Signatures.h"
#include "updraft/package/Package.h"

#include <algorithm>
#include <filesystem>
#include <map>

namespace updraft::publish {

using base::Fs;

namespace {
constexpr std::size_t kLargestManifest = 4 << 20;

base::Error refused(std::string why) { return {base::Error::Kind::Parse, std::move(why)}; }
}

bool ReleaseFolder::write(const std::string &root, const std::string &tag, const BuiltManifest &built, const std::vector<std::string> &files, std::string *why)
{
    std::map<std::string, std::string> named;
    for (const std::string &path : files) named[Fs::utf8(Fs::path(path).filename())] = path;
    if (!StaticLayout::writeRelease(root, built.product, tag, named, why)) return false;
    const std::string tmp = root + "/.updraft-manifest-" + base::Crypto::toHex(base::Crypto::randomBytes(6));
    const std::string manifest = tmp + "/manifest.json", signature = manifest + ".sig";
    const bool ok = Fs::makeDirs(tmp, why) && Fs::writeFileAtomic(manifest, built.json, Fs::Access::KeepOrShared, why)
                    && Fs::writeFileAtomic(signature, built.signature, Fs::Access::KeepOrShared, why)
                    && StaticLayout::writeRelease(root, built.product, tag, {{"manifest.json", manifest}, {"manifest.json.sig", signature}}, why);
    Fs::removeTree(tmp);
    return ok;
}

std::vector<ReleaseFolder::SignedManifest> ReleaseFolder::manifests(const std::string &root, const Wanted &wanted, Room room, std::int64_t *leftOut)
{
    std::vector<std::string> files;
    std::error_code ec;
    using Walk = std::filesystem::directory_iterator;
    for (const auto &product : Walk(Fs::path(root + "/releases"), ec))
        for (const auto &release : Walk(product.path(), ec)) files.push_back(Fs::utf8(release.path()) + "/manifest.json");
    std::sort(files.begin(), files.end());
    std::vector<SignedManifest> out;
    std::size_t bytes = 0;
    for (const std::string &file : files) {
        auto json = Fs::readFile(file, kLargestManifest), signature = Fs::readFile(file + ".sig", Signatures::kMaxBytes);
        if (!json || !signature || !wanted(*json, *signature)) continue;
        bytes += json->size() + signature->size();
        if (out.size() < room.count && bytes <= room.bytes) out.push_back({std::move(*json), std::move(*signature)});
        else ++*leftOut;
    }
    return out;
}

base::Result<std::string> ReleaseFolder::add(const std::string &root, ManifestInput in, std::string_view secretKey)
{
    const std::string tag = "v" + in.version;
    if (!StaticLayout::validSegment(in.product) || !StaticLayout::validSegment(tag)) return refused("the product or version can't be a folder's name");
    const std::string folder = root + "/" + StaticLayout::releaseDir(in.product, tag);
    std::vector<std::string> added = in.packages;
    for (const ExternalInput &e : in.externals)
        if (!e.file.empty()) added.push_back(e.file);
    if (Fs::existsAny(folder + "/manifest.json"))
        if (const std::string why = takeUp(folder, secretKey, &in); !why.empty()) return refused(why);
    const auto built = ManifestBuilder::build(in, secretKey);
    if (!built) return built.error();
    std::string why;
    if (!write(root, tag, *built, added, &why)) return base::Error(base::Error::Kind::Io, why);
    return folder;
}

std::string ReleaseFolder::takeUp(const std::string &folder, std::string_view secretKey, ManifestInput *in)
{
    const auto json = Fs::readFile(folder + "/manifest.json", kLargestManifest), signature = Fs::readFile(folder + "/manifest.json.sig", 4096);
    const std::string what = in->product + " " + in->version;
    if (!json || !signature || secretKey.size() != 64) return what + " is in the folder already and cannot be read";
    // the very key: a release is one account's, and nobody signs over what somebody else made
    if (*signature != Signatures::file(DocumentKind::Release, *json, secretKey)) return what + " is in the folder already, signed with another key";
    std::string why;
    const auto m = Manifest::fromJson(*json, &why);
    if (!m) return what + " is in the folder already and cannot be read: " + why;
    for (const Artifact &a : m->artifacts)
        if (why = takeUpArtifact(folder, a, in); !why.empty()) return why;
    if (in->notesMarkdown.empty()) in->notesMarkdown = m->notesMarkdown;
    if (m->minAgent) in->minAgent = m->minAgent->toString();
    in->upgradeFrom = m->upgradeFrom.toString();
    in->downgradeAllowed = m->downgradeAllowed;
    in->undoAllowed = m->undoAllowed;
    if (m->released && in->released.empty()) in->released = base::Time::toIso(*m->released);
    return {};
}

std::string ReleaseFolder::takeUpArtifact(const std::string &folder, const Artifact &a, ManifestInput *in)
{
    const std::string what = in->product + " " + in->version;
    const auto same = [&a](const ExternalInput &e) { return e.platform == a.platform; };
    const bool packaged = std::ranges::any_of(in->packages, [&a](const std::string &p) { const auto l = pkg::Package::inspect(p); return l && l->info.platform == a.platform; });
    if (packaged || std::ranges::any_of(in->externals, same)) return what + " for " + a.platform + " is in the folder already. Give it a new version.";
    if (!a.deltas.empty() || a.requiresReboot) return what + " was made with settings only updraftctl can keep. Add this to it there.";
    const std::string file = a.url.empty() ? folder + "/" + a.asset : std::string();
    std::int64_t size = 0;
    const auto digest = file.empty() ? std::nullopt : base::Sha256::file(file, &size);
    if (!file.empty() && (!digest || base::Crypto::toHex(*digest) != a.sha256)) return a.asset + " in the folder is not what was signed";
    if (a.external()) in->externals.push_back({a.platform, file, a.url, a.sha256, a.size, *a.installer});
    else in->packages.push_back(file);
    return {};
}

} // namespace updraft::publish
