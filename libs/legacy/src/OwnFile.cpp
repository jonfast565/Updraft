#include "updraft/legacy/OwnFile.h"

#include "updraft/base/Crypto.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/StateFile.h"
#include "updraft/model/HomeFleet.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingsEdit.h"

#include <functional>
#include <map>

namespace updraft::legacy
{

using base::Json;
using settings::OwnSettings;
using settings::SettingRows;
using settings::SettingsEdit;

namespace
{

constexpr const char* kFleets[] =
{
    "root_certificate", "source.url", "source.kind", "policy_repo", "policy_ref", "report.url", "enroll_code"
}; // what a fleet says about itself

}

Json OwnFile::list(const std::vector<std::string>& all)
{
    Json out = Json::Array{};

    for (const std::string& s : all)
    {
        out.push(s);
    }

    return out;
}

SettingsKeeper OwnFile::keeperOf(Host& host, const std::string& folder)
{
    std::string ignored;
    const auto state = StateFile(host, folder).load(&ignored);

    return SettingsKeeper::parse(state ? state->settings : std::string());
}

Json OwnFile::ownOf(Host& host, const std::string& folder, std::string* why)
{
    const auto text = Files::read(host, CentralSettings::fileOf(host, folder), Config::kMaxBytes, why);
    const auto own = text ? Json::parse(*text, why) : std::nullopt;

    return own && own->isObject() ? *own : Json();
}

// What counts here: without a file the computer goes by Updraft's own releases, and only the window makes a file of it.
Json OwnFile::ownOrHome(Host& host, const std::string& folder, std::string* why)
{
    return Files::exists(host, CentralSettings::fileOf(host, folder))
               ? ownOf(host, folder, why)
               : Json::parse(CentralSettings::home(host)).value_or(Json());
}

std::vector<std::string> OwnFile::paths(const Host& host)
{
    std::vector<std::string> all =
    {
        "report.url", "report.find", "root_certificate", "machine_id", "proxy", "policy_path", "min_policy_serial"
    };

    if (host.paths().style() != Paths::Style::Windows)
    {
        all.emplace_back("applications");
    }

    for (const std::string_view path : Config::followed())
    {
        if (CentralSettings::follows(path, host))
        {
            all.emplace_back(path);
        }
    }

    return all;
}

// How the system's own settings stood when they were last looked at.
SystemReport::States OwnFile::statesOf(Host& host, const std::string& folder)
{
    std::string why;
    const auto state = StateFile(host, folder).load(&why);
    const auto report = SystemReport::read(Json::parse(state ? state->system : "").value_or(Json()));

    return report ? report->states : SystemReport::States{};
}

// Lists and texts that are empty have nothing to say; everything else is as Config has it.
Json OwnFile::inForce(const Config& c, const std::string& path)
{
    using Get = std::function<Json(const Config&)>;

    static const std::map<std::string, Get> all =
    {
        {
            "install_mode",
            [](const Config& x)
            {
                return Json(x.automatic ? "auto" : "ask");
            }
        },
        {
            "undo_window_hours",
            [](const Config& x)
            {
                return Json(x.undoWindowHours);
            }
        },
        {
            "policy_path",
            [](const Config& x)
            {
                return Json(x.policyPath);
            }
        },
        {
            "min_policy_serial",
            [](const Config& x)
            {
                return Json(x.minPolicySerial);
            }
        },
        {
            "report.find",
            [](const Config& x)
            {
                return Json(x.report.find);
            }
        },
        {
            "report.state",
            [](const Config& x)
            {
                return Json(x.report.state);
            }
        },
        {
            "report.telemetry",
            [](const Config& x)
            {
                return Json(x.report.telemetry);
            }
        },
        {
            "report.disks",
            [](const Config& x)
            {
                return Json(x.report.disks);
            }
        },
        {
            "report.identify",
            [](const Config& x)
            {
                return Json(x.report.identify);
            }
        },
        {
            "report.details",
            [](const Config& x)
            {
                return Json(x.report.details);
            }
        },
        {
            "report.commands",
            [](const Config& x)
            {
                return Json(x.report.commands);
            }
        },
        {
            "report.live",
            [](const Config& x)
            {
                return Json(x.report.live);
            }
        },
        {
            "report.software",
            [](const Config& x)
            {
                return Json(x.report.software);
            }
        },
        {
            "report.requests",
            [](const Config& x)
            {
                return Json(x.report.requests);
            }
        },
        {
            "restart.enabled",
            [](const Config& x)
            {
                return Json(x.restart.enabled);
            }
        },
        {
            "restart.defer_hours",
            [](const Config& x)
            {
                return Json(x.restart.deferHours);
            }
        },
        {
            "restart.warn_minutes",
            [](const Config& x)
            {
                return Json(x.restart.warnMinutes);
            }
        },
        {
            "messages.enabled",
            [](const Config& x)
            {
                return Json(x.messages);
            }
        },
        {
            "automation.enabled",
            [](const Config& x)
            {
                return Json(x.automation);
            }
        },
        {
            "automation.build_folder",
            [](const Config& x)
            {
                return Json(x.buildFolder);
            }
        },
        {
            "external_installers.enabled",
            [](const Config& x)
            {
                return Json(x.external.enabled);
            }
        },
        {
            "external_installers.without_grant",
            [](const Config& x)
            {
                return Json(x.external.withoutGrant);
            }
        },
        {
            "portal.enabled",
            [](const Config& x)
            {
                return Json(x.portal.enabled);
            }
        },
        {
            "scripts.enabled",
            [](const Config& x)
            {
                return Json(x.scripts.enabled);
            }
        },
        {
            "scripts.interpreters",
            [](const Config& x)
            {
                return list(x.scripts.interpreters);
            }
        },
        {
            "scripts.max_output_kib",
            [](const Config& x)
            {
                return Json(x.scripts.maxOutputKib);
            }
        },
        {
            "collect.enabled",
            [](const Config& x)
            {
                return Json(x.collect.enabled);
            }
        },
        {
            "collect.max_kib",
            [](const Config& x)
            {
                return Json(x.collect.maxKib);
            }
        },
        {
            "files.enabled",
            [](const Config& x)
            {
                return Json(x.files.enabled);
            }
        },
        {
            "files.change",
            [](const Config& x)
            {
                return Json(x.files.change);
            }
        },
        {
            "files.folders",
            [](const Config& x)
            {
                return list(x.files.folders);
            }
        },
        {
            "files.at_once",
            [](const Config& x)
            {
                return Json(x.files.atOnce);
            }
        },
        {
            "files.max_minutes",
            [](const Config& x)
            {
                return Json(x.files.maxMinutes);
            }
        },
        {
            "files.max_gib",
            [](const Config& x)
            {
                return Json(x.files.maxGib);
            }
        },
        {
            "desktop.enabled",
            [](const Config& x)
            {
                return Json(x.desktop.enabled);
            }
        },
        {
            "desktop.control",
            [](const Config& x)
            {
                return Json(x.desktop.control);
            }
        },
        {
            "desktop.ask",
            [](const Config& x)
            {
                return Json(x.desktop.ask);
            }
        },
        {
            "desktop.max_minutes",
            [](const Config& x)
            {
                return Json(x.desktop.maxMinutes);
            }
        },
        {
            "desktop.max_fps",
            [](const Config& x)
            {
                return Json(x.desktop.maxFps);
            }
        },
        {
            "self_update.enabled",
            [](const Config& x)
            {
                return Json(x.selfUpdate);
            }
        },
        {
            "self_service.health",
            [](const Config& x)
            {
                return Json(x.selfService.health);
            }
        },
        {
            "self_service.programs",
            [](const Config& x)
            {
                return Json(x.selfService.programs);
            }
        },
        {
            "self_service.help",
            [](const Config& x)
            {
                return Json(x.selfService.help);
            }
        },
        {
            "self_service.services",
            [](const Config& x)
            {
                return list(x.selfService.services);
            }
        },
        {
            "system.apply",
            [](const Config& x)
            {
                return Json(x.system.apply == SystemItems::Apply::Keep    ? "keep"
                            : x.system.apply == SystemItems::Apply::Watch ? "watch"
                                                                          : "off");
            }
        },
    };

    const auto it = all.find(path);

    return it == all.end() ? Json() : it->second(c);
}

Json OwnFile::view(Host& host, const std::string& folder)
{
    std::string why;
    const Json own = ownOrHome(host, folder, &why);
    const auto now = CentralSettings::load(host, folder, false, &why);

    const auto charset = [&now](const std::string& path)
    {
        return now ? inForce(*now, path) : Json();
    };

    auto rows =
        SettingRows::of(own.isNull() ? Json(Json::Object{}) : own, keeperOf(host, folder), paths(host), charset);

    const auto states = statesOf(host, folder);
    for (auto& r : rows.rows)
    {
        r.system = SystemReport::below(states, r.path);
    }

    const auto root = base::Crypto::fromBase64Up(own["root_certificate"].asString(), 8192);
    Json json = Json()
                    .set("root", root && !root->empty() ? base::Crypto::sha256Hex(*root) : std::string())
                    .set("fleet", !own["report"]["url"].isNull())
                    .set("paths", std::string(host.paths().builder().name()))
                    .set("https", host.speaksHttps())
                    .set("problem", now ? std::string() : why);

    if (!own.isNull())
    {
        json.set("settings", rows.toJson()); // without a file there is nothing to change: joining makes one
    }

    return json;
}

void OwnFile::show(Host& host, const std::string& folder)
{
    const std::string file = host.paths().join(folder, kShown);
    const std::string text = view(host, folder).dump();
    std::string ignored;

    if (Files::exists(host, file) && Files::read(host, file, Config::kMaxBytes * 4, &ignored) == text)
    {
        return;
    }

    Files::write(host, file, text, &ignored); // what can't be shown is no reason to do less
}

std::string OwnFile::taken(Host& host, const std::string& file, const std::string& sha256, std::string* text)
{
    std::string why;
    const auto in = host.openLog(file); // others may have put it there

    if (!in)
    {
        return "cannot open " + file;
    }

    const auto all = Files::read(*in, file, SettingsEdit::kMaxBytes, &why);

    if (!all)
    {
        return why;
    }

    if (base::Crypto::sha256Hex(*all) != sha256)
    {
        return "the changes are not the ones that were made in the window";
    }

    *text = *all;

    return {};
}

std::string OwnFile::apply(Host& host, const std::string& folder, const std::string& file, const std::string& sha256)
{
    std::string text;
    std::string why = taken(host, file, sha256, &text);

    if (!why.empty())
    {
        return why;
    }

    const auto edit = SettingsEdit::parse(text, &why);

    if (!edit)
    {
        return why;
    }

    const std::string at = CentralSettings::fileOf(host, folder);
    const std::string home = Files::exists(host, at) ? std::string() : CentralSettings::home(host);
    const auto own = home.empty() ? Files::read(host, at, Config::kMaxBytes, &why) : std::optional(home);

    if (!own)
    {
        return why;
    }

    const SettingsKeeper fleet = keeperOf(host, folder);

    const OwnSettings::Reader reader
    {
        [&host](const Json& c, std::string* w)
        {
            return CentralSettings::alone(c, host, w);
        },
        settings::SettingsFor::OldClients,
        [&](const Json& o)
        {
            return CentralSettings::merged(o, fleet, host);
        }
    };

    const auto next = OwnSettings::apply(*own, fleet, *edit, reader, &why);

    return next ? write(host, folder, *next) : why;
}

std::string OwnFile::joinProblem(const Json& o)
{
    if (!o.isObject() || o["enroll_code"].asString().empty())
    {
        return "That is no settings file to join a fleet with.";
    }

    if (!o["report"]["url"].asString().starts_with("http://"))
    {
        return "That file is for newer systems. Choose Old system when you make the code.";
    }

    return o["root_certificate"].asString().empty() || o["source"]["url"].asString().empty()
               ? "There is no fleet in that file."
               : "";
}

std::string OwnFile::join(Host& host, const std::string& folder, const std::string& file, const std::string& sha256)
{
    std::string text;
    std::string why = taken(host, file, sha256, &text);

    if (!why.empty())
    {
        return why;
    }

    const auto fleets = Json::parse(text, &why);

    if (!fleets)
    {
        return why;
    }

    return joinAs(host, folder, *fleets);
}

std::string OwnFile::joinAs(Host& host, const std::string& folder, const Json& fleets)
{
    std::string why = joinProblem(fleets);

    if (!why.empty())
    {
        return why;
    }

    std::string none;
    const Json before = ownOf(host, folder, &none);
    Json next = !CentralSettings::alone(before, host, &none) ? fleets
                : HomeFleet::builtIn().isIn(before)          ? HomeFleet::without(before)
                                                             : before;

    for (const auto& [key, value] : fleets.object())
    {
        if (!next.contains(key))
        {
            next.set(key, value);
        }
    }

    for (const char* path : kFleets)
    {
        SettingsSchema::set(&next, path, SettingsSchema::at(fleets, path));
    }

    if (!CentralSettings::alone(next, host, &why))
    {
        return why;
    }

    if (why = write(host, folder, next.dump(2) + "\n"); !why.empty())
    {
        return why;
    }

    if (before["root_certificate"] != next["root_certificate"])
    {
        leaveFleet(host, folder);
    }

    return {};
}

// What is installed here stays known; what the fleet before said, signed and set goes.
void OwnFile::leaveFleet(Host& host, const std::string& folder)
{
    std::string why;
    const StateFile file(host, folder);
    const auto before = file.load(&why);

    if (!before)
    {
        return;
    }

    State next;
    next.products = before->products;
    next.chosen = before->chosen;
    next.history = before->history;
    next.paused = before->paused;
    next.machine = before->machine;

    file.save(next, &why);
}

std::string OwnFile::write(Host& host, const std::string& folder, const std::string& text)
{
    std::string why;
    const std::string file = CentralSettings::fileOf(host, folder);
    const std::string next = host.paths().join(folder, "config.new");

    host.remove(next);

    if (!Files::writePrivate(host, next, text, &why))
    {
        return why;
    }

    if ((!Files::exists(host, file) || host.remove(file)) && host.rename(next, file))
    {
        return {};
    }

    return "cannot write " + file;
}

} // namespace updraft::legacy
