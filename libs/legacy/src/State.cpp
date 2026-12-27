#include "updraft/legacy/State.h"

#include "CommandsReader.h"
#include "MemberReader.h"
#include "MessagesReader.h"
#include "ProductReader.h"
#include "SelfServiceReader.h"
#include "SoftwareReader.h"
#include "updraft/base/Json.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Files.h"

namespace updraft::legacy
{

using base::Json;
using base::Version;

void State::report(std::string record)
{
    unsent.push_back(std::move(record));

    if (unsent.size() > kMaxUnsent)
    {
        unsent.erase(unsent.begin());
    }
}

void State::ended(const std::string& product, const Attempt& attempt)
{
    history.push_back({ product, attempt });

    if (history.size() > kMaxHistory)
    {
        history.erase(history.begin());
    }
}

std::string State::toJson() const
{
    Json list = Json::Object{};

    for (const auto& [name, p] : products)
    {
        list.set(name, ProductReader::write(p));
    }

    Json o;
    o.set("format", 1).set("products", std::move(list));
    Json gone = Json::Object{};

    for (const auto& [name, v] : had)
    {
        gone.set(name, v.toString());
    }

    if (!had.empty())
    {
        o.set("had", std::move(gone));
    }

    Json past = Json::Array{};

    for (const Past& h : history)
    {
        past.push(ProductReader::write(h.attempt).set("product", h.product));
    }

    if (!history.empty())
    {
        o.set("history", std::move(past));
    }

    if (paused)
    {
        o.set("paused", true);
    }

    if (!machine.empty())
    {
        o.set("machine", machine);
    }

    if (!trust.empty())
    {
        o.set("trust", Json::parse(trust).value_or(Json()));
    }

    if (const std::string p = policies.toJson(); !p.empty())
    {
        o.set("policies", *Json::parse(p));
    }

    SoftwareReader::write(*this, &o);

    if (!member.machine.empty())
    {
        o.set("member", MemberReader::write(member));
    }

    if (!settings.empty())
    {
        o.set("settings", settings);
    }

    if (!kept.empty())
    {
        o.set("kept", kept);
    }

    if (!system.empty())
    {
        o.set("system", system);
    }

    if (!commands.last.empty() || !commands.used.empty() || !commands.usedByTwo.empty())
    {
        o.set("commands", CommandsReader::write(commands));
    }

    if (!tasks.empty())
    {
        o.set("tasks", tasks);
    }

    SelfServiceReader::write(*this, &o);

    if (!messages.empty())
    {
        o.set("messages", MessagesReader::write(messages));
    }

    Json waiting = Json::Array{};

    for (const std::string& r : unsent)
    {
        waiting.push(r);
    }

    if (!unsent.empty())
    {
        o.set("unsent", std::move(waiting));
    }

    if (toldAt)
    {
        o.set("told", Json().set("what", told).set("at", base::Time::toIso(*toldAt)));
    }

    return o.dump(2) + "\n";
}

std::optional<State> State::fromJson(std::string_view json, std::string* error)
{
    const auto fail = [error](const std::string& m)
    {
        *error = m;
        return std::nullopt;
    };

    std::string why;
    const auto doc = json.size() > kMaxBytes ? std::nullopt : Json::parse(json, &why);

    if (!doc || !doc->isObject())
    {
        return fail("not valid JSON " + why);
    }

    if ((*doc)["format"].integer() != 1)
    {
        return fail("written by another version");
    }

    if (!(*doc)["products"].isObject())
    {
        return fail("products are missing");
    }

    State s;

    if (doc->contains("policies") && !s.policies.restore((*doc)["policies"].dump()))
    {
        return fail("the policy record is damaged");
    }

    for (const auto& [name, value] : (*doc)["products"].object())
    {
        const auto p = ProductReader::read(value);

        if (!p)
        {
            return fail("the record of " + name + " is damaged");
        }

        s.products[name] = *p;
    }

    for (const auto& [name, value] : (*doc)["had"].object())
    {
        const auto v = Version::parse(value.asString());

        if (!v)
        {
            return fail("the record of what was removed is damaged");
        }

        s.had.emplace(name, *v);
    }

    if (!SoftwareReader::read(*doc, &s))
    {
        return fail("the record of the catalogue is damaged");
    }

    if (doc->contains("trust"))
    {
        s.trust = (*doc)["trust"].dump(); // Trust checks it, signature and all
    }

    if (!(*doc)["paused"].isNull() && !(*doc)["paused"].isBool())
    {
        return fail("the record of the pause is damaged");
    }

    s.paused = (*doc)["paused"].asBool(false);
    s.machine = (*doc)["machine"].asString();

    if (s.machine.size() > 64)
    {
        return fail("the machine ID is too long");
    }

    s.member = MemberReader::read((*doc)["member"]);
    s.settings = (*doc)["settings"].asString();
    s.kept = (*doc)["kept"].asString();
    s.system = (*doc)["system"].asString();

    if (doc->contains("commands"))
    {
        const auto c = CommandsReader::read((*doc)["commands"]);

        if (!c)
        {
            return fail("the record of commands is damaged");
        }

        s.commands = *c;
    }

    s.tasks = (*doc)["tasks"].asString();
    s.messages = MessagesReader::read((*doc)["messages"]);
    SelfServiceReader::read(*doc, &s);

    for (const Json& r : (*doc)["unsent"].array())
    {
        if (s.unsent.size() < kMaxUnsent && r.isString())
        {
            s.unsent.push_back(r.asString());
        }
    }

    s.toldAt = base::Time::parseIso((*doc)["told"]["at"].asString());

    if (s.toldAt)
    {
        s.told = (*doc)["told"]["what"].asString();
    }

    for (const Json& h : (*doc)["history"].array())
    {
        // only to look at: a damaged line is left out
        const auto a = ProductReader::attempt(h);
        if (a && h["product"].isString() && s.history.size() < kMaxHistory)
        {
            s.history.push_back({ h["product"].asString(), *a });
        }
    }

    return s;
}

} // namespace updraft::legacy
