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

    Json otherJson;
    otherJson.set("format", 1).set("products", std::move(list));
    Json gone = Json::Object{};

    for (const auto& [name, v] : had)
    {
        gone.set(name, v.toString());
    }

    if (!had.empty())
    {
        otherJson.set("had", std::move(gone));
    }

    Json past = Json::Array{};

    for (const Past& h : history)
    {
        past.push(ProductReader::write(h.attempt).set("product", h.product));
    }

    if (!history.empty())
    {
        otherJson.set("history", std::move(past));
    }

    if (paused)
    {
        otherJson.set("paused", true);
    }

    if (!machine.empty())
    {
        otherJson.set("machine", machine);
    }

    if (!trust.empty())
    {
        otherJson.set("trust", Json::parse(trust).value_or(Json()));
    }

    if (const std::string json = policies.toJson(); !json.empty())
    {
        otherJson.set("policies", *Json::parse(json));
    }

    SoftwareReader::write(*this, &otherJson);

    if (!member.machine.empty())
    {
        otherJson.set("member", MemberReader::write(member));
    }

    if (!settings.empty())
    {
        otherJson.set("settings", settings);
    }

    if (!kept.empty())
    {
        otherJson.set("kept", kept);
    }

    if (!system.empty())
    {
        otherJson.set("system", system);
    }

    if (!commands.last.empty() || !commands.used.empty() || !commands.usedByTwo.empty())
    {
        otherJson.set("commands", CommandsReader::write(commands));
    }

    if (!tasks.empty())
    {
        otherJson.set("tasks", tasks);
    }

    SelfServiceReader::write(*this, &otherJson);

    if (!messages.empty())
    {
        otherJson.set("messages", MessagesReader::write(messages));
    }

    Json waiting = Json::Array{};

    for (const std::string& r : unsent)
    {
        waiting.push(r);
    }

    if (!unsent.empty())
    {
        otherJson.set("unsent", std::move(waiting));
    }

    if (toldAt)
    {
        otherJson.set("told", Json().set("what", told).set("at", base::Time::toIso(*toldAt)));
    }

    return otherJson.dump(2) + "\n";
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

    State state;

    if (doc->contains("policies") && !state.policies.restore((*doc)["policies"].dump()))
    {
        return fail("the policy record is damaged");
    }

    for (const auto& [name, value] : (*doc)["products"].object())
    {
        const auto content = ProductReader::read(value);

        if (!content)
        {
            return fail("the record of " + name + " is damaged");
        }

        state.products[name] = *content;
    }

    for (const auto& [name, value] : (*doc)["had"].object())
    {
        const auto version = Version::parse(value.asString());

        if (!version)
        {
            return fail("the record of what was removed is damaged");
        }

        state.had.emplace(name, *version);
    }

    if (!SoftwareReader::read(*doc, &state))
    {
        return fail("the record of the catalogue is damaged");
    }

    if (doc->contains("trust"))
    {
        state.trust = (*doc)["trust"].dump(); // Trust checks it, signature and all
    }

    if (!(*doc)["paused"].isNull() && !(*doc)["paused"].isBool())
    {
        return fail("the record of the pause is damaged");
    }

    state.paused = (*doc)["paused"].asBool(false);
    state.machine = (*doc)["machine"].asString();

    if (state.machine.size() > 64)
    {
        return fail("the machine ID is too long");
    }

    state.member = MemberReader::read((*doc)["member"]);
    state.settings = (*doc)["settings"].asString();
    state.kept = (*doc)["kept"].asString();
    state.system = (*doc)["system"].asString();

    if (doc->contains("commands"))
    {
        const auto content = CommandsReader::read((*doc)["commands"]);

        if (!content)
        {
            return fail("the record of commands is damaged");
        }

        state.commands = *content;
    }

    state.tasks = (*doc)["tasks"].asString();
    state.messages = MessagesReader::read((*doc)["messages"]);
    SelfServiceReader::read(*doc, &state);

    for (const Json& r : (*doc)["unsent"].array())
    {
        if (state.unsent.size() < kMaxUnsent && r.isString())
        {
            state.unsent.push_back(r.asString());
        }
    }

    state.toldAt = base::Time::parseIso((*doc)["told"]["at"].asString());

    if (state.toldAt)
    {
        state.told = (*doc)["told"]["what"].asString();
    }

    for (const Json& h : (*doc)["history"].array())
    {
        // only to look at: a damaged line is left out
        const auto attempt = ProductReader::attempt(h);
        if (attempt && h["product"].isString() && state.history.size() < kMaxHistory)
        {
            state.history.push_back({ h["product"].asString(), *attempt });
        }
    }

    return state;
}

} // namespace updraft::legacy
