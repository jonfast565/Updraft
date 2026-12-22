#include "updraft/agent/PackageJob.h"

#include "updraft/base/Text.h"

namespace updraft::agent {

using base::Text;

namespace {

std::string shown(const PackageManager::Argv &argv) { return "$ " + Text::join(argv, " ") + "\n"; }

base::Process::Options quiet()
{
    base::Process::Options q;
    q.timeoutMs = 60000;
    q.mergeStderr = false;
    q.discardStderr = true;
#ifndef _WIN32
    q.workingDir = "/";
#endif
    return q;
}

} // namespace

PackageJob::Step PackageJob::exec(const PackageManager::Argv &argv, const Options &o, OutputChunker *out)
{
    Step s;
    const std::string program = PackageManager::find(argv.at(0), PackageManager::toolDirs(o.kind, o.dirs));
    if (program.empty()) { s.missingTool = true; return s; }
    out->add("out", shown(argv));
    base::Process::Options p;
    p.timeoutMs = o.timeoutMs;
    p.mergeStderr = false;
    p.captureStderr = true;
#ifndef _WIN32
    p.workingDir = "/";   // dnf and zypper take a name ending .rpm as a file: never one in the agent's folder
#endif
    p.environment = PackageManager::environment(o.kind);
    p.cancelled = [&] { out->tick(); return o.cancel && o.cancel->load(); };
    p.onOutput = [&](std::string_view d) { out->add("out", d); };
    p.onErrorOutput = [&](std::string_view d) {
        out->add("err", d);
        s.errorTail.append(d);
        if (s.errorTail.size() > 8192) s.errorTail.erase(0, s.errorTail.size() - 8192);
    };
    s.outcome = base::Process::run(program, {argv.begin() + 1, argv.end()}, p);
    return s;
}

// The tool's own failure, named: a lock held by another install, a timeout, a cancel, or its exit code.
bool PackageJob::failed(const Step &s, PackageManager::Kind kind, Result *r)
{
    const base::Process::Outcome &x = s.outcome;
    if (s.missingTool || !x.started) { *r = {"failed", "start", s.missingTool ? "the package manager's tool is not installed" : x.error, {}, r->seq}; return true; }
    if (x.cancelled) { *r = {"failed", "cancelled", "", {}, r->seq}; return true; }
    if (x.timedOut) { *r = {"failed", "timeout", "", {}, r->seq}; return true; }
    if (PackageManager::succeeded(kind, x.exitCode) && !x.crashed) return false;
    const std::string &all = s.errorTail;
    const bool lock = Text::contains(all, "Could not get lock") || Text::contains(all, "is locked by another process") || Text::contains(all, "System management is locked");
    *r = {"failed", lock ? "locked" : "exit", "exit " + std::to_string(x.exitCode), {}, r->seq};
    return true;
}

PackageJob::Result PackageJob::run(const fleet::Packages &packages, const Options &o)
{
    Result r;
    OutputChunker out(o.output);
    const auto finish = [&](Result res) { out.finish(); res.seq = out.seq(); return res; };
    std::vector<PackageManager::Argv> steps;
    using Op = fleet::Packages::Op;
    if (o.refreshFirst || packages.op == Op::Refresh || packages.op == Op::Upgrade) steps.push_back(PackageManager::refresh(o.kind));
    if (packages.op == fleet::Packages::Op::Install) steps.push_back(PackageManager::install(o.kind, packages.packages, o.downgrade));
    if (packages.op == fleet::Packages::Op::Remove) steps.push_back(PackageManager::remove(o.kind, packages.packages));
    if (packages.op == Op::Upgrade) steps.push_back(PackageManager::upgrade(o.kind));
    for (const auto &argv : steps)
        if (failed(exec(argv, o, &out), o.kind, &r)) {
            out.add("err", "-- " + r.code + (r.detail.empty() ? "" : ": " + r.detail) + "\n");
            return finish(r);
        }
    r = {"applied", "", "", {}, 0};
    verify(packages, o, &r);
    for (const auto &[name, v] : r.versions) out.add("out", name + ": " + (v.empty() ? "not installed" : v) + "\n");
    if (packages.op == Op::Upgrade) countWaiting(o, &out, &r);
    if (r.outcome == "applied") healthCheck(o, &out, &r);
    return finish(r);
}

// Updates can stay behind for good reasons (held back, or handed out in stages), so they are counted, not judged.
void PackageJob::countWaiting(const Options &o, OutputChunker *out, Result *r)
{
    const auto argv = PackageManager::waiting(o.kind);
    const std::string program = argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(o.kind, o.dirs));
    std::optional<int> n;
    if (!program.empty()) {
        base::Process::Options q = quiet();
        q.environment = PackageManager::environment(o.kind);
        const auto x = base::Process::run(program, {argv.begin() + 1, argv.end()}, q);
        if (x.started && !x.timedOut && !x.crashed) n = PackageManager::waitingFrom(o.kind, x.output, x.exitCode);
    }
    r->detail = "updates still waiting: " + (n ? std::to_string(*n) : std::string("not known"));
    out->add("out", r->detail + "\n");
}

void PackageJob::healthCheck(const Options &o, OutputChunker *out, Result *r)
{
    if (o.healthCheck.empty()) return;
    base::Process::Options p;
    p.timeoutMs = o.healthCheckTimeoutMs;
    p.discardOutput = true;
    p.cancelled = [&] { return o.cancel && o.cancel->load(); };
    const auto x = base::Process::run(o.healthCheck.front(), {o.healthCheck.begin() + 1, o.healthCheck.end()}, p);
    if (x.ok()) return out->add("out", "health check passed\n");
    const std::string why = !x.started ? std::string("could not start") : x.timedOut ? std::string("timed out") : x.crashed ? std::string("crashed")
                                                                                     : "exit " + std::to_string(x.exitCode);
    out->add("err", "health check failed: " + why + "\n");
    *r = {"failed", "health", "health check failed (" + why + ")", r->versions, r->seq};
}

// What is installed now decides the outcome, not what the tool printed: an install must leave the version asked for
// (or any, when none was named), a removal nothing.
void PackageJob::verify(const fleet::Packages &p, const Options &o, Result *r)
{
    for (const fleet::PackageRef &ref : p.packages) {
        const auto v = installed(o.kind, ref.name, o.dirs);
        r->versions[ref.name] = v.value_or("unknown");
        if (!v) continue;   // the tool cannot say (winget): its exit code stands
        const bool ok = p.op == fleet::Packages::Op::Remove ? v->empty()
                                                            : !v->empty() && (ref.version.empty() || PackageManager::sameVersion(*v, ref.version));
        if (!ok && r->outcome == "applied") *r = {"failed", "missing", ref.name + (v->empty() ? " is not installed" : " is at " + *v), r->versions, r->seq};
    }
}

std::optional<std::string> PackageJob::installed(PackageManager::Kind kind, const std::string &name, const std::vector<std::string> &dirs)
{
    const auto argv = PackageManager::query(kind, name);
    const std::string program = argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(kind, dirs));
    if (program.empty()) return std::nullopt;
    base::Process::Options q = quiet();
    q.environment = PackageManager::environment(kind);
    const auto x = base::Process::run(program, {argv.begin() + 1, argv.end()}, q);
    if (!x.started || x.timedOut || x.crashed) return std::nullopt;
    return PackageManager::versionFrom(kind, x.output, x.exitCode);
}

std::optional<bool> PackageJob::older(PackageManager::Kind kind, const std::string &a, const std::string &b, const std::vector<std::string> &dirs)
{
    if (PackageManager::sameVersion(a, b)) return false;
    const auto argv = PackageManager::compare(kind, a, b);
    const std::string program = argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(kind, dirs));
    if (program.empty()) return std::nullopt;
    base::Process::Options q = quiet();
    q.environment = PackageManager::environment(kind);
    const auto x = base::Process::run(program, {argv.begin() + 1, argv.end()}, q);
    const auto c = PackageManager::compareFrom(kind, x.output, x.started ? x.exitCode : -1);
    if (!c) return std::nullopt;
    return *c < 0;
}

} // namespace updraft::agent
