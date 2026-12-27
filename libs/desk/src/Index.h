// +--------------------------------------------------------------------------------------------------+
// | File:        Index.h                                                                             |
// | Description: Which tile is where, on the side that decides it.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Image.h"
#include "updraft/desk/Rect.h"

#include <cstddef>
#include <cstring>
#include <list>
#include <optional>
#include <unordered_map>

namespace updraft::desk
{

// Which tile is where, on the side that decides it. The one not used for the longest time makes room.
class Index
{
public:
    static constexpr std::size_t kSlots = 3072; // 48 MB on each side when all are in use

public:
    static std::uint64_t hash(const Image& i, const Rect& t);

    std::optional<std::size_t> find(std::uint64_t h);

    std::size_t add(std::uint64_t h);

    void clear()
    {
        m_order.clear();
        m_places.clear();
    }

private:
    struct Entry
    {
        std::uint64_t hash;
        std::size_t slot;
    };

    std::list<Entry> m_order;
    std::unordered_map<std::uint64_t, std::list<Entry>::iterator> m_places;
};

} // namespace updraft::desk
