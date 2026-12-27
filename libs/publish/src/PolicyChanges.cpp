#include "updraft/publish/PolicyChanges.h"

#include "PolicyChangesField.h"
#include "PolicyChangesKind.h"
#include "PolicyChangesType.h"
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

const PolicyChangesField kProduct
{
    "product",
    PolicyChangesType::Text,
    true
};

const PolicyChangesField kChannel
{
    "channel",
    PolicyChangesType::Text,
    true
};

const PolicyChangesField kVersion
{
    "version",
    PolicyChangesType::Text,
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
                { kProduct, kChannel, kVersion, { "rollout", PolicyChangesType::Number, false } },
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
                    { "install_at", PolicyChangesType::Text, false },
                    { "predownload", PolicyChangesType::Flag, false },
                    { "next", PolicyChangesType::Text, false },
                    { "force_after_hours", PolicyChangesType::Number, false }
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
                { kProduct, kChannel, { "rollout", PolicyChangesType::Number, true } },
                [](const Json& c, E& e)
                {
                    return e.setRollout(text(c, "product"), text(c, "channel"), number(c, "rollout", -1));
                }
            }
        },
        {
            "schedule",
            {
                { kProduct, { "group", PolicyChangesType::Text, true }, { "schedule", PolicyChangesType::Object, true } },
                [](const Json& c, E& e)
                {
                    return e.setSchedule(text(c, "product"), text(c, "group"), c["schedule"]);
                }
            }
        },
        {
            "clear-schedule",
            {
                { kProduct, { "group", PolicyChangesType::Text, true } },
                [](const Json& c, E& e)
                {
                    return e.clearSchedule(text(c, "product"), text(c, "group"));
                }
            }
        },
        {
            "recall",
            {
                { kProduct, kVersion, { "to", PolicyChangesType::Text, false } },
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
                { kProduct, { "who", PolicyChangesType::Text, true }, kVersion },
                [](const Json& c, E& e)
                {
                    return e.pin(text(c, "product"), text(c, "who"), text(c, "version"));
                }
            }
        },
        {
            "unpin",
            {
                { kProduct, { "who", PolicyChangesType::Text, true } },
                [](const Json& c, E& e)
                {
                    return e.unpin(text(c, "product"), text(c, "who"));
                }
            }
        },
        {
            "override",
            {
                { kProduct, { "platform", PolicyChangesType::Text, true }, kChannel, kVersion },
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
                { kProduct, { "platform", PolicyChangesType::Text, true }, kChannel },
                [](const Json& c, E& e)
                {
                    return e.clearPlatformOverride(text(c, "product"), text(c, "platform"), text(c, "channel"));
                }
            }
        },
        {
            "step-back",
            {
                { { "document", PolicyChangesType::Signed, true }, { "signatures", PolicyChangesType::Signed, true } },
                [](const Json& c, E& e)
                {
                    return e.addStepBack(text(c, "document"), text(c, "signatures"));
                }
            }
        },
        {
            "expire",
            {
                { { "days", PolicyChangesType::Number, true } },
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

bool fits(const Json& v, PolicyChangesType type)
{
    switch (type)
    {
    case PolicyChangesType::Text:
        return v.isString() && v.asString().size() <= 500;
    case PolicyChangesType::Signed:
        return v.isString() && v.asString().size() <= Signatures::kMaxBytes;
    case PolicyChangesType::Number:
        return v.integer().has_value();
    case PolicyChangesType::Flag:
        return v.isBool();
    case PolicyChangesType::Object:
        return v.isObject();
    }

    return false;
}

}

std::string PolicyChanges::problem(const Json& c)
{
    const auto kind = c.isObject() ? kinds().find(text(c, "do")) : kinds().end();

    if (kind == kinds().end())
    {
        return "\"" + (c.isObject() ? text(c, "do") : std::string()) + "\" is not a change to a policy";
    }

    const std::vector<PolicyChangesField>& fields = kind->second.fields;

    for (const PolicyChangesField& f : fields)
    {
        const bool there = c.contains(f.name);

        if (!there && f.needed)
        {
            return kind->first + " needs \"" + f.name + "\"";
        }

        if (there && !fits(c[f.name], f.type))
        {
            return kind->first + ": \"" + f.name + "\" is not valid";
        }
    }

    for (const auto& [name, value] : c.object())
    {
        if (name != "do" && std::ranges::none_of(fields,
                                                 [&, n = name](const PolicyChangesField& f)
                                                 {
                                                     return n == f.name;
                                                 }))
        {
            return kind->first + " has no \"" + name + "\"";
        }
    }

    return {};
}

std::optional<PolicyChanges> PolicyChanges::parse(const Json& list, std::string* why)
{
    const auto fail = [why](std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return std::nullopt;
    };

    if (!list.isArray() || list.size() == 0 || list.size() > kMax)
    {
        return fail("expected a list of 1 to " + std::to_string(kMax) + " changes");
    }

    PolicyChanges out;

    for (const Json& c : list.array())
    {
        if (std::string bad = problem(c); !bad.empty())
        {
            return fail(bad);
        }

        out.m_list.push_back(c);
    }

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

    for (const PolicyChangesField& field : kinds().at(text(change, "do")).fields)
    {
        if (!change.contains(field.name))
        {
            continue;
        }

        const Json& given = change[field.name];
        const std::string value = given.isString() ? given.asString() : given.dump();
        if (field.needed && field.type == PolicyChangesType::Text && std::string(field.name) != "channel")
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
