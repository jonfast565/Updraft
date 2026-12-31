// +--------------------------------------------------------------------------------------------------+
// | File:        PackageProducts.h                                                                   |
// | Description: Keeps OS packages at the version the signed policy names, going back when a health  |
// |              check fails.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Package products: OS packages whose version the signed policy decides ("packages" in channels.json). Each policy
// check compares the policy's target with what the package manager says is installed and, inside the same gates as
// any product (pause, maintenance window, install schedule), installs it through the PackageRunner. A failed health
// check goes back to the version that was there before; when the repositories no longer have it, that is reported
// (rollback-unavailable), never passed over.

#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_work/Export.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/model/Policy.h"
#include "updraft/model/ResolveContext.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_WORK_EXPORT PackageProducts
{
public:
    struct Host
    {
        std::function<void(const std::string& level, const std::string& product, const std::string& message)> log;
        std::function<std::string(const std::string& key)> setting;
        std::function<void(const std::string& key, const std::string& value)> setSetting;
        // What the package manager says is there now. False: it is not wanted here any more (somebody took it off by
        // hand).
        std::function<bool(const std::string& product, const std::string& version)> installed;
        // Whether the policy may take it back from `had` to `to` (GoingBack::allowed). Without it, nothing goes back.
        std::function<bool(const ProductConfig& pc, const std::string& had, const std::string& to,
                           const GoingBack::Older& older)>
            mayGoBack;
    };

    struct Gates
    {
        std::string deferral; // "" = automatic installs may run now (pause, maintenance window, metered)
        base::TimePoint now;
        int retryMinutes = 240; // the same target is tried again (and "latest" refreshed) at most this often
    };

    PackageProducts(PackageRunner& runner, std::vector<ProductConfig> products, std::vector<std::string> dirs,
                    Host host);

    void apply(const Policy& policy, const std::function<ResolveContext(const ProductConfig&)>& contextFor,
               const Gates& gates);

    const std::vector<ProductConfig>& products() const { return m_products; }

    void setProducts(std::vector<ProductConfig> products) { m_products = std::move(products); }

    // Installs one of them now, whatever the gates say. "" when it is under way, `done` then gets how it ended; else
    // why not.
    std::string installNow(const ProductConfig& pc, const PackageTarget& target, base::TimePoint now,
                           PackageRunner::Done done);

    static std::string hadKey(const std::string& product)
    {
        return "package.had." + product;
    } // the last version seen here: removing it doesn't forget it

    static std::string badKey(const std::string& product) { return "package.bad." + product; }

private:
    void consider(const ProductConfig& pc, const PackageTarget& target, const Gates& gates);

    // from what is there to what should be
    struct Move
    {
        std::string from;
        std::string to;
        bool latest = false;
        bool downgrade = false;
        bool wanted = true;
        std::string held; // why the policy may not do this here, "" = it may
    };

    static bool namesOne(const std::string& target) { return !target.empty() && target != "latest"; }

    void keepHeld(const ProductConfig& pc, const Move& move, base::TimePoint now);
    std::string heldBack(const ProductConfig& pc, const Move& m) const;
    std::optional<std::string>
    installedNow(const ProductConfig& pc) const; // and remembers it; nothing when it is not known what is there
    Move moveFor(const ProductConfig& pc, const std::string& installed, const std::string& target) const;
    std::string submit(const ProductConfig& pc, const Move& move, base::TimePoint now, PackageRunner::Done done);
    void onInstalled(const ProductConfig& pc, const std::string& from, const std::string& target,
                     const PackageJob::Result& r);
    void rollBack(const ProductConfig& pc, const std::string& from, bool hold, const std::string& why);

    PackageRunner& m_runner;
    std::vector<ProductConfig> m_products;
    std::vector<std::string> m_dirs;
    Host m_host;

    struct Attempt
    {
        std::string target;
        base::TimePoint at;
    };

    std::map<std::string, Attempt> m_attempts;
    std::map<std::string, std::string> m_said; // why something stays, said once
};

} // namespace updraft::agent
