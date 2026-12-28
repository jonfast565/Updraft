#include "updraft/publish/ReleaseFolder.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/model/Signatures.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/publish/ReleaseJoin.h"

#include <algorithm>
#include <filesystem>
#include <map>

namespace updraft::publish
{

using base::Fs;

namespace
{

constexpr std::size_t kLargestManifest = 4 << 20;

}

base::Error ReleaseFolder::refused(std::string why)
{
    return { base::Error::Kind::Parse, std::move(why) };
}

bool ReleaseFolder::write(const std::string& root, const std::string& tag, const BuiltManifest& built,
                          const std::vector<std::string>& files, std::string* why)
{
    std::map<std::string, std::string> named;

    for (const std::string& path : files)
    {
        named[Fs::utf8(Fs::path(path).filename())] = path;
    }

    if (!StaticLayout::writeRelease(root, built.product, tag, named, why))
    {
        return false;
    }

    const std::string tmp = root + "/.updraft-manifest-" + base::Crypto::toHex(base::Crypto::randomBytes(6));
    const std::string manifest = tmp + "/manifest.json";
    const std::string signature = manifest + ".sig";
    const bool ok =
        Fs::makeDirs(tmp, why) && Fs::writeFileAtomic(manifest, built.json, Fs::Access::KeepOrShared, why) &&
        Fs::writeFileAtomic(signature, built.signature, Fs::Access::KeepOrShared, why) &&
        StaticLayout::writeRelease(root, built.product, tag,
                                   { { "manifest.json", manifest }, { "manifest.json.sig", signature } }, why);

    Fs::removeTree(tmp);
    return ok;
}

std::vector<ReleaseFolder::SignedManifest> ReleaseFolder::manifests(const std::string& root, const Wanted& wanted,
                                                                    Room room, std::int64_t* leftOut)
{
    std::vector<std::string> files;
    std::error_code ec;
    using Walk = std::filesystem::directory_iterator;

    for (const auto& product : Walk(Fs::path(root + "/releases"), ec))
    {
        for (const auto& release : Walk(product.path(), ec))
        {
            files.push_back(Fs::utf8(release.path()) + "/manifest.json");
        }
    }

    std::ranges::sort(files);

    std::vector<SignedManifest> out;

    std::size_t bytes = 0;
    for (const std::string& file : files)
    {
        auto json = Fs::readFile(file, kLargestManifest);
        auto signature = Fs::readFile(file + ".sig", Signatures::kMaxBytes);

        if (!json || !signature || !wanted(*json, *signature))
        {
            continue;
        }

        bytes += json->size() + signature->size();

        if (out.size() < room.count && bytes <= room.bytes)
        {
            out.push_back({ std::move(*json), std::move(*signature) });
        }
        else
        {
            ++*leftOut;
        }
    }

    return out;
}

base::Result<std::string> ReleaseFolder::add(const std::string& root, ManifestInput in, std::string_view secretKey)
{
    const std::string tag = "v" + in.version;

    if (!StaticLayout::validSegment(in.product) || !StaticLayout::validSegment(tag))
    {
        return refused("the product or version can't be a folder's name");
    }

    const std::string folder = root + "/" + StaticLayout::releaseDir(in.product, tag);
    std::vector<std::string> added = in.packages;

    for (const ExternalInput& e : in.externals)
    {
        if (!e.file.empty())
        {
            added.push_back(e.file);
        }
    }

    auto built = ManifestBuilder::build(in, secretKey);

    if (Fs::existsAny(folder + "/manifest.json") && built)
    {
        const auto json = Fs::readFile(folder + "/manifest.json", kLargestManifest);
        const auto signature = Fs::readFile(folder + "/manifest.json.sig", Signatures::kMaxBytes);

        if (!json || !signature)
        {
            return refused(in.product + " " + in.version + " is there already and cannot be read");
        }

        built = ReleaseJoin::add(*json, *signature, std::move(*built), secretKey);
    }

    if (!built)
    {
        return built.error();
    }

    std::string why;
    if (!write(root, tag, *built, added, &why))
    {
        return base::Error(base::Error::Kind::Io, why);
    }

    return folder;
}

} // namespace updraft::publish
