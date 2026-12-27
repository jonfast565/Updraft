#include "SetupCommand.h"

#include "EventLog.h"
#include "FleetServer.h"
#include "ServerConfig.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/TrustedPath.h"

#include <iostream>

using updraft::accounts::AccountAdmin;
using updraft::accounts::AccountRules;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::TrustedPath;

bool SetupCommand::read(const std::string& file, First* first, std::string* why)
{
    if (!TrustedPath::isTrusted(file, why))
    {
        return false;
    }

    if (!TrustedPath::isPrivate(file))
    {
        *why = "others can read " + file;
        return false;
    }

    const auto text = Fs::readFile(file, 16 * 1024, why);

    if (!text)
    {
        return false;
    }

    if (!Fs::remove(file))
    {
        *why = "cannot remove " + file;
        return false;
    }

    const auto j = Json::parse(*text, why);

    const bool whole = j && j->isObject() && j->size() == 3 && (*j)["user"].isString() && (*j)["name"].isString() &&
                       (*j)["password_hash"].isString();
    if (!whole)
    {
        if (why->empty())
        {
            *why = "it needs user, name and password_hash, and nothing else";
        }

        return false;
    }

    *first = { (*j)["user"].asString(), (*j)["name"].asString(), (*j)["password_hash"].asString() };
    if (AccountRules::userName(first->user).empty())
    {
        *why = "that can't be a user name";
    }
    else if (!first->passwordHash.starts_with("$argon2id$"))
    {
        *why = "password_hash is not one";
    }
    else
    {
        *why = AccountRules::checkDisplayName(first->name);
    }

    return why->empty();
}

bool SetupCommand::make(const std::string& config, const First& first, std::string* request, std::string* why)
{
    FleetServer::Options o;

    if (!ServerConfig::load(config, &o, why))
    {
        return false;
    }

    if (FleetServer::sqliteFile(o).empty() && o.dbUrl.empty())
    {
        *why = "a server without a database keeps no accounts";
        return false;
    }

    if (!o.approver.on())
    {
        *why = "the config has no approver";
        return false;
    }

    o.accounts.events = EventLog::write;
    FleetServer server(o);

    if (!server.start(why))
    {
        return false;
    }

    server.exclusively(
        [&]
        {
            auto& store = server.accounts().store();

            if (!store.all().empty())
            {
                *why = "this server has accounts already";
                return;
            }

            AccountAdmin admin(store, EventLog::write);
            *why = admin.create({ first.user, first.name, first.passwordHash, updraft::accounts::Role::Admin, false },
                                { "set-up", "" });
            if (why->empty())
            {
                *request = server.approverRequest();
            }
        });

    if (why->empty() && request->empty())
    {
        *why = "the server's key has a certificate already";
    }

    return why->empty();
}

int SetupCommand::run(const std::vector<std::string>& args)
{
    updraft::base::CommandLine c("updraftfleetd setup",
                                 "The first admin of a new fleet, for the console on this computer");
    c.add({ "config", "file", "The server's settings file", "" })
        .add({ "first", "file", "Who the first admin is; it is removed once it is read", "" });
    std::string why, request;

    if (!c.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 2;
    }

    if (c.helpRequested())
    {
        std::cout << c.helpText();
        return 0;
    }

    if (!c.isSet("config") || !c.isSet("first"))
    {
        std::cerr << "error: setup needs --config and --first\n";
        return 2;
    }

    First first;
    if (!read(c.value("first"), &first, &why) || !make(c.value("config"), first, &request, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    std::cout << Json().set("request", request).dump() << std::endl;
    return 0;
}
