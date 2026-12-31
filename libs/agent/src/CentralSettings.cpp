#include "updraft/agent/CentralSettings.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"

#include <algorithm>

namespace updraft::agent
{

using base::Fs;
using base::Json;

namespace
{

constexpr std::size_t kMaxFile = 1 << 20;
constexpr const char* kNotReached = "the agent did not reach the fleet server with them";

}

SettingsKeeper CentralSettings::kept(const std::string& file)
{
    return SettingsKeeper::parse(Fs::readFile(file, kMaxFile).value_or(""));
}

// The GitHub token in it is for this agent alone. It goes on with a file it can't close: an agent that doesn't start
// updates nothing.
void CentralSettings::keepToken(const AgentConfig& c, const CentralSettings::Log& log)
{
    if (c.github.token.empty() || base::TrustedPath::isPrivate(c.file))
    {
        return;
    }

    std::string why;
    if (base::TrustedPath::restrictToOwner(c.file, &why))
    {
        log("info", c.file + " holds a github_token: other people can no longer read it");
    }
    else
    {
        log("error", c.file + " holds a github_token and other people can read it (chmod 600): " + why);
    }
}

bool CentralSettings::write(const std::string& file, const SettingsKeeper& k)
{
    return Fs::writeFileAtomic(file, k.dump(), Fs::Access::Private);
}

std::optional<AgentConfig> CentralSettings::load(const std::string& configFile, std::string* err, const Log& log,
                                                 bool starting, const std::string& hardware)
{
    return read(configFile, err, log, starting, starting, hardware);
}

std::optional<AgentConfig> CentralSettings::read(const std::string& configFile, std::string* err, const Log& log,
                                                 bool starting, bool counts, const std::string& hardware)
{
    std::string why;
    const auto text = Fs::readFile(configFile, kMaxOwn, &why);

    if (!text)
    {
        *err = "cannot read " + configFile + ": " + why;

        return std::nullopt;
    }

    auto own = AgentConfig::fromJson(*text, &why);

    if (!own)
    {
        *err = configFile + ": " + why;

        return std::nullopt;
    }

    own->file = Fs::absolutePath(configFile);
    own->own = *text;

    if (starting)
    {
        keepToken(*own, log);
    }

    MachineCopy::settle(&*own, starting, log, hardware); // first: a copy does not take over the original's settings

    const std::string file = fileOf(*own);

    if (!Fs::existsAny(file))
    {
        return own;
    }

    auto keeper = kept(file);

    if (counts && keeper.started())
    {
        log("error", "the fleet's new settings were undone: " + std::string(kNotReached));
    }

    const Json mine = *Json::parse(*text);
    auto both = AgentConfig::fromJson(keeper.over(mine).dump(), &why);

    if (!both && keeper.undo(why))
    {
        // agent.json was changed since, or this is another version of the agent
        log("error", "the fleet's new settings were undone: " + why);
        both = AgentConfig::fromJson(keeper.over(mine).dump(), &why);
    }

    if (starting && !write(file, keeper))
    {
        log("error", "cannot write " + file);
    }

    if (!both)
    {
        log("error", "the fleet's settings are not used, only those of this machine: " + why);
        return own;
    }

    both->file = own->file;
    both->machineId = own->machineId;
    both->own = *text;
    return both;
}

CentralSettings::CentralSettings(const AgentConfig& c, Log log)
    : m_file(fileOf(c)),
      m_log(std::move(log))
{
    if (c.own.empty())
    {
        return;
    }

    m_own = Json::parse(c.own).value_or(Json());

    std::string checked;

    m_locks = SettingsKeeper::locksOf(m_own, &checked);
    m_keeper = kept(m_file);
}

bool CentralSettings::save() const
{
    if (write(m_file, m_keeper))
    {
        return true;
    }

    m_log("error", "cannot write " + m_file);
    return false;
}

bool CentralSettings::take(const Json& files, const Trust& trust, const std::string& machine, base::TimePoint now)
{
    if (!on())
    {
        return false;
    }

    const SettingsKeeper before = m_keeper;

    const auto works = [this](const SettingsKeeper& with, std::string* why)
    {
        return AgentConfig::fromJson(with.over(m_own).dump(), why).has_value();
    };

    const auto taken = m_keeper.take(files, trust, machine, now, works);

    for (const std::string& text : taken.trouble)
    {
        m_log("warn", text);
    }

    if (m_keeper.dump() == before.dump() || save())
    {
        return taken.restart;
    }

    m_keeper = before;
    return false;
}

bool CentralSettings::denied(const std::string& package) const
{
    const auto all = m_keeper.denied();

    return std::ranges::find(all, package) != all.end();
}

void CentralSettings::reached()
{
    if (!m_keeper.onTrial())
    {
        return;
    }

    m_keeper.reached();
    save();
}

bool CentralSettings::giveUp()
{
    if (!m_keeper.undo(kNotReached))
    {
        return false;
    }

    m_log("error", "the fleet's new settings were undone: " + std::string(kNotReached));
    return save();
}

std::string CentralSettings::fileOf(const AgentConfig& c)
{
    return c.stateDir + kFile;
}

std::optional<AgentConfig> CentralSettings::again(const std::string& configFile, std::string* err, const Log& log)
{
    return read(configFile, err, log, true, false, MachineCopy::hardware());
}

} // namespace updraft::agent
