#include "updraft/github/StaticLayout.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Url.h"

#include <filesystem>

namespace updraft
{

using base::Json;

bool StaticLayout::validSegment(std::string_view s)
{
    if (s.empty() || s == "." || s.find("..") != std::string_view::npos)
    {
        return false;
    }

    for (const char ch : s)
    {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '/' || c == '\\' || c == '?' || c == '#' || c == '%' || c < 0x20 || c == 0x7f)
        {
            return false;
        }
    }

    const std::size_t units = base::Text::utf16Length(s);

    return units > 0 && units <= 200 && base::Text::fromUtf16(base::Text::toUtf16(s)) == s; // valid UTF-8 only
}

std::string StaticLayout::releaseDir(const std::string& product, const std::string& tag)
{
    return "releases/" + product + "/" + tag;
}

std::string StaticLayout::encodeSegment(std::string_view s)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    static constexpr std::string_view kKeep = "-._~!$&'()*+,;=:@";
    std::string out;

    for (const char ch : s)
    {
        const auto c = static_cast<unsigned char>(ch);

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            kKeep.find(ch) != std::string_view::npos)
        {
            out += ch;
            continue;
        }

        out += '%';
        out += kHex[c >> 4];
        out += kHex[c & 15];
    }

    return out;
}

std::string StaticLayout::under(const std::string& base, const std::string& relative)
{
    std::string folder = base.substr(0, base.find_first_of("?#")); // the base folder, without query or fragment

    if (folder.empty() || folder.back() != '/')
    {
        folder += '/';
    }

    const auto root = base::Url::parse(folder);

    if (!root)
    {
        return {};
    }

    std::string encoded;

    for (const std::string& seg : base::Text::split(relative, '/'))
    {
        encoded += (encoded.empty() ? "" : "/") + encodeSegment(seg);
    }

    const auto resolved = base::Url::resolve(*root, encoded);

    return resolved ? resolved->toString() : std::string();
}

std::string StaticLayout::assetUrl(const std::string& base, const std::string& product, const std::string& tag,
                                   const std::string& name)
{
    return under(base, releaseDir(product, tag) + "/" + name);
}

std::string StaticLayout::indexJson(const std::string& tag,
                                    const std::vector<std::pair<std::string, std::int64_t>>& assets)
{
    Json list = Json::Array();

    for (const auto& [name, size] : assets)
    {
        list.push(Json().set("name", name).set("size", size));
    }

    Json json;

    json.set("tag", tag).set("published", base::Time::toIso(base::Time::now())).set("assets", std::move(list));
    return json.dump(4) + "\n";
}

std::map<std::string, std::int64_t> StaticLayout::listedIn(const std::string& dir)
{
    std::map<std::string, std::int64_t> listed;
    const auto index = base::Fs::readFile(dir + "/index.json", 4 * 1024 * 1024);
    const auto doc = index ? Json::parse(*index) : std::nullopt;

    if (!doc)
    {
        return listed;
    }

    std::error_code ec;
    for (const Json& asset : (*doc)["assets"].array())
    {
        const std::string& name = asset["name"].asString();
        if (validSegment(name) && std::filesystem::exists(base::Fs::path(dir + "/" + name), ec))
        {
            listed[name] = asset["size"].asInt();
        }
    }

    return listed;
}

bool StaticLayout::writeRelease(const std::string& root, const std::string& product, const std::string& tag,
                                const std::map<std::string, std::string>& files, std::string* error, Take take)
{
    const auto fail = [&](const std::string& m)
    {
        if (error)
        {
            *error = m;
        }

        return false;
    };

    if (!validSegment(product) || !validSegment(tag))
    {
        return fail("'" + product + "' / '" + tag + "' cannot be used as folder names");
    }

    const std::string dir = root + "/" + releaseDir(product, tag);

    if (!base::Fs::makeDirs(dir))
    {
        return fail("cannot create " + dir);
    }

    std::error_code ec;

    // keep what is already published there, replacing assets of the same name
    std::map<std::string, std::int64_t> listed = listedIn(dir);

    for (const auto& [name, source] : files)
    {
        if (!validSegment(name) || name == "index.json")
        {
            return fail("'" + name + "' cannot be an asset name");
        }

        const auto dest = base::Fs::path(dir + "/" + name);
        const auto tmp = base::Fs::path(dir + "/" + name + ".tmp");

        std::filesystem::remove(tmp, ec);

        if (take == Take::Copy && !std::filesystem::copy_file(base::Fs::path(source), tmp, ec))
        {
            return fail("cannot copy " + source + " to " + dir);
        }

        std::filesystem::rename(take == Take::Copy ? tmp : base::Fs::path(source), dest, ec);

        if (ec)
        {
            return fail("cannot write " + dir + "/" + name);
        }

        listed[name] = std::int64_t(std::filesystem::file_size(dest, ec));
    }

    std::vector<std::pair<std::string, std::int64_t>> assets(listed.begin(), listed.end());

    // readable like the assets next to it (a web server serves the folder), replaced in one rename
    if (!base::Fs::writeFileAtomic(dir + "/index.json", indexJson(tag, assets), base::Fs::Access::KeepOrShared))
    {
        return fail("cannot write " + dir + "/index.json");
    }

    return true;
}

} // namespace updraft
