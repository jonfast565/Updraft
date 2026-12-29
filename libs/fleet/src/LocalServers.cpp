#include "updraft/fleet/LocalServers.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Elevated.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <filesystem>

namespace updraft::fleet
{

using base::AppPaths;
using base::Fs;
using base::Json;
using base::TrustedPath;

LocalServers::LocalServers(Places places)
    : m_places(std::move(places))
{}

LocalServers LocalServers::system()
{
    const std::string user = AppPaths::userDataHome() + "/updraft-fleet/servers";
    const std::string computer = AppPaths::stateDir(AppPaths::Scope::System) + "/servers";

    return base::Elevated::isElevated() ? LocalServers({ computer, { user }, true })
                                        : LocalServers({ user, { computer }, false });
}

std::string LocalServers::address(const std::string& bind, int port, const std::string& name)
{
    const std::string at = ":" + std::to_string(port);

    if (!name.empty())
    {
        return "https://" + name + at;
    }

    const bool isHere = bind == "127.0.0.1" || bind == "0.0.0.0" || bind == "localhost";

    return isHere ? "http://127.0.0.1" + at : std::string(); // plain HTTP is for this computer only
}

std::string LocalServers::ownFile() const
{
    return m_places.own + "/" + std::to_string(base::Process::currentPid()) + ".json";
}

std::vector<std::string> LocalServers::files(const std::string& folder)
{
    constexpr std::size_t kMost = 100;
    std::vector<std::string> found;

    std::error_code error;
    for (std::filesystem::directory_iterator at(Fs::path(folder), error), end; !error && at != end; at.increment(error))
    {
        if (at->path().extension() == ".json" && found.size() < kMost)
        {
            found.push_back(Fs::utf8(at->path()));
        }
    }

    return found;
}

std::string LocalServers::prepare() const
{
    std::string why;

    if (!m_places.isShared)
    {
        return TrustedPath::makePrivateDir(m_places.own, 0700, &why) ? std::string() : why;
    }

    return Fs::makeDirs(m_places.own, &why) && TrustedPath::shareReadOnly(m_places.own, &why) ? std::string() : why;
}

std::string LocalServers::note(const std::string& url) const
{
    if (std::string why = prepare(); !why.empty())
    {
        return why;
    }

    // One that was killed could not take its note back.
    for (const std::string& file : files(m_places.own))
    {
        if (!read(file))
        {
            Fs::remove(file);
        }
    }

    Json json;

    json.set("format", 1).set("url", url).set("process", base::Process::currentPid());
    json.set("since", base::Time::toIso(base::Time::now(), true));

    std::string why;
    const auto access = m_places.isShared ? Fs::Access::KeepOrShared : Fs::Access::Private;

    return Fs::writeFileAtomic(ownFile(), json.dump(), access, &why) ? std::string() : why;
}

void LocalServers::forget() const
{
    Fs::remove(ownFile());
}

std::optional<LocalServers::Note> LocalServers::read(const std::string& file)
{
    constexpr std::size_t kMaxBytes = 4096;

    if (!TrustedPath::isTrusted(file, nullptr))
    {
        return std::nullopt;
    }

    const auto text = Fs::readRegular(file, kMaxBytes);
    const auto json = text ? Json::parse(*text) : std::nullopt;

    if (!json || (*json)["format"].asInt() != 1 || !base::Process::isAlive((*json)["process"].asInt()))
    {
        return std::nullopt;
    }

    const auto url = base::Url::parse((*json)["url"].asString());

    const bool isWeb = url && (url->scheme() == "http" || url->scheme() == "https");
    if (!isWeb || url->host().empty() || !url->userInfo().empty())
    {
        return std::nullopt;
    }

    return Note
    {
        url->toString(),
        (*json)["since"].asString()
    };
}

std::vector<std::string> LocalServers::running() const
{
    std::vector<std::string> folders = m_places.others;
    std::vector<Note> notes;

    folders.insert(folders.begin(), m_places.own);

    for (const std::string& folder : folders)
    {
        if (!TrustedPath::isTrusted(folder, nullptr))
        {
            continue;
        }

        for (const std::string& file : files(folder))
        {
            if (auto note = read(file))
            {
                notes.push_back(std::move(*note));
            }
        }
    }

    std::ranges::stable_sort(notes, std::ranges::greater{}, &Note::since);

    std::vector<std::string> urls;

    for (const Note& note : notes)
    {
        urls.push_back(note.url);
    }

    return urls;
}

} // namespace updraft::fleet
