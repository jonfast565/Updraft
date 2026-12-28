#include "updraft/publish/AutoDelta.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/Manifest.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"

#include <algorithm>
#include <filesystem>
#include <map>

namespace updraft::publish
{

using base::Fs;
using base::Version;

struct AutoDelta::Input
{
    std::string path;
    std::string product;
    std::string platform;
    std::string versionText;
    Version version;
    std::int64_t size = 0;
};

bool AutoDelta::read(const std::vector<std::string>& paths, std::vector<Input>* out, std::string* error)
{
    for (const std::string& path : paths)
    {
        const auto listing = pkg::Package::inspect(path);

        if (!listing)
        {
            *error = path + ": " + listing.error().message;

            return false;
        }

        const auto version = Version::parse(listing->info.version);
        std::error_code ec;
        const auto size = std::filesystem::file_size(Fs::path(path), ec);

        if (!version || ec)
        {
            *error = path + ": " + (ec ? "cannot be read" : "its version is not valid");

            return false;
        }

        out->push_back(
        {
            path, listing->info.product, listing->info.platform, listing->info.version, *version, std::int64_t(size)
        });
    }

    return true;
}

bool AutoDelta::one(const Input& from, const Input& to, const std::string& dir, int level, Outcome* out)
{
    const std::string what = from.versionText + " for " + to.platform;

    if (std::max(from.size, to.size) > kMaxPackageBytes)
    {
        out->skipped.push_back(what + ": the package is over 1 GiB");
        return true;
    }

    const std::string stem = Fs::utf8(Fs::path(to.path).stem());
    const std::string path = dir + "/" + stem + "-from-" + from.versionText + ".udelta";

    const auto made = pkg::Delta::make(from.path, to.path, path, level);
    if (!made)
    {
        out->error = "delta from " + what + ": " + made.error().message;
        return false;
    }

    std::error_code ec;
    const auto size = std::int64_t(std::filesystem::file_size(Fs::path(path), ec));

    if (ec)
    {
        out->error = "cannot read " + path;
        return false;
    }

    if (double(size) > double(to.size) * (1 - kMinSaving))
    {
        Fs::remove(path);
        out->skipped.push_back(what + ": a delta would be " + base::Text::bytesIec(double(size)) + " of " +
                               base::Text::bytesIec(double(to.size)));
        return true;
    }

    out->made.push_back({ from.versionText, to.platform, path, size, to.size });
    return true;
}

AutoDelta::Outcome AutoDelta::make(const std::vector<std::string>& older, const std::vector<std::string>& packages,
                                   const std::string& dir, int level)
{
    Outcome out;
    std::vector<Input> from;
    std::vector<Input> to;

    if (!read(packages, &to, &out.error) || !read(older, &from, &out.error))
    {
        return out;
    }

    for (const Input& old : from)
    {
        const auto hasPlatform = [&](const Input& n)
        {
            return n.platform == old.platform;
        };

        const auto target = std::ranges::find_if(to, hasPlatform);

        if (target == to.end())
        {
            out.error = old.path + " is for " + old.platform + ", which this release has no package for";
            return out;
        }

        if (target->product != old.product)
        {
            out.error = old.path + " is a package of " + old.product + ", not of " + target->product;
            return out;
        }

        if (Version::compare(old.version, target->version) >= 0)
        {
            out.error = old.path + " is " + old.versionText + ", not older than " + target->versionText;
            return out;
        }

        const auto matches = [&](const Made& m)
        {
            return m.from == old.versionText && m.platform == old.platform;
        };

        const bool again = std::ranges::any_of(out.made, matches);
        if (!again && !one(old, *target, dir, level, &out))
        {
            return out;
        }
    }

    return out;
}

std::vector<std::string> AutoDelta::packagesFor(const std::vector<Input>& to, const Manifest& manifest,
                                                const std::string& dir)
{
    std::vector<std::string> found;

    for (const Artifact& artifact : manifest.artifacts)
    {
        const auto hasPlatform = [&](const Input& input)
        {
            return input.platform == artifact.platform;
        };

        const std::string file = dir + "/" + artifact.asset;
        const bool wanted = std::ranges::any_of(to, hasPlatform);
        if (wanted && !artifact.external() && StaticLayout::validSegment(artifact.asset) && Fs::existsAny(file))
        {
            found.push_back(file);
        }
    }

    return found;
}

std::vector<std::string> AutoDelta::lastReleases(const std::string& root, const std::vector<std::string>& packages,
                                                 int versions, std::string* error)
{
    std::vector<Input> to;

    if (!read(packages, &to, error) || to.empty())
    {
        return {};
    }

    const auto newer = [](const Version& a, const Version& b)
    {
        return Version::compare(a, b) > 0;
    };

    std::map<Version, std::vector<std::string>, decltype(newer)> found(newer); // newest first

    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(Fs::path(root + "/releases/" + to[0].product), ec))
    {
        const std::string dir = Fs::utf8(entry.path());
        const auto text = Fs::readFile(dir + "/manifest.json", 4 * 1024 * 1024);
        const auto manifest = text ? Manifest::fromJson(*text, nullptr) : std::nullopt;

        if (!manifest || manifest->product != to[0].product || Version::compare(manifest->version, to[0].version) >= 0)
        {
            continue;
        }

        // a release with nothing for these platforms doesn't count as one
        if (const std::vector<std::string> files = packagesFor(to, *manifest, dir); !files.empty())
        {
            std::vector<std::string>& all = found[manifest->version];

            all.insert(all.end(), files.begin(), files.end());
        }
    }

    std::vector<std::string> out;

    for (const auto& [version, files] : found)
    {
        if (versions-- <= 0)
        {
            break;
        }

        out.insert(out.end(), files.begin(), files.end());
    }

    return out;
}

} // namespace updraft::publish
