#include "updraft/agent/PackageProducts.h"

namespace updraft::agent {

PackageProducts::PackageProducts(PackageRunner &runner, std::vector<ProductConfig> products, std::vector<std::string> dirs, Host host)
    : m_runner(runner), m_products(std::move(products)), m_dirs(std::move(dirs)), m_host(std::move(host))
{
}

void PackageProducts::apply(const Policy &policy, const std::function<ResolveContext(const ProductConfig &)> &contextFor, const Gates &gates)
{
    for (const ProductConfig &pc : m_products) consider(pc, policy.packageTarget(contextFor(pc)), gates);
}

// Nothing runs twice at once, outside its gates, or more often than retryMinutes for the same target; a target whose
// health check failed is not tried again until the policy names another.
void PackageProducts::consider(const ProductConfig &pc, const PackageTarget &target, const Gates &gates)
{
    const auto kind = m_runner.kind();
    if (target.version.empty() || !kind || m_runner.holdsLabel(pc.name)) return;
    if (!gates.deferral.empty() || (!pc.installSchedule.empty() && !pc.installSchedule.allows(gates.now))) return;
    if (m_host.setting(badKey(pc.name)) == target.version) return;
    const auto last = m_attempts.find(pc.name);
    if (last != m_attempts.end() && last->second.target == target.version && gates.now - last->second.at < std::chrono::minutes(gates.retryMinutes)) return;
    const auto installed = PackageJob::installed(*kind, pc.package, m_dirs);
    if (!installed) return m_host.log("warn", pc.name, "cannot tell which version of " + pc.package + " is installed");
    const bool latest = target.version == "latest";
    if (!latest && PackageManager::sameVersion(*installed, target.version)) return;
    PackageRunner::Extras x;
    x.refreshFirst = latest;
    x.downgrade = !latest && !installed->empty() && PackageJob::older(*kind, target.version, *installed, m_dirs).value_or(false);
    x.healthCheck = pc.healthCheck;
    x.healthCheckTimeoutMs = pc.healthCheckTimeoutMs;
    fleet::Packages p{fleet::Packages::Op::Install, {{pc.package, latest ? std::string() : target.version}}};
    if (!m_runner.submit(pc.name, p, x, [this, pc, from = *installed, t = target.version](const PackageJob::Result &r) { onInstalled(pc, from, t, r); }))
        return m_host.log("warn", pc.name, pc.package + " cannot be installed: " + m_runner.refusal(p));
    m_attempts[pc.name] = {target.version, gates.now};
    m_host.log("info", pc.name, std::string(x.downgrade ? "going back" : "updating") + " " + pc.package + " " + (installed->empty() ? "(none)" : *installed) + " -> " +
                                    target.version + " (" + target.reason + ")");
}

void PackageProducts::onInstalled(const ProductConfig &pc, const std::string &from, const std::string &target, const PackageJob::Result &r)
{
    const std::string now = r.versions.contains(pc.package) ? r.versions.at(pc.package) : std::string();
    if (r.outcome == "applied") {
        m_host.setSetting(badKey(pc.name), {});
        return m_host.log("info", pc.name, pc.package + " is at " + now + (now == from ? " (already)" : " (was " + (from.empty() ? std::string("none") : from) + ")"));
    }
    m_host.log("warn", pc.name, pc.package + " " + target + ": " + r.code + (r.detail.empty() ? "" : " (" + r.detail + ")"));
    if (r.code != "health") return;   // the tool's own failures are tried again later
    m_host.setSetting(badKey(pc.name), target);
    rollBack(pc, from, r.detail);
}

// Back to the version installed before, downgrade allowed and not health-gated (that could flap between two versions).
void PackageProducts::rollBack(const ProductConfig &pc, const std::string &from, const std::string &why)
{
    if (from.empty()) return m_host.log("warn", pc.name, why + "; it was not installed before, so it stays");
    PackageRunner::Extras x;
    x.downgrade = true;
    const fleet::Packages p{fleet::Packages::Op::Install, {{pc.package, from}}};
    const bool queued = m_runner.submit(pc.name, p, x, [this, pc, from](const PackageJob::Result &r) {
        if (r.outcome == "applied") return m_host.log("info", pc.name, "rolled back " + pc.package + " to " + from);
        m_host.log("error", pc.name, "rollback-unavailable: " + pc.package + " " + from + " could not be installed again (" + r.code +
                                         (r.detail.empty() ? "" : ": " + r.detail) + "); it may no longer be in the repositories");
    });
    if (!queued) m_host.log("error", pc.name, "rollback-unavailable: " + m_runner.refusal(p));
}

} // namespace updraft::agent
