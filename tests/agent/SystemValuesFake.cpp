#include "SystemValuesFake.h"

#include "updraft/base/Text.h"

#include <map>

using namespace updraft;

SystemValuesFake::Outcome SystemValuesFake::run(const std::string& program, const std::vector<std::string>& args)
{
    const std::string name = program.substr(program.rfind('/') + 1);
    const std::string line = name + " " + base::Text::join(args, " ");

    told.push_back(line);

    if (const auto it = tools.find(line); it != tools.end())
    {
        return it->second;
    }

    if (name == "systemctl")
    {
        return systemctl(args);
    }

    if (name == "defaults")
    {
        return defaults(args);
    }

    return Outcome{};
}

SystemValuesFake::Outcome SystemValuesFake::systemctl(const std::vector<std::string>& a)
{
    if (a[0] == "is-enabled" || a[0] == "is-active")
    {
        return printed(on.contains(a[1]) ? (a[0] == "is-active" ? "active\n" : "enabled\n") : "disabled\n",
                       on.contains(a[1]) ? 0 : 1);
    }

    if (a[0] == "enable")
    {
        on.insert(a.back());
    }
    else
    {
        on.erase(a.back());
    }

    return printed("");
}

SystemValuesFake::Outcome SystemValuesFake::defaults(const std::vector<std::string>& a)
{
    const std::string at = a[1].substr(a[1].rfind('/') + 1) + " " + a[2];

    if (a[1].starts_with("/Library/Managed"))
    {
        return printed("", prefs.contains("managed " + at) ? 0 : 1);
    }

    if (a[0] == "delete")
    {
        prefs.erase(at);
        return printed("");
    }

    if (a[0] == "write")
    {
        static const std::map<std::string, std::string> types
        {
            {
                "-string",
                "string"
            },
            {
                "-int",
                "integer"
            },
            {
                "-float",
                "float"
            },
            {
                "-bool",
                "boolean"
            }
        };

        prefs[at] = { types.at(a[3]), a[3] == "-bool" ? (a[4] == "true" ? "1" : "0") : a[4] };
        return printed("");
    }

    const auto it = prefs.find(at);

    if (it == prefs.end())
    {
        return printed(base::Text::replaceAll(base::Text::replaceAll(none, "%1", a[1]), "%2", a[2]) + "\n", 1);
    }

    return printed(a[0] == "read-type" ? "Type is " + it->second.first + "\n" : it->second.second + "\n");
}
