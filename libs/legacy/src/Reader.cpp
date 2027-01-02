#include "Reader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Collect.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Product.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/Trust.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>

namespace updraft::legacy
{

std::optional<Config> Reader::read(std::string* error)
{
    static constexpr bool (Reader::* kSteps[])() =
    {
        &Reader::keys, &Reader::source, &Reader::policy, &Reader::software, &Reader::fleet, &Reader::scripts,
        &Reader::collect, &Reader::files, &Reader::desktop, &Reader::selfService, &Reader::messages,
        &Reader::automation, &Reader::system, &Reader::times, &Reader::restart, &Reader::proxy, &Reader::products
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

bool Reader::known(const base::Json& o, const std::string& where, std::initializer_list<std::string_view> keys)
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

bool Reader::text(const base::Json& v, const std::string& what, std::size_t max, std::string* out)
{
    if (v.isNull())
    {
        return true;
    }

    const std::string& text = v.asString();

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    const bool plain = std::none_of(text.begin(), text.end(), matches);
    if (text.empty() || text.size() > max || !plain)
    {
        return fail(what + " must be one line of text");
    }

    *out = text;

    return true;
}

bool Reader::texts(const base::Json& v, const std::string& what, std::vector<std::string>* out)
{
    if (v.isNull())
    {
        return true;
    }

    if (!v.isArray() || v.size() > 500)
    {
        return fail(what + " must be a list");
    }

    for (const base::Json& x : v.array())
    {
        std::string currentText;

        if (!text(x, what, 200, &currentText))
        {
            return false;
        }

        if (currentText.empty())
        {
            return fail(what + " must be a list of names");
        }

        out->push_back(std::move(currentText));
    }

    return true;
}

bool Reader::flag(const base::Json& v, const std::string& what, bool* out)
{
    if (!v.isNull() && !v.isBool())
    {
        return fail(what + " must be true or false");
    }

    *out = v.asBool(*out);

    return true;
}

bool Reader::mode(const base::Json& v, const std::string& what, bool* automatic)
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

bool Reader::keys()
{
    return known(m_o, "config",
                 {
                     "root_certificate", "source", "policy_path", "min_policy_serial", "machine_id", "host_groups",
                     "categories", "install_mode", "applications", "external_installers", "portal", "products",
                     "undo_window_hours", "install_schedule", "maintenance_window", "proxy", "report", "scripts",
                     "collect", "files", "desktop", "messages", "restart", "automation", "self_service", "system",
                     "enroll_code", "locks", "policy_repo", "policy_ref", "self_update"
                 }) &&
           applications();
}

bool Reader::applications()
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

// A project on GitHub: its policy is in a branch, and the packages are with its releases.
bool Reader::project()
{
    const std::string& repository = m_o["policy_repo"].asString();
    const std::string branch = m_o.contains("policy_ref") ? m_o["policy_ref"].asString() : "main";

    const auto good = [](const std::string& name)
    {
        const auto plain = [](unsigned char c)
        {
            return std::isalnum(c) || c == '-' || c == '_' || c == '.';
        };

        return !name.empty() && name.size() <= 100 && name.front() != '.' &&
               std::all_of(name.begin(), name.end(), plain);
    };

    const auto slash = repository.find('/');
    if (slash == std::string::npos || !good(repository.substr(0, slash)) || !good(repository.substr(slash + 1)))
    {
        return fail("policy_repo must be \"owner/repository\"");
    }

    if (!good(branch))
    {
        return fail("policy_ref must be a branch's name");
    }

    std::string why;
    const auto updates =
        Address::parse("https://raw.githubusercontent.com/" + repository + "/" + branch, m_paths, &why, m_secure);
    const auto releases =
        Address::parse("https://github.com/" + repository + "/releases/download", m_paths, &why, m_secure);

    if (!updates || !releases)
    {
        return fail("policy_repo: this client does not speak https");
    }

    m_c.updates = *updates;
    m_c.releases = *releases;
    return true;
}

bool Reader::source()
{
    const base::Json& source = m_o["source"];

    if (m_o.contains("policy_repo"))
    {
        return source.isNull() ? project() : fail("policy_repo and source exclude each other");
    }

    if (!known(source, "source", { "kind", "url" }))
    {
        return false;
    }

    if (source.contains("kind") && source["kind"].asString() != "https")
    {
        return fail("source.kind must be \"https\"; the address itself is in source.url");
    }

    std::string why;
    const auto address = Address::parse(source["url"].asString(), m_paths, &why, m_secure);

    if (!address)
    {
        return fail(why);
    }

    m_c.updates = *address;
    return true;
}

bool Reader::policy()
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

    m_c.asks = m_o["install_mode"].asString() == "ask";
    return text(m_o["machine_id"], "machine_id", 200, &m_c.machineId) &&
           texts(m_o["host_groups"], "host_groups", &m_c.hostGroups) &&
           texts(m_o["categories"], "categories", &m_c.categories) &&
           mode(m_o["install_mode"], "install_mode", &m_c.automatic) && enabled("self_update", &m_c.selfUpdate) &&
           number(m_o["undo_window_hours"], "undo_window_hours", 0, 10000, &m_c.undoWindowHours);
}

bool Reader::software()
{
    const base::Json& vendors = m_o["external_installers"];
    if (m_o.contains("external_installers") &&
        !(known(vendors, "external_installers", { "enabled", "without_grant" }) &&
          flag(vendors["enabled"], "external_installers.enabled", &m_c.external.enabled) &&
          flag(vendors["without_grant"], "external_installers.without_grant", &m_c.external.withoutGrant)))
    {
        return false;
    }

    return enabled("portal", &m_c.portal.enabled);
}

bool Reader::times()
{
    std::string why;
    if (m_o.contains("maintenance_window"))
    {
        const auto window = MaintenanceWindow::fromJson(m_o["maintenance_window"], &why);

        if (!window)
        {
            return fail("maintenance_window: " + why);
        }

        m_c.window = *window;
    }

    return schedule(m_o, "install_schedule", &m_c.schedule);
}

bool Reader::restart() // after times(): without a window of its own it goes by the maintenance window
{
    const base::Json& json = m_o["restart"];
    RestartConfig& restart = m_c.restart;

    restart.window = m_c.window;

    if (json.isNull())
    {
        return true;
    }

    if (!known(json, "restart", { "enabled", "defer_hours", "warn_minutes", "window" }) ||
        !flag(json["enabled"], "restart.enabled", &restart.enabled) ||
        !number(json["defer_hours"], "restart.defer_hours", 0, RestartConfig::kMaxDeferHours, &restart.deferHours) ||
        !number(json["warn_minutes"], "restart.warn_minutes", 1, 120, &restart.warnMinutes))
    {
        return false;
    }

    if (!json.contains("window"))
    {
        return true;
    }

    std::string why;
    const auto window = MaintenanceWindow::fromJson(json["window"], &why);

    if (!window)
    {
        return fail("restart.window: " + why);
    }

    restart.window = *window;
    return true;
}

bool Reader::schedule(const base::Json& o, const std::string& what, InstallSchedule* out)
{
    if (!o.contains("install_schedule"))
    {
        return true;
    }

    std::string why;
    const auto schedule = InstallSchedule::fromJson(o["install_schedule"], &why);

    if (!schedule)
    {
        return fail(what + ": " + why);
    }

    *out = *schedule;

    return true;
}

bool Reader::proxy()
{
    if (!m_o.contains("proxy"))
    {
        return true;
    }

    std::string why;

    m_c.proxy = Proxy::parse(m_o["proxy"].asString(), &why);
    return m_c.proxy || fail(why);
}

bool Reader::health(const base::Json& o, Product* p)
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

bool Reader::system()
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

bool Reader::fleet()
{
    std::string why;

    m_c.locks = SettingsKeeper::locksOf(m_o, &why);

    if (!why.empty())
    {
        return fail(why);
    }

    const base::Json& report = m_o["report"];

    if (report.isNull())
    {
        return m_o["enroll_code"].isNull() || fail("enroll_code is for a fleet server: name it in report.url");
    }

    if (!known(report, "report",
               {
                   "url", "find", "state", "telemetry", "disks", "identify", "details", "commands", "live", "software",
                   "requests"
               }) ||
        !flag(report["identify"], "report.identify", &m_c.report.identify) ||
        !flag(report["find"], "report.find", &m_c.report.find) ||
        !flag(report["disks"], "report.disks", &m_c.report.disks) ||
        !flag(report["software"], "report.software", &m_c.report.software) ||
        !flag(report["requests"], "report.requests", &m_c.report.requests) || !details(report) ||
        !flag(report["commands"], "report.commands", &m_c.report.commands) || !live(report) ||
        !flag(report["state"], "report.state", &m_c.report.state) ||
        !flag(report["telemetry"], "report.telemetry", &m_c.report.telemetry))
    {
        return false;
    }

    if (report["url"].isNull())
    {
        return true;
    }

    const auto server = Address::parse(report["url"].asString(), m_paths, &why);

    if (!server || server->kind() != Address::Kind::Http || !server->path().empty())
    {
        return fail("report.url must be the server's address for old clients, such as http://192.0.2.10:8446");
    }

    m_c.report.server = *server;

    if (!text(m_o["enroll_code"], "enroll_code", 200, &m_c.enrollCode))
    {
        return false;
    }

    return m_c.enrollCode.empty() || EnrollCode::parse(m_c.enrollCode, &why) || fail("enroll_code: " + why);
}

bool Reader::number(const base::Json& v, const std::string& what, int least, int most, int* out)
{
    if (v.isNull())
    {
        return true;
    }

    const auto number = v.integer();

    if (!number || *number < least || *number > most)
    {
        return fail(what + " must be " + std::to_string(least) + " to " + std::to_string(most));
    }

    *out = int(*number);

    return true;
}

bool Reader::scripts()
{
    const base::Json& scripts = m_o["scripts"];
    Config::Scripts& otherScripts = m_c.scripts;

    if (scripts.isNull())
    {
        return true;
    }

    if (!known(scripts, "scripts", { "enabled", "interpreters", "max_output_kib" }) ||
        !flag(scripts["enabled"], "scripts.enabled", &otherScripts.enabled) ||
        !texts(scripts["interpreters"], "scripts.interpreters", &otherScripts.interpreters) ||
        !number(scripts["max_output_kib"], "scripts.max_output_kib", 1, 4096, &otherScripts.maxOutputKib))
    {
        return false;
    }

    for (const std::string& i : otherScripts.interpreters)
    {
        if (!fleet::ScriptLanguages::find(i))
        {
            return fail("scripts.interpreters: unknown interpreter \"" + i + "\"");
        }
    }

    return true;
}

bool Reader::collect()
{
    const base::Json& collect = m_o["collect"];
    Config::Collect& otherCollect = m_c.collect;

    if (collect.isNull())
    {
        return true;
    }

    if (!known(collect, "collect", { "enabled", "entries", "max_kib" }) ||
        !flag(collect["enabled"], "collect.enabled", &otherCollect.enabled) ||
        !number(collect["max_kib"], "collect.max_kib", 16, 2900, &otherCollect.maxKib))
    {
        return false;
    }

    if (collect["entries"].size() > 64)
    {
        return fail("collect.entries: at most 64");
    }

    for (const auto& [name, patterns] : collect["entries"].object())
    {
        if (!fleet::Collect::validName(name))
        {
            return fail("collect.entries: a name may have lower-case letters, digits, - and _");
        }

        if (!texts(patterns, "collect.entries." + name, &otherCollect.entries[name]))
        {
            return false;
        }

        const auto& all = otherCollect.entries[name];

        const auto matches = [this](const std::string& p)
        {
            return m_paths.pattern(p);
        };

        if (all.empty() || all.size() > 32 || !std::all_of(all.begin(), all.end(), matches))
        {
            return fail("collect.entries." + name +
                        " must list 1 to 32 full paths of this system, with * and ? in the file name alone");
        }
    }

    return true; // on without a list allows nothing: the list is a person's to sign and may come later
}

bool Reader::buildFolder(const base::Json& json)
{
    m_c.buildFolder = json.asString();

    return json.isNull() || (json.isString() && (m_c.buildFolder.empty() || m_paths.absolute(m_c.buildFolder))) ||
           fail("automation.build_folder must be a full path");
}

bool Reader::files()
{
    const base::Json& files = m_o["files"];
    Config::Files& other = m_c.files;

    if (files.isNull())
    {
        return true;
    }

    if (!known(files, "files", { "enabled", "change", "folders", "at_once", "max_minutes", "max_gib" }) ||
        !flag(files["enabled"], "files.enabled", &other.enabled) ||
        !flag(files["change"], "files.change", &other.change) ||
        !texts(files["folders"], "files.folders", &other.folders) ||
        !number(files["at_once"], "files.at_once", 1, 16, &other.atOnce) ||
        !number(files["max_minutes"], "files.max_minutes", 1, 10 * 366 * 24 * 60, &other.maxMinutes) ||
        !number(files["max_gib"], "files.max_gib", 1, 1024, &other.maxGib))
    {
        return false;
    }

    const auto isWhole = [this](const std::string& folder)
    {
        return m_paths.absolute(folder);
    };

    return (other.folders.size() <= Config::Files::kMostFolders &&
            std::all_of(other.folders.begin(), other.folders.end(), isWhole)) ||
           fail("files.folders: at most 64 full paths");
}

bool Reader::desktop()
{
    const base::Json& desktop = m_o["desktop"];
    Config::Desktop& otherDesktop = m_c.desktop;

    return desktop.isNull() ||
           (known(desktop, "desktop", { "enabled", "control", "ask", "max_minutes", "max_fps" }) &&
            flag(desktop["enabled"], "desktop.enabled", &otherDesktop.enabled) &&
            flag(desktop["control"], "desktop.control", &otherDesktop.control) &&
            flag(desktop["ask"], "desktop.ask", &otherDesktop.ask) &&
            number(desktop["max_minutes"], "desktop.max_minutes", 1, 10 * 366 * 24 * 60, &otherDesktop.maxMinutes) &&
            number(desktop["max_fps"], "desktop.max_fps", 1, 60, &otherDesktop.maxFps));
}

bool Reader::selfService()
{
    const base::Json& selfService = m_o["self_service"];
    Config::SelfService& service = m_c.selfService;

    if (selfService.isNull())
    {
        return true;
    }

    if (!known(selfService, "self_service", { "health", "programs", "help", "services" }) ||
        !flag(selfService["health"], "self_service.health", &service.health) ||
        !flag(selfService["programs"], "self_service.programs", &service.programs) ||
        !flag(selfService["help"], "self_service.help", &service.help) ||
        !texts(selfService["services"], "self_service.services", &service.services))
    {
        return false;
    }

    const auto plain = [](const std::string& name)
    {
        const auto matches = [](unsigned char c)
        {
            return c < 0x20 || c == '/' || c == '\\';
        };

        return std::none_of(name.begin(), name.end(), matches);
    };

    return (service.services.size() <= Config::SelfService::kMostServices &&
            std::all_of(service.services.begin(), service.services.end(), plain)) ||
           fail("self_service.services: at most 32 names of services");
}

bool Reader::products()
{
    const base::Json& list = m_o["products"];
    const bool fromElsewhere = m_c.report.server || m_c.portal.enabled;

    if (list.isNull() && fromElsewhere)
    {
        return true;
    }

    if (!list.isArray() || (list.size() == 0 && !fromElsewhere) || list.size() > 200)
    {
        return fail("products must be a list of 1 to 200 products");
    }

    const auto matches = [this](const base::Json& p)
    {
        return product(p);
    };

    return std::all_of(list.array().begin(), list.array().end(), matches);
}

bool Reader::product(const base::Json& o)
{
    if (!known(o, "products",
               {
                   "name", "channel", "tag_prefix", "install_mode", "install_schedule", "health_check",
                   "health_check_timeout_ms", "self"
               }))
    {
        return false;
    }

    Product product;
    product.automatic = m_c.automatic;

    if (!text(o["name"], "a product's name", 80, &product.name))
    {
        return false;
    }

    if (!Paths::validName(product.name))
    {
        return fail("every product needs a name that can be a folder name");
    }

    if (m_c.product(product.name))
    {
        return fail(product.name + " is listed twice");
    }

    if (!flag(o["self"], product.name + ": self", &product.self))
    {
        return false;
    }

    const auto matches = [](const Product& q)
    {
        return q.self;
    };

    if (product.self && std::any_of(m_c.products.begin(), m_c.products.end(), matches))
    {
        return fail("only one product can be Updraft itself");
    }

    if (!text(o["channel"], product.name + ": channel", 80, &product.channel) ||
        !mode(o["install_mode"], product.name + ": install_mode", &product.automatic))
    {
        return false;
    }

    if (!schedule(o, product.name + ": install_schedule", &product.schedule) || !health(o, &product))
    {
        return false;
    }

    const base::Json& prefix = o["tag_prefix"];

    if (!prefix.isNull() && !prefix.isString())
    {
        return fail(product.name + ": tag_prefix must be text");
    }

    if (prefix.isString())
    {
        product.tagPrefix = prefix.asString();
    }

    if (!Paths::validName(product.tagPrefix + "1"))
    {
        return fail(product.name + ": tag_prefix cannot be part of a folder name");
    }

    m_c.products.push_back(std::move(product));
    return true;
}

} // namespace updraft::legacy
