#include "SystemCommand.h"

#include "Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Registry.h"

namespace updraft::uds
{

using base::Json;
using base::Text;

bool SystemCommand::run(const std::string& program, const std::vector<std::string>& args, std::string* err)
{
    base::Process::Options options;
    options.timeoutMs = 60000;
    const base::Process::Outcome outcome = base::Process::run(program, args, options);

    if (outcome.ok())
    {
        return true;
    }

    if (err)
    {
        *err = Text::trimmed(program + " " + Text::join(args, " ") +
                             " failed: " + (outcome.error.empty() ? Text::trimmed(outcome.output) : outcome.error));
    }

    return false;
}

Json SystemCommand::undo(const SystemRules::Commands& cmds)
{
    Json arr = Json::Array{};

    for (const SystemRules::Command& c : cmds)
    {
        Json words = Json::Array{};

        for (const std::string& w : c)
        {
            words.push(w);
        }

        arr.push(std::move(words));
    }

    return Json().set("k", "os_cmd").set("cmds", std::move(arr));
}

std::string SystemCommand::applyUndo(const Json& a)
{
    std::vector<std::string> errors;

    for (const Json& v : a["cmds"].array())
    {
        std::vector<std::string> list;

        for (const Json& s : v.array())
        {
            list.push_back(s.asString());
        }

        if (list.empty())
        {
            continue;
        }

        std::string err;
        if (!run(list.front(), { list.begin() + 1, list.end() }, &err))
        {
            errors.push_back(err);
        }
    }

    return Text::join(errors, "\n");
}

std::string SystemCommand::applyServiceRemove(const Json& a)
{
    const std::string& root = a["root"].asString();
    const std::string& name = a["name"].asString();
    std::string err;

    if (root.empty())
    {
        if (!kWindowsNative)
        {
            return "service removal needs native Windows support";
        }

        return run("sc.exe", { "delete", name }, &err) ? std::string() : err;
    }

    const auto reg = Registry::open(root, &err);

    if (!reg)
    {
        return err;
    }

    return reg->removeTree("HKLM\\SYSTEM\\CurrentControlSet\\Services\\" + name, &err) ? std::string() : err;
}

} // namespace updraft::uds
