#include "updraft/agent/CentralSettings.h"

#include "updraft/base/Fs.h"

#include <algorithm>

namespace updraft::agent {

using base::Fs;
using base::Json;

namespace {
constexpr std::size_t kMaxFile = 1 << 20;
constexpr const char *kNotReached = "the agent did not reach the fleet server with them";
SettingsKeeper read(const std::string &file) { return SettingsKeeper::parse(Fs::readFile(file, kMaxFile).value_or("")); }
bool write(const std::string &file, const SettingsKeeper &k) { return Fs::writeFileAtomic(file, k.dump(), Fs::Access::Private); }
}

std::optional<AgentConfig> CentralSettings::load(const std::string &configFile, std::string *err, const Log &log, bool starting, const std::string &hardware)
{
    std::string why;
    const auto text = Fs::readFile(configFile, kMaxOwn, &why);
    if (!text) { *err = "cannot read " + configFile + ": " + why; return std::nullopt; }
    auto own = AgentConfig::fromJson(*text, &why);
    if (!own) { *err = configFile + ": " + why; return std::nullopt; }
    own->file = Fs::absolutePath(configFile);
    own->own = *text;
    MachineCopy::settle(&*own, starting, log, hardware);   // first: a copy does not take over the original's settings
    const std::string file = fileOf(*own);
    if (!Fs::existsAny(file)) return own;

    auto keeper = read(file);
    if (starting && keeper.started()) log("error", "the fleet's new settings were undone: " + std::string(kNotReached));
    const Json mine = *Json::parse(*text);
    auto both = AgentConfig::fromJson(keeper.over(mine).dump(), &why);
    if (!both && keeper.undo(why)) {      // agent.json was changed since, or this is another version of the agent
        log("error", "the fleet's new settings were undone: " + why);
        both = AgentConfig::fromJson(keeper.over(mine).dump(), &why);
    }
    if (starting && !write(file, keeper)) log("error", "cannot write " + file);
    if (!both) { log("error", "the fleet's settings are not used, only those of this machine: " + why); return own; }
    both->file = own->file;
    both->machineId = own->machineId;
    both->own = *text;
    return both;
}

CentralSettings::CentralSettings(const AgentConfig &c, Log log) : m_file(fileOf(c)), m_log(std::move(log))
{
    if (c.own.empty()) return;
    m_own = Json::parse(c.own).value_or(Json());
    std::string checked;
    m_locks = SettingsKeeper::locksOf(m_own, &checked);
    m_keeper = read(m_file);
}

bool CentralSettings::save() const
{
    if (write(m_file, m_keeper)) return true;
    m_log("error", "cannot write " + m_file);
    return false;
}

bool CentralSettings::take(const Json &files, const Trust &trust, const std::string &machine, base::TimePoint now)
{
    if (!on() || !files.isArray() || files.size() > SettingsSchema::parts().size()) return false;
    const SettingsKeeper before = m_keeper;
    bool news = false, restart = false;
    for (const Json &one : files.array()) {
        std::string why;
        const auto f = SettingsFile::open(one["file"].asString(), one["signature"].asString(), trust, machine, now, &why);
        if (!f) { m_log("warn", "ignored settings from the fleet server: " + why); continue; }   // whose they are is unknown: nothing to refuse
        SettingsKeeper with = m_keeper;
        if (!with.offer(*f)) continue;
        if (!AgentConfig::fromJson(with.over(m_own).dump(), &why)) {
            m_log("warn", "the fleet's settings can't be used here: " + why);
            m_keeper.refuse(*f, why);
            save();
            continue;
        }
        m_keeper = std::move(with);
        news = true;
        restart = restart || f->part != SettingsSchema::Part::Software;
    }
    if (!news) return false;
    if (save()) return restart;
    m_keeper = before;
    return false;
}

bool CentralSettings::declined(const std::string &package) const
{
    const auto all = m_keeper.declined();
    return std::find(all.begin(), all.end(), package) != all.end();
}

void CentralSettings::reached()
{
    if (!m_keeper.onTrial()) return;
    m_keeper.reached();
    save();
}

bool CentralSettings::giveUp()
{
    if (!m_keeper.undo(kNotReached)) return false;
    m_log("error", "the fleet's new settings were undone: " + std::string(kNotReached));
    return save();
}

} // namespace updraft::agent
