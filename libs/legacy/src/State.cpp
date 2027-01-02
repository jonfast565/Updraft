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
    Json all;

    all.set("format", 1);
    writeProducts(&all);

    if (paused)
    {
        all.set("paused", true);
    }

    if (!machine.empty())
    {
        all.set("machine", machine);
    }

    if (!trust.empty())
    {
        all.set("trust", Json::parse(trust).value_or(Json()));
    }

    if (const std::string json = policies.toJson(); !json.empty())
    {
        all.set("policies", *Json::parse(json));
    }

    SoftwareReader::write(*this, &all);

    writeFleet(&all);
    SelfServiceReader::write(*this, &all);

    if (!messages.empty())
    {
        all.set("messages", MessagesReader::write(messages));
    }

    writeReports(&all);
    return all.dump(2) + "\n";
}

void State::writeProducts(Json* all) const
{
    Json list = Json::Object{};

    for (const auto& [name, product] : products)
    {
        list.set(name, ProductReader::write(product));
    }

    all->set("products", std::move(list));

    Json gone = Json::Object{};

    for (const auto& [name, version] : had)
    {
        gone.set(name, version.toString());
    }

    if (!had.empty())
    {
        all->set("had", std::move(gone));
    }

    Json past = Json::Array{};

    for (const Past& ended : history)
    {
        past.push(ProductReader::write(ended.attempt).set("product", ended.product));
    }

    if (!history.empty())
    {
        all->set("history", std::move(past));
    }
}

void State::writeFleet(Json* all) const
{
    if (!member.machine.empty())
    {
        all->set("member", MemberReader::write(member));
    }

    if (!found.empty())
    {
        all->set("found", found);
    }

    if (!settings.empty())
    {
        all->set("settings", settings);
    }

    if (!kept.empty())
    {
        all->set("kept", kept);
    }

    if (!system.empty())
    {
        all->set("system", system);
    }

    if (!commands.last.empty() || !commands.used.empty() || !commands.usedByTwo.empty())
    {
        all->set("commands", CommandsReader::write(commands));
    }

    if (!tasks.empty())
    {
        all->set("tasks", tasks);
    }

    if (restart.plan.empty())
    {
        return;
    }

    Json planned = Json().set("plan", restart.plan).set("heard", restart.heard);

    if (restart.at)
    {
        planned.set("told", base::Time::toIso(*restart.at));
    }

    all->set("restart", std::move(planned));
}

void State::writeReports(Json* all) const
{
    Json waiting = Json::Array{};

    for (const std::string& record : unsent)
    {
        waiting.push(record);
    }

    if (!unsent.empty())
    {
        all->set("unsent", std::move(waiting));
    }

    if (toldAt)
    {
        all->set("told", Json().set("what", told).set("at", base::Time::toIso(*toldAt)));
    }
}

std::optional<State> State::fromJson(std::string_view json, std::string* error)
{
    const auto fail = [error](const std::string& problem)
    {
        *error = problem;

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

    if (!state.readProducts(*doc, error))
    {
        return std::nullopt;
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
    state.found = (*doc)["found"].asString();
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

    const Json& restart = (*doc)["restart"];
    state.restart =
    {
        restart["plan"].asString(), restart["heard"].asBool(false), base::Time::parseIso(restart["told"].asString())
    };

    state.messages = MessagesReader::read((*doc)["messages"]);
    SelfServiceReader::read(*doc, &state);

    state.readReports(*doc);
    return state;
}

bool State::readProducts(const Json& doc, std::string* error)
{
    for (const auto& [name, value] : doc["products"].object())
    {
        const auto content = ProductReader::read(value);

        if (!content)
        {
            *error = "the record of " + name + " is damaged";

            return false;
        }

        products[name] = *content;
    }

    for (const auto& [name, value] : doc["had"].object())
    {
        const auto version = Version::parse(value.asString());

        if (!version)
        {
            *error = "the record of what was removed is damaged";

            return false;
        }

        had.emplace(name, *version);
    }

    return true;
}

void State::readReports(const Json& doc)
{
    for (const Json& record : doc["unsent"].array())
    {
        if (unsent.size() < kMaxUnsent && record.isString())
        {
            unsent.push_back(record.asString());
        }
    }

    toldAt = base::Time::parseIso(doc["told"]["at"].asString());

    if (toldAt)
    {
        told = doc["told"]["what"].asString();
    }

    for (const Json& ended : doc["history"].array())
    {
        // only to look at: a damaged line is left out
        const auto attempt = ProductReader::attempt(ended);
        if (attempt && ended["product"].isString() && history.size() < kMaxHistory)
        {
            history.push_back({ ended["product"].asString(), *attempt });
        }
    }
}

} // namespace updraft::legacy
