#include "updraft/legacy/Config.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/model/Trust.h"

#include <algorithm>
#include <initializer_list>

namespace updraft::legacy
{

using base::Json;

namespace
{

constexpr std::size_t kMaxCertificate = 8192;

// One section per method; each returns false with the reason in `m_error`.
class Reader
{
public:
    Reader(const Json& o, const Paths& paths, bool secure)
        : m_o(o),
          m_paths(paths),
          m_secure(secure)
    {}

    std::optional<Config> read(std::string* error)
    {
        static constexpr bool (Reader::* kSteps[])() =
        {
            &Reader::keys, &Reader::source, &Reader::policy, &Reader::software, &Reader::fleet, &Reader::scripts,
            &Reader::collect, &Reader::desktop, &Reader::selfService, &Reader::messages, &Reader::automation,
            &Reader::system, &Reader::times, &Reader::proxy, &Reader::products
        };

        for (const auto step : kSteps)
        {
            if ((this->*step)())
            {
                continue;
            }

            *error = m_error;
            return std::nullopt;
        }

        return m_c;
    }

private:
    bool fail(std::string m)
    {
        m_error = std::move(m);
        return false;
    }

    bool known(const Json& o, const std::string& where, std::initializer_list<std::string_view> keys)
    {
        if (!o.isObject())
        {
            return fail(where + " must be an object");
        }

        for (const auto& [key, value] : o.object())
        {
            if (std::find(keys.begin(), keys.end(), key) == keys.end())
            {
                return fail(where + ": this client does not support \"" + key + "\"");
            }
        }

        return true;
    }

    // Absent keeps the default; present must be a string of 1 to `max` characters on one line.
    bool text(const Json& v, const std::string& what, std::size_t max, std::string* out)
    {
        if (v.isNull())
        {
            return true;
        }

        const std::string& s = v.asString();

        const bool plain = std::none_of(s.begin(), s.end(),
                                        [](char c)
                                        {
                                            return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
                                        });
        if (s.empty() || s.size() > max || !plain)
        {
            return fail(what + " must be one line of text");
        }

        *out = s;
        return true;
    }

    bool texts(const Json& v, const std::string& what, std::vector<std::string>* out)
    {
        if (v.isNull())
        {
            return true;
        }

        if (!v.isArray() || v.size() > 500)
        {
            return fail(what + " must be a list");
        }

        for (const Json& x : v.array())
        {
            std::string s;

            if (!text(x, what, 200, &s))
            {
                return false;
            }

            if (s.empty())
            {
                return fail(what + " must be a list of names");
            }

            out->push_back(std::move(s));
        }

        return true;
    }

    bool flag(const Json& v, const std::string& what, bool* out)
    {
        if (!v.isNull() && !v.isBool())
        {
            return fail(what + " must be true or false");
        }

        *out = v.asBool(*out);
        return true;
    }

    bool mode(const Json& v, const std::string& what, bool* automatic)
    {
        if (v.isNull())
        {
            return true;
        }

        if (v.asString() != "auto" && v.asString() != "ask")
        {
            return fail(what + " must be \"ask\" or \"auto\"");
        }

        *automatic = v.asString() == "auto";
        return true;
    }

    bool keys()
    {
        return known(m_o, "config",
                     {
                         "root_certificate", "source", "policy_path", "min_policy_serial", "machine_id", "host_groups",
                         "categories", "install_mode", "applications", "external_installers", "portal", "products",
                         "undo_window_hours", "install_schedule", "maintenance_window", "proxy", "report", "scripts",
                         "collect", "desktop", "messages", "automation", "self_service", "system", "enrol_code", "locks"
                     }) &&
               applications();
    }

    bool applications()
    {
        if (!m_o.contains("applications"))
        {
            return true;
        }

        if (m_paths.style() == Paths::Style::Windows)
        {
            return fail("applications: only the Mac clients have such a folder");
        }

        if (!text(m_o["applications"], "applications", 200, &m_c.applications))
        {
            return false;
        }

        return m_paths.absolute(m_c.applications) || fail("applications must be a folder's full path");
    }

    bool source()
    {
        const Json& s = m_o["source"];

        if (!known(s, "source", { "kind", "url" }))
        {
            return false;
        }

        if (s.contains("kind") && s["kind"].asString() != "https")
        {
            return fail("source.kind must be \"https\"; the address itself is in source.url");
        }

        std::string why;
        const auto address = Address::parse(s["url"].asString(), m_paths, &why, m_secure);

        if (!address)
        {
            return fail(why);
        }

        m_c.updates = *address;
        return true;
    }

    bool policy()
    {
        const auto root = base::Crypto::fromBase64Up(m_o["root_certificate"].asString(), kMaxCertificate);
        m_c.rootKey = root ? Trust::rootKeyIn(*root) : std::string();

        if (m_c.rootKey.empty())
        {
            return fail(
                "root_certificate must be the fleet's root certificate: updates nobody approved are never accepted");
        }

        if (!text(m_o["policy_path"], "policy_path", 200, &m_c.policyPath))
        {
            return false;
        }

        for (const std::string& part : base::Text::split(m_c.policyPath, '/'))
        {
            if (!Paths::validName(part))
            {
                return fail("policy_path must be a file in the update folder");
            }
        }

        if (TrustFile::beside(m_c.policyPath) == m_c.policyPath)
        {
            return fail("policy_path: that is the trust file's name");
        }

        if (m_o.contains("min_policy_serial"))
        {
            const auto least = m_o["min_policy_serial"].integer();

            if (!least || *least < 0)
            {
                return fail("min_policy_serial must be a whole number, 0 or more");
            }

            m_c.minPolicySerial = *least;
        }

        return text(m_o["machine_id"], "machine_id", 200, &m_c.machineId) &&
               texts(m_o["host_groups"], "host_groups", &m_c.hostGroups) &&
               texts(m_o["categories"], "categories", &m_c.categories) &&
               mode(m_o["install_mode"], "install_mode", &m_c.automatic) &&
               number(m_o["undo_window_hours"], "undo_window_hours", 0, 10000, &m_c.undoWindowHours);
    }

    // Only switches: what may be installed is said by the signed catalogue.
    bool software()
    {
        const Json& vendors = m_o["external_installers"];
        if (m_o.contains("external_installers") &&
            !(known(vendors, "external_installers", { "enabled", "without_grant" }) &&
              flag(vendors["enabled"], "external_installers.enabled", &m_c.external.enabled) &&
              flag(vendors["without_grant"], "external_installers.without_grant", &m_c.external.withoutGrant)))
        {
            return false;
        }

        return enabled("portal", &m_c.portal.enabled);
    }

    bool enabled(const char* name, bool* out)
    {
        return !m_o.contains(name) || (known(m_o[name], name, { "enabled" }) &&
                                       flag(m_o[name]["enabled"], std::string(name) + ".enabled", out));
    }

    bool times()
    {
        std::string why;
        if (m_o.contains("maintenance_window"))
        {
            const auto w = MaintenanceWindow::fromJson(m_o["maintenance_window"], &why);

            if (!w)
            {
                return fail("maintenance_window: " + why);
            }

            m_c.window = *w;
        }

        return schedule(m_o, "install_schedule", &m_c.schedule);
    }

    bool schedule(const Json& o, const std::string& what, InstallSchedule* out)
    {
        if (!o.contains("install_schedule"))
        {
            return true;
        }

        std::string why;
        const auto s = InstallSchedule::fromJson(o["install_schedule"], &why);

        if (!s)
        {
            return fail(what + ": " + why);
        }

        *out = *s;
        return true;
    }

    bool proxy()
    {
        if (!m_o.contains("proxy"))
        {
            return true;
        }

        std::string why;
        m_c.proxy = Proxy::parse(m_o["proxy"].asString(), &why);
        return m_c.proxy || fail(why);
    }

    bool health(const Json& o, Product* p)
    {
        if (!texts(o["health_check"], p->name + ": health_check", &p->healthCheck))
        {
            return false;
        }

        if (!p->healthCheck.empty() && !m_paths.absolute(p->healthCheck[0]))
        {
            return fail(p->name + ": health_check must begin with a program's full path");
        }

        if (!o.contains("health_check_timeout_ms"))
        {
            return true;
        }

        const auto ms = o["health_check_timeout_ms"].integer();

        if (!ms || *ms < 1000 || *ms > 3600 * 1000)
        {
            return fail(p->name + ": health_check_timeout_ms must be 1000 to 3600000");
        }

        p->healthCheckSeconds = int(*ms / 1000);
        return true;
    }

    bool details(const Json& report)
    {
        m_c.report.details = m_c.report.identify;
        return flag(report["details"], "report.details", &m_c.report.details);
    }

    bool messages()
    {
        const Json& o = m_o["messages"];
        return o.isNull() ||
               (known(o, "messages", { "enabled" }) && flag(o["enabled"], "messages.enabled", &m_c.messages));
    }

    bool automation()
    {
        const Json& o = m_o["automation"];
        return o.isNull() ||
               (known(o, "automation", { "enabled" }) && flag(o["enabled"], "automation.enabled", &m_c.automation));
    }

    bool system()
    {
        std::string why;
        const auto all = SystemItems::parse(m_o["system"], &why);

        if (!all)
        {
            return fail("system: " + why);
        }

        m_c.system = *all;
        return true;
    }

    bool fleet()
    {
        std::string why;
        m_c.locks = SettingsKeeper::locksOf(m_o, &why);

        if (!why.empty())
        {
            return fail(why);
        }

        const Json& r = m_o["report"];

        if (r.isNull())
        {
            return m_o["enrol_code"].isNull() || fail("enrol_code is for a fleet server: name it in report.url");
        }

        if (!known(
                r, "report",
                { "url", "state", "telemetry", "disks", "identify", "details", "commands", "software", "requests" }) ||
            !flag(r["identify"], "report.identify", &m_c.report.identify) ||
            !flag(r["disks"], "report.disks", &m_c.report.disks) ||
            !flag(r["software"], "report.software", &m_c.report.software) ||
            !flag(r["requests"], "report.requests", &m_c.report.requests) || !details(r) ||
            !flag(r["commands"], "report.commands", &m_c.report.commands) ||
            !flag(r["state"], "report.state", &m_c.report.state) ||
            !flag(r["telemetry"], "report.telemetry", &m_c.report.telemetry))
        {
            return false;
        }

        if (r["url"].isNull())
        {
            return true;
        }

        const auto server = Address::parse(r["url"].asString(), m_paths, &why);

        if (!server || server->kind() != Address::Kind::Http || !server->path().empty())
        {
            return fail("report.url must be the server's address for old clients, such as http://192.0.2.10:8446");
        }

        m_c.report.server = *server;

        if (!text(m_o["enrol_code"], "enrol_code", 200, &m_c.enrolCode))
        {
            return false;
        }

        return m_c.enrolCode.empty() || EnrolCode::parse(m_c.enrolCode, &why) || fail("enrol_code: " + why);
    }

    bool number(const Json& v, const std::string& what, int least, int most, int* out)
    {
        if (v.isNull())
        {
            return true;
        }

        const auto n = v.integer();

        if (!n || *n < least || *n > most)
        {
            return fail(what + " must be " + std::to_string(least) + " to " + std::to_string(most));
        }

        *out = int(*n);
        return true;
    }

    bool scripts()
    {
        const Json& o = m_o["scripts"];
        Config::Scripts& s = m_c.scripts;

        if (o.isNull())
        {
            return true;
        }

        if (!known(o, "scripts", { "enabled", "interpreters", "max_output_kib" }) ||
            !flag(o["enabled"], "scripts.enabled", &s.enabled) ||
            !texts(o["interpreters"], "scripts.interpreters", &s.interpreters) ||
            !number(o["max_output_kib"], "scripts.max_output_kib", 1, 4096, &s.maxOutputKib))
        {
            return false;
        }

        for (const std::string& i : s.interpreters)
        {
            if (!fleet::ScriptLanguages::find(i))
            {
                return fail("scripts.interpreters: unknown interpreter \"" + i + "\"");
            }
        }

        return true;
    }

    bool collect()
    {
        const Json& o = m_o["collect"];
        Config::Collect& c = m_c.collect;

        if (o.isNull())
        {
            return true;
        }

        if (!known(o, "collect", { "enabled", "entries", "max_kib" }) ||
            !flag(o["enabled"], "collect.enabled", &c.enabled) ||
            !number(o["max_kib"], "collect.max_kib", 16, 2900, &c.maxKib))
        {
            return false;
        }

        if (o["entries"].size() > 64)
        {
            return fail("collect.entries: at most 64");
        }

        for (const auto& [name, patterns] : o["entries"].object())
        {
            if (!fleet::Collect::validName(name))
            {
                return fail("collect.entries: a name may have lower-case letters, digits, - and _");
            }

            if (!texts(patterns, "collect.entries." + name, &c.entries[name]))
            {
                return false;
            }

            const auto& all = c.entries[name];
            if (all.empty() || all.size() > 32 ||
                !std::all_of(all.begin(), all.end(),
                             [this](const std::string& p)
                             {
                                 return m_paths.pattern(p);
                             }))
            {
                return fail("collect.entries." + name +
                            " must list 1 to 32 full paths of this system, with * and ? in the file name alone");
            }
        }

        return true; // on without a list allows nothing: the list is a person's to sign and may come later
    }

    bool desktop()
    {
        const Json& o = m_o["desktop"];
        Config::Desktop& d = m_c.desktop;
        return o.isNull() ||
               (known(o, "desktop", { "enabled", "control", "ask", "max_minutes", "max_fps" }) &&
                flag(o["enabled"], "desktop.enabled", &d.enabled) &&
                flag(o["control"], "desktop.control", &d.control) && flag(o["ask"], "desktop.ask", &d.ask) &&
                number(o["max_minutes"], "desktop.max_minutes", 1, 10 * 366 * 24 * 60, &d.maxMinutes) &&
                number(o["max_fps"], "desktop.max_fps", 1, 60, &d.maxFps));
    }

    bool selfService()
    {
        const Json& o = m_o["self_service"];
        Config::SelfService& s = m_c.selfService;

        if (o.isNull())
        {
            return true;
        }

        if (!known(o, "self_service", { "health", "programs", "help", "services" }) ||
            !flag(o["health"], "self_service.health", &s.health) ||
            !flag(o["programs"], "self_service.programs", &s.programs) ||
            !flag(o["help"], "self_service.help", &s.help) ||
            !texts(o["services"], "self_service.services", &s.services))
        {
            return false;
        }

        const auto plain = [](const std::string& name)
        {
            return std::none_of(name.begin(), name.end(),
                                [](unsigned char c)
                                {
                                    return c < 0x20 || c == '/' || c == '\\';
                                });
        };

        return (s.services.size() <= Config::SelfService::kMostServices &&
                std::all_of(s.services.begin(), s.services.end(), plain)) ||
               fail("self_service.services: at most 32 names of services");
    }

    // They may come from the fleet, or from the catalogue when somebody chooses them.
    bool products()
    {
        const Json& list = m_o["products"];
        const bool fromElsewhere = m_c.report.server || m_c.portal.enabled;

        if (list.isNull() && fromElsewhere)
        {
            return true;
        }

        if (!list.isArray() || (list.size() == 0 && !fromElsewhere) || list.size() > 200)
        {
            return fail("products must be a list of 1 to 200 products");
        }

        return std::all_of(list.array().begin(), list.array().end(),
                           [this](const Json& p)
                           {
                               return product(p);
                           });
    }

    bool product(const Json& o)
    {
        if (!known(o, "products",
                   {
                       "name", "channel", "tag_prefix", "install_mode", "install_schedule", "health_check",
                       "health_check_timeout_ms", "self"
                   }))
        {
            return false;
        }

        Product p;
        p.automatic = m_c.automatic;

        if (!text(o["name"], "a product's name", 80, &p.name))
        {
            return false;
        }

        if (!Paths::validName(p.name))
        {
            return fail("every product needs a name that can be a folder name");
        }

        if (m_c.product(p.name))
        {
            return fail(p.name + " is listed twice");
        }

        if (!flag(o["self"], p.name + ": self", &p.self))
        {
            return false;
        }

        if (p.self && std::any_of(m_c.products.begin(), m_c.products.end(),
                                  [](const Product& q)
                                  {
                                      return q.self;
                                  }))
        {
            return fail("only one product can be Updraft itself");
        }

        if (!text(o["channel"], p.name + ": channel", 80, &p.channel) ||
            !mode(o["install_mode"], p.name + ": install_mode", &p.automatic))
        {
            return false;
        }

        if (!schedule(o, p.name + ": install_schedule", &p.schedule) || !health(o, &p))
        {
            return false;
        }

        const Json& prefix = o["tag_prefix"];

        if (!prefix.isNull() && !prefix.isString())
        {
            return fail(p.name + ": tag_prefix must be text");
        }

        if (prefix.isString())
        {
            p.tagPrefix = prefix.asString();
        }

        if (!Paths::validName(p.tagPrefix + "1"))
        {
            return fail(p.name + ": tag_prefix cannot be part of a folder name");
        }

        m_c.products.push_back(std::move(p));
        return true;
    }

    const Json& m_o;
    const Paths& m_paths;
    Config m_c;
    bool m_secure;
    std::string m_error;
};

} // namespace

const std::vector<std::string_view>& Config::followed()
{
    static const std::vector<std::string_view> all =
    {
        "host_groups", "categories", "install_mode", "install_schedule", "maintenance_window", "report.state",
        "report.telemetry", "report.disks", "report.identify", "report.details", "messages.enabled",
        "automation.enabled", "products", "undo_window_hours", "source.url", "external_installers.enabled",
        "external_installers.without_grant", "portal.enabled", "report.software", "report.requests", "report.commands",
        "scripts.enabled", "scripts.interpreters", "scripts.max_output_kib", "collect.enabled", "collect.max_kib",
        "collect.entries", "desktop.enabled", "desktop.control", "desktop.ask", "desktop.max_minutes",
        "desktop.max_fps", "self_service.health", "self_service.programs", "self_service.help", "self_service.services",
        "system.apply", "system.files", "system.registry", "system.services"
    };

    return all;
}

std::vector<std::string> Config::audiences() const
{
    std::vector<std::string> all = hostGroups;
    all.insert(all.end(), categories.begin(), categories.end());
    return all;
}

const Product* Config::product(std::string_view name) const
{
    const auto it = std::find_if(products.begin(), products.end(),
                                 [&](const Product& p)
                                 {
                                     return p.name == name;
                                 });
    return it == products.end() ? nullptr : &*it;
}

std::optional<Config> Config::fromJson(std::string_view json, const Paths& paths, std::string* error, bool secure)
{
    std::string why;
    const auto doc = json.size() > kMaxBytes ? std::nullopt : Json::parse(json, &why);

    if (!doc)
    {
        *error = "config is not valid JSON: " + (why.empty() ? std::string("too large") : why);
        return std::nullopt;
    }

    return Reader(*doc, paths, secure).read(error);
}

} // namespace updraft::legacy
