#include "OwnInstaller.h"

#include <cstddef>
#include <utility>
#include <vector>

namespace updraft::legacy
{

using base::Version;

OwnInstaller::OwnInstaller(Host& host, std::string folder)
    : m_host(host),
      m_folder(std::move(folder))
{}

std::string OwnInstaller::platform(const Host& host)
{
    return host.platform() + (host.cameByMsi() ? kSuffix : "");
}

std::string OwnInstaller::file(const Version& version) const
{
    const Paths paths = m_host.paths();

    return paths.join(paths.join(m_folder, "msi"), version.toString() + ".msi");
}

std::string OwnInstaller::keep(const std::string& package, const Version& version) const
{
    m_host.makeFolder(m_host.paths().join(m_folder, "msi"));
    return copy(package, file(version));
}

void OwnInstaller::drop(const Version& version) const
{
    m_host.remove(file(version));
}

std::string OwnInstaller::copyClient(const std::string& to) const
{
    m_host.makeFolder(to);
    return copy(m_host.program(), m_host.paths().join(to, m_host.paths().name(m_host.program())));
}

std::string OwnInstaller::copy(const std::string& from, const std::string& to) const
{
    const auto in = m_host.open(from, false);

    if (!in)
    {
        return "Cannot open " + from;
    }

    const auto out = m_host.open(to, true);
    std::vector<char> block(32 * 1024);
    std::ptrdiff_t got = 0;
    bool good = out != nullptr;

    while (good && (got = in->read(block.data(), block.size())) > 0)
    {
        good = out->write(block.data(), std::size_t(got));
    }

    return good && got == 0 && out->finish() ? std::string() : "Cannot write " + to;
}

std::string OwnInstaller::run(const Version& version, Way way, bool* restart) const
{
    constexpr int kBusy = 1618; // another installation is going on
    constexpr int kRestart = 3010;
    RunRequest request;
    request.file = file(version);
    request.folder = m_host.paths().join(m_folder, "work");
    request.type = InstallerSpec::Type::Msi;
    request.args = { "MSIRESTARTMANAGERCONTROL=Disable" };

    if (way == Way::Back)
    {
        request.args.push_back("GOBACK=1");
        request.args.push_back("REINSTALLMODE=amus"); // older files over newer ones, too
    }

    const RunResult result = m_host.run(request);

    if (result.end != RunResult::End::Exited)
    {
        return result.end == RunResult::End::TimedOut ? "Windows Installer took too long"
                                                      : "Windows Installer did not start. " + result.error;
    }

    *restart = result.exitCode == kRestart;
    if (result.exitCode == 0 || *restart)
    {
        return {};
    }

    return result.exitCode == kBusy ? "Another installation is going on. Try again when it is done"
                                    : "Windows Installer ended with " + std::to_string(result.exitCode);
}

} // namespace updraft::legacy
