#include "updraft/fleet/CommandReview.h"

#include "Leaves.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;
using base::Text;

namespace
{

bool sealed(const std::string& path)
{
    return path == "script.sealed" || path == "file_job.sealed";
}

}

bool CommandReview::refuse(std::string* why, const std::string& message)
{
    if (why)
    {
        *why = message;
    }

    return false;
}

// Shown on their own lines, in words.
bool CommandReview::isHeader(const std::string& path)
{
    static const std::vector<std::string> names =
    {
        "v", "id", "account", "serial", "issued", "expires", "action", "all"
    };

    return std::find(names.begin(), names.end(), path) != names.end() || path.starts_with("machines[") ||
           path.starts_with("host_groups[");
}

std::optional<CommandReview> CommandReview::open(std::string_view envelope, const Trust& trust, base::TimePoint now,
                                                 std::string* why)
{
    const auto env = CommandEnvelope::parse(envelope);

    if (!env || env->signatures.size() != 1)
    {
        refuse(why, "not a command waiting for a second approval");
        return std::nullopt;
    }

    const auto decoded = CommandCodec::decode(env->payload, why);

    if (!decoded)
    {
        return std::nullopt;
    }

    if (!decoded->needsTwo)
    {
        refuse(why, "the command is not made for two approvals");
        return std::nullopt;
    }

    CommandReview review;
    review.m_payload = env->payload;
    review.m_json = Json::parse(env->payload).value_or(Json());
    review.m_command = *decoded;
    review.m_trust = trust;
    review.m_approver = Approver::of(trust, env->signatures.front().key);
    const Trust::Verdict who = trust.approversOf(DocumentKind::Command, env->payload, env->signatures, now);
    const bool own = who.ok() && who.approvers.front()->id == decoded->account;
    review.m_first = own                                       ? First::Verified
                     : who.ok() || who.code == "bad-signature" ? First::BadSignature
                                                               : First::Unknown;
    review.m_doubt = who.error;

    return review;
}

std::vector<CommandReview> CommandReview::openAll(const Json& answer, const Trust& trust, base::TimePoint now,
                                                  int* unreadable)
{
    std::vector<CommandReview> out;

    if (unreadable)
    {
        *unreadable = 0;
    }

    for (const Json& e : answer["pending"].array())
    {
        auto opened = open(e["envelope"].dump(), trust, now, nullptr);
        if (opened)
        {
            out.push_back(std::move(*opened));
        }
        else if (unreadable)
        {
            ++*unreadable;
        }
    }

    const auto isBefore = [](const CommandReview& a, const CommandReview& b)
    {
        return a.m_command.serial < b.m_command.serial;
    };

    std::sort(out.begin(), out.end(), isBefore);
    return out;
}

std::string CommandReview::firstText() const
{
    switch (m_first)
    {
    case First::Verified:
        return m_approver.name();
    case First::Unknown:
        return m_approver.name() + ": " + m_doubt;
    case First::BadSignature:
        break;
    }

    return "bad signature (it claims " + m_approver.name() + ")";
}

std::string CommandReview::targetsText(const Command& c)
{
    std::vector<std::string> parts;

    if (c.allMachines)
    {
        parts.push_back("Every machine");
    }

    if (!c.hostGroups.empty())
    {
        parts.push_back((c.hostGroups.size() == 1 ? "Group " : "Groups ") + Text::join(c.hostGroups, ", "));
    }

    if (!c.machines.empty())
    {
        parts.push_back((c.machines.size() == 1 ? "Machine " : "Machines ") + Text::join(c.machines, ", "));
    }

    return Text::join(parts, "; ");
}

std::vector<CommandReview::Fact> CommandReview::content(const Command& c, const Json& payload)
{
    std::vector<Fact> out
    {
        {
            "Action",
            CommandCodec::actionName(c.action)
        },
        {
            "Targets",
            targetsText(c)
        },
        {
            "Valid until",
            base::Time::toIso(c.expires)
        }
    };

    const auto visit = [&](const std::string& path, const Json& v)
    {
        if (isHeader(path))
        {
            return;
        }

        if (sealed(path))
        {
            return out.push_back({ path.substr(0, path.find('.')), "encrypted: your key opens it" }), void();
        }

        const std::string text = v.isString() ? v.asString() : v.dump();

        out.push_back(
        {
            ApproverLabel::revealed(path), Leaves::isLong(path, v)
                                               ? std::to_string(text.size()) + " bytes, shown in full below"
                                               : ApproverLabel::revealed(text)
        });
    };

    Leaves::walk(payload, {}, visit);
    return out;
}

std::vector<CommandReview::Fact> CommandReview::factsOf(const Command& c)
{
    return content(c, Json::parse(CommandCodec::encode(c)).value_or(Json()));
}

std::vector<CommandReview::Fact> CommandReview::textsOf(const Command& c)
{
    return longTexts(Json::parse(CommandCodec::encode(c)).value_or(Json()));
}

std::vector<CommandReview::Fact> CommandReview::texts() const
{
    return longTexts(m_json);
}

std::vector<CommandReview::Fact> CommandReview::facts() const
{
    const Command& command = m_command;
    std::vector<Fact> out = content(command, m_json);

    for (Fact f :
    {
        Fact
        {
            "First approval",
            firstText()
        },
        Fact
        {
            "Issued",
            base::Time::toIso(command.issued)
        },
        Fact
        {
            "Serial",
            std::to_string(command.serial)
        },
        Fact
        {
            "Command",
            command.id
        }
    })
    {
        out.push_back(std::move(f));
    }

    return out;
}

std::vector<CommandReview::Fact> CommandReview::longTexts(const Json& payload)
{
    std::vector<Fact> out;

    const auto visit = [&](const std::string& path, const Json& v)
    {
        if (!isHeader(path) && !sealed(path) && Leaves::isLong(path, v))
        {
            out.push_back({ ApproverLabel::revealed(path), ApproverLabel::revealed(v.asString()) });
        }
    };

    Leaves::walk(payload, {}, visit);
    return out;
}

void CommandReview::setScript(Script script)
{
    m_json.set("script", Script::toJson(script));
    m_command.script = std::move(script);
    m_opened = true;
}

void CommandReview::setFileJob(FileJob job)
{
    m_json.set("file_job", job.shown());
    m_command.fileJob = std::move(job);
    m_opened = true;
}

std::string CommandReview::problem(base::TimePoint now) const
{
    if (now >= m_command.expires)
    {
        return "It has expired: push it again.";
    }

    if (m_first == First::BadSignature)
    {
        return "The first signature is not genuine: decline it.";
    }

    if (m_first == First::Unknown)
    {
        return "Nobody in the trust file vouches for it (" + m_doubt + "): deny it.";
    }

    if (!Rights::may(*m_trust.file()->find(m_command.account), m_command))
    {
        return m_approver.name() + " may not approve " + CommandCodec::actionName(m_command.action) +
               ": machines would refuse it.";
    }

    // the codec reads past fields it does not know; the first signer could hide something from the second that way
    if (CommandCodec::encode(m_command) != m_payload)
    {
        return "The approved bytes hold something this version cannot show. Update this program, or deny it.";
    }

    return {};
}

CommandReview::Approval CommandReview::approve(std::string_view secretKey, base::TimePoint now) const
{
    if (std::string why = problem(now); !why.empty())
    {
        return { {}, std::move(why) };
    }

    if (scriptUnread())
    {
        return { {}, "Read what it does before you approve it." };
    }

    const auto sig = CommandSigner::signPayload(m_payload, secretKey);

    if (!sig)
    {
        return { {}, "Couldn't approve the command with that key." };
    }

    const Account* mine = m_trust.file()->holder(sig->key);

    if (!mine)
    {
        return { {}, "Your key belongs to no account in the trust file: machines would refuse it." };
    }

    if (mine->id == m_command.account)
    {
        return { {}, "You approved it first. A different person must approve it second." };
    }

    if (!Rights::may(*mine, m_command))
    {
        return
        {
            {},
            mine->name() + " may not approve " + CommandCodec::actionName(m_command.action) +
                ": machines would refuse it."
        };
    }

    return { Json().set("key", sig->key).set("signature", Crypto::toBase64(sig->signature)).dump(), {} };
}

// Only two lists of named machines can be told apart from here; which machines are in a group is the agents' to know.
bool CommandReview::mayOverlap(const Command& a, const Command& b)
{
    const bool named = !a.allMachines && !b.allMachines && a.hostGroups.empty() && b.hostGroups.empty();
    if (!named)
    {
        return true;
    }

    const auto matches = [&](const std::string& m)
    {
        return std::find(b.machines.begin(), b.machines.end(), m) != b.machines.end();
    };

    return std::any_of(a.machines.begin(), a.machines.end(), matches);
}

std::vector<std::string> CommandReview::overtakes(const std::vector<CommandReview>& waiting) const
{
    std::vector<std::string> ids;

    for (const CommandReview& o : waiting)
    {
        if (o.m_command.account == m_command.account && o.m_command.serial < m_command.serial &&
            mayOverlap(o.m_command, m_command))
        {
            ids.push_back(o.m_command.id);
        }
    }

    return ids;
}

} // namespace updraft::fleet
