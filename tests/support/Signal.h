// +--------------------------------------------------------------------------------------------------+
// | File:        Signal.h                                                                            |
// | Description: A list of callbacks called together, standing in for a Qt signal.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <map>

namespace updraft::test
{

template <class... A>
class Signal
{
public:
    using Slot = std::function<void(const A&...)>;

    int connect(Slot slot)
    {
        m_slots.emplace(++m_next, std::move(slot));
        return m_next;
    }

    void disconnect(int id) { m_slots.erase(id); }

    void operator()(const A&... args) const
    {
        const auto copy = m_slots; // a slot may disconnect itself
        for (const auto& [id, slot] : copy)
        {
            slot(args...);
        }
    }

private:
    std::map<int, Slot> m_slots;
    int m_next = 0;
};

} // namespace updraft::test
