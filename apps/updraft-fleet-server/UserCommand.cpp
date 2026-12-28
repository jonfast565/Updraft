#include "UserCommand.h"

#include "AuditLog.h"
#include "EventLog.h"
#include "ServerConfig.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Fs.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/base/Time.h"

#include <functional>
#include <iostream>
#include <map>

using namespace updraft::accounts;
using updraft::base::CommandLine;
using updraft::base::SecretPrompt;

namespace
{

const char* const kUsage =
    "usage: updraftfleetd user add NAME --role viewer|operator|admin [--name \"Display Name\"] [--temporary] WHERE\n"
    "       updraftfleetd user list WHERE\n"
    "       updraftfleetd user enable|disable|reset-password|reset-2fa NAME WHERE\n"
    "       updraftfleetd user shared-token|sso-only on|off WHERE\n"
    "WHERE is the server's own --config FILE, --data FILE or --db-url URL. A password is asked for, or read from standard input.\n";

}

CommandLine UserCommand::commandLine()
{
    CommandLine line("updraftfleetd user", "Accounts of the fleet server, managed on the machine it runs on");

    line.add({ "config", "file", "The server's settings file", "" })
        .add({ "data", "file", "The server's SQLite file", "" })
        .add({ "db-url", "url", "The server's database url", "" })
        .add({ "role", "role", "add: viewer, operator or admin", "" })
        .add({ "name", "text", "add: the person's name, as shown to others", "" })
        .add({ "temporary", "", "add: the password must be changed at the first sign-in", "" })
        .positionals(1, 2, "add|list|enable|disable|reset-password|reset-2fa|shared-token|sso-only [NAME|on|off]");
    return line;
}

// The database the server uses. It must exist: a mistyped path would otherwise make a new, empty one that no server
// reads.
std::optional<std::string> UserCommand::databaseUrl(const CommandLine& c, std::string* why)
{
    FleetServer::Options options;

    if (c.isSet("config"))
    {
        if (!updraft::base::Fs::existsAny(c.value("config")))
        {
            *why = "there is no " + c.value("config");

            return std::nullopt;
        }

        if (!ServerConfig::load(c.value("config"), &options, why))
        {
            return std::nullopt;
        }
    }

    if (c.isSet("data"))
    {
        options.dataFile = c.value("data");
    }

    if (c.isSet("db-url"))
    {
        options.dbUrl = c.value("db-url");
    }

    const std::string file = FleetServer::sqliteFile(options);

    if (options.dbUrl.empty() && file.empty())
    {
        *why = "say which server: --config FILE, --data FILE or --db-url URL (a server without one keeps no accounts)";

        return std::nullopt;
    }

    if (!file.empty() && !updraft::base::Fs::existsAny(file))
    {
        *why = "there is no database " + file + "; start the server once first";

        return std::nullopt;
    }

    return FleetServer::databaseUrl(options);
}

int UserCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = commandLine();
    std::string why;

    if (!line.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << kUsage;
        return 2;
    }

    if (line.helpRequested())
    {
        std::cout << kUsage;
        return 0;
    }

    const auto url = databaseUrl(line, &why);

    if (!url)
    {
        std::cerr << "error: " << why << "\n";
        return 2;
    }

    const auto db = updraft::db::Database::open(*url, &why);

    if (!db)
    {
        std::cerr << "error: cannot open the database: " << why << "\n";
        return 1;
    }

    AccountStore store(*db);

    if (!store.createTables(&why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    // the server's record is in the same database: what is changed here belongs in it too
    FleetTrust trust; // no command is recorded here
    AuditLog audit(*db, trust);
    const bool recorded = audit.createTables(&why);

    const auto token = [&](const updraft::accounts::AccountEvent& e)
    {
        EventLog::write(e);

        if (recorded)
        {
            audit.account(e);
        }
    };

    Admin admin(store, token);

    return act(line, store, admin);
}

std::map<std::string, UserCommand::OnAccount> UserCommand::accountVerbs(Admin& admin)
{
    const Admin::By by
    {
        "local command",
        ""
    };

    return
    {
        {
            "enable",
            [&admin, by](const Account& account)
            {
                return admin.setEnabled(account.id, true, by);
            }
        },
        {
            "disable",
            [&admin, by](const Account& account)
            {
                return admin.setEnabled(account.id, false, by);
            }
        },
        {
            "reset-2fa",
            [&admin, by](const Account& account)
            {
                return admin.clearSecondFactor(account.id, by);
            }
        },
        {
            "reset-password",
            [&admin, by](const Account& account)
            {
            std::string why;
            const auto hash = newPasswordHash(account.name, &why);

            return hash ? admin.setPassword(account.id, *hash, false, by) : why;
            }
        }
    };
}

int UserCommand::act(const CommandLine& line, AccountStore& store, Admin& admin)
{
    const std::string verb = line.positional()[0];
    const std::string what = line.positional().size() > 1 ? line.positional()[1] : std::string();
    const auto onAccount = accountVerbs(admin);
    std::string problem;

    if (verb == "list" && what.empty())
    {
        problem = list(store);
    }
    else if (verb == "add" && !what.empty())
    {
        problem = add(line, admin, what);
    }
    else if ((verb == "shared-token" || verb == "sso-only") && (what == "on" || what == "off"))
    {
        problem = setting(admin, verb, what);
    }
    else if (const auto it = onAccount.find(verb); it != onAccount.end() && !what.empty())
    {
        const auto found = store.byName(AccountRules::userName(what));

        problem = found ? it->second(*found) : "there is no account '" + what + "'";

        if (problem.empty())
        {
            std::cout << verb << ": " << found->name << " (every session of this account has ended)\n";
        }
    }
    else
    {
        std::cerr << kUsage;
        return 2;
    }

    if (problem.empty())
    {
        return 0;
    }

    std::cerr << "error: " << problem << "\n";
    return 1;
}

std::optional<std::string> UserCommand::newPasswordHash(const std::string& user, std::string* why)
{
    const auto typed = SecretPrompt::readNew("New password for " + user, why);

    if (!typed)
    {
        return std::nullopt;
    }

    const std::string password = AccountRules::normalPassword(*typed);
    *why = AccountRules::checkPassword(password, user);

    if (!why->empty())
    {
        return std::nullopt;
    }

    const std::string hash = updraft::base::PasswordHash::make(password, {});

    if (hash.empty())
    {
        *why = "not enough memory to hash the password";
    }

    return hash.empty() ? std::nullopt : std::optional(hash);
}

std::string UserCommand::add(const CommandLine& c, Admin& admin, const std::string& name)
{
    const auto role = Roles::parse(c.value("role"));

    if (!role)
    {
        return "--role must be viewer, operator or admin";
    }

    if (AccountRules::userName(name).empty())
    {
        return "a user name is 1 to 64 of the letters a-z, digits and . _ - @ +, starting with a letter or digit";
    }

    std::string why;
    const auto hash = newPasswordHash(AccountRules::userName(name), &why);

    if (!hash)
    {
        return why;
    }

    why = admin.create({ name, c.value("name"), *hash, *role, c.isSet("temporary") }, { "local command", "" });

    if (why.empty())
    {
        std::cout << "added " << AccountRules::userName(name) << " (" << Roles::name(*role) << ")\n";
    }

    return why;
}

std::string UserCommand::list(const AccountStore& store)
{
    for (const Account& a : store.all())
    {
        const std::string last =
            a.lastSignIn ? updraft::base::Time::toIso(updraft::base::TimePoint(std::chrono::seconds(a.lastSignIn)))
                         : "never";

        std::cout << a.name << "  " << Roles::name(a.role) << (a.enabled ? "" : "  disabled")
                  << (a.secondFactor() ? "  2fa" : "") << (a.issuer.empty() ? "" : "  company") << "  last sign-in "
                  << last << (a.displayName.empty() ? "" : "  " + a.displayName) << "\n";
    }

    if (store.all().empty())
    {
        std::cout << "no accounts yet\n";
    }

    return {};
}

std::string UserCommand::setting(Admin& admin, const std::string& name, const std::string& value)
{
    const std::string why = admin.setSettings({ { name == "sso-only" ? "sso_only" : "shared_token", value == "on" } },
                                              { "local command", "" });

    if (why.empty())
    {
        std::cout << name << ": " << value << "\n";
    }

    return why;
}
