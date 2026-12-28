#include "updraft/package/Package.h"

#include "Builder.h"
#include "FileCloser.h"
#include "Item.h"
#include "PackageFiles.h"
#include "Scanner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/PackageContents.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/package/PackageLimits.h"
#include "updraft/package/PackageListing.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>

namespace updraft::pkg
{

namespace fs = std::filesystem;
using base::Error;
using base::Fs;
using base::Result;

namespace
{

using File = std::unique_ptr<std::FILE, FileCloser>;

std::string packageJson(const PackageInfo& i)
{
    base::Json json;

    json.set("format_version", std::int64_t(i.formatVersion))
        .set("product", i.product)
        .set("version", i.version)
        .set("platform", i.platform);
    return json.dump();
}

Result<std::vector<Item>> collectPayload(const std::string& payloadDir)
{
    std::vector<Item> items;

    if (payloadDir.empty())
    {
        return items;
    }

    std::error_code ec;
    const fs::path root = fs::absolute(payloadDir, ec);

    if (ec || !fs::is_directory(root))
    {
        return Builder::ioErr("payload directory " + payloadDir + " does not exist");
    }

    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        const fs::file_status st = it->symlink_status();
        const std::string rel = Fs::utf8(it->path().lexically_relative(root));

        if (fs::is_symlink(st))
        {
            return Builder::ioErr("symlinks are not allowed in a payload: " + rel);
        }

        const bool dir = fs::is_directory(st);

        if (!dir && !fs::is_regular_file(st))
        {
            return Builder::ioErr("not a regular file or directory: " + rel);
        }

        if (const std::string why = Package::validateEntryPath(rel); !why.empty())
        {
            return Builder::ioErr("payload path '" + rel + "' is not allowed: " + why);
        }

        const bool exec = Fs::ownerCanExecute(it->path(), st);

        items.push_back({ rel, it->path(), dir, dir ? 0 : std::int64_t(it->file_size()), exec ? 0755 : 0644 });
    }

    if (ec)
    {
        return Builder::ioErr("cannot read " + payloadDir + ": " + ec.message());
    }

    const auto byRel = [](const Item& a, const Item& b)
    {
        return a.rel < b.rel;
    };

    std::sort(items.begin(), items.end(), byRel);
    return items;
}

std::optional<Error> writeArchive(Builder& b, const PackageInfo& info, std::string_view install,
                                  std::string_view uninstall, const std::vector<Item>& items)
{
    std::int64_t bytes = 0;

    for (const Item& it : items)
    {
        bytes += it.size;
    }

    b.expect(bytes);

    if (auto blob = b.blob("package.json", packageJson(info)))
    {
        return blob;
    }

    if (auto blob = b.blob("install.udsc", install))
    {
        return blob;
    }

    if (!uninstall.empty())
    {
        if (auto blob = b.blob("uninstall.udsc", uninstall))
        {
            return blob;
        }
    }

    if (!items.empty())
    {
        if (auto dir = b.dir("payload"))
        {
            return dir;
        }
    }

    for (const Item& it : items)
    {
        const std::string name = "payload/" + it.rel;
        if (auto dir = it.dir ? b.dir(name) : b.file(name, it))
        {
            return dir;
        }
    }

    return std::nullopt;
}

}

// Never leaves a half-extracted tree behind; a directory that existed (empty) before stays, emptied again.
void Package::cleanUp(const std::string& destDir, bool preExisting)
{
    std::error_code ec;

    if (!preExisting)
    {
        fs::remove_all(destDir, ec);
        return;
    }

    for (const auto& e : fs::directory_iterator(destDir, ec))
    {
        fs::remove_all(e.path(), ec);
    }
}

Result<bool> Package::build(const std::string& outPath, const PackageInfo& info, std::string_view installScript,
                            std::string_view uninstallScript, const std::string& payloadDir, const BuildOptions& opt)
{
    auto items = collectPayload(payloadDir);

    if (!items)
    {
        return items.error();
    }

    // written next to the target and renamed into place only when complete
    const std::string tmp = outPath + ".part";
    std::error_code ec;

    fs::remove(tmp, ec);

    File out(std::fopen(tmp.c_str(), "wb"));

    if (!out)
    {
        return Builder::ioErr("cannot write " + outPath);
    }

    std::optional<Error> err;

    {
        Builder builder(out.get(), opt);

        err = writeArchive(builder, info, installScript, uninstallScript, *items);

        if (!err && !builder.finish())
        {
            err = Builder::ioErr("cannot write " + outPath);
        }
    }

    if (!err && std::fclose(out.release()) != 0)
    {
        err = Builder::ioErr("cannot write " + outPath);
    }

    if (!err)
    {
        fs::rename(tmp, outPath, ec);
    }

    if (!err && ec)
    {
        err = Builder::ioErr("cannot finalize " + outPath + ": " + ec.message());
    }

    if (!err)
    {
        return true;
    }

    out.reset();
    fs::remove(tmp, ec);
    return *err;
}

Result<PackageListing> Package::inspect(const std::string& path, const PackageLimits& limits)
{
    auto result = Scanner({}, limits).run(path, {});

    if (!result)
    {
        return result.error();
    }

    return result->listing;
}

Result<PackageContents> Package::extract(const std::string& path, const std::string& destDir,
                                         const PackageLimits& limits, const ByteProgress& progress)
{
    if (destDir.empty())
    {
        return Builder::ioErr("no destination directory");
    }

    // Checked before anything can be cleaned up: never touch a directory that did not start empty.
    std::error_code ec;
    const bool preExisting = fs::exists(fs::symlink_status(destDir, ec));

    if (preExisting && !PackageFiles::isEmptyDir(destDir))
    {
        return Builder::ioErr("extraction target " + destDir + " must be an empty directory");
    }

    auto result = Scanner(destDir, limits).run(path, progress);

    if (!result)
    {
        cleanUp(destDir, preExisting);
        return result.error();
    }

    if (progress)
    {
        const auto size = std::int64_t(fs::file_size(path, ec));

        progress(size, size);
    }

    return result;
}

} // namespace updraft::pkg
