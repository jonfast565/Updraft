#include "DoctorCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"

#include <algorithm>
#include <iostream>
#include <map>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Time;
using updraft::fleet::KeyFingerprint;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
constexpr int kLookedAt = 10;

const char* const kText =
    "usage: updraftctl fleet doctor MACHINE --server URL [--token-file FILE]   (its id, the start of it, or its label; exit code 1: something is wrong)\n";

} // namespace

bool DoctorCommand::has(const Json& list, const std::string& text)
{
    const auto hasAsString = [&](const Json& v)
    {
        return v.asString() == text;
    };

    return list.isArray() && std::any_of(list.array().begin(), list.array().end(), hasAsString);
}

int DoctorCommand::run(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet doctor", "Why a machine does not answer");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .positionals(1, 1, "MACHINE");

    std::string why;
    if (!line.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << kText;
        return kUsage;
    }

    if (line.helpRequested())
    {
        std::cout << kText << "\n" << line.helpText();
        return kOk;
    }

    FleetProfile::fill(&line);

    if (!line.isSet("server"))
    {
        std::cerr << "error: --server is needed\n" << kText;
        return kUsage;
    }

    return DoctorCommand(line).look();
}

std::optional<Json> DoctorCommand::get(const std::string& path, std::string* why) const
{
    const std::string server = m_p.value("server");

    return FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("token-file")), "GET", path, {}, why);
}

int DoctorCommand::look()
{
    std::string why;
    const auto all = get("/admin/machines", &why);

    if (!all)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    const std::string server = m_p.value("server");
    const auto ids = FleetCommand::machineIds(server, FleetCommand::tokenFor(server, m_p.value("token-file")),
                                              { m_p.positional()[0] }, &why);

    for (const Json& m : (*all)["machines"].array())
    {
        if (ids && m["id"].asString() == ids->front())
        {
            m_machine = m;
        }
    }

    if (!m_machine.isObject())
    {
        std::cout
            << (ids ? "The server has never heard from it.\n" : why + "\n")
            << "  On the machine: is updraftd running (updraftctl agent status), and is report.url in its agent.json this server's address, ending in /v1/report?\n"
            << "  It must have joined that server with a code: updraftd enrol.\n";
        return kFail;
    }

    m_id = ids->front();
    std::cout << (m_machine["label"].asString().empty() ? m_id : m_machine["label"].asString() + " (" + m_id + ")")
              << ", agent " << m_machine["agent"].asString() << ", " << m_machine["platform"].asString() << "\n";
    presence();
    trust();
    commands();

    if (m_problems == 0)
    {
        std::cout << "Nothing wrong from here.\n";
    }

    return m_problems == 0 ? kOk : kFail;
}

void DoctorCommand::fine(const std::string& text)
{
    std::cout << "  ok     " << text << "\n";
}

void DoctorCommand::wrong(const std::string& text, const std::string& todo)
{
    ++m_problems;
    std::cout << "  WRONG  " << text << "\n         " << todo << "\n";
}

std::string DoctorCommand::ago(const std::string& iso)
{
    const auto then = Time::parseIso(iso);

    if (!then)
    {
        return "at an unknown time";
    }

    const auto minutes =
        std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::minutes>(Time::now() - *then).count());

    if (minutes < 120)
    {
        return std::to_string(minutes) + " min ago";
    }

    return minutes < 48 * 60 ? std::to_string(minutes / 60) + " hours ago"
                             : std::to_string(minutes / (24 * 60)) + " days ago";
}

void DoctorCommand::presence()
{
    const std::string& state = m_machine["presence"].asString();
    const std::string last = "last reported " + ago(m_machine["last_seen"].asString());
    const std::string every = "it checks every " + std::to_string(m_machine["interval_minutes"].asInt()) + " min";

    if (state == "Online")
    {
        return fine(last + "; " + every);
    }

    wrong(
        last + "; " + every,
        "It is off, asleep or without a network, or its agent has stopped. On the machine: updraftctl agent status. To wake it: updraftctl fleet wake");
}

void DoctorCommand::trust()
{
    const Json& trust = m_machine["trust"];

    if (!trust.isObject())
    {
        return fine("has not said which trust file it has (report.state is off)");
    }

    const auto& fleet = updraft::keys::KnownFleet::shared();

    const auto root = fleet.root();
    if (root && trust["root"].asString() != KeyFingerprint::of(root->key()))
    {
        return wrong(
            "it was set up with another root certificate",
            "It belongs to another fleet, or its root_certificate in agent.json is wrong. It ignores what you approve.");
    }

    if (trust["problem"].asString() == "damaged")
    {
        return wrong("its trust file is damaged", "Install the agent again.");
    }

    if (trust["problem"].asString() == "refused")
    {
        return wrong(
            "it refused the published trust file",
            "Is trust.json beside the policy approved by your root, with a higher serial than before? updraftctl verify trust.json");
    }

    const std::int64_t has = trust["serial"].asInt();
    const std::int64_t newest = fleet.trust().serial();

    if (has == 0)
    {
        return wrong("it has no trust file yet, so it accepts no commands",
                     "Publish trust.json and trust.json.sig beside channels.json.");
    }

    if (has < newest)
    {
        return wrong("it has trust file " + std::to_string(has) + ", the newest is " + std::to_string(newest),
                     "It takes the new one at its next check, if it can reach it.");
    }

    fine("has trust file " + std::to_string(has));
}

bool DoctorCommand::isFor(const Json& targets) const
{
    if (targets["all"].asBool() || has(targets["machines"], m_id))
    {
        return true;
    }

    const auto& groups = m_machine["host_groups"].array();

    const auto matches = [&](const Json& g)
    {
        return has(targets["host_groups"], g.asString());
    };

    return std::ranges::any_of(groups, matches);
}

void DoctorCommand::commands()
{
    std::string why;
    const auto list = get("/admin/commands", &why);

    if (!list)
    {
        return wrong("its commands can't be read: " + why, "Sign in with a role that may.");
    }

    int looked = 0;

    for (const Json& c : (*list)["commands"].array())
    {
        if (!isFor(c["targets"]) || looked == kLookedAt)
        {
            continue;
        }

        ++looked;
        answer(c);
    }

    if (m_silent > 0)
    {
        wrong(
            "has reported since, but not answered " + std::to_string(m_silent) + " command(s)",
            "Its owner has to turn on report.commands in agent.json. A command it can't verify gets no answer either.");
    }

    if (m_missed > 0)
    {
        wrong(std::to_string(m_missed) + " command(s) expired before it took them",
              "Push again, with a longer --valid-for if it is often away.");
    }

    if (looked == 0)
    {
        fine("no command was sent to it");
    }
}

void DoctorCommand::answer(const Json& command)
{
    std::string why;
    const std::string id = command["id"].asString();
    const std::string what = command["action"].asString() + " " + id;
    const auto answer = get("/admin/commands/" + id + "/machines", &why);

    if (!answer)
    {
        return;
    }

    for (const Json& m : (*answer)["machines"].array())
    {
        if (m["machine"].asString() != m_id)
        {
            continue;
        }

        const std::string& outcome = m["outcome"].asString();
        const std::string& code = m["code"].asString();

        if (outcome == "applied")
        {
            return fine(what + ": taken " + ago(m["received"].asString()));
        }

        const std::string owner = setting(code);

        return wrong(what + ": " + outcome + (code.empty() ? "" : " (" + code + ")"),
                     owner.empty() ? "See updraftctl fleet results " + id
                                   : "Its owner has to turn on " + owner + " in agent.json.");
    }

    const auto sent = Time::parseIso(command["received"].asString());
    const auto seen = Time::parseIso(m_machine["last_seen"].asString());
    if (command["expired"].asBool())
    {
        ++m_missed;
    }
    else if (sent && seen && *seen > *sent)
    {
        ++m_silent;
    }
    else
    {
        fine(what + ": waiting for it");
    }
}

std::string DoctorCommand::setting(const std::string& code)
{
    static const std::map<std::string, std::string> settings
    {
        {
            "scripts-off",
            "scripts.enabled"
        },
        {
            "interpreter",
            "that language in scripts.interpreters"
        },
        {
            "packages-off",
            "os_packages.enabled"
        },
        {
            "remove-off",
            "os_packages.remove"
        },
        {
            "upgrade-off",
            "os_packages.upgrade"
        },
        {
            "os-updates-off",
            "os_updates.enabled"
        },
        {
            "hold-off",
            "os_updates.hold"
        },
        {
            "vms-off",
            "vms.enabled"
        },
        {
            "pictures-off",
            "vms.pictures"
        },
        {
            "downloads-off",
            "downloads.enabled"
        },
        {
            "collect-off",
            "collect.enabled"
        },
        {
            "restart-off",
            "restart.enabled"
        },
        {
            "wake-off",
            "wake.send"
        },
        {
            "desktop-off",
            "desktop.enabled"
        },
        {
            "control-off",
            "desktop.control"
        },
        {
            "macros-off",
            "desktop.macros"
        },
        {
            "terminal-off",
            "terminal.enabled"
        },
        {
            "manage-off",
            "manage.enabled"
        },
        {
            "manage-control-off",
            "manage.control"
        },
        {
            "vendor-off",
            "external_installers.enabled"
        },
        {
            "netboot-off",
            "netboot.enabled"
        },
        {
            "accounts-off",
            "accounts.enabled"
        },
        {
            "automation-off",
            "automation.enabled"
        },
        {
            "hypervisor-off",
            "that hypervisor in vms.hypervisors"
        }
    };

    const auto it = settings.find(code);

    return it == settings.end() ? std::string() : it->second;
}
