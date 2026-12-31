#include "updraft/agent_install/PendingRelease.h"

#include "updraft/machine_care/StoredValues.h"

namespace updraft::agent
{

PendingRelease PendingRelease::parse(std::string_view stored)
{
    PendingRelease release;
    base::Json::ParseOptions opt;
    opt.refuseDuplicateKeys = false; // as QJsonDocument read it: the last one wins

    if (auto parsed = base::Json::parse(stored, nullptr, opt); parsed && parsed->isObject())
    {
        release.m_o = std::move(*parsed);
    }

    return release;
}

PendingRelease PendingRelease::load(const StateDb& db, const std::string& product)
{
    return parse(db.setting("pending." + product));
}

bool PendingRelease::save(StateDb& db, const std::string& product, const PendingRelease& p)
{
    return db.setSetting("pending." + product, p.stored());
}

std::optional<base::TimePoint> PendingRelease::time(std::string_view key) const
{
    return StoredValues::time(text(key));
}

PendingRelease& PendingRelease::set(std::string_view key, base::Json v)
{
    m_o.set(key, std::move(v));
    return *this;
}

PendingRelease& PendingRelease::setTime(std::string_view key, base::TimePoint t)
{
    return set(key, StoredValues::localTimeText(t));
}

PendingRelease& PendingRelease::erase(std::string_view key)
{
    m_o.erase(key);
    return *this;
}

} // namespace updraft::agent
