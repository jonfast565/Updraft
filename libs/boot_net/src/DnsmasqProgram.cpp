#include "updraft/boot_net/DnsmasqProgram.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/boot_net/MachO.h"

#include <algorithm>
#include <filesystem>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::boot_net
{

using base::Fs;
namespace fs = std::filesystem;

namespace
{

constexpr std::size_t kMaxProgram = 32 * 1024 * 1024;

bool runsAsRoot()
{
#ifdef _WIN32
    return false;
#else
    return ::geteuid() == 0;
#endif
}

DnsmasqProgram::Places here()
{
    DnsmasqProgram::Places p;
    p.root = runsAsRoot();
    return p;
}

} // namespace

DnsmasqProgram::DnsmasqProgram()
    : DnsmasqProgram(here())
{}

bool DnsmasqProgram::Places::changeable(const std::string& path) const
{
    return !(safe ? safe(path) : base::TrustedPath::onlyAdministratorsChange(path));
}

std::string DnsmasqProgram::find(const std::string& named) const
{
    if (!named.empty())
    {
        return Fs::existsAny(named) ? named : std::string();
    }

    std::vector<std::string> all = m_places.system;
    all.push_back(copyPath());
    all.insert(all.end(), m_places.others.begin(), m_places.others.end());
    const auto it = std::find_if(all.begin(), all.end(),
                                 [this](const std::string& p)
                                 {
                                     return Fs::existsAny(p) && (!m_places.root || !m_places.changeable(p));
                                 });
    return it == all.end() ? std::string() : *it;
}

std::string DnsmasqProgram::warning(const std::string& named) const
{
    const std::string program = find(named);

    if (program.empty() || !m_places.root)
    {
        return {};
    }

    if (m_places.changeable(program))
    {
        return program + " runs as root, and people who are no administrators can change it";
    }

    if (program == copyPath() && copy() == Copy::Older)
    {
        return "the protected dnsmasq is older than the one it was made from";
    }

    return {};
}

std::string DnsmasqProgram::Candidate::described() const
{
    std::error_code ec;
    const fs::path real = fs::canonical(Fs::path(path), ec);
    return (ec ? path : Fs::utf8(real)) + "\n  " + std::to_string(bytes.size()) + " bytes, SHA-256 " + sha256 + "\n";
}

DnsmasqProgram::Copy DnsmasqProgram::copy() const
{
    if (!Fs::existsAny(copyPath()))
    {
        return Copy::None;
    }

    const auto record = base::Json::parse(Fs::readRegular(recordPath(), 64 * 1024).value_or(std::string()));

    if (!record || !record->isObject())
    {
        return Copy::SourceGone;
    }

    const auto now = Fs::readRegular((*record)["from"].asString(), kMaxProgram);

    if (!now)
    {
        return Copy::SourceGone;
    }

    return base::Crypto::sha256Hex(*now) == (*record)["sha256"].asString() ? Copy::Fresh : Copy::Older;
}

std::optional<DnsmasqProgram::Candidate> DnsmasqProgram::candidate(const std::string& from, std::string* why) const
{
    const auto fail = [&](const std::string& m)
    {
        if (why)
        {
            *why = m;
        }

        return std::nullopt;
    };

    std::string path = from;

    for (const std::string& p : m_places.others)
    {
        if (path.empty() && Fs::existsAny(p))
        {
            path = p;
        }
    }

    if (path.empty())
    {
        return fail("dnsmasq is not installed (brew install dnsmasq)");
    }

    std::string err;
    auto bytes = Fs::readRegular(path, kMaxProgram, &err);

    if (!bytes)
    {
        return fail("cannot read " + path + ": " + err);
    }

    const std::string foreign = MachO::foreign(*bytes);
    if (!foreign.empty())
    {
        return fail(path + " can't be copied: " + foreign);
    }

    std::string sum = base::Crypto::sha256Hex(*bytes);
    return Candidate
    {
        path,
        std::move(sum),
        std::move(*bytes)
    };
}

bool DnsmasqProgram::keep(const Candidate& c, std::string* why) const
{
    const auto fail = [&](const std::string& m)
    {
        if (why)
        {
            *why = m;
        }

        return false;
    };

    std::string err;

    if (!Fs::makeDirs(m_places.folder, &err))
    {
        return fail("cannot make " + m_places.folder + ": " + err);
    }

    base::TrustedPath::shareReadOnly(m_places.folder, nullptr);

    if (m_places.changeable(m_places.folder))
    {
        return fail(m_places.folder + " can be changed by people who are no administrators");
    }

    base::Json record = base::Json::Object();
    record.set("from", c.path).set("sha256", c.sha256);

    // A running dnsmasq keeps the file it was started from: the new one takes its place under the same name.
    if (!Fs::writeFileAtomic(copyPath(), c.bytes, Fs::Access::Private, &err) ||
        !Fs::writeFileAtomic(recordPath(), record.dump(), Fs::Access::KeepOrShared, &err))
    {
        return fail("cannot write to " + m_places.folder + ": " + err);
    }

    base::TrustedPath::shareReadOnly(recordPath(), nullptr);
    std::error_code ec;
    fs::permissions(Fs::path(copyPath()), fs::perms(0755), fs::perm_options::replace, ec);
    return !ec || fail("cannot make " + copyPath() + " a program");
}

bool DnsmasqProgram::forget() const
{
    return Fs::removeTree(m_places.folder);
}

} // namespace updraft::boot_net
