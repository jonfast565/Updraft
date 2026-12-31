#include "updraft/fleet/AuditEntry.h"

#include "AuditFields.h"
#include "EventText.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;
using base::Text;

namespace
{

std::string count(std::int64_t n, const char* one)
{
    return std::to_string(n) + " " + one + (n == 1 ? "" : "s");
}

std::string names(const Json& list)
{
    std::vector<std::string> out;

    for (const Json& v : list.array())
    {
        out.push_back(v.asString());
    }

    return Text::join(out, ", ");
}

std::string targets(const Json& t)
{
    if (t["all"].asBool())
    {
        return "everyone";
    }

    if (t["host_groups"].size() > 0)
    {
        return "groups " + names(t["host_groups"]);
    }

    return count(t["machine_count"].asInt(), "machine");
}

std::string pushed(const AuditEntry& e)
{
    const Json& detail = e.detail;
    std::string action = detail["action"].asString();

    for (const char* k : { "product", "version" })
    {
        if (!detail[k].asString().empty())
        {
            action += " " + detail[k].asString();
        }
    }

    action += " to " + targets(detail["targets"]) + ", serial " + std::to_string(detail["serial"].asInt());

    std::vector<std::string> shown;

    for (const Json& k : detail["keys"].array())
    {
        shown.push_back(k.asString().substr(0, 16));
    }

    action += " for " + detail["account"].asString() + (shown.size() == 1 ? ", key " : ", keys ") +
              Text::join(shown, " and ");
    return detail["verified"].asBool() ? action : action + " (not checked here)";
}

std::string reason(const AuditEntry& e)
{
    return e.detail["reason"].asString();
}

std::string rules(const AuditEntry& e)
{
    std::vector<std::string> parts;

    for (const char* k : { "added", "changed", "removed" })
    {
        const Json& one = e.detail[k];

        if (one["count"].asInt() == 0)
        {
            continue;
        }

        const auto shown = std::int64_t(one["ids"].size());
        const auto all = one["count"].asInt();

        parts.push_back(std::string(k) + " " + names(one["ids"]) +
                        (all > shown ? " and " + std::to_string(all - shown) + " more" : ""));
    }

    const std::string total = count(e.detail["rules"].asInt(), "rule") + " now";

    return parts.empty() ? "nothing changed, " + total : Text::join(parts, "; ") + "; " + total;
}

std::string readOf(const AuditEntry& e)
{
    const std::string& machine = e.detail["machine"].asString();

    return machine.empty() ? std::string() : "machine " + machine.substr(0, 12);
}

std::string refusedRequest(const AuditEntry& e)
{
    return e.detail["route"].asString() + ": " + reason(e);
}

std::string refusedMore(const AuditEntry& e)
{
    static const std::pair<const char*, const char*> groups[] =
    {
        {
            "machine",
            " from machines that could not prove themselves"
        },
        {
            "token",
            " without a valid sign-in or token"
        },
        {
            "admin",
            " from an admin"
        },
        {
            "sign-in",
            ": failed sign-ins"
        }
    };

    std::string currentCount = count(e.detail["count"].asInt(), "more refused request");

    for (const auto& [name, text] : groups)
    {
        if (e.detail["group"].asString() == name)
        {
            currentCount += text;
        }
    }

    return currentCount + ", not listed one by one";
}

std::string sweep(const AuditEntry& e)
{
    struct Item
    {
        const char* key;
        const char* one;
        const char* many;
    };

    static const Item items[] =
    {
        {
            "outputs",
            " output log",
            " output logs"
        },
        {
            "commands",
            " command",
            " commands"
        },
        {
            "results",
            " command result",
            " command results"
        },
        {
            "installs",
            " install log entry",
            " install log entries"
        },
        {
            "reports",
            " report",
            " reports"
        },
        {
            "audit",
            " entry of this record",
            " entries of this record"
        },
        {
            "changes",
            " change of a machine",
            " changes of machines"
        }
    };

    std::vector<std::string> parts;

    for (const Item& i : items)
    {
        const std::int64_t n = e.detail[i.key].asInt();

        if (n == 0)
        {
            continue;
        }

        std::string text = std::to_string(n) + (n == 1 ? i.one : i.many);

        if (std::string_view(i.key) == "outputs")
        {
            text += " (" + Text::bytesIec(double(e.detail["output_bytes"].asInt())) + ")";
        }

        parts.push_back(text);
    }

    std::string text = parts.empty() ? "removed nothing" : "removed " + Text::join(parts, ", ");

    if (const auto over = e.detail["over_cap_bytes"].asInt(); over > 0)
    {
        text += "; still " + Text::bytesIec(double(over)) + " over the cap (jobs that have not ended)";
    }

    return reason(e).empty() ? text : text + "; stopped early: " + reason(e);
}

std::string lost(const AuditEntry& e)
{
    const std::int64_t n = e.detail["dropped"].asInt();

    return std::to_string(n) + (n == 1 ? " entry" : " entries") + " not delivered: " + reason(e);
}

std::string account(const AuditEntry& e)
{
    const std::string& who = e.detail["account"].asString();
    const std::string& note = e.detail["note"].asString();

    return who + (who.empty() || note.empty() ? "" : ": ") + note;
}

std::string ran(const AuditEntry& e)
{
    return e.subject + ": " + e.detail["action"].asString() + ", because: " + e.detail["reason"].asString();
}

std::string drafted(const AuditEntry& e)
{
    const std::string& action = e.detail["action"].asString();
    const std::string& command = e.detail["command"].asString();

    return e.subject + (action.empty() ? "" : ": " + action) + (command.empty() ? "" : ", sent as " + command);
}

std::string tagged(const AuditEntry& e)
{
    const Json& detail = e.detail;
    std::vector<std::string> parts{ count(detail["machines"].asInt(), "machine") };

    if (detail.contains("tags"))
    {
        parts.push_back(detail["tags"].size() == 0 ? "no tags" : "tags now " + names(detail["tags"]));
    }

    for (const char* k : { "added", "removed" })
    {
        if (detail[k].size() > 0)
        {
            parts.push_back(std::string(k) + " " + names(detail[k]));
        }
    }

    if (detail["note_changed"].asBool())
    {
        parts.push_back("note changed");
    }

    return Text::join(parts, ", ");
}

std::string excepted(const AuditEntry& e)
{
    const std::string& until = e.detail["until"].asString();

    return "machine " + e.detail["machine"].asString().substr(0, 12) + (until.empty() ? "" : ", until " + until) +
           (reason(e).empty() ? "" : ": " + reason(e));
}

std::string policy(const AuditEntry& e)
{
    return "serial " + std::to_string(e.detail["serial"].asInt()) + ": " + e.detail["changes"].asString();
}

std::string release(const AuditEntry& e)
{
    return e.subject + (e.detail.contains("files") ? ", " + count(e.detail["files"].asInt(), "new file") : "") +
           (e.detail.contains("repository") ? " from " + e.detail["repository"].asString() : "");
}

std::string listed(const AuditEntry& e)
{
    return count(e.detail["accounts"].asInt(), "account");
}

// Not its beginning: that is what whoever grants the key has to be read out (certs::ReadOut).
std::string key(const AuditEntry& e)
{
    const std::string& whole = e.detail["key"].asString();

    return "key ending in " + whole.substr(whole.size() - std::min<std::size_t>(whole.size(), 6));
}

// About one machine, whose id is the entry's subject.
std::string machineOf(const AuditEntry& e)
{
    std::vector<std::string> parts{ "machine " + e.subject.substr(0, 12) };

    for (const char* k : { "code", "access", "account", "reason" })
    {
        if (const std::string& one = e.detail[k].asString(); !one.empty())
        {
            parts.push_back(one);
        }
    }

    return Text::join(parts, ", ");
}

std::string codeOf(const AuditEntry& e)
{
    const Json& detail = e.detail;

    return "code " + e.subject +
           (detail.contains("uses")
                ? ", " + count(detail["uses"].asInt(), "machine") + ", until " + detail["until"].asString()
                : "");
}

std::string settingsOf(const AuditEntry& e)
{
    if (e.detail.contains("order"))
    {
        return "order of the groups: " + names(e.detail["order"]);
    }

    const std::string& name = e.detail["name"].asString();

    return (e.subject == "fleet" ? "all machines" : e.subject + " " + name.substr(0, 40)) + ": " +
           names(e.detail["settings"]);
}

std::string approvedFor(const AuditEntry& e)
{
    return count(e.detail["machines"].asInt(), "machine");
}

std::string assigned(const AuditEntry& e)
{
    const Json& detail = e.detail;
    std::vector<std::string> parts;

    if (detail["packages"].size() > 0)
    {
        parts.push_back(names(detail["packages"]));
    }

    if (detail.contains("machines"))
    {
        parts.push_back(count(detail["machines"].asInt(), "machine"));
    }

    if (detail["standing"].asBool())
    {
        parts.push_back(detail["required"].asBool() ? "standing, required" : "standing");
    }

    return "assignment " + e.subject + ": " + Text::join(parts, ", ");
}

std::string answered(const AuditEntry& e)
{
    return e.subject + ", machine " + e.detail["machine"].asString().substr(0, 12);
}

std::string sorted(const AuditEntry& e)
{
    return e.subject.empty() ? count(e.detail["machines"].asInt(), "machine") : "machine " + e.subject.substr(0, 12);
}

std::string nothing(const AuditEntry&)
{
    return {};
}

std::string byWay(const AuditEntry& e)
{
    return e.subject == "mail" ? "by mail" : "by webhook";
}

std::string lostAlerts(const AuditEntry& e)
{
    return byWay(e) + ": " + reason(e);
}

std::string acknowledged(const AuditEntry& e)
{
    return count(e.detail["alerts"].asInt(), "alert");
}

std::string hushed(const AuditEntry& e)
{
    const std::string& until = e.detail["until"].asString();

    return e.subject + (until.empty() ? ", no longer" : ", until " + until);
}

constexpr EventText kEvents[] =
{
    {
        "command-pushed",
        "Command sent",
        pushed
    },
    {
        "command-refused",
        "Command refused",
        reason
    },
    {
        "command-waiting",
        "Waits for a second approval",
        pushed
    },
    {
        "command-cosigned",
        "Second approval added, sent",
        pushed
    },
    {
        "command-declined",
        "Waiting command denied",
        pushed
    },
    {
        "rules-changed",
        "Rules changed",
        rules
    },
    {
        "rules-refused",
        "Rules refused",
        reason
    },
    {
        "script-read",
        "Script text read",
        readOf
    },
    {
        "output-read",
        "Output read",
        readOf
    },
    {
        "envelope-read",
        "Approved command read",
        readOf
    },
    {
        "install-log-read",
        "Install log read",
        readOf
    },
    {
        "request-refused",
        "Request refused",
        refusedRequest
    },
    {
        "requests-refused",
        "Requests refused",
        refusedMore
    },
    {
        "sweep",
        "Old data removed",
        sweep
    },
    {
        "export-failed",
        "Export failed",
        lost
    },
    {
        "sign-in",
        "Signed in",
        account
    },
    {
        "sign-in-failed",
        "Sign-in failed",
        account
    },
    {
        "sign-out",
        "Signed out",
        account
    },
    {
        "session-ended",
        "Session ended",
        account
    },
    {
        "account-created",
        "Account made",
        account
    },
    {
        "account-changed",
        "Account changed",
        account
    },
    {
        "settings-changed",
        "Server settings changed",
        account
    },
    {
        "access-key-made",
        "Access key made",
        account
    },
    {
        "access-key-ended",
        "Access key ended",
        account
    },
    {
        "client-connected",
        "Program connected",
        account
    },
    {
        "client-ended",
        "Connected program ended",
        account
    },
    {
        "draft-made",
        "Command drafted",
        drafted
    },
    {
        "draft-sent",
        "Draft approved and sent",
        drafted
    },
    {
        "draft-declined",
        "Draft denied",
        drafted
    },
    {
        "automation-ran",
        "Command approved without a person",
        ran
    },
    {
        "automation-stopped",
        "Automation stopped",
        nothing
    },
    {
        "automation-resumed",
        "Automation turned on again",
        nothing
    },
    {
        "automation-renewed",
        "Automation has a new key",
        key
    },
    {
        "automation-replaced",
        "New key for automation made",
        key
    },
    {
        "tags-changed",
        "Tags or note changed",
        tagged
    },
    {
        "policy-signed",
        "Policy approved by this server",
        policy
    },
    {
        "signing-refused",
        "Not approved",
        reason
    },
    {
        "release-uploaded",
        "Release uploaded",
        release
    },
    {
        "release-followed",
        "Release fetched from GitHub",
        release
    },
    {
        "release-token",
        "Token for GitHub",
        release
    },
    {
        "release-removed",
        "Release removed",
        release
    },
    {
        "icon-uploaded",
        "Picture uploaded",
        release
    },
    {
        "trust-published",
        "Trust file published",
        listed
    },
    {
        "certificate-asked",
        "Certificate asked for",
        key
    },
    {
        "request-removed",
        "Request for a certificate removed",
        key
    },
    {
        "signer-renewed",
        "This server has a new key",
        key
    },
    {
        "signer-replaced",
        "New key for this server made",
        key
    },
    {
        "machine-forgotten",
        "Machine forgotten",
        reason
    },
    {
        "alert-settings-changed",
        "Alert settings changed",
        nothing
    },
    {
        "alerts-not-sent",
        "Alerts could not be sent",
        lostAlerts
    },
    {
        "alerts-acknowledged",
        "Alerts acknowledged",
        acknowledged
    },
    {
        "alerts-silenced",
        "Alerts silenced",
        hushed
    },
    {
        "alerts-tested",
        "Test alert sent",
        byWay
    },
    {
        "machine-enrolled",
        "Machine joined",
        machineOf
    },
    {
        "machine-renewed",
        "Machine has a new key",
        machineOf
    },
    {
        "machine-copied",
        "Two machines with one key",
        machineOf
    },
    {
        "machine-vouched",
        "Machine vouched for",
        machineOf
    },
    {
        "machine-access",
        "Machine's access changed",
        machineOf
    },
    {
        "enroll-code-made",
        "Enrollment code made",
        codeOf
    },
    {
        "enroll-code-removed",
        "Enrollment code removed",
        codeOf
    },
    {
        "machine-settings-changed",
        "Machine settings changed",
        settingsOf
    },
    {
        "machine-settings-signed",
        "Machine settings approved",
        approvedFor
    },
    {
        "machine-categories-changed",
        "Machine categories changed",
        nothing
    },
    {
        "machine-categories-set",
        "Machine's categories set",
        sorted
    },
    {
        "smart-groups-changed",
        "Smart groups changed",
        nothing
    },
    {
        "software-assigned",
        "Software assigned",
        assigned
    },
    {
        "assignment-ended",
        "Assignment ended",
        assigned
    },
    {
        "assignment-confirmed",
        "More machines confirmed",
        assigned
    },
    {
        "assignment-tried-again",
        "Assignment tried again",
        assigned
    },
    {
        "assignment-asks",
        "Assignment waits for a yes",
        assigned
    },
    {
        "assignment-grew",
        "More machines get it",
        assigned
    },
    {
        "software-request-approved",
        "Request approved",
        answered
    },
    {
        "software-request-declined",
        "Request denied",
        answered
    },
    {
        "exception-made",
        "Exception from a rule made",
        excepted
    },
    {
        "exception-ended",
        "Exception from a rule ended",
        excepted
    },
};

const EventText* known(const std::string& event)
{
    const auto matches = [&](const EventText& t)
    {
        return event == t.event;
    };

    const auto it = std::find_if(std::begin(kEvents), std::end(kEvents), matches);

    return it == std::end(kEvents) ? nullptr : it;
}

}

bool AuditEntry::validName(const std::string& s)
{
    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || c == '-';
    };

    return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), matches);
}

// Every string in a detail value, keys included, is plain text.
bool AuditEntry::plainValue(const Json& j)
{
    if (j.isString())
    {
        return AuditEntry::isPlain(j.asString());
    }

    if (j.isArray())
    {
        return std::all_of(j.array().begin(), j.array().end(), plainValue);
    }

    const auto matches = [](const auto& e)
    {
        return AuditEntry::isPlain(e.first) && plainValue(e.second);
    };

    return std::all_of(j.object().begin(), j.object().end(), matches);
}

bool AuditEntry::isPlain(std::string_view s)
{
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const auto c = static_cast<unsigned char>(s[i]);

        if (c < 0x20 || c == 0x7f)
        {
            return false;
        }

        if (c == 0xc2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) < 0xa0)
        {
            return false; // U+0080 to U+009F
        }
    }

    return true;
}

std::string AuditEntry::clean(std::string_view s, std::size_t max)
{
    std::u16string units = Text::toUtf16(s);

    for (char16_t& c : units)
    {
        if (c < 0x20 || (c >= 0x7f && c < 0xa0))
        {
            c = u'?';
        }
    }

    return Text::leftUtf16(Text::fromUtf16(units), max);
}

Json AuditEntry::toJson() const
{
    Json json;

    return json.set("id", id)
        .set("ts", ts)
        .set("event", event)
        .set("outcome", outcome)
        .set("subject", subject)
        .set("detail", detail);
}

std::optional<AuditEntry> AuditEntry::fromJson(const Json& j, std::string* why)
{
    const auto id = j["id"].integer();
    AuditEntry entry;
    entry.ts = j["ts"].asString();
    entry.event = j["event"].asString();
    entry.outcome = j["outcome"].asString();
    entry.subject = j["subject"].asString();
    entry.detail = j["detail"];

    if (!id || *id < 1 || *id > AuditFields::kMaxId)
    {
        return AuditFields::refuse<AuditEntry>(why, "an entry needs a positive id");
    }

    if (!base::Time::parseIso(entry.ts))
    {
        return AuditFields::refuse<AuditEntry>(why, "an entry needs a time");
    }

    if (!validName(entry.event))
    {
        return AuditFields::refuse<AuditEntry>(why, "an entry needs an event name");
    }

    if (entry.outcome != "ok" && entry.outcome != "refused" && entry.outcome != "failed")
    {
        return AuditFields::refuse<AuditEntry>(why, "an entry's outcome must be ok, refused or failed");
    }

    if (entry.subject.size() > 100 || !isPlain(entry.subject))
    {
        return AuditFields::refuse<AuditEntry>(why, "an entry's subject must be short plain text");
    }

    if (!entry.detail.isObject() || !plainValue(entry.detail) || entry.detail.dump().size() > kMaxDetailBytes)
    {
        return AuditFields::refuse<AuditEntry>(why, "an entry's detail must be a small object of plain text");
    }

    entry.id = *id;
    return entry;
}

std::string AuditEntry::title() const
{
    const EventText* text = known(event);

    return text ? text->title : event;
}

std::string AuditEntry::details() const
{
    const EventText* eventText = known(event);

    if (!eventText)
    {
        return detail.dump();
    }

    const std::string text = eventText->details(*this);
    const std::string& by = detail["by"].asString();

    return by.empty() || by == detail["account"].asString() ? text : text + (text.empty() ? "by " : ", by ") + by;
}

} // namespace updraft::fleet
