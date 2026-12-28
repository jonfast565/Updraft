#include "updraft/legacy/InstallerBox.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Sha256.h"
#include "updraft/legacy/Progress.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace updraft::legacy
{

using base::Json;

namespace
{

constexpr std::string_view kMark = "UPDRAFT-BOX-1\n";
constexpr std::size_t kDigits = 8;

}

std::string InstallerBox::open()
{
    const std::string end = tail();

    if (end.empty())
    {
        return "Cannot read " + m_file;
    }

    return readList(end) ? std::string() : kDamaged;
}

// Streams have no way to skip, so the file is read to its end.
std::string InstallerBox::tail() const
{
    const auto in = m_host.open(m_file, false);
    std::string last;

    std::vector<char> block(32 * 1024);
    for (std::ptrdiff_t n = 0; in && (n = in->read(block.data(), block.size())) != 0;)
    {
        if (n < 0)
        {
            return {};
        }

        last.append(block.data(), std::size_t(n));

        if (last.size() > kTail)
        {
            last.erase(0, last.size() - kTail);
        }
    }

    return last;
}

bool InstallerBox::readList(const std::string& tail)
{
    const std::size_t fixed = kMark.size() + kDigits;

    if (tail.size() < fixed || std::string_view(tail).substr(tail.size() - kMark.size()) != kMark)
    {
        return false;
    }

    const std::size_t length = std::size_t(std::atoi(tail.substr(tail.size() - fixed, kDigits).c_str()));

    if (length == 0 || length > tail.size() - fixed)
    {
        return false;
    }

    const auto list = Json::parse(tail.substr(tail.size() - fixed - length, length));

    if (!list || (*list)["version"].asString().empty())
    {
        return false;
    }

    m_version = (*list)["version"].asString();
    m_parts.clear();

    for (const Json& p : (*list)["parts"].array())
    {
        m_parts.push_back({ p["platform"].asString(), p["size"].integer().value_or(0), p["sha256"].asString() });
    }

    const auto usable = [](const Part& p) // a 68K Mac has the program in the resource fork: then it is empty here
    {
        return (p.size > 0 || (p.size == 0 && p.platform.empty())) && p.sha256.size() == 64;
    };

    return m_parts.size() > 1 && m_parts.front().platform.empty() &&
           std::all_of(m_parts.begin(), m_parts.end(), usable);
}

bool InstallerBox::has(const std::string& platform) const
{
    const auto isIt = [&platform](const Part& p)
    {
        return p.platform == platform;
    };

    return !platform.empty() && std::any_of(m_parts.begin(), m_parts.end(), isIt);
}

bool InstallerBox::readPart(Stream& in, const Part& part, Stream* out) const
{
    base::Sha256 hash;

    std::vector<char> block(32 * 1024);
    for (std::int64_t left = part.size; left > 0;)
    {
        const std::ptrdiff_t n = in.read(block.data(), std::size_t(std::min(left, std::int64_t(block.size()))));

        if (n <= 0 || (out && !out->write(block.data(), std::size_t(n))))
        {
            return false;
        }

        hash.add(std::string_view(block.data(), std::size_t(n)));
        left -= n;
    }

    return base::Crypto::toHex(hash.finish()) == part.sha256;
}

// Everything before the package is checked with it, the program first.
std::string InstallerBox::take(const std::string& platform, const std::string& to) const
{
    std::int64_t size = 0;

    for (const Part& p : m_parts)
    {
        size += p.size;

        if (p.platform == platform)
        {
            break;
        }
    }

    const auto in = Progress::counted(m_host, m_host.open(m_file, false), size);
    for (const Part& p : m_parts)
    {
        const bool wanted = p.platform == platform;
        const auto out = wanted ? m_host.open(to, true) : nullptr;

        if (wanted && !out)
        {
            return "Cannot write " + to;
        }

        const bool good = in && readPart(*in, p, out.get());

        if (out && !out->finish() && good)
        {
            m_host.remove(to);
            return "Cannot write " + to + " (is the disk full?)";
        }

        if (!good)
        {
            m_host.remove(to);
            return kDamaged;
        }

        if (wanted)
        {
            return {};
        }
    }

    return "This installer has nothing for this system";
}

} // namespace updraft::legacy
