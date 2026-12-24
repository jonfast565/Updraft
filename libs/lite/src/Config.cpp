#include "updraft/lite/Config.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <initializer_list>

namespace updraft::lite {

using base::Json;

namespace {

// One section per method; each returns false with the reason in `m_error`.
class Reader {
public:
    Reader(const Json &o, const Paths &paths, bool secure) : m_o(o), m_paths(paths), m_secure(secure) {}

    std::optional<Config> read(std::string *error)
    {
        static constexpr bool (Reader::*kSteps[])() = {&Reader::keys, &Reader::source, &Reader::policy, &Reader::external, &Reader::times, &Reader::proxy, &Reader::products};
        for (const auto step : kSteps) {
            if ((this->*step)()) continue;
            *error = m_error;
            return std::nullopt;
        }
        return m_c;
    }

private:
    bool fail(std::string m) { m_error = std::move(m); return false; }

    bool known(const Json &o, const std::string &where, std::initializer_list<std::string_view> keys)
    {
        if (!o.isObject()) return fail(where + " must be an object");
        for (const auto &[key, value] : o.object())
            if (std::find(keys.begin(), keys.end(), key) == keys.end()) return fail(where + ": this client does not support \"" + key + "\"");
        return true;
    }
    // Absent keeps the default; present must be a string of 1 to `max` characters on one line.
    bool text(const Json &v, const std::string &what, std::size_t max, std::string *out)
    {
        if (v.isNull()) return true;
        const std::string &s = v.asString();
        const bool plain = std::none_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
        if (s.empty() || s.size() > max || !plain) return fail(what + " must be one line of text");
        *out = s;
        return true;
    }
    bool texts(const Json &v, const std::string &what, std::vector<std::string> *out)
    {
        if (v.isNull()) return true;
        if (!v.isArray() || v.size() > 500) return fail(what + " must be a list");
        for (const Json &x : v.array()) {
            std::string s;
            if (!text(x, what, 200, &s)) return false;
            if (s.empty()) return fail(what + " must be a list of names");
            out->push_back(std::move(s));
        }
        return true;
    }
    bool flag(const Json &v, const std::string &what, bool *out)
    {
        if (!v.isNull() && !v.isBool()) return fail(what + " must be true or false");
        *out = v.asBool(*out);
        return true;
    }
    bool mode(const Json &v, const std::string &what, bool *automatic)
    {
        if (v.isNull()) return true;
        if (v.asString() != "auto" && v.asString() != "ask") return fail(what + " must be \"ask\" or \"auto\"");
        *automatic = v.asString() == "auto";
        return true;
    }

    bool keys()
    {
        return known(m_o, "config", {"public_key", "source", "policy_path", "min_policy_serial", "machine_id", "host_groups", "install_mode",
                                     "applications", "external_installers", "products", "install_schedule", "maintenance_window", "proxy"})
               && applications();
    }

    bool applications()
    {
        if (!m_o.contains("applications")) return true;
        if (m_paths.style() == Paths::Style::Windows) return fail("applications: only the Mac clients have such a folder");
        if (!text(m_o["applications"], "applications", 200, &m_c.applications)) return false;
        return m_paths.absolute(m_c.applications) || fail("applications must be a folder's full path");
    }

    bool source()
    {
        const Json &s = m_o["source"];
        if (!known(s, "source", {"kind", "url"})) return false;
        if (s.contains("kind") && s["kind"].asString() != "https") return fail("source.kind must be \"https\"; the address itself is in source.url");
        std::string why;
        const auto address = Address::parse(s["url"].asString(), m_paths, &why, m_secure);
        if (!address) return fail(why);
        m_c.updates = *address;
        return true;
    }

    bool policy()
    {
        m_c.publicKey = m_o["public_key"].asString();
        if (!base::Crypto::fromBase64(m_c.publicKey, base::Crypto::kPublicKeyBytes))
            return fail("public_key (base64 Ed25519) is required: updates are never accepted unsigned");
        if (!text(m_o["policy_path"], "policy_path", 200, &m_c.policyPath)) return false;
        for (const std::string &part : base::Text::split(m_c.policyPath, '/'))
            if (!Paths::validName(part)) return fail("policy_path must be a file in the update folder");
        if (m_o.contains("min_policy_serial")) {
            const auto least = m_o["min_policy_serial"].integer();
            if (!least || *least < 0) return fail("min_policy_serial must be a whole number, 0 or more");
            m_c.minPolicySerial = *least;
        }
        return text(m_o["machine_id"], "machine_id", 200, &m_c.machineId) && texts(m_o["host_groups"], "host_groups", &m_c.hostGroups)
               && mode(m_o["install_mode"], "install_mode", &m_automatic);
    }

    bool external()
    {
        if (!m_o.contains("external_installers")) return true;
        const Json &e = m_o["external_installers"];
        return known(e, "external_installers", {"enabled", "products", "licenses", "hosts"}) && flag(e["enabled"], "external_installers.enabled", &m_c.external.enabled)
               && texts(e["products"], "external_installers.products", &m_c.external.products)
               && texts(e["licenses"], "external_installers.licenses", &m_c.external.licenses) && hosts(e["hosts"]);
    }
    bool hosts(const Json &v)
    {
        if (!v.isNull() && !m_secure) return fail("external_installers.hosts: vendors' servers need https, which this client cannot do");
        return texts(v, "external_installers.hosts", &m_c.external.hosts);
    }

    bool times()
    {
        std::string why;
        if (m_o.contains("maintenance_window")) {
            const auto w = MaintenanceWindow::fromJson(m_o["maintenance_window"], &why);
            if (!w) return fail("maintenance_window: " + why);
            m_c.window = *w;
        }
        return schedule(m_o, "install_schedule", &m_c.schedule);
    }
    bool schedule(const Json &o, const std::string &what, InstallSchedule *out)
    {
        if (!o.contains("install_schedule")) return true;
        std::string why;
        const auto s = InstallSchedule::fromJson(o["install_schedule"], &why);
        if (!s) return fail(what + ": " + why);
        *out = *s;
        return true;
    }

    bool proxy()
    {
        if (!m_o.contains("proxy")) return true;
        std::string why;
        m_c.proxy = Proxy::parse(m_o["proxy"].asString(), &why);
        return m_c.proxy || fail(why);
    }

    bool health(const Json &o, Product *p)
    {
        if (!texts(o["health_check"], p->name + ": health_check", &p->healthCheck)) return false;
        if (!p->healthCheck.empty() && !m_paths.absolute(p->healthCheck[0])) return fail(p->name + ": health_check must begin with a program's full path");
        if (!o.contains("health_check_timeout_ms")) return true;
        const auto ms = o["health_check_timeout_ms"].integer();
        if (!ms || *ms < 1000 || *ms > 3600 * 1000) return fail(p->name + ": health_check_timeout_ms must be 1000 to 3600000");
        p->healthCheckSeconds = int(*ms / 1000);
        return true;
    }

    bool products()
    {
        const Json &list = m_o["products"];
        if (!list.isArray() || list.size() == 0 || list.size() > 200) return fail("products must be a list of 1 to 200 products");
        return std::all_of(list.array().begin(), list.array().end(), [this](const Json &p) { return product(p); });
    }

    bool product(const Json &o)
    {
        if (!known(o, "products", {"name", "channel", "tag_prefix", "install_mode", "install_schedule", "health_check", "health_check_timeout_ms", "self"})) return false;
        Product p;
        p.automatic = m_automatic;
        if (!text(o["name"], "a product's name", 80, &p.name)) return false;
        if (!Paths::validName(p.name)) return fail("every product needs a name that can be a folder name");
        if (m_c.product(p.name)) return fail(p.name + " is listed twice");
        if (!flag(o["self"], p.name + ": self", &p.self)) return false;
        if (p.self && std::any_of(m_c.products.begin(), m_c.products.end(), [](const Product &q) { return q.self; })) return fail("only one product can be Updraft itself");
        if (!text(o["channel"], p.name + ": channel", 80, &p.channel) || !mode(o["install_mode"], p.name + ": install_mode", &p.automatic)) return false;
        if (!schedule(o, p.name + ": install_schedule", &p.schedule) || !health(o, &p)) return false;
        const Json &prefix = o["tag_prefix"];
        if (!prefix.isNull() && !prefix.isString()) return fail(p.name + ": tag_prefix must be text");
        if (prefix.isString()) p.tagPrefix = prefix.asString();
        if (!Paths::validName(p.tagPrefix + "1")) return fail(p.name + ": tag_prefix cannot be part of a folder name");
        m_c.products.push_back(std::move(p));
        return true;
    }

    const Json &m_o;
    const Paths &m_paths;
    Config m_c;
    bool m_secure, m_automatic = false;
    std::string m_error;
};

} // namespace

const Product *Config::product(std::string_view name) const
{
    const auto it = std::find_if(products.begin(), products.end(), [&](const Product &p) { return p.name == name; });
    return it == products.end() ? nullptr : &*it;
}

std::optional<Config> Config::fromJson(std::string_view json, const Paths &paths, std::string *error, bool secure)
{
    std::string why;
    const auto doc = json.size() > kMaxBytes ? std::nullopt : Json::parse(json, &why);
    if (!doc) {
        *error = "config is not valid JSON: " + (why.empty() ? std::string("too large") : why);
        return std::nullopt;
    }
    return Reader(*doc, paths, secure).read(error);
}

} // namespace updraft::lite
