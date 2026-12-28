#include "SystemForms.h"

#include "Make.h"
#include "updraft/model/SystemItems.h"
#include "updraft/settings/SettingShape.h"

#include <algorithm>
#include <map>

namespace updraft::settings
{

SettingShape SystemForms::services()
{
    const auto words = [](const base::Json& o)
    {
        return o["service"].asString() + (o["state"].asString() == "off" ? ": off" : ": running");
    };

    return list("Service", "system.services",
                {
                    system({ "windows", "macos", "linux" }),
                    Make::text("service", "Service", &SystemItems::serviceProblem, "As the machine calls it.", true),
                    Make::choice("state", "Is", { "Running", "Off" }, { "running", "off" })
                },
                base::Json().set("system", "linux").set("state", "running"), words);
}

SettingShape SystemForms::files()
{
    Part text = Make::text("text", "Text", &SystemItems::textProblem,
                           "Not secret: the fleet server can read it. At most 16 KiB.");
    text.kind = Part::Block;

    const auto words = [](const base::Json& o)
    {
        return o["path"].asString();
    };

    return list("File", "system.files",
                {
                    system(SystemItems::systems()), Make::text("path", "Path", &path, "The whole path there.", true),
                    text,
                    Make::choice("readers", "Who may read it",
                                 { "As it is; a new one everybody", "Everybody", "Only administrators" },
                                 { base::Json(), "everyone", "admins" }),
                    Make::text("restart", "Then restart", &SystemItems::serviceProblem,
                               "A service that reads this file. Empty: none.")
                },
                base::Json().set("system", "linux").set("text", ""), words);
}

SettingShape SystemForms::registry()
{
    const auto words = [](const base::Json& o)
    {
        return o["key"].asString() + "\\" + o["name"].asString() + " = " + o["value"].asString();
    };

    return list(
        "Value", "system.registry",
        {
            Make::text("key", "Key in HKEY_LOCAL_MACHINE", &SystemItems::registryKeyProblem, "Such as SOFTWARE\\Example.",
                       true),
            Make::text("name", "Value name", &SystemItems::wordProblem, "Empty: the key's default value."),
            Make::choice("type", "Type",
                         { "Text", "Text with %variables%", "Number, 32 bits", "Number, 64 bits", "Several lines" },
                         { "sz", "expand", "dword", "qword", "multi" }),
            value()
        },
        base::Json().set("type", "sz").set("value", ""), words);
}

SettingShape SystemForms::preferences()
{
    const auto words = [](const base::Json& o)
    {
        return o["file"].asString() + " " + o["key"].asString() + " = " + o["value"].asString();
    };

    return list("Preference", "system.preferences",
                {
                    Make::text("file", "File in /Library/Preferences", &SystemItems::preferenceFileProblem,
                               "Such as com.example.app.", true),
                    Make::text("key", "Key", &SystemItems::wordProblem, "", true), kinds(), typed(), answer()
                },
                base::Json().set("type", "text").set("value", ""), words);
}

SystemForms::Part SystemForms::typed()
{
    Part part = value();

    part.has = [](const base::Json& o)
    {
        return !yesNo(o);
    };

    return part;
}

SystemForms::Part SystemForms::answer()
{
    Part part = Make::choice("yes", "Value", { "Yes", "No" }, {});

    part.which = [](const base::Json& o)
    {
        return o["value"].asString() == "yes" ? 0 : 1;
    };

    part.pick = [](base::Json* o, int i)
    {
        o->set("value", i == 0 ? "yes" : "no");
    };

    part.has = &yesNo;
    return part;
}

SystemForms::Part SystemForms::kinds()
{
    static const std::vector<std::string> types{ "text", "number", "yesno" };
    Part part = Make::choice("type", "Type", { "Text", "Number", "Yes or no" }, {});

    part.which = [](const base::Json& o)
    {
        return int(
            std::max<std::ptrdiff_t>(0, std::find(types.begin(), types.end(), o["type"].asString()) - types.begin()) %
            std::ptrdiff_t(types.size()));
    };

    part.pick = [](base::Json* o, int i)
    {
        o->set("type", types[std::size_t(std::clamp(i, 0, 2))]).set("value", i == 2 ? "no" : "");
    };

    return part;
}

SystemForms::Part SystemForms::system(const std::vector<std::string>& which)
{
    static const std::map<std::string, std::string> names
    {
        {
            "windows",
            "Windows"
        },
        {
            "macos",
            "macOS"
        },
        {
            "linux",
            "Linux"
        },
        {
            "haiku",
            "Haiku"
        }
    };

    std::vector<std::string> words;
    std::vector<base::Json> values;

    for (const std::string& s : which)
    {
        words.push_back(names.at(s));
        values.emplace_back(s);
    }

    return Make::choice("system", "On", words, values);
}

SettingShape SystemForms::list(const char* entry, const char* setting, std::vector<Part> parts, base::Json fresh,
                               std::function<std::string(const base::Json&)> words)
{
    for (Part& p : parts)
    {
        p.has = [more = p.has](const base::Json& o)
        {
            return !left(o) && (!more || more(o));
        };
    }

    Part what = Make::choice("leave", "Here", { "As below", "Leave alone, whatever is set for more machines" }, {});

    what.which = [](const base::Json& o)
    {
        return left(o) ? 1 : 0;
    };

    what.pick = [fresh](base::Json* o, int i)
    {
        if ((i == 1) != left(*o))
        {
            *o = i == 1 ? base::Json().set("leave", true) : fresh;
        }
    };

    parts.insert(parts.begin(), std::move(what));

    SettingShape shape;
    shape.layout = SettingShape::Named;
    shape.entry = entry;
    shape.most = int(SystemItems::kMost);
    shape.fresh = std::move(fresh);

    shape.nameProblem = [](const std::string& n)
    {
        return std::string(SystemItems::validName(n) ? "" : "At most 40 lower-case letters, digits, - and _.");
    };

    shape.parts = std::move(parts);

    shape.problem = [setting](const base::Json& all)
    {
        return SystemItems::listProblem(setting, all);
    };

    shape.words = [words = std::move(words)](const base::Json& o)
    {
        return left(o) ? std::string("Left alone") : words(o);
    };

    return shape;
}

} // namespace updraft::settings
