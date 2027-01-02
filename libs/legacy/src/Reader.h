// +--------------------------------------------------------------------------------------------------+
// | File:        Reader.h                                                                            |
// | Description: One section per method; each returns false with the reason in `m_error`.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Product.h"

#include <initializer_list>

namespace updraft::legacy
{

// One section per method; each returns false with the reason in `m_error`.
class Reader
{
    static constexpr std::size_t kMaxCertificate = 8192;

public:
    Reader(const base::Json& o, const Paths& paths, bool secure)
        : m_o(o),
          m_paths(paths),
          m_secure(secure)
    {}

    std::optional<Config> read(std::string* error);

private:
    bool fail(std::string m)
    {
        m_error = std::move(m);
        return false;
    }

    bool known(const base::Json& o, const std::string& where, std::initializer_list<std::string_view> keys);

    // Absent keeps the default; present must be a string of 1 to `max` characters on one line.
    bool text(const base::Json& v, const std::string& what, std::size_t max, std::string* out);

    bool texts(const base::Json& v, const std::string& what, std::vector<std::string>* out);

    bool flag(const base::Json& v, const std::string& what, bool* out);

    bool mode(const base::Json& v, const std::string& what, bool* automatic);

    bool keys();

    bool applications();

    bool project();
    bool source();

    bool policy();

    // Only switches: what may be installed is said by the signed catalogue.
    bool software();

    bool enabled(const char* name, bool* out)
    {
        return !m_o.contains(name) || (known(m_o[name], name, { "enabled" }) &&
                                       flag(m_o[name]["enabled"], std::string(name) + ".enabled", out));
    }

    bool times();

    bool restart();

    bool schedule(const base::Json& o, const std::string& what, InstallSchedule* out);

    bool proxy();

    bool health(const base::Json& o, Product* p);

    bool details(const base::Json& report)
    {
        m_c.report.details = m_c.report.identify;
        return flag(report["details"], "report.details", &m_c.report.details);
    }

    bool live(const base::Json& report) // after report.commands, without which there is nothing to ask for
    {
        bool on = true;

        if (!flag(report["live"], "report.live", &on))
        {
            return false;
        }

        m_c.report.live = on && m_c.report.commands;
        return true;
    }

    bool messages()
    {
        const base::Json& json = m_o["messages"];

        return json.isNull() ||
               (known(json, "messages", { "enabled" }) && flag(json["enabled"], "messages.enabled", &m_c.messages));
    }

    bool automation()
    {
        const base::Json& json = m_o["automation"];

        return json.isNull() ||
               (known(json, "automation", { "enabled", "build_folder" }) &&
                flag(json["enabled"], "automation.enabled", &m_c.automation) && buildFolder(json["build_folder"]));
    }

    bool buildFolder(const base::Json& json);

    bool system();

    bool fleet();

    bool number(const base::Json& v, const std::string& what, int least, int most, int* out);

    bool scripts();

    bool collect();

    bool files();
    bool desktop();

    bool selfService();

    // They may come from the fleet, or from the catalogue when somebody chooses them.
    bool products();

    bool product(const base::Json& o);

    const base::Json& m_o;
    const Paths& m_paths;
    Config m_c;
    bool m_secure;
    std::string m_error;
};

} // namespace updraft::legacy
