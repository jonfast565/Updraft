#include "updraft/files/Operation.h"

#include "updraft/files/Names.h"

#include <array>
#include <set>

namespace updraft::files
{

using base::Json;

namespace
{

constexpr std::array<const char*, 7> kNames{ "get", "send", "copy", "move", "make-folder", "rename", "delete" };

} // namespace

const char* Operation::name(Kind kind)
{
    return kNames[std::size_t(kind)];
}

std::optional<Operation::Kind> Operation::kindOf(const std::string& name)
{
    for (std::size_t i = 0; i < kNames.size(); ++i)
    {
        if (name == kNames[i])
        {
            return Kind(i);
        }
    }

    return std::nullopt;
}

std::string Operation::pathsProblem() const
{
    if (paths.empty() || paths.size() > kPaths)
    {
        return "it names no file, or more than " + std::to_string(kPaths);
    }

    std::set<std::string> names;
    for (const std::string& path : paths)
    {
        const bool good = kind == Kind::Send ? Names::part(path) : Names::absolute(path);
        if (!good)
        {
            return "this is no path: " + path.substr(0, 100);
        }

        if (kind != Kind::Send && Names::folderOf(path).empty())
        {
            return "a whole volume can't be moved, copied or deleted";
        }

        // they arrive beside each other
        if (kind != Kind::Delete && !names.insert(Names::last(path)).second)
        {
            return "two of them have the same name";
        }
    }

    return {};
}

std::string Operation::problem() const
{
    if (std::string why = pathsProblem(); !why.empty())
    {
        return why;
    }

    const bool one = kind == Kind::Rename || kind == Kind::MakeFolder;
    if (one && paths.size() != 1)
    {
        return "only one at a time can be made or renamed";
    }

    if (kind == Kind::Rename)
    {
        return Names::part(to) ? "" : "this can't be a name";
    }

    if (kind == Kind::Get || kind == Kind::Delete || kind == Kind::MakeFolder)
    {
        return to.empty() ? "" : "it names a place to go to, and needs none";
    }

    return Names::absolute(to) ? "" : "it doesn't say where to";
}

Json Operation::toJson() const
{
    Json list = Json(Json::Array());

    for (const std::string& path : paths)
    {
        list.push(path);
    }

    Json out = Json().set("kind", name(kind)).set("paths", list);

    if (!to.empty())
    {
        out.set("to", to);
    }

    if (replace)
    {
        out.set("replace", true);
    }

    if (bytes > 0)
    {
        out.set("bytes", std::int64_t(bytes));
    }

    return out;
}

std::optional<Operation> Operation::read(const Json& json, std::string* why)
{
    const auto refuse = [why](const std::string& text)
    {
        *why = text;

        return std::nullopt;
    };

    for (const auto& [key, value] : json.object())
    {
        if (key != "kind" && key != "paths" && key != "to" && key != "replace" && key != "bytes")
        {
            return refuse("unknown field " + key.substr(0, 40));
        }
    }

    const auto kind = kindOf(json["kind"].asString());

    if (!json.isObject() || !kind || !json["paths"].isArray())
    {
        return refuse("no kind of file operation");
    }

    Operation out;
    out.kind = *kind;

    for (const Json& path : json["paths"].array())
    {
        if (!path.isString())
        {
            return refuse("a path is no text");
        }

        out.paths.push_back(path.asString());
    }

    if ((json.contains("to") && !json["to"].isString()) || (json.contains("replace") && !json["replace"].isBool()) ||
        (json.contains("bytes") && json["bytes"].integer().value_or(-1) < 0))
    {
        return refuse("a field has the wrong type");
    }

    out.to = json["to"].asString();
    out.replace = json["replace"].asBool();
    out.bytes = std::uint64_t(json["bytes"].integer().value_or(0));

    if (const std::string problem = out.problem(); !problem.empty())
    {
        return refuse(problem);
    }

    return out;
}

} // namespace updraft::files
