#include "updraft/keys/MachineDesk.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <map>
#include <set>

namespace updraft::keys
{

using base::Crypto;
using base::Json;
using base::Text;
using base::Time;
using certs::Certificate;
using certs::EnrolledMachine;
using certs::MachineVouch;

std::optional<MachineDesk::Me> MachineDesk::me(std::string_view right, TimePoint now, std::string* why)
{
    const auto active = m_ring.approver();

    if (!active)
    {
        *why = "there is no personal key on this computer";

        return std::nullopt;
    }

    if (*why = m_fleet.trust().approvalProblem(right, active->publicKey, now); !why->empty())
    {
        return std::nullopt;
    }

    const auto account = m_fleet.holder(active->publicKey);
    const auto key = m_ring.approvalKey();

    if (!account || !key.ok())
    {
        *why = key.ok() ? "this key has no account" : key.error;

        return std::nullopt;
    }

    for (const AccountCertificate& c : account->certificates)
    {
        if (c.key != active->publicKey)
        {
            continue;
        }

        if (auto mine = Certificate::parse(c.x509, why))
        {
            return Me
            {
                key.key,
                std::move(*mine)
            };
        }
    }

    if (why->empty())
    {
        *why = "this key has no certificate";
    }

    return std::nullopt;
}

std::optional<MachineDesk::Code> MachineDesk::newCode(const CodeFor& what, TimePoint now, std::string* why)
{
    // Without the right the machines would join, and nobody could be sure of them by this code.
    const auto mine = me(Right::kEnroll, now, why);
    const auto code = mine ? EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), mine->secret) : std::nullopt;

    if (!code)
    {
        return std::nullopt;
    }

    Json body = Json()
                    .set("hash", code->hash())
                    .set("label", what.label)
                    .set("uses", what.uses)
                    .set("until", Time::toIso(now + std::chrono::hours(24) * what.days));

    if (const auto root = m_fleet.root())
    {
        body.set("root", EnrollCode::rootCheck(code->secret(), root->der())); // so the code alone is enough to join
    }

    if (!what.machine.empty())
    {
        body.set("machine", what.machine);
    }

    if (what.old)
    {
        body.set("old", true);
    }

    if (what.old && isUnlisted(what.server))
    {
        body.set("server", Json()
                               .set("account", what.server.account)
                               .set("check", EnrollCode::serverCheck(code->secret(), what.server)));
    }

    return Code
    {
        code->text(),
        std::move(body)
    };
}

VouchedServer MachineDesk::serverIn(const Json& list)
{
    const Json& server = list["server"];
    return
    {
        server["account"].asString(), Crypto::fromBase64(server["key"].asString(), Crypto::kPublicKeyBytes).value_or("")
    };
}

bool MachineDesk::isUnlisted(const VouchedServer& server) const
{
    return m_fleet.trust().mayVouchFor(server);
}

Json MachineDesk::settingsFile(const Certificate& root, const std::string& server, const std::string& code, bool old)
{
    Json source =
        old ? Json().set("url", server + "/updates") : Json().set("kind", "https").set("url", server + "/updates/");
    Json report = Json().set("url", old ? server : server + "/v1/report");

    report.set("commands", true)
        .set("identify",
             true); // as `updraftd enroll` does: a machine that joins takes approved commands and says its name

    if (!old)
    {
        report.set("live", true);
    }

    Json json = Json()
                    .set("root_certificate", root.text())
                    .set("source", std::move(source))
                    .set("report", std::move(report))
                    .set("products", Json(Json::Array{}));

    if (!code.empty())
    {
        json.set("enroll_code", code);
    }

    return json;
}

std::vector<EnrolledMachine> MachineDesk::read(const Json& list)
{
    const auto keys = m_ring.openingKeys(); // old ones too: a code made before one's key was renewed
    const Trust trust = m_fleet.trust();
    const auto roots = m_fleet.roots();
    std::vector<EnrolledMachine> all;

    for (const Json& one : list["machines"].array())
    {
        if (auto machine = EnrolledMachine::read(one, trust, roots, keys))
        {
            all.push_back(std::move(*machine));
        }
    }

    return all;
}

std::optional<Json> MachineDesk::vouch(const EnrolledMachine& m, const std::string& name, TimePoint now,
                                       std::string* why)
{
    const auto mine = me(Right::kEnroll, now, why);
    const std::string text =
        mine ? MachineVouch::make(m.machine, m.key, name, mine->certificate, mine->secret, now) : std::string();

    return text.empty() ? std::nullopt : std::optional(Json().set("vouch", text));
}

std::optional<std::vector<MachineDesk::Waiting>> MachineDesk::waiting(const Json& answer, std::string* why)
{
    std::vector<Waiting> all;

    for (const Json& one : answer["files"].array())
    {
        const std::string& text = one["file"].asString();
        auto parsed = SettingsFile::parse(text, why);

        if (!parsed)
        {
            return std::nullopt;
        }

        all.push_back({ std::move(*parsed), text, one["before"] });
    }

    return all;
}

// Which software would be put there. The numbers only say how often it was asked for.
std::vector<std::string> MachineDesk::software(const Waiting& w)
{
    std::vector<std::string> lines;
    const auto items =
        AssignedSoftware::parse(w.file.settings["assigned"], nullptr).value_or(AssignedSoftware::Items{});

    for (const auto& [package, item] : items)
    {
        lines.push_back("install " + package + (item.required ? ", required" : ""));
    }

    for (const auto& [package, before] : w.before["assigned"].object())
    {
        if (!items.contains(package))
        {
            lines.push_back(package + ": no longer assigned");
        }
    }

    for (const Json& package : w.file.settings["declined"].array())
    {
        lines.push_back("request denied: " + package.asString());
    }

    return lines;
}

std::string MachineDesk::list(const std::vector<std::string>& machines, const Names& names, std::size_t named)
{
    std::vector<std::string> said;

    for (const std::string& m : machines)
    {
        if (said.size() == named)
        {
            break;
        }

        const std::string name = names ? names(m) : std::string();
        const std::string id = m.substr(0, 8);

        said.push_back(name.empty() || m.starts_with(name) ? id : name + " (" + id + ")");
    }

    return base::Text::join(said, ", ") +
           (machines.size() > named ? " and " + std::to_string(machines.size() - named) + " more" : "");
}

void MachineDesk::addValues(const Waiting& change, Changes* changes)
{
    for (const auto& entry : SettingsSchema::entries())
    {
        if (entry.part != change.file.part || entry.part == SettingsSchema::Part::Software)
        {
            continue;
        }

        const Json& now = SettingsSchema::at(
            change.file.settings, entry.path); // `before` is only the server's word, so what stays is told too
        if (!now.isNull())
        {
            (*changes)[std::string(entry.path) + ": " + now.dump()].push_back(change.file.machine);
        }
        else if (!SettingsSchema::at(change.before, entry.path).isNull())
        {
            (*changes)[std::string(entry.path) + ": back to the machine's own"].push_back(change.file.machine);
        }
    }
}

std::vector<std::string> MachineDesk::describe(const std::vector<Waiting>& all, const Names& names, std::size_t named)
{
    Changes changes;

    for (const Waiting& change : all)
    {
        addValues(change, &changes);
    }

    for (const Waiting& change : all)
    {
        if (change.file.part != SettingsSchema::Part::Software)
        {
            continue;
        }

        for (const std::string& line : software(change))
        {
            changes[line].push_back(change.file.machine);
        }
    }

    std::vector<std::string> lines;

    for (const auto& [what, on] : changes)
    {
        lines.push_back(what + " (" + std::to_string(on.size()) + (on.size() == 1 ? " machine: " : " machines: ") +
                        list(on, names, named) + ")");
    }

    return lines;
}

// `before` is the server's word, so what a file leaves out can't be listed: it is said that it goes.
std::vector<std::string> MachineDesk::rest(const std::vector<Waiting>& all, const Names& names, std::size_t named)
{
    std::vector<std::string> lines;
    std::vector<std::string> empty;
    std::set<SettingsSchema::Part> parts;

    for (const Waiting& w : all)
    {
        parts.insert(w.file.part);

        const auto& entries = SettingsSchema::entries();

        const auto matches = [&](const auto& e)
        {
            return e.part == w.file.part && !SettingsSchema::at(w.file.settings, e.path).isNull();
        };

        const bool some = std::ranges::any_of(entries, matches);
        if (!some)
        {
            empty.push_back(w.file.machine);
        }
    }

    if (parts.contains(SettingsSchema::Part::Everyday))
    {
        lines.push_back("Every everyday setting that is not listed goes back to the machine's own.");
    }

    if (parts.contains(SettingsSchema::Part::Protected))
    {
        lines.push_back("Every protected setting that is not listed goes back to the machine's own.");
    }

    if (parts.contains(SettingsSchema::Part::Software))
    {
        lines.push_back("Software that is not listed is no longer assigned.");
    }

    if (!empty.empty())
    {
        lines.push_back("Nothing at all is listed for: " + list(empty, names, named) + ".");
    }

    return lines;
}

void MachineDesk::approvePart(const std::vector<Waiting>& all, SettingsSchema::Part part, const std::string& secret,
                              Json* files)
{
    for (const Waiting& change : all)
    {
        if (change.file.part == part)
        {
            files->push(Json()
                            .set("file", change.text)
                            .set("signature", Signatures::file(DocumentKind::Settings, change.text, secret)));
        }
    }
}

std::optional<Json> MachineDesk::approve(const std::vector<Waiting>& all, TimePoint now, std::string* why)
{
    // A number far ahead of the clock would stand in the way of every later change to that machine.
    const std::int64_t highest =
        std::chrono::duration_cast<std::chrono::seconds>((now + kMaxAhead).time_since_epoch()).count();
    for (const Waiting& change : all)
    {
        if (change.file.serial > highest)
        {
            *why = "the server gave the settings of " + change.file.machine.substr(0, 8) +
                   " a number far ahead of the clock; nothing was approved";

            return std::nullopt;
        }
    }

    Json files = Json::Array{};

    for (const auto part : SettingsSchema::parts())
    {
        const auto matches = [&](const Waiting& change)
        {
            return change.file.part == part;
        };

        if (std::ranges::none_of(all, matches))
        {
            continue;
        }

        const auto mine = me(SettingsFile::rightFor(part), now, why);

        if (!mine)
        {
            return std::nullopt;
        }

        approvePart(all, part, mine->secret, &files);
    }

    return Json().set("files", std::move(files));
}

} // namespace updraft::keys
