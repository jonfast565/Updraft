#include "updraft/bundle/BundleReader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/bundle/BundlePack.h"
#include "updraft/fleet/Collect.h"
#include "updraft/package/Tar.h"
#include "updraft/package/Zstd.h"
#include "updraft/model/SealedOutput.h"

#include <algorithm>

namespace updraft::bundle
{

using base::Json;

namespace
{

BundleReader::Bundle no(std::string why)
{
    return { {}, {}, std::move(why) };
}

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

    const auto o = SealedFiles::open(command, machine, *sealed, mySecret);

    if (!o)
    {
        return no(
            "This key does not open the files (it takes a key that approved the command), or they did not arrive whole.");
    }

    if (!machineKeys.empty() && !o->from(machineKeys))
    {
        return no("These files are not from that machine: its key did not sign them.");
    }

    Bundle b = read(o->archive, command, machine);
    b.unchecked = machineKeys.empty();
    return b;
}

BundleReader::Bundle BundleReader::read(std::string_view compressed, std::string_view command, std::string_view machine)
{
    Bundle b;

    if (std::string why = unpack(compressed, &b.tar); !why.empty())
    {
        return no(std::move(why));
    }

    std::string list, bad;
    bool first = true, inList = false;
    pkg::TarReader::Handler h;
    h.onEntry = [&](const pkg::TarEntry& e)
    {
        inList = first && e.path == BundlePack::kList;

        if (e.type != '0' || (first != inList) || (!first && !plainPath(e.path)))
        {
            bad = "The archive holds something other than the files that were asked for.";
        }

        if (!first)
        {
            b.files.push_back(e.path);
        }

        first = false;
        return bad.empty();
    };

    h.onData = [&](const char* d, std::int64_t n)
    {
        if (inList)
        {
            list.append(d, std::size_t(n));
        }

        return true;
    };

    h.onEntryEnd = []
    {
        return true;
    };

    pkg::TarReader reader(std::move(h));
    const auto err = reader.feed(b.tar.data(), std::int64_t(b.tar.size()));

    if (!bad.empty())
    {
        return no(bad);
    }

    if (err || reader.finish())
    {
        return no("The archive is damaged.");
    }

    if (std::string why = checkList(list, command, machine, b.files); !why.empty())
    {
        return no(std::move(why));
    }

    return b;
}

std::string BundleReader::content(const Bundle& b, const std::string& path)
{
    std::string out;
    bool wanted = false;
    pkg::TarReader::Handler h;
    h.onEntry = [&](const pkg::TarEntry& e)
    {
        wanted = e.path == path;
        return true;
    };

    h.onData = [&](const char* d, std::int64_t n)
    {
        if (wanted)
        {
            out.append(d, std::size_t(n));
        }

        return true;
    };

    h.onEntryEnd = []
    {
        return true;
    };

    pkg::TarReader reader(std::move(h));
    return reader.feed(b.tar.data(), std::int64_t(b.tar.size())) || reader.finish() ? std::string() : out;
}

std::string BundleReader::unpack(std::string_view compressed, std::string* tar)
{
    pkg::ZstdDecompressor zstd;
    bool tooLong = false;
    const auto err = zstd.feed(compressed,
                               [&](std::string_view b)
                               {
                                   tooLong = std::int64_t(tar->size() + b.size()) > kMaxTar;

                                   if (!tooLong)
                                   {
                                       tar->append(b);
                                   }

                                   return !tooLong;
                               });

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
    return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string::npos &&
           base::Text::sanitizeUtf8(name) == name &&
           std::none_of(name.begin(), name.end(),
                        [](char c)
                        {
                            return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
                        });
}

std::string BundleReader::checkList(const std::string& json, std::string_view command, std::string_view machine,
                                    const std::vector<std::string>& files)
{
    const auto o = Json::parse(json);

    if (!o || !o->isObject() || (*o)["v"].asInt() != 1)
    {
        return "The archive has no list of its files.";
    }

    if ((*o)["command"].asString() != command || (*o)["machine"].asString() != machine)
    {
        return "These files belong to another command or machine.";
    }

    std::vector<std::string> listed;

    for (const Json& e : (*o)["entries"].array())
    {
        for (const Json& f : e["files"].array())
        {
            listed.push_back(e["name"].asString() + "/" + f["name"].asString());
        }
    }

    return listed == files ? "" : "The archive does not hold what its list says.";
}

} // namespace updraft::bundle
