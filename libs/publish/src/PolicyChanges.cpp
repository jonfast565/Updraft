#include "updraft/publish/PolicyChanges.h"

#include "ChangeField.h"
#include "PolicyChangesKind.h"
#include "updraft/base/Text.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/StepBack.h"

#include <algorithm>
#include <map>

namespace updraft::publish
{

using base::Json;

namespace
{

const std::string& text(const Json& c, const char* name)
{
    return c[name].asString();
}

int number(const Json& c, const char* name, std::int64_t otherwise)
{
    return int(std::clamp<std::int64_t>(c[name].asInt(otherwise), INT32_MIN, INT32_MAX));
}

PolicyEditor::ChannelOptions options(const Json& c)
{
    PolicyEditor::ChannelOptions channelOptions;

    if (c.contains("install_at"))
    {
        channelOptions.installAt = text(c, "install_at");
    }

    if (c.contains("predownload"))
    {
        channelOptions.predownload = c["predownload"].asBool();
    }

    if (c.contains("next"))
    {
        channelOptions.next = text(c, "next");
    }

    if (c.contains("force_after_hours"))
    {
        channelOptions.forceAfterHours = number(c, "force_after_hours", 0);
    }

    return channelOptions;
}

const ChangeField kProduct
{
    "product",
    ChangeType::Line,
    true
};

const ChangeField kChannel
{
    "channel",
    ChangeType::Line,
    true
};

const ChangeField kVersion
{
    "version",
    ChangeType::Line,
    true
};

const std::map<std::string, PolicyChangesKind>& kinds()
{
    using E = PolicyEditor;

    static const std::map<std::string, PolicyChangesKind> all
    {
        {
            "promote",
            {
                { kProduct, kChannel, kVersion, { "rollout", ChangeType::Number, false } },
                [](const Json& c, E& e)
                {
                    return e.promote(text(c, "product"), text(c, "channel"), text(c, "version"), number(c, "rollout", 100));
                }
            }
        },
        {
            "options",
            {
                {
                    kProduct,
                    kChannel,
                    { "install_at", ChangeType::Line, false },
                    { "predownload", ChangeType::Flag, false },
                    { "next", ChangeType::Line, false },
                    { "force_after_hours", ChangeType::Number, false }
                },
                [](const Json& c, E& e)
                {
                    return e.setChannelOptions(text(c, "product"), text(c, "channel"), options(c));
                }
            }
        },
        {
            "rollout",
            {
                { kProduct, kChannel, { "rollout", ChangeType::Number, true } },
                [](const Json& c, E& e)
                {
                    return e.setRollout(text(c, "product"), text(c, "channel"), number(c, "rollout", -1));
                }
            }
        },
        {
            "schedule",
            {
                { kProduct, { "group", ChangeType::Line, true }, { "schedule", ChangeType::Object, true } },
                [](const Json& c, E& e)
                {
                    return e.setSchedule(text(c, "product"), text(c, "group"), c["schedule"]);
                }
            }
        },
        {
            "clear-schedule",
            {
                { kProduct, { "group", ChangeType::Line, true } },
                [](const Json& c, E& e)
                {
                    return e.clearSchedule(text(c, "product"), text(c, "group"));
                }
            }
        },
        {
            "recall",
            {
                { kProduct, kVersion, { "to", ChangeType::Line, false } },
                [](const Json& c, E& e)
                {
                    return e.recall(text(c, "product"), text(c, "version"), text(c, "to"));
                }
            }
        },
        {
            "unrecall",
            {
                { kProduct, kVersion },
                [](const Json& c, E& e)
                {
                    return e.unrecall(text(c, "product"), text(c, "version"));
                }
            }
        },
        {
            "pin",
            {
                { kProduct, { "who", ChangeType::Line, true }, kVersion },
                [](const Json& c, E& e)
                {
                    return e.pin(text(c, "product"), text(c, "who"), text(c, "version"));
                }
            }
        },
        {
            "unpin",
            {
                { kProduct, { "who", ChangeType::Line, true } },
                [](const Json& c, E& e)
                {
                    return e.unpin(text(c, "product"), text(c, "who"));
                }
            }
        },
        {
            "override",
            {
                { kProduct, { "platform", ChangeType::Line, true }, kChannel, kVersion },
                [](const Json& c, E& e)
                {
                    return e.setPlatformOverride(text(c, "product"), text(c, "platform"), text(c, "channel"),
                                                 text(c, "version"));
                }
            }
        },
        {
            "clear-override",
            {
                { kProduct, { "platform", ChangeType::Line, true }, kChannel },
                [](const Json& c, E& e)
                {
                    return e.clearPlatformOverride(text(c, "product"), text(c, "platform"), text(c, "channel"));
                }
            }
        },
        {
            "step-back",
            {
                { { "document", ChangeType::Signed, true }, { "signatures", ChangeType::Signed, true } },
                [](const Json& c, E& e)
                {
                    return e.addStepBack(text(c, "document"), text(c, "signatures"));
                }
            }
        },
        {
            "expire",
            {
                { { "days", ChangeType::Number, true } },
                [](const Json& c, E& e)
                {
                    return e.setValidity(number(c, "days", -1));
                }
            }
        },
        {
            "renew",
            {
                {},
                [](const Json&, E& e)
                {
                    return e.expires() ? std::string() : std::string("this policy does not expire");
                }
            }
        },
        {
            "resign",
            {
                {},
                [](const Json&, E&)
                {
                    return std::string();
                }
            }
        }, // signs what is there once more
    };

    return all;
}

}

std::string PolicyChanges::problem(const Json& c)
{
    const auto kind = c.isObject() ? kinds().find(text(c, "do")) : kinds().end();

    if (kind == kinds().end())
    {
        return "\"" + (c.isObject() ? text(c, "do") : std::string()) + "\" is not a change to a policy";
    }

    return ChangeField::problem(c, kind->first, kind->second.fields);
}

std::optional<PolicyChanges> PolicyChanges::parse(const Json& list, std::string* why)
{
    if (std::string bad = ChangeField::listProblem(list, kMax, &PolicyChanges::problem); !bad.empty())
    {
        if (why)
        {
            *why = std::move(bad);
        }

        return std::nullopt;
    }

    PolicyChanges out;
    out.m_list = list.array();

    return out;
}

std::string PolicyChanges::unproven(const Trust& trust, base::TimePoint now) const
{
    for (const Json& c : m_list)
    {
        if (text(c, "do") != "step-back")
        {
            continue;
        }

        if (const std::string why =
                trust.vouched(DocumentKind::StepBack, Right::kPolicy, text(c, "document"), text(c, "signatures"), now);
            !why.empty())
        {
            return "No machine would go back: " + why + ".";
        }
    }

    return {};
}

std::string PolicyChanges::apply(PolicyEditor* editor, std::vector<std::string>* warnings) const
{
    PolicyEditor next = *editor;
    std::vector<std::string> said;

    for (const Json& c : m_list)
    {
        if (std::string bad = problem(c); !bad.empty())
        {
            return bad;
        }

        next.clearWarnings();

        if (std::string bad = kinds().at(text(c, "do")).apply(c, next); !bad.empty())
        {
            return bad;
        }

        said.insert(said.end(), next.warnings().begin(), next.warnings().end());
    }

    *editor = std::move(next);

    if (warnings)
    {
        *warnings = std::move(said);
    }

    return {};
}

bool PolicyChanges::only(std::string_view what) const
{
    return m_list.size() == 1 && m_list[0]["do"].asString() == what;
}

std::string PolicyChanges::describeOne(const Json& change)
{
    if (const auto back = StepBack::parse(text(change, "document"), nullptr))
    {
        return "step-back " + back->product + " " + back->from + " -> " + back->to + " (until " +
               base::Time::toIso(back->until) + ")";
    }

    std::vector<std::string> words{ text(change, "do") };
    std::vector<std::string> more;

    for (const ChangeField& field : kinds().at(text(change, "do")).fields)
    {
        if (!change.contains(field.name))
        {
            continue;
        }

        const Json& given = change[field.name];
        const std::string value = given.isString() ? given.asString() : given.dump();
        if (field.needed && field.type == ChangeType::Line && std::string(field.name) != "channel")
        {
            words.push_back(value);
        }
        else
        {
            more.push_back(std::string(field.name) + " " + value);
        }
    }

    return base::Text::join(words, " ") + (more.empty() ? "" : " (" + base::Text::join(more, ", ") + ")");
}

std::string PolicyChanges::describe() const
{
    std::vector<std::string> all;

    for (const Json& change : m_list)
    {
        all.push_back(describeOne(change));
    }

    return base::Text::join(all, "; ");
}

} // namespace updraft::publish
