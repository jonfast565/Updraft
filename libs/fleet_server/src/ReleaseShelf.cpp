#include "ReleaseShelf.h"

#include "updraft/base/Fs.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

using updraft::Manifest;
using updraft::base::Fs;
using updraft::base::Time;

namespace files = std::filesystem;

std::int64_t ReleaseShelf::bytesIn(const std::string& folder)
{
    std::int64_t sum = 0;

    std::error_code ec;
    for (files::recursive_directory_iterator it(Fs::path(folder), ec), end; !ec && it != end; it.increment(ec))
    {
        std::error_code one;
        if (it->is_regular_file(one))
        {
            sum += std::int64_t(it->file_size(one));
        }
    }

    return sum;
}

ReleaseShelf::Json ReleaseShelf::policy() const
{
    const auto text = Fs::readFile(m_folder + "/channels.json", 8 * 1024 * 1024);

    return text ? Json::parse(*text).value_or(Json()) : Json();
}

// Anywhere in what the policy says of the product: a channel, a pin, a rollout, what a recall goes back to.
bool ReleaseShelf::names(const Json& policy, const std::string& product, const std::string& version)
{
    const auto in = [&version](const auto& self, const Json& j) -> bool
    {
        if (j.isString())
        {
            return j.asString() == version;
        }

        if (j.isArray())
        {
            const auto matches = [&](const Json& one)
            {
                return self(self, one);
            };

            return std::ranges::any_of(j.array(), matches);
        }

        const auto leadsTo = [&](const auto& member)
        {
            return member.first == version || self(self, member.second);
        };

        return j.isObject() && std::ranges::any_of(j.object(), leadsTo);
    };

    return in(in, policy["products"][product]);
}

std::optional<std::string> ReleaseShelf::approverOf(const updraft::Trust& trust, const std::string& manifest,
                                                    const std::string& signature)
{
    std::optional<std::string> name;
    const auto& file = trust.file();

    if (!file)
    {
        return name;
    }

    for (const updraft::Account& account : file->accounts)
    {
        if (updraft::certs::TrustEditor::approvedBy(account, { manifest, signature }))
        {
            name = account.label.empty() ? account.id : account.label;
        }
    }

    return name;
}

ReleaseShelf::Json ReleaseShelf::describe(const std::string& product, const std::string& tag, const Json& policy,
                                          const updraft::Trust& trust, TimePoint now) const
{
    const std::string folder = releaseOf(product, tag);
    const auto json = Fs::readFile(folder + "/manifest.json", kMaxManifest);
    const auto signature = Fs::readFile(folder + "/manifest.json.sig", updraft::Signatures::kMaxBytes);
    Json out = Json().set("product", product).set("tag", tag).set("bytes", bytesIn(folder));
    std::string why;
    const auto manifest = json && signature ? Manifest::fromJson(*json, &why) : std::nullopt;

    if (!manifest)
    {
        return out.set("problem", why.empty() ? "it is not complete" : why);
    }

    Json platforms = Json::Array{};

    for (const auto& artifact : manifest->artifacts)
    {
        platforms.push(artifact.platform);
    }

    out.set("version", manifest->version.toString())
        .set("platforms", std::move(platforms))
        .set("used", names(policy, product, manifest->version.toString()));

    if (manifest->released)
    {
        out.set("released", Time::toIso(*manifest->released));
    }

    if (const auto approver = approverOf(trust, *json, *signature))
    {
        out.set("by", *approver);
    }

    if (why = trust.vouched(updraft::DocumentKind::Release, updraft::Right::kRelease, *json, *signature, now);
        !why.empty())
    {
        out.set("problem", why);
    }

    return out;
}

void ReleaseShelf::findTags(const files::path& product, std::set<std::pair<std::string, std::string>>* found)
{
    std::error_code ec;
    for (const auto& tag : files::directory_iterator(product, ec))
    {
        if (found->size() < kMaxReleases && tag.is_directory(ec))
        {
            found->emplace(Fs::utf8(product.filename()), Fs::utf8(tag.path().filename()));
        }
    }
}

std::set<std::pair<std::string, std::string>> ReleaseShelf::all() const
{
    std::set<std::pair<std::string, std::string>> found;

    std::error_code ec;
    for (const auto& product : files::directory_iterator(Fs::path(m_folder + "/releases"), ec))
    {
        findTags(product.path(), &found);
    }

    return found;
}
