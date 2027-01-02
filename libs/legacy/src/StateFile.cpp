#include "updraft/legacy/StateFile.h"

#include "updraft/legacy/Files.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

StateFile::StateFile(Host& host, std::string folder)
    : m_host(host),
      m_folder(std::move(folder))
{}

std::string StateFile::path(std::string_view name) const
{
    return m_host.paths().join(m_folder, name);
}

// state.new is only read when the machine stopped between the two renames, so state.jsn is gone: it was complete by
// then.
std::optional<State> StateFile::load(std::string* why) const
{
    bool any = false;
    std::string damage;

    for (const char* name : { "state.jsn", "state.new", "state.bak" })
    {
        if (!Files::exists(m_host, path(name)))
        {
            continue;
        }

        any = true;

        std::string error;

        const auto bytes = Files::read(m_host, path(name), State::kMaxBytes, &error);
        if (auto state = bytes ? State::fromJson(*bytes, &error) : std::nullopt)
        {
            m_mark = mark(*bytes);
            return state;
        }

        damage = path(name) + ": " + error;
    }

    if (!any)
    {
        return State{};
    }

    *why = "The record of earlier updates is damaged (" + damage + ")";

    return std::nullopt;
}

bool StateFile::save(const State& state, std::string* why) const
{
    const std::string current = path("state.jsn");
    const std::string next = path("state.new");
    const std::string backup = path("state.bak");
    const std::string json = state.toJson();

    if (!State::fromJson(json, why))
    {
        return false; // what could not be read again never replaces what can
    }

    m_host.remove(next); // one from before may be open to others

    if (!Files::writePrivate(m_host, next, json, why))
    {
        return false;
    }

    if (Files::exists(m_host, current))
    {
        m_host.remove(backup);

        if (!m_host.rename(current, backup))
        {
            *why = "cannot write " + backup;

            return false;
        }
    }

    if (!m_host.rename(next, current))
    {
        *why = "cannot write " + current;

        return false;
    }

    m_mark = mark(json);
    return true;
}

bool StateFile::isCurrent() const
{
    std::string why;
    const auto bytes = Files::read(m_host, path("state.jsn"), State::kMaxBytes, &why);

    return bytes && mark(*bytes) == m_mark;
}

} // namespace updraft::legacy
