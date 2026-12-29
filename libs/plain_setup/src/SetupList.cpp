#include "updraft/plain_setup/SetupList.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <array>
#include <set>

namespace updraft::plain_setup
{

using base::Json;
using base::Text;

namespace
{

constexpr std::int64_t kLargest = 0x7fffffff;
constexpr std::size_t kMostFiles = 100000;
constexpr std::array<const char*, 3> kOffers{ "", "menu", "path" };
constexpr int kFormat = 1;

}

std::int64_t SetupList::total() const
{
    std::int64_t sum = 0;

    for (const File& file : files)
    {
        sum += file.size;
    }

    return sum;
}

std::string SetupList::text() const
{
    Json::Array list;

    for (const File& file : files)
    {
        Json::Object one;
        one["path"] = file.path;

        if (file.isFolder)
        {
            one["folder"] = true;
        }
        else
        {
            one["size"] = file.size;
        }

        list.emplace_back(std::move(one));
    }

    Json::Object all;
    all["format"] = kFormat;
    all["id"] = id;
    all["name"] = name;
    all["version"] = version;
    all["publisher"] = publisher;
    all["system"] = system;
    all["folder"] = folder;
    all["offer"] = kOffers[std::size_t(offer)];
    all["starts"] = starts;
    all["files"] = std::move(list);

    return Json(std::move(all)).dump();
}

std::optional<SetupList> SetupList::read(std::string_view text, std::string* why)
{
    const auto json = text.size() <= kLongest ? Json::parse(text) : std::nullopt;

    if (!json || !json->isObject() || (*json)["format"].asInt() != kFormat)
    {
        *why = "the list of files can't be read";

        return std::nullopt;
    }

    SetupList out;
    out.id = (*json)["id"].asString();
    out.name = (*json)["name"].asString();
    out.version = (*json)["version"].asString();
    out.publisher = (*json)["publisher"].asString();
    out.system = (*json)["system"].asString();
    out.folder = (*json)["folder"].asString();
    out.starts = (*json)["starts"].asString();

    const auto offer = std::ranges::find(kOffers, (*json)["offer"].asString());

    if (offer == kOffers.end())
    {
        *why = "it is offered in an unknown place";

        return std::nullopt;
    }

    out.offer = Offer(offer - kOffers.begin());

    for (const Json& one : (*json)["files"].array())
    {
        const bool isFolder = one["folder"].asBool();

        out.files.push_back({ one["path"].asString(), isFolder ? 0 : one["size"].asInt(-1), isFolder });
    }

    *why = out.problem();

    return why->empty() ? std::optional(std::move(out)) : std::nullopt;
}

bool SetupList::isLine(const std::string& text, std::size_t longest)
{
    const auto isControl = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return !text.empty() && text.size() <= longest && Text::sanitizeUtf8(text) == text &&
           std::ranges::none_of(text, isControl);
}

std::string SetupList::nameProblem(std::string_view name)
{
    static const std::set<std::string> devices
    {
        "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9", "lpt1",
        "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
    };

    const auto isBad = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 ||
               std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos;
    };

    if (name.empty() || std::ranges::any_of(name, isBad) || name.back() == '.' || name.back() == ' ')
    {
        return "Windows doesn't take this name";
    }

    return devices.contains(Text::lower(std::string(name.substr(0, name.find('.')))))
               ? "Windows keeps this name for itself"
               : "";
}

std::string SetupList::pathProblem(std::string_view path)
{
    constexpr std::size_t kLongestPath = 200; // with the folder before it, Windows takes 259

    if (Text::sanitizeUtf8(path) != path)
    {
        return "a name can't be read";
    }

    for (const std::string& name : Text::split(path, '/'))
    {
        if (std::string why = nameProblem(name); !why.empty())
        {
            return why;
        }
    }

    return Text::utf16Length(path) > kLongestPath ? "a path is too long for Windows" : "";
}

std::string SetupList::filesProblem() const
{
    std::set<std::string> seen{ std::string(kFile), std::string(kRemover) };
    for (const File& file : files)
    {
        const std::string low = Text::lower(file.path);

        if (const std::string why = pathProblem(file.path); !why.empty())
        {
            return why + ": " + file.path;
        }

        if (low == kWork || low.starts_with(std::string(kWork) + "/"))
        {
            return "the installer needs this name for itself: " + file.path;
        }

        if (!seen.insert(low).second)
        {
            return "a name is there twice, or is the uninstaller's: " + file.path;
        }

        if (file.size < 0 || file.size > kLargest)
        {
            return "a size is wrong: " + file.path;
        }
    }

    return {};
}

std::string SetupList::problem() const
{
    constexpr std::size_t kLongestText = 200;

    const auto isIdPart = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
               c == '_';
    };

    if (id.empty() || id.size() > kLongestText || !std::ranges::all_of(id, isIdPart))
    {
        return "the product ID is wrong";
    }

    // Its name becomes a shortcut's
    if (!isLine(name, kLongestText) || !isLine(publisher, kLongestText) || !isLine(system, kLongestText) ||
        !isLine(folder, kLongestText) || !nameProblem(name).empty())
    {
        return "a name is missing or holds what Windows doesn't take";
    }

    if (!base::Version::parse(version))
    {
        return "the version is wrong";
    }

    if (files.empty() || files.size() > kMostFiles || total() > kLargest)
    {
        return files.empty() ? "it holds no files" : "it holds more than 2 GB or 100,000 files";
    }

    const auto isStarted = [this](const File& file)
    {
        return !file.isFolder && file.path == starts;
    };

    if (offer != Offer::Nowhere && std::ranges::none_of(files, isStarted))
    {
        return "it doesn't hold what it offers";
    }

    return filesProblem();
}

} // namespace updraft::plain_setup
