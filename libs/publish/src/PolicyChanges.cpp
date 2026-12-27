#include "updraft/publish/PolicyChanges.h"

#include "updraft/base/Text.h"
#include "updraft/model/StepBack.h"

#include <algorithm>
#include <map>

namespace updraft::publish
{

using base::Json;

namespace
{

enum class Type
{
    Text,
    Number,
    Flag,
    Object,
    Signed
};

struct Field
{
    const char* name;
    Type type;
    bool needed;
};

using Apply = std::string (*)(const Json&, PolicyEditor&);

struct Kind
{
    std::vector<Field> fields;
    Apply apply;
};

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
    PolicyEditor::ChannelOptions o;

    if (c.contains("install_at"))
    {
        o.installAt = text(c, "install_at");
    }

    if (c.contains("predownload"))
    {
        o.predownload = c["predownload"].asBool();
    }

    if (c.contains("next"))
    {
        o.next = text(c, "next");
    }

    if (c.contains("force_after_hours"))
    {
        o.forceAfterHours = number(c, "force_after_hours", 0);
    }

    return o;
}

const Field kProduct{ "product", Type::Text, true }, kChannel{ "channel", Type::Text, true },
    kVersion{ "version", Type::Text, true };

const std::map<std::string, Kind>& kinds()
{
    using E = PolicyEditor;

    static const std::map<std::string, Kind> all
    {
        {
            "promote",
            {
                { kProduct, kChannel, kVersion, { "rollout", Type::Number, false } },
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
                    { "install_at", Type::Text, false },
                    { "predownload", Type::Flag, false },
                    { "next", Type::Text, false },
                    { "force_after_hours", Type::Number, false }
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
                { kProduct, kChannel, { "rollout", Type::Number, true } },
                [](const Json& c, E& e)
                {
                    return e.setRollout(text(c, "product"), text(c, "channel"), number(c, "rollout", -1));
                }
            }
        },
        {
            "schedule",
            {
                { kProduct, { "group", Type::Text, true }, { "schedule", Type::Object, true } },
                [](const Json& c, E& e)
                {
                    return e.setSchedule(text(c, "product"), text(c, "group"), c["schedule"]);
                }
            }
        },
        {
            "clear-schedule",
            {
                { kProduct, { "group", Type::Text, true } },
                [](const Json& c, E& e)
                {
                    return e.clearSchedule(text(c, "product"), text(c, "group"));
                }
            }
        },
        {
            "recall",
            {
                { kProduct, kVersion, { "to", Type::Text, false } },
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
                { kProduct, { "who", Type::Text, true }, kVersion },
                [](const Json& c, E& e)
                {
                    return e.pin(text(c, "product"), text(c, "who"), text(c, "version"));
                }
            }
        },
        {
            "unpin",
            {
                { kProduct, { "who", Type::Text, true } },
                [](const Json& c, E& e)
                {
                    return e.unpin(text(c, "product"), text(c, "who"));
                }
            }
        },
        {
            "override",
            {
                { kProduct, { "platform", Type::Text, true }, kChannel, kVersion },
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
                { kProduct, { "platform", Type::Text, true }, kChannel },
                [](const Json& c, E& e)
                {
                    return e.clearPlatformOverride(text(c, "product"), text(c, "platform"), text(c, "channel"));
                }
            }
        },
        {
            "step-back",
            {
                { { "document", Type::Signed, true }, { "signatures", Type::Signed, true } },
                [](const Json& c, E& e)
                {
                    return e.addStepBack(text(c, "document"), text(c, "signatures"));
                }
            }
        },
        {
            "expire",
            {
                { { "days", Type::Number, true } },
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

bool fits(const Json& v, Type type)
{
    switch (type)
    {
    case Type::Text:
        return v.isString() && v.asString().size() <= 500;
    case Type::Signed:
        return v.isString() && v.asString().size() <= Signatures::kMaxBytes;
    case Type::Number:
        return v.integer().has_value();
    case Type::Flag:
        return v.isBool();
    case Type::Object:
        return v.isObject();
    }

    return false;
}

std::string problem(const Json& c)
{
    const auto kind = c.isObject() ? kinds().find(text(c, "do")) : kinds().end();

    if (kind == kinds().end())
    {
        return "\"" + (c.isObject() ? text(c, "do") : std::string()) + "\" is not a change to a policy";
    }

    const std::vector<Field>& fields = kind->second.fields;

    for (const Field& f : fields)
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
        if (name != "do" && std::none_of(fields.begin(), fields.end(),
                                         [&, n = name](const Field& f)
                                         {
                                             return n == f.name;
                                         }))
        {
            return kind->first + " has no \"" + name + "\"";
        }
    }

    return {};
}

} // namespace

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

std::string PolicyChanges::describe() const
{
    std::vector<std::string> all;

    for (const Json& c : m_list)
    {
        if (const auto s = StepBack::parse(text(c, "document"), nullptr))
        {
            all.push_back("step-back " + s->product + " " + s->from + " -> " + s->to + " (until " +
                          base::Time::toIso(s->until) + ")");
            continue;
        }

        std::vector<std::string> words{ text(c, "do") }, more;

        for (const Field& f : kinds().at(text(c, "do")).fields)
        {
            if (!c.contains(f.name))
            {
                continue;
            }

            const std::string value = c[f.name].isString() ? c[f.name].asString() : c[f.name].dump();
            if (f.needed && f.type == Type::Text && std::string(f.name) != "channel")
            {
                words.push_back(value);
            }
            else
            {
                more.push_back(std::string(f.name) + " " + value);
            }
        }

        all.push_back(base::Text::join(words, " ") + (more.empty() ? "" : " (" + base::Text::join(more, ", ") + ")"));
    }

    return base::Text::join(all, "; ");
}

} // namespace updraft::publish
