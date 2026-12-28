#include "PackageRun.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/uds/SystemProbe.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

namespace updraft::selfswap
{

using base::Fs;

// Beside the plan, where nobody else can write, and under a name that Windows Installer knows. Checked there, so that
// what was checked is what runs.
std::string PackageRun::copyChecked(const std::string& to) const
{
    std::error_code ec;

    std::filesystem::copy_file(Fs::path(m_plan.package), Fs::path(to),
                               std::filesystem::copy_options::overwrite_existing, ec);

    if (ec)
    {
        return "cannot copy " + m_plan.package + ": " + ec.message();
    }

    const bool same = !m_plan.sha256.empty() &&
                      base::Crypto::toHex(base::Sha256::file(to).value_or("")) == base::Text::lower(m_plan.sha256);

    return same ? std::string() : "the package is not the approved one: refusing it";
}

std::string PackageRun::install(std::vector<std::string>* warnings) const
{
    const std::string file = m_dir.newPackage();

    if (std::string why = copyChecked(file); !why.empty())
    {
        return why;
    }

    return run(file, m_plan.mode == "downgrade" ? Way::Back : Way::Forward, warnings);
}

// Also right when nothing was changed: the package that is installed already stays as it is.
std::string PackageRun::putBack(std::vector<std::string>* warnings) const
{
    if (!Fs::existsAny(m_dir.previousPackage()))
    {
        return "the previous version's package was not kept";
    }

    return run(m_dir.previousPackage(), Way::Back, warnings);
}

int PackageRun::start(const std::vector<std::string>& args, std::string* why) const
{
    base::Process::Options options;
    options.timeoutMs = 30 * 60 * 1000;
    const auto done = base::Process::run(m_plan.installer, args, options);

    if (!done.started || done.timedOut)
    {
        *why = done.timedOut ? "Windows Installer took too long" : "cannot start Windows Installer: " + done.error;

        return -1;
    }

    return done.exitCode;
}

std::string PackageRun::run(const std::string& file, Way way, std::vector<std::string>* warnings) const
{
    constexpr int kBusy = 1618; // another installation is going on
    constexpr int kRestart = 3010;
    const std::string log = m_dir.packageLog(way == Way::Back);

    std::vector<std::string> args
    {
        "/i", uds::SystemProbe::nativeSeparators(file), "/qn", "/norestart", "/l*v",
        uds::SystemProbe::nativeSeparators(log), "MSIRESTARTMANAGERCONTROL=Disable"
    };

    if (way == Way::Back)
    {
        args.push_back("GOBACK=1");
        args.push_back("REINSTALLMODE=amus"); // older files over newer ones, too
    }

    std::string why;
    int code = start(args, &why);

    const auto began = std::chrono::steady_clock::now();
    while (code == kBusy && std::chrono::steady_clock::now() - began < std::chrono::milliseconds(m_plan.busyMs))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(m_plan.busyMs, 5000)));
        code = start(args, &why);
    }

    if (code == kRestart)
    {
        warnings->push_back("Windows Installer wants a restart to finish");
    }

    if (code == 0 || code == kRestart)
    {
        return {};
    }

    return !why.empty()    ? why
           : code == kBusy ? "another installation was going on all the time"
                           : "Windows Installer ended with " + std::to_string(code) + " (see " + log + ")";
}

} // namespace updraft::selfswap
