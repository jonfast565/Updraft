#include "updraft/fleet/CommandReview.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <functional>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;
using base::Text;

namespace
{

bool refuse(std::string* why, const std::string& message)
{
    if (why)
    {
        *why = message;
    }

    return false;
}

// Every value inside a payload with the path to it ("script.checks[0].name").
class Leaves
{
public:
    using Visit = std::function<void(const std::string& path, const Json& value)>;

    static void walk(const Json& v, const std::string& path, const Visit& visit)
    {
        if (v.isObject() && v.size() > 0)
        {
            for (const auto& [key, member] : v.object())
            {
                walk(member, path.empty() ? key : path + "." + key, visit);
            }

            return;
        }

        if (v.isArray() && v.size() > 0)
        {
            for (std::size_t i = 0; i < v.size(); ++i)
            {
                walk(v[i], path + "[" + std::to_string(i) + "]", visit);
            }

            return;
        }

        visit(path, v);
    }

    static bool isLong(const std::string& path, const Json& v)
    {
        return v.isString() &&
               (path == "script.body" || v.asString().size() > 120 || Text::contains(v.asString(), "\n"));
    }
};

constexpr const char* kSealed = "script.sealed";

// Shown on their own lines, in words.
bool isHeader(const std::string& path)
{
    static const std::vector<std::string> names =
    {
        "v", "id", "account", "serial", "issued", "expires", "action", "all"
    };

    return std::find(names.begin(), names.end(), path) != names.end() || path.starts_with("machines[") ||
           path.starts_with("host_groups[");
}

} // namespace

std::optional<CommandReview> CommandReview::open(std::string_view envelope, const Trust& trust, base::TimePoint now,
                                                 std::string* why)
{
    const auto env = CommandEnvelope::parse(envelope);

    if (!env || env->signatures.size() != 1)
    {
        refuse(why, "not a command waiting for a second approval");
        return std::nullopt;
    }

    const auto c = CommandCodec::decode(env->payload, why);

    if (!c)
    {
        return std::nullopt;
    }

    if (!c->needsTwo)
    {
        refuse(why, "the command is not made for two approvals");
        return std::nullopt;
    }

    CommandReview r;
    r.m_payload = env->payload;
    r.m_json = Json::parse(env->payload).value_or(Json());
    r.m_command = *c;
    r.m_trust = trust;
    r.m_approver = Approver::of(trust, env->signatures.front().key);
    const Trust::Verdict who = trust.approversOf(DocumentKind::Command, env->payload, env->signatures, now);
    const bool own = who.ok() && who.approvers.front()->id == c->account;
    r.m_first = own ? First::Verified : who.ok() || who.code == "bad-signature" ? First::BadSignature : First::Unknown;
    r.m_doubt = who.error;
    return r;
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
        auto r = open(e["envelope"].dump(), trust, now, nullptr);
        if (r)
        {
            out.push_back(std::move(*r));
        }
        else if (unreadable)
        {
            ++*unreadable;
        }
    }

    std::sort(out.begin(), out.end(),
              [](const CommandReview& a, const CommandReview& b)
              {
                  return a.m_command.serial < b.m_command.serial;
              });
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

    Leaves::walk(payload, {},
                 [&](const std::string& path, const Json& v)
                 {
                     if (isHeader(path))
                     {
                         return;
                     }

                     if (path == kSealed)
                     {
                         return out.push_back({ "script", "encrypted: your key opens it" }), void();
                     }

                     const std::string text = v.isString() ? v.asString() : v.dump();
                     out.push_back(
                     {
                         ApproverLabel::revealed(path),
                         Leaves::isLong(path, v)
                             ? std::to_string(text.size()) + " bytes, shown in full below"
                             : ApproverLabel::revealed(text)
                     });
                 });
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
    const Command& c = m_command;
    std::vector<Fact> out = content(c, m_json);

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
            base::Time::toIso(c.issued)
        },
        Fact
        {
            "Serial",
            std::to_string(c.serial)
        },
        Fact
        {
            "Command",
            c.id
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
    Leaves::walk(payload, {},
                 [&](const std::string& path, const Json& v)
                 {
                     if (!isHeader(path) && path != kSealed && Leaves::isLong(path, v))
                     {
                         out.push_back({ ApproverLabel::revealed(path), ApproverLabel::revealed(v.asString()) });
                     }
                 });
    return out;
}

void CommandReview::setScript(Script script)
{
    m_json.set("script", Script::toJson(script));
    m_command.script = std::move(script);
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
        return { {}, "Read the script before you approve it." };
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

    return std::any_of(a.machines.begin(), a.machines.end(),
                       [&](const std::string& m)
                       {
                           return std::find(b.machines.begin(), b.machines.end(), m) != b.machines.end();
                       });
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
