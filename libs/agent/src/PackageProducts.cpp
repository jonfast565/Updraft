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
    const auto move = moveFor(pc, target);
    if (!move) return m_host.log("warn", pc.name, "cannot tell which version of " + pc.package + " is installed");
    if (!move->wanted || (!move->latest && PackageManager::sameVersion(move->from, move->to))) return;
    if (const std::string why = submit(pc, *move, gates.now, {}); !why.empty()) return m_host.log("warn", pc.name, pc.package + " cannot be installed: " + why);
    m_host.log("info", pc.name, std::string(move->downgrade ? "going back" : "updating") + " " + pc.package + " " + (move->from.empty() ? "(none)" : move->from) + " -> " +
                                    target.version + " (" + target.reason + ")");
}

std::string PackageProducts::installNow(const ProductConfig &pc, const PackageTarget &target, base::TimePoint now, PackageRunner::Done done)
{
    if (!m_runner.kind()) return "no-manager";
    if (target.version.empty()) return "no-version";
    if (m_runner.holdsLabel(pc.name)) return "busy";
    const auto move = moveFor(pc, target);
    return move ? submit(pc, *move, now, std::move(done)) : "unknown";
}

std::optional<PackageProducts::Move> PackageProducts::moveFor(const ProductConfig &pc, const PackageTarget &target) const
{
    const PackageManager::Kind kind = *m_runner.kind();
    const auto installed = PackageJob::installed(kind, pc.package, m_dirs);
    if (!installed) return std::nullopt;
    Move m{*installed, target.version, target.version == "latest"};
    m.wanted = !m_host.installed || m_host.installed(pc.name, *installed);
    m.downgrade = !m.latest && !m.from.empty() && PackageJob::older(kind, m.to, m.from, m_dirs).value_or(false);
    return m;
}

std::string PackageProducts::submit(const ProductConfig &pc, const Move &move, base::TimePoint now, PackageRunner::Done done)
{
    PackageRunner::Extras x;
    x.refreshFirst = move.latest;
    x.downgrade = move.downgrade;
    x.healthCheck = pc.healthCheck;
    x.healthCheckTimeoutMs = pc.healthCheckTimeoutMs;
    const fleet::Packages p{fleet::Packages::Op::Install, {{pc.package, move.latest ? std::string() : move.to}}};
    const auto finished = [this, pc, move, done = std::move(done)](const PackageJob::Result &r) {
        onInstalled(pc, move.from, move.to, r);
        if (done) done(r);
    };
    if (!m_runner.submit(pc.name, p, x, finished)) return m_runner.refusal(p);
    m_attempts[pc.name] = {move.to, now};
    return {};
}

void PackageProducts::onInstalled(const ProductConfig &pc, const std::string &from, const std::string &target, const PackageJob::Result &r)
{
    const std::string now = r.versions.contains(pc.package) ? r.versions.at(pc.package) : std::string();
    if (m_host.installed && r.versions.contains(pc.package)) m_host.installed(pc.name, now);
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
