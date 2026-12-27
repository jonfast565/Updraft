#include "updraft/fleet/Netboot.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet/Command.h"

namespace updraft::fleet
{

using base::Json;

namespace
{

bool refuse(std::string* why, std::string text)
{
    if (why)
    {
        *why = std::move(text);
    }

    return false;
}

std::string folderOf(const std::string& path)
{
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

} // namespace

bool ProfilesFile::read(const std::string& path, Netboot* out, std::string* why)
{
    const auto text = base::Fs::readFile(path, 256 * 1024, why);

    if (!text)
    {
        return false;
    }

    return parse(*text, folderOf(path), out, why);
}

bool ProfilesFile::parse(std::string_view json, const std::string& folder, Netboot* out, std::string* why)
{
    auto doc = Json::parse(json);

    if (!doc)
    {
        return refuse(why, "the profiles file is not JSON");
    }

    Json list = doc->isObject() ? (*doc)["profiles"] : *doc;

    if (!list.isArray())
    {
        return refuse(why, "the profiles file must hold a list of profiles");
    }

    Json resolved = Json::Array{};

    for (Json p : list.array())
    {
        const std::string config = p["config"].asString();
        if (config.starts_with("@"))
        {
            const std::string name = config.substr(1);

            if (!Fetch::validName(name))
            {
                return refuse(why, "\"config\": \"@name\" must name a file next to the profiles file");
            }

            const auto body = base::Fs::readFile(folder + "/" + name, Netboot::kMaxConfigBytes + 1, why);

            if (!body)
            {
                return refuse(why, "cannot read " + name);
            }

            p.set("config", *body);
        }

        resolved.push(std::move(p));
    }

    return Netboot::read(resolved, out, why, true);
}

std::string ProfilesFile::text(const Netboot& n)
{
    return Json().set("profiles", Netboot::toJson(n)).dump(2) + "\n";
}

} // namespace updraft::fleet
