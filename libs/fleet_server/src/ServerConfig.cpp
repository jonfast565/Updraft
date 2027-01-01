#include "ServerConfig.h"

#include "HousekeepingOptions.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <map>

using updraft::base::Fs;
using updraft::base::Json;

namespace
{

constexpr std::size_t kMaxBytes = 64 * 1024;

// One setter per key; a path is resolved against the config's folder.
using Setter = std::function<bool(const Json&, const std::string& dir, FleetServer::Options*)>;

bool text(const Json& v, std::string* out)
{
    if (!v.isString())
    {
        return false;
    }

    *out = v.asString();

    return true;
}

bool path(const Json& v, const std::string& dir, std::string* out)
{
    if (!text(v, out))
    {
        return false;
    }

    if (!out->empty() && !Fs::isAbsolute(*out))
    {
        *out = Fs::cleanPath(dir + "/" + *out);
    }

    return true;
}

bool port(const Json& v, int* out)
{
    const double n = v.asNumber(-1);

    if (!v.isNumber() || n < 0 || n > 65535 || std::floor(n) != n)
    {
        return false;
    }

    *out = int(n);

    return true;
}

const std::map<std::string, Setter>& setters()
{
    static const std::map<std::string, Setter> s =
    {
        {
            "bind",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return text(v, &o->http.bindAddress);
            }
        },
        {
            "port",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                int n = 0;

                if (!port(v, &n))
                {
                    return false;
                }

                o->http.port = std::uint16_t(n);
                return true;
            }
        },
        {
            "trusted_proxies",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                std::vector<std::string> names;

                for (const Json& n : v.array())
                {
                    names.push_back(n.asString());
                }

                std::string why;
                const auto proxies = updraft::http::TrustedProxies::parse(names, &why);

                if (proxies)
                {
                    o->http.proxies = *proxies;
                }

                return v.isArray() && proxies;
            }
        },
        {
            "live",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                std::vector<updraft::live::Transport> offers;

                for (const Json& n : v.array())
                {
                    const auto name = updraft::live::Transports::fromName(n.asString());

                    if (!name)
                    {
                        return false;
                    }

                    offers.push_back(*name);
                }

                o->live.offers = std::move(offers);
                return v.isArray();
            }
        },
        {
            "mcp",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                o->mcp = v.asBool();
                return v.isBool();
            }
        },
        {
            "mcp_sign_in",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return text(v, &o->mcpSignIn);
            }
        },
        {
            "desk",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                o->desk.on = v.asBool();
                return v.isBool();
            }
        },
        {
            "desk_port",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return port(v, &o->desk.port);
            }
        },
        {
            "desk_url",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return text(v, &o->desk.url);
            }
        },
        {
            "files_dir",
            [](const Json& v, const std::string& d, FleetServer::Options* o)
            {
                return path(v, d, &o->files.folder);
            }
        },
        {
            "files_limit",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return v.integer() && FileShelf::Options::limitFrom(std::to_string(*v.integer()), &o->files);
            }
        },
        {
            "updates",
            [](const Json& v, const std::string& d, FleetServer::Options* o)
            {
                return path(v, d, &o->updates.folder);
            }
        },
        {
            "updates_upload",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                o->repository.on = v.asBool();
                return v.isBool();
            }
        },
        {
            "updates_limit",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return v.integer() && Repository::Options::limitFrom(std::to_string(*v.integer()), &o->repository);
            }
        },
        {
            "github_api",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return text(v, &o->follower.api);
            }
        },
        {
            "root",
            [](const Json& v, const std::string& d, FleetServer::Options* o)
            {
                return path(v, d, &o->rootFile);
            }
        },
        {
            "updates_port",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return port(v, &o->updates.httpPort);
            }
        },
        {
            "gopher_port",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return port(v, &o->updates.gopherPort);
            }
        },
        {
            "old_clients_port",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return port(v, &o->oldClientsPort);
            }
        },
        {
            "find",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                o->find.on = v.asBool();
                return v.isBool();
            }
        },
        {
            "find_port",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return port(v, &o->find.port);
            }
        },
        {
            "find_url",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return text(v, &o->find.url);
            }
        },
        {
            "updates_bind",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return text(v, &o->updates.bind);
            }
        },
        {
            "data",
            [](const Json& v, const std::string& d, FleetServer::Options* o)
            {
                return path(v, d, &o->dataFile);
            }
        },
        {
            "ready",
            [](const Json& v, const std::string& d, FleetServer::Options* o)
            {
                return path(v, d, &o->readyFile);
            }
        },
        {
            "db_url",
            [](const Json& v, const std::string&, FleetServer::Options* o)
            {
                return text(v, &o->dbUrl);
            }
        },
        {
            "tls",
            [](const Json& v, const std::string& d, FleetServer::Options* o)
            {
                return path(v, d, &o->http.tlsCert);
            }
        },
        {
            "tls_key",
            [](const Json& v, const std::string& d, FleetServer::Options* o)
            {
                return path(v, d, &o->http.tlsKey);
            }
        },
    };

    return s;
}

} // namespace

// Ageing out and the server's record: the command line's names with _ for -, their limits included. A number may be
// written as one, and the secret's file is beside the config.
bool ServerConfig::housekeeping(const std::string& key, const Json& v, const std::string& dir, FleetServer::Options* o,
                                std::string* why)
{
    if (key == "syslog")
    {
        if (!v.isBool())
        {
            *why = "must be true or false";

            return false;
        }

        o->auditExport.syslog = v.asBool();
        return true;
    }

    std::string value;

    const double n = v.asNumber(-1);
    if (v.isNumber() && n >= 0 && n <= 1e9 && std::floor(n) == n)
    {
        value = std::to_string(std::int64_t(n));
    }
    else if (!v.isString())
    {
        *why = "has the wrong type or value";

        return false;
    }
    else if (key == "webhook_secret_file" || key == "metrics_token_file")
    {
        path(v, dir, &value);
    }
    else
    {
        value = v.asString();
    }

    return HousekeepingOptions::set(updraft::base::Text::replaceAll(key, "_", "-"), value, o, why);
}

bool ServerConfig::sso(const Json& v, FleetServer::Options* o, std::string* why)
{
    updraft::accounts::SsoConfig config;

    if (!updraft::accounts::SsoConfig::parse(v, &config, why))
    {
        return false;
    }

    o->accounts.sso = config;
    return true;
}

// 0.29.0 and before made one in every new file. This may go with the first release after 2027-03-29.
std::string ServerConfig::retired(const std::string& key)
{
    return key == "admin_token" ? "'admin_token' opens nothing any more: people sign in with an account. Take it out"
                                : std::string();
}

bool ServerConfig::fail(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

bool ServerConfig::set(const std::string& key, const Json& value, const std::string& dir, FleetServer::Options* options,
                       std::string* why)
{
    if (!retired(key).empty())
    {
        return true;
    }

    if (key == "sso")
    {
        return sso(value, options, why); // a group of keys with their own reasons
    }

    if (key == "approver" || key == "automation")
    {
        OwnKey::Options& own = key == "approver" ? options->approver : options->automation;

        const bool known =
            value.isObject() && value.size() == 2 && value["account"].isString() && path(value["keys"], dir, &own.keys);
        if (!known)
        {
            return fail(why, "'" + key + "' takes {\"account\", \"keys\"}");
        }

        own.account = value["account"].asString();
        return true;
    }

    const auto setter = setters().find(key);
    if (setter != setters().end())
    {
        return setter->second(value, dir, options) || fail(why, "'" + key + "' has the wrong type or value");
    }

    if (key.find('-') != std::string::npos ||
        !HousekeepingOptions::known(updraft::base::Text::replaceAll(key, "_", "-")))
    {
        return fail(why, "unknown key '" + key + "'");
    }

    std::string reason;

    return housekeeping(key, value, dir, options, &reason) || fail(why, "'" + key + "': " + reason);
}

bool ServerConfig::parse(const std::string& text, const std::string& dir, FleetServer::Options* options,
                         std::string* why)
{
    std::string err;
    const auto config = Json::parse(text, &err);

    if (!config)
    {
        return fail(why, "not JSON: " + err);
    }

    if (!config->isObject())
    {
        return fail(why, "the config must be a JSON object");
    }

    FleetServer::Options parsed = *options;

    for (const auto& [key, value] : config->object())
    {
        if (!set(key, value, dir, &parsed, &err))
        {
            return fail(why, err);
        }
    }

    if (parsed.http.tlsCert.empty() != parsed.http.tlsKey.empty())
    {
        return fail(why, "tls and tls_key go together");
    }

    *options = parsed;

    return true;
}

bool ServerConfig::load(const std::string& file, FleetServer::Options* o, std::string* why)
{
    std::string err;
    const std::string dir = Fs::utf8(Fs::path(Fs::absolutePath(file)).parent_path());

    if (!updraft::base::TrustedPath::isTrusted(dir, &err) || !updraft::base::TrustedPath::isTrusted(file, &err))
    {
        return fail(why, "unsafe config " + file + ": " + err);
    }

    const auto bytes = Fs::readFile(file, kMaxBytes, &err);

    if (!bytes)
    {
        return fail(why, "cannot read " + file + ": " + err);
    }

    FleetServer::Options parsed = *o;

    if (!parse(*bytes, dir, &parsed, &err))
    {
        return fail(why, file + ": " + err);
    }

    if (parsed.accounts.sso && !parsed.accounts.sso->clientSecret.empty() &&
        !updraft::base::TrustedPath::isPrivate(file))
    {
        return fail(why, file + " holds a client_secret, so nobody else may read it (chmod 600)");
    }

    *o = parsed;

    const auto config = Json::parse(*bytes, &err);
    for (const auto& [key, value] : config->object())
    {
        if (const std::string note = retired(key); !note.empty())
        {
            std::cerr << "note: " << file << ": " << note << "\n";
        }
    }

    return true;
}

bool ServerConfig::createIfMissing(const std::string& file, std::string* why)
{
    std::string err;

    const std::string dir = Fs::utf8(Fs::path(Fs::absolutePath(file)).parent_path());
    if (!updraft::base::TrustedPath::makePrivateDir(dir, 0700, &err))
    {
        return fail(why, err);
    }

    if (Fs::existsAny(file))
    {
        return true;
    }

    Json json;

    json.set("bind", "127.0.0.1").set("port", 8444).set("data", "fleet.sqlite");

    if (!Fs::writeFileAtomic(file, json.dump(2) + "\n", &err))
    {
        return fail(why, "cannot write " + file + ": " + err);
    }

    if (!updraft::base::TrustedPath::restrictToOwner(file, &err))
    {
        return fail(why, err);
    }

    return true;
}
