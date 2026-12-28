#include "Prerequisites.h"

#include "Req.h"
#include "Session.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Process.h"
#include "updraft/base/SystemStats.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/RequirementStatus.h"
#include "updraft/uds/SystemProbe.h"

#include <map>

namespace updraft::uds::internal
{

namespace
{

using base::Json;
using base::Text;
using P = SystemProbe;
using Status = RequirementStatus;

void detail(Machine& m, const std::string& line)
{
    m.detail(line);
}

bool sandboxed(const Machine& m)
{
    return !m.env.sys.sysRoot.empty();
}

std::string fakePath(const Machine& m)
{
    return m.env.sys.sysRoot + "/prereqs.json";
}

// The sandbox's prereqs.json; an empty object when it is missing or does not parse.
Json fake(const Machine& m)
{
    std::string raw;

    std::string err;
    if (!Files::readFileLimited(fakePath(m), 1 << 20, &raw, &err))
    {
        return Json::Object{};
    }

    auto doc = Json::parse(raw);

    return doc && doc->isObject() ? *doc : Json(Json::Object{});
}

void saveFake(const Machine& m, const Json& o)
{
    base::Fs::writeFileAtomic(fakePath(m), o.dump(4) + "\n");
}

std::string osLabel(const std::string& os)
{
    return os == "windows" ? "Windows" : os == "macos" ? "macOS" : os == "haiku" ? "Haiku" : "Linux";
}

// The running OS's version, as `Requires os` compares it.
std::string osVersion(const Machine& m)
{
    if (sandboxed(m))
    {
        const Json json = fake(m);
        const std::string version = json["os"]["version"].asString();
        if (!version.empty())
        {
            return version;
        }
    }

    return P::osVersion();
}

// Output of a detection command ("" when it cannot run). Sandbox: prereqs.json "commands".
std::string commandOutput(const Machine& m, const std::string& cmd)
{
    if (sandboxed(m))
    {
        return std::string(fake(m)["commands"][cmd].asString());
    }

    return P::commandOutput(cmd);
}

std::string registryValue(const Machine& m, const std::string& key, const std::string& name)
{
    const auto reg = Registry::open(m.env.sys.sysRoot, nullptr);
    RegValue value;

    if (!reg || !reg->get(key, name, &value))
    {
        return {};
    }

    return value.data;
}

// Installed version of a runtime ("" = none). Known names have built-in detection; others use /detect.
std::string runtimeVersion(const Machine& m, const Req& r)
{
    const std::string name = r.arg(0);
    const std::string need = r.arg(1);

    if (sandboxed(m))
    {
        const Json json = fake(m);
        const Json& runtime = json["runtimes"][name];
        if (runtime.isString())
        {
            return runtime.asString();
        }
    }

    if (!r.ir.detect.empty())
    {
        return P::firstVersion(commandOutput(m, r.ir.detect));
    }

    if (name.rfind("vcredist-", 0) == 0)
    {
        const std::string arch = name.substr(9);
        const std::string key = arch == "x86"
                                    ? "HKLM\\SOFTWARE\\WOW6432Node\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x86"
                                    : "HKLM\\SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\" + arch;

        if (registryValue(m, key, "Installed") != "1")
        {
            return {};
        }

        return P::firstVersion(registryValue(m, key, "Version")); // "v14.38.33130.00"
    }

    // .NET: `dotnet --list-runtimes` lines "Microsoft.WindowsDesktop.App 8.0.1 [path]". A newer major does not run an
    // app built for an older one, so take the newest of the same major as the required version.
    const std::string family = name == "dotnet-desktop" ? "Microsoft.WindowsDesktop.App"
                               : name == "aspnetcore"   ? "Microsoft.AspNetCore.App"
                                                        : "Microsoft.NETCore.App";
    const P::Segments needV = P::segments(need);
    const int major = need.empty() ? -1 : needV.empty() ? 0 : int(needV[0]);

    return P::newestRuntime(commandOutput(m, "dotnet --list-runtimes"), family, major);
}

std::int64_t freeBytes(Machine& m, const std::string& dir)
{
    if (sandboxed(m))
    {
        const Json json = fake(m);
        const Json& currentFreeBytes = json["free_bytes"];
        if (currentFreeBytes.isNumber())
        {
            return std::int64_t(currentFreeBytes.asNumber());
        }
    }

    return base::Fs::freeBytes(dir);
}

// `os` alternatives: "windows>=10.0.19041", "macos", ...
void evaluateOs(Machine& m, const Req& r, Status& st)
{
    std::vector<std::string> wanted;
    const std::string have = Text::readUtf8(osVersion(m));

    for (const std::string& alt : r.ir.args)
    {
        const std::string name = Text::lowerUnicode(alt.substr(0, alt.find('>')));
        const std::string need = Text::contains(alt, ">=") ? alt.substr(alt.find('=') + 1) : std::string();

        wanted.push_back(need.empty() ? osLabel(name) : osLabel(name) + " " + need + " or later");

        if (name == m.env.os && P::atLeast(have, need))
        {
            st.met = true;
        }
    }

    st.what = Text::join(wanted, " or ");
    st.found = osLabel(m.env.os) + " " + have;

    if (!st.met)
    {
        st.message = "This program needs " + st.what + "; this computer has " + st.found + ".";
    }
}

void evaluateDesktop(Machine& m, const Req&, Status& st)
{
    st.what = "A desktop";
    st.met = P::hasDesktop(m.env.os, m.env.sys.sysRoot);
    st.found = st.met ? "found" : "not found";

    if (!st.met)
    {
        st.message = "This program needs a computer with a desktop.";
    }
}

void evaluateDiskSpace(Machine& m, const Req& r, Status& st)
{
    std::int64_t need = 0;

    if (!Text::toInt64(r.arg(0), &need))
    {
        need = 0;
    }

    std::string err;
    const auto dir = m.expand(r.ir.dir, &err);
    const std::string path = dir ? *dir : r.ir.dir;
    const std::int64_t have = freeBytes(m, path);
    const std::string shown = P::nativeSeparators(path);

    st.what = Text::bytesSi(need) + " free on " + shown;
    st.found = have < 0 ? "unknown" : Text::bytesSi(have) + " free";
    st.met = have < 0 || have >= need; // unknown: do not block (the copy itself reports a full disk)

    if (!st.met)
    {
        st.message = "Not enough disk space: " + Text::bytesSi(need) + " needed on " + shown + ", " +
                     Text::bytesSi(have) + " available.";
    }
}

std::int64_t memoryBytes(const Machine& m)
{
    if (sandboxed(m))
    {
        const Json currentFake = fake(m);
        if (const Json& json = currentFake["memory_bytes"]; json.isNumber())
        {
            return std::int64_t(json.asNumber());
        }
    }

    return base::SystemStats::memory().totalBytes;
}

void evaluateMemory(Machine& m, const Req& r, Status& st)
{
    std::int64_t need = 0;

    if (!Text::toInt64(r.arg(0), &need))
    {
        need = 0;
    }

    const std::int64_t have = memoryBytes(m);

    st.what = Text::bytesSi(need) + " of memory";
    st.found = have < 0 ? "unknown" : Text::bytesSi(have);
    st.met = have >= need;

    if (!st.met)
    {
        st.message = "This program needs " + st.what + "; " +
                     (have < 0 ? "how much this computer has can't be told." : "this computer has " + st.found + ".");
    }
}

void evaluateRuntime(Machine& m, const Req& r, Status& st)
{
    const std::string name = r.arg(0);
    const std::string need = r.arg(1);
    const std::string have = Text::readUtf8(runtimeVersion(m, r));

    st.what = need.empty() ? name : name + " " + need;
    st.found = have.empty() ? "not found" : have;
    st.met = !have.empty() && P::atLeast(have, need);
    st.willInstall = !st.met && !r.ir.installer.empty();

    if (!st.met)
    {
        st.message = have.empty() ? st.what + " is required but not installed."
                                  : st.what + " is required; " + have + " is installed.";
    }
}

void evaluateCommand(Machine& m, const Req& r, Status& st)
{
    const std::string name = r.arg(0);
    const std::string need = r.arg(1);
    const std::string out = Text::readUtf8(commandOutput(m, r.ir.detect.empty() ? name + " --version" : r.ir.detect));
    const std::string have = P::firstVersion(out);

    st.what = need.empty() ? name : name + " " + need + " or later";
    st.found = out.empty() ? "not found" : have.empty() ? "found" : have;
    st.met = !out.empty() && (need.empty() || P::atLeast(have, need));

    if (st.met)
    {
        return;
    }

    st.message = out.empty() ? "The program '" + name + "' is required but was not found."
                             : st.what + " is required; " + (have.empty() ? std::string("an unknown version") : have) +
                                   " was found.";
}

void evaluateCheck(Machine& m, const Req& r, Status& st)
{
    st.what = r.arg(0);

    // read-only (the compiler enforces it); run in dry-run mode so even a stray op changes nothing
    const Flow flow = m.runCallback(r.arg(0));

    st.met = flow == Flow::Next;
    st.found = st.met ? "ok" : "refused";

    if (!st.met)
    {
        st.message = m.error.empty() ? "refused by " + st.what : m.error;
    }

    m.error.clear();
}

Status evaluate(Machine& m, const RequirementIR& ir)
{
    using Check = void (*)(Machine&, const Req&, Status&);

    static const std::map<std::string, Check> checks =
    {
        {
            "os",
            evaluateOs
        },
        {
            "desktop",
            evaluateDesktop
        },
        {
            "diskspace",
            evaluateDiskSpace
        },
        {
            "memory",
            evaluateMemory
        },
        {
            "runtime",
            evaluateRuntime
        },
        {
            "command",
            evaluateCommand
        },
        {
            "check",
            evaluateCheck
        },
    };

    const Req req
    {
        ir
    };

    Status st;
    st.kind = ir.kind;
    st.section = ir.section;

    if (const auto it = checks.find(ir.kind); it != checks.end())
    {
        it->second(m, req, st);
    }

    return st;
}

// Where a bundled installer is: inside the payload, or "" when it is not (QDir::filePath, then cleaned).
std::string installerFile(const Machine& m, const std::string& installer)
{
    const std::string payload = base::Fs::cleanPath(m.env.payloadDir());
    const bool absolute = installer.starts_with('/') || installer.starts_with(':');
    const std::string file = base::Fs::cleanPath(absolute || payload.empty() ? installer : payload + '/' + installer);

    return !payload.empty() && file.starts_with(payload + '/') && Files::isFile(file) ? file : std::string();
}

// Sandbox: nothing runs; prereqs.json says how it went, and a success makes the runtime "installed".
int fakeInstall(Machine& m, const Req& r)
{
    Json json = fake(m);
    const std::string name = r.arg(0);
    const int code = int(json["installer_exit"][name].asNumber(0));

    detail(m, "[sandbox] would run " + r.ir.installer + " " + r.ir.installerArgs);

    if (code == 0 || code == 3010 || code == 1641)
    {
        Json rt = json["runtimes"].isObject() ? json["runtimes"] : Json(Json::Object{});

        rt.set(name, r.arg(1, "1.0"));
        json.set("runtimes", rt);
        saveFake(m, json);
    }

    return code;
}

bool realInstall(Machine& m, const Req& r, const std::string& file, int* code, std::string* err)
{
    const std::string name = r.arg(0);
    base::Process::Options options;
    options.discardOutput = true;
    options.timeoutMs = 30 * 60 * 1000;

    options.cancelled = [&m]
    {
        return m.host.cancelled();
    };

    const auto run = base::Process::run(file, base::Process::splitCommand(r.ir.installerArgs), options);

    if (!run.started)
    {
        *err = "cannot start the installer for " + name + ": " + Text::readUtf8(run.error);

        return false;
    }

    if (run.cancelled)
    {
        *err = "cancelled";

        return false;
    }

    if (run.timedOut)
    {
        *err = "the installer for " + name + " did not finish in 30 minutes";

        return false;
    }

    if (run.crashed)
    {
        *err = "the installer for " + name + " crashed";

        return false;
    }

    *code = run.exitCode;

    return true;
}

// Runs a bundled prerequisite installer. Exit 0 = done; 3010/1641 = done, restart needed.
bool runInstaller(Machine& m, const RequirementIR& ir, std::string* err)
{
    const Req req
    {
        ir
    };

    const std::string name = req.arg(0);
    const std::string file = installerFile(m, ir.installer);

    if (file.empty())
    {
        *err = "the installer for " + name + " (" + ir.installer + ") is not in the package";

        return false;
    }

    if (!m.env.record("Requires", { name, ir.installer }, {}, /*irreversible*/ true))
    {
        *err = m.env.abortOutcome().error;

        return false;
    }

    int code = 0;

    if (sandboxed(m))
    {
        code = fakeInstall(m, req);
    }
    else if (!realInstall(m, req, file, &code, err))
    {
        return false;
    }

    m.env.done();

    if (code == 3010 || code == 1641)
    {
        m.vars["REBOOT_REQUIRED"] = "1";
        detail(m, name + " was installed; a restart is needed to finish");
        return true;
    }

    // chained arguments, as the message has always been built
    if (code != 0)
    {
        *err = Text::qtArg("the installer for " + name + " failed (exit code %2)", std::to_string(code));

        return false;
    }

    return true;
}

}

std::vector<RequirementStatus> evaluateRequirements(Machine& m)
{
    std::vector<RequirementStatus> out;

    for (const RequirementIR& r : m.prog.requirements)
    {
        out.push_back(evaluate(m, r));
    }

    return out;
}

// A requirement of one part (/section) counts only where that part is installed.
bool isWanted(const Machine& m, const RequirementIR& r)
{
    const auto matches = [&](const SectionIR& s)
    {
        return Text::equalsIgnoreCase(s.id, r.section) && sectionSelected(s, m.opt);
    };

    return r.section.empty() || std::any_of(m.prog.sections.begin(), m.prog.sections.end(), matches);
}

Flow ensureRequirements(Machine& m)
{
    if (m.prog.requirements.empty())
    {
        return Flow::Next;
    }

    std::vector<std::string> missing;
    Instr at;

    for (const RequirementIR& requirement : m.prog.requirements)
    {
        if (!isWanted(m, requirement))
        {
            continue;
        }

        Status status = evaluate(m, requirement);

        at.file = requirement.file;
        at.line = requirement.line;

        const bool installable = !status.met && status.willInstall;

        if (installable && m.opt.dryRun)
        {
            detail(m, "[dry-run] would install prerequisite " + status.what);
            continue;
        }

        if (installable)
        {
            m.host.prerequisite(status.what);
            detail(m, "Installing prerequisite " + status.what);
        }

        std::string err;
        if (installable && !runInstaller(m, requirement, &err))
        {
            m.setError(at, err);
            return Flow::Fail;
        }

        if (installable)
        {
            status = evaluate(m, requirement);
            status.message = status.what + " is still missing after running its installer.";
        }

        if (status.met)
        {
            detail(m, "Requirement: " + status.what + " (" + status.found + ")");
            continue;
        }

        missing.push_back(status.message);
    }

    if (missing.empty())
    {
        return Flow::Next;
    }

    m.setError(at, Text::join(missing, " "));
    return Flow::Fail;
}

} // namespace updraft::uds::internal
