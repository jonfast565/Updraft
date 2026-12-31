#include "StatusVerb.h"

#include "fleet/FleetApi.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Removed.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

int StatusVerb::run() const
{
    const int stale = m_p.isSet("stale-days") ? std::atoi(m_p.value("stale-days").c_str()) : 7;
    const double maxRate = m_p.isSet("max-failure-rate") ? std::atof(m_p.value("max-failure-rate").c_str()) : 0.05;
    std::string why;
    const auto summary = FleetApi::summary(m_p.value("server"), FleetApi::tokenFor(m_p.value("server")),
                                           m_p.value("product"), m_p.value("channel"), stale, &why);

    if (!summary)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*summary);
        return kOk;
    }

    const auto& products = (*summary)["products"].array();

    if (products.empty())
    {
        std::cout << "no reports yet\n";
        return kOk;
    }

    for (const updraft::base::Json& pr : products)
    {
        printProduct(pr, stale, maxRate);
    }

    if (const auto kept = (*summary)["reports_kept_days"].asInt(); kept > 0)
    {
        std::cout << "(reports older than " << updraft::fleet::Removed::days(kept)
                  << " are removed: the counts cover what is kept)\n";
    }

    return kOk;
}

std::string StatusVerb::counted(const updraft::base::Json& list, const std::string& name, const std::string& count,
                                const std::string& sep)
{
    std::vector<std::string> parts;

    for (const updraft::base::Json& v : list.array())
    {
        parts.push_back(v[name].asString() + " ×" + num(v[count]));
    }

    return updraft::base::Text::join(parts, sep);
}

void StatusVerb::printProduct(const updraft::base::Json& pr, int stale, double maxRate)
{
    std::cout << pr["product"].asString() << ": " << num(pr["machines"]) << " machine(s)\n";
    std::cout << "  versions:   " << counted(pr["versions"], "version", "machines", "   ") << "\n";

    bool above = false;
    if (const std::string newest = newestVersionLine(pr, maxRate, &above); !newest.empty())
    {
        char pct[32];

        std::snprintf(pct, sizeof pct, "%g", maxRate * 100);
        std::cout << "  " << newest
                  << (above ? std::string("   <- above ") + pct + "%: consider pausing the rollout" : std::string())
                  << "\n";
    }

    std::vector<std::string> failures;
    std::vector<std::string> ready;

    for (const updraft::base::Json& f : pr["failures"].array())
    {
        failures.push_back(f["version"].asString() + " " + f["error_code"].asString() + " ×" + num(f["count"]));
    }

    std::cout << "  failures:   " << (failures.empty() ? "none" : updraft::base::Text::join(failures, ", ")) << "\n";
    std::cout << "  rollbacks:  " << num(pr["rollbacks"]) << "\n";

    for (const updraft::base::Json& r : pr["ready"].array())
    {
        ready.push_back(r["version"].asString() + " ×" + num(r["machines"]) + " (" + r["reason"].asString() + ")");
    }

    if (!ready.empty())
    {
        std::cout << "  downloaded: " << updraft::base::Text::join(ready, "   ") << "\n";
    }

    if (const std::string sch = counted(pr["scheduled"], "install_at", "machines", "   "); !sch.empty())
    {
        std::cout << "  installs at: " << sch << "\n";
    }

    const auto& staleList = pr["stale"].array();

    std::cout << "  not seen for " << stale
              << " day(s): " << (staleList.empty() ? "none" : std::to_string(staleList.size())) << "\n";

    for (const updraft::base::Json& m : staleList)
    {
        std::cout << "    " << m["machine"].asString() << "  " << m["version"].asString() << "  last seen "
                  << m["last_seen"].asString() << "\n";
    }
}

std::string StatusVerb::newestVersionLine(const updraft::base::Json& product, double maxRate, bool* above)
{
    const updraft::base::Json& newest = product["newest"];
    *above = false;

    if (newest.object().empty())
    {
        return {};
    }

    const double rate = newest["failure_rate"].asNumber();
    *above = rate > maxRate;
    char pct[32];

    std::snprintf(pct, sizeof pct, rate * 100 < 10 ? "%.1f" : "%.0f", rate * 100);
    return "newest " + newest["version"].asString() + ": " + num(newest["attempts"]) + " attempt(s), " +
           num(newest["failed"]) + " failed (" + pct + "%)";
}
