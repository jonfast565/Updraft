#include "updraft/agent/SoftwareIcons.h"

#include "updraft/base/Fs.h"
#include "updraft/model/SoftwareIcon.h"

#include <algorithm>
#include <filesystem>
#include <vector>

namespace updraft::agent
{

namespace fs = std::filesystem;
using base::Fs;

SoftwareIcons::SoftwareIcons(std::string folder, const std::string& beside, Fetch fetch, Came came)
    : m_folder(std::move(folder)),
      m_beside(beside.substr(0, beside.rfind('/') + 1)),
      m_fetch(std::move(fetch)),
      m_came(std::move(came))
{}

std::string SoftwareIcons::file(const std::string& hash) const
{
    return m_folder + "/" + hash + ".png";
}

SoftwareIcons::Answer SoftwareIcons::get(const std::string& hash, base::TimePoint now)
{
    m_now = now;

    if (const auto kept = Fs::readFile(file(hash), SoftwareIcon::kMaxPng))
    {
        if (SoftwareIcon::is(*kept, hash, false))
        {
            return { *kept, false };
        }

        Fs::remove(file(hash)); // damaged: it comes again
    }

    if (const auto it = m_failed.find(hash); it != m_failed.end())
    {
        if (now >= it->second && now - it->second < kAgain)
        {
            return {};
        }

        m_failed.erase(it);
    }

    if (!m_running.contains(hash) && std::ranges::find(m_waiting, hash) == m_waiting.end())
    {
        m_waiting.push_back(hash);
    }

    pump();
    return { {}, true };
}

void SoftwareIcons::pump()
{
    while (!m_waiting.empty() && m_running.size() < std::size_t(kAtOnce))
    {
        const std::string hash = m_waiting.front();
        m_waiting.pop_front();
        m_running.insert(hash);
        m_fetch(m_beside + SoftwareIcon::place(hash, false),
                [this, hash, alive = std::weak_ptr<bool>(m_alive)](base::Result<FetchedFile> f)
                {
                    if (!alive.expired())
                    {
                        fetched(hash, f);
                    }
                });
    }
}

void SoftwareIcons::fetched(const std::string& hash, const base::Result<FetchedFile>& f)
{
    m_running.erase(hash);
    const bool ok = f && SoftwareIcon::is(f->bytes, hash, false) && Fs::makeDirs(m_folder) &&
                    Fs::writeFileAtomic(file(hash), f->bytes);

    if (ok)
    {
        makeRoom();
    }
    else
    {
        m_failed[hash] = m_now;
    }

    m_came(hash, ok);
    pump();
}

void SoftwareIcons::keepOnly(const std::set<std::string>& named)
{
    std::erase_if(m_failed,
                  [&](const auto& f)
                  {
                      return !named.contains(f.first);
                  });
    std::erase_if(m_waiting,
                  [&](const std::string& hash)
                  {
                      return !named.contains(hash);
                  });
    std::error_code ec;
    std::vector<fs::path> gone;

    for (fs::directory_iterator it(Fs::path(m_folder), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!named.contains(Fs::utf8(it->path().stem())))
        {
            gone.push_back(it->path());
        }
    }

    for (const fs::path& p : gone)
    {
        Fs::remove(Fs::utf8(p));
    }
}

void SoftwareIcons::makeRoom() const
{
    struct Kept
    {
        fs::file_time_type when;
        std::uintmax_t bytes;
        fs::path path;
    };

    std::vector<Kept> all;
    std::uintmax_t sum = 0;

    std::error_code ec;
    for (fs::directory_iterator it(Fs::path(m_folder), ec), end; !ec && it != end; it.increment(ec))
    {
        std::error_code gone;

        const Kept k
        {
            it->last_write_time(gone),
            it->file_size(gone),
            it->path()
        };

        if (gone)
        {
            continue;
        }

        sum += k.bytes;
        all.push_back(k);
    }

    if (sum <= kMost)
    {
        return;
    }

    std::ranges::sort(all, {}, &Kept::when);

    for (const Kept& k : all)
    {
        if (sum <= kMost)
        {
            return;
        }

        if (Fs::remove(Fs::utf8(k.path)))
        {
            sum -= k.bytes;
        }
    }
}

} // namespace updraft::agent
