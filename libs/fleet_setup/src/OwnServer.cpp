#include "updraft/fleet_setup/OwnServer.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/io/Detours.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include <filesystem>
#include <thread>

namespace updraft::fleet_setup
{

using base::Fs;
using base::Text;
using base::Version;
namespace fs = std::filesystem;

namespace
{

constexpr const char* kPrograms = "program";
constexpr const char* kUsed = "program/used";     // the version whose copy the service runs
constexpr const char* kFailed = "program/failed"; // the one that did not answer: not tried again
constexpr const char* kProgram = "/bin/updraftfleetd";

}

std::string OwnServer::line(const std::string& file)
{
    const auto text = Fs::readFile(file, 256, nullptr);

    return text ? Text::trimmed(*text) : std::string();
}

std::string OwnServer::usualFolder()
{
    return base::AppPaths::stateDir(base::AppPaths::Scope::User) + "/fleet-server";
}

bool OwnServer::goDirect(const std::string& folder)
{
    const auto url = base::Url::parse(line(folder + "/" + kAddress));
    const std::string key =
        url && url->scheme() == "https" ? tls::OpenSsl::keyHash(folder + "/" + kCertificate) : std::string();

    return !key.empty() &&
           io::Detours::set(url->toString(), { "https://127.0.0.1:" + std::to_string(url->effectivePort()), key });
}

void OwnServer::stopDirect(const std::string& folder)
{
    if (const std::string url = line(folder + "/" + kAddress); !url.empty())
    {
        io::Detours::clear(url);
    }
}

std::optional<OwnServer::Carried> OwnServer::Carried::at(const std::string& dir)
{
    const std::string version = line(dir + "/version");

    if (!Version::parse(version) || !Fs::existsAny(dir + kProgram))
    {
        return std::nullopt;
    }

    return Carried{ dir, version };
}

std::optional<OwnServer::Carried> OwnServer::Carried::usual()
{
    const std::string here = base::Process::executableDir();
#ifdef __APPLE__
    const char* way = "/../Resources/fleet-server";
#else
    const char* way = "/../fleet-server";
#endif

    return here.empty() ? std::nullopt : at(Fs::cleanPath(here + way));
}

OwnServer::OwnServer(std::string folder, std::shared_ptr<ServerService> service)
    : m_folder(std::move(folder)),
      m_service(std::move(service))
{}

std::string OwnServer::programOf(const std::string& version) const
{
    return at(std::string(kPrograms) + "/" + version + kProgram);
}

std::string OwnServer::used() const
{
    const std::string version = line(at(kUsed));

    return Version::parse(version) ? version : std::string();
}

std::string OwnServer::note(const std::string& version) const
{
    std::string why;

    return Fs::writeFileAtomic(at(kUsed), version + "\n", Fs::Access::Private, &why) ? std::string() : why;
}

bool OwnServer::due(const Carried& c) const
{
    const auto now = Version::parse(used());
    const auto next = Version::parse(c.version);

    return now && next && *now < *next && line(at(kFailed)) != c.version && Fs::existsAny(at("server.json"));
}

// Whole or not at all: it gets its name once everything is there.
std::string OwnServer::bring(const Carried& c, std::string* program) const
{
    std::string why;
    const std::string to = at(std::string(kPrograms) + "/" + c.version);
    const std::string part = to + ".part";

    if (!base::TrustedPath::makePrivateDir(at(kPrograms), 0700, &why))
    {
        return why;
    }

    Fs::removeTree(part);

    std::error_code ec;

    fs::copy(Fs::path(c.dir), Fs::path(part), fs::copy_options::recursive, ec);

    if (!ec)
    {
        Fs::removeTree(to);
        fs::rename(Fs::path(part), Fs::path(to), ec);
    }

    if (ec)
    {
        Fs::removeTree(part);
        return "The server's program could not be copied: " + ec.message();
    }

    if (program)
    {
        *program = programOf(c.version);
    }

    return {};
}

// The system starts a server that ended again and again, and each writes that it is ready: the same one has to be there
// for a while.
std::string OwnServer::run(const std::string& version, const std::atomic<bool>& stop)
{
    using Clock = std::chrono::steady_clock;
    const std::string ready = at(kReady);

    Fs::remove(ready);

    if (const std::string why = m_service->replace({ programOf(version), at("server.json"), at("server.log") });
        !why.empty())
    {
        return why;
    }

    const auto start = Clock::now();
    auto since = start;
    std::string seen;

    while (!stop && Clock::now() - start < m_patience.answer)
    {
        const std::string now = line(ready);

        if (now != seen || !now.starts_with(version + " "))
        {
            since = Clock::now();
        }
        else if (Clock::now() - since >= m_patience.stays)
        {
            return {};
        }

        seen = now;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    return stop ? "It was interrupted." : seen.empty() ? "It does not answer." : "It does not stay up.";
}

void OwnServer::tidy(const std::string& now, const std::string& before) const
{
    std::error_code ec;
    std::vector<std::string> old;

    for (fs::directory_iterator it(Fs::path(at(kPrograms)), ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = Fs::utf8(it->path().filename());
        if (it->is_directory(ec) && name != now && name != before)
        {
            old.push_back(Fs::utf8(it->path()));
        }
    }

    for (const std::string& dir : old)
    {
        Fs::removeTree(dir);
    }
}

// Interrupted anywhere, the next console finds the version before still noted, and does it again.
OwnServer::Outcome OwnServer::update(const Carried& c, const std::atomic<bool>& stop)
{
    const std::string before = used();

    if (const std::string why = bring(c, nullptr); !why.empty())
    {
        return { before, why };
    }

    std::string why = run(c.version, stop);

    if (why.empty())
    {
        why = note(c.version);
    }

    if (why.empty())
    {
        tidy(c.version, before);
        return { c.version, {} };
    }

    if (!stop)
    {
        Fs::writeFileAtomic(at(kFailed), c.version + "\n", Fs::Access::Private);
    }

    const std::string back = m_service->replace({ programOf(before), at("server.json"), at("server.log") });

    return { before, back.empty() ? why : why + " And the one before could not be started: " + back };
}

} // namespace updraft::fleet_setup
