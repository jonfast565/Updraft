#include "updraft/bundle/BundleReader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/bundle/BundlePack.h"
#include "updraft/fleet/Collect.h"
#include "updraft/model/SealedFiles.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarReader.h"
#include "updraft/package/ZstdDecompressor.h"

#include <algorithm>

namespace updraft::bundle
{

using base::Json;

BundleReader::Bundle BundleReader::no(std::string why)
{
    return { {}, {}, std::move(why) };
}

BundleReader::Bundle BundleReader::open(std::string_view base64, std::string_view mySecret, std::string_view command,
                                        std::string_view machine, const std::vector<std::string>& machineKeys)
{
    if (base64.empty())
    {
        return no("There are no files in this command's output.");
    }

    const auto sealed = base::Crypto::fromBase64Up(base64, 8 * 1024 * 1024);

    if (!sealed)
    {
        return no("The files did not arrive whole.");
    }

    const auto files = SealedFiles::open(command, machine, *sealed, mySecret);

    if (!files)
    {
        return no(
            "This key does not open the files (it takes a key that approved the command), or they did not arrive whole.");
    }

    if (!machineKeys.empty() && !files->from(machineKeys))
    {
        return no("These files are not from that machine: its key did not sign them.");
    }

    Bundle bundle = read(files->archive, command, machine);
    bundle.unchecked = machineKeys.empty();

    return bundle;
}

BundleReader::Bundle BundleReader::read(std::string_view compressed, std::string_view command, std::string_view machine)
{
    Bundle bundle;

    if (std::string why = unpack(compressed, &bundle.tar); !why.empty())
    {
        return no(std::move(why));
    }

    std::string list;
    std::string bad;
    bool first = true;
    bool inList = false;
    pkg::TarReader::Handler handler;

    handler.onEntry = [&](const pkg::TarEntry& e)
    {
        inList = first && e.path == BundlePack::kList;

        if (e.type != '0' || (first != inList) || (!first && !plainPath(e.path)))
        {
            bad = "The archive holds something other than the files that were asked for.";
        }

        if (!first)
        {
            bundle.files.push_back(e.path);
        }

        first = false;
        return bad.empty();
    };

    handler.onData = [&](const char* d, std::int64_t n)
    {
        if (inList)
        {
            list.append(d, std::size_t(n));
        }

        return true;
    };

    handler.onEntryEnd = []
    {
        return true;
    };

    pkg::TarReader reader(std::move(handler));
    const auto err = reader.feed(bundle.tar.data(), std::int64_t(bundle.tar.size()));

    if (!bad.empty())
    {
        return no(bad);
    }

    if (err || reader.finish())
    {
        return no("The archive is damaged.");
    }

    if (std::string why = checkList(list, command, machine, bundle.files); !why.empty())
    {
        return no(std::move(why));
    }

    return bundle;
}

std::string BundleReader::content(const Bundle& b, const std::string& path)
{
    std::string out;
    bool wanted = false;
    pkg::TarReader::Handler handler;

    handler.onEntry = [&](const pkg::TarEntry& e)
    {
        wanted = e.path == path;
        return true;
    };

    handler.onData = [&](const char* d, std::int64_t n)
    {
        if (wanted)
        {
            out.append(d, std::size_t(n));
        }

        return true;
    };

    handler.onEntryEnd = []
    {
        return true;
    };

    pkg::TarReader reader(std::move(handler));

    return reader.feed(b.tar.data(), std::int64_t(b.tar.size())) || reader.finish() ? std::string() : out;
}

std::string BundleReader::unpack(std::string_view compressed, std::string* tar)
{
    pkg::ZstdDecompressor zstd;
    bool tooLong = false;

    const auto sink = [&](std::string_view b)
    {
        tooLong = std::int64_t(tar->size() + b.size()) > kMaxTar;

        if (!tooLong)
        {
            tar->append(b);
        }

        return !tooLong;
    };

    const auto err = zstd.feed(compressed, sink);

    if (tooLong)
    {
        return "The archive is larger than any the agent makes.";
    }

    return err || !zstd.finished() ? "The archive is damaged." : "";
}

// <entry>/<file>, which cannot leave the folder it is unpacked in on any system.
bool BundleReader::plainPath(const std::string& p)
{
    const std::size_t slash = p.find('/');

    if (slash == std::string::npos || !fleet::Collect::validName(std::string_view(p).substr(0, slash)))
    {
        return false;
    }

    const std::string name = p.substr(slash + 1);

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string::npos &&
           base::Text::sanitizeUtf8(name) == name && std::none_of(name.begin(), name.end(), matches);
}

std::string BundleReader::checkList(const std::string& json, std::string_view command, std::string_view machine,
                                    const std::vector<std::string>& files)
{
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isObject() || (*parsed)["v"].asInt() != 1)
    {
        return "The archive has no list of its files.";
    }

    if ((*parsed)["command"].asString() != command || (*parsed)["machine"].asString() != machine)
    {
        return "These files belong to another command or machine.";
    }

    std::vector<std::string> listed;

    for (const Json& e : (*parsed)["entries"].array())
    {
        for (const Json& f : e["files"].array())
        {
            listed.push_back(e["name"].asString() + "/" + f["name"].asString());
        }
    }

    return listed == files ? "" : "The archive does not hold what its list says.";
}

} // namespace updraft::bundle
