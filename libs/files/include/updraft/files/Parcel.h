// +--------------------------------------------------------------------------------------------------+
// | File:        Parcel.h                                                                            |
// | Description: Files on their way over somebody who must not read them: a list of them, then the   |
// |              bytes of each with a word on how that went, all cut into chunks that are locked one |
// |              by one.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"
#include "updraft/files/Item.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::files
{

// Files on their way over somebody who must not read them: a list of them, then the bytes of each with a word on how
// that went, all cut into chunks that are locked one by one. Each chunk has a key of its own, worked out from the
// parcel's, its place and the size of the whole, so none can be changed, moved or left out. Every chunk but the last
// has the same size: one can begin anywhere.
class UPDRAFT_FILES_EXPORT Parcel
{
public:
    static constexpr std::size_t kPlain = 64 * 1024;
    static constexpr std::size_t kLocked = kPlain + 40;
    static constexpr std::size_t kKey = 32;
    static constexpr std::size_t kMaxList = 32 * 1024 * 1024;

    // Where something is: in the list, or so far into an item. At the end of an item's bytes stands how it went.
    struct Spot
    {
        bool list = false;
        std::size_t item = 0;
        std::uint64_t at = 0;
    };

    static Parcel pack(std::vector<Item> items);
    // From its beginning, as far as it is there: nothing and no reason, more of it is needed.
    static std::optional<Parcel> unpack(std::string_view begin, std::string* why);

    const std::vector<Item>& items() const { return m_items; }

    const std::string& list() const { return m_list; } // what it begins with

    std::uint64_t plain() const { return m_starts.back(); }

    std::uint64_t locked() const { return lockedOf(plain()); }

    std::uint64_t start(std::size_t item) const { return m_starts[item]; }

    Spot spot(std::uint64_t plain) const;

    static std::uint64_t chunks(std::uint64_t locked) { return (locked + kLocked - 1) / kLocked; }

    static bool possible(std::uint64_t locked); // whether a whole one can have this size
    static std::string lock(std::string_view plain, std::uint64_t chunk, std::uint64_t locked, std::string_view key);
    static std::optional<std::string> unlock(std::string_view box, std::uint64_t chunk, std::uint64_t locked,
                                             std::string_view key);

    static char mark(const std::string& code); // how an item went, as one byte
    static std::string codeOf(char mark);

private:
    static std::string number(std::uint64_t n);

    Parcel(std::vector<Item> items, std::string list);

    static std::uint64_t lockedOf(std::uint64_t plain);
    static std::string chunkKey(std::uint64_t chunk, std::uint64_t locked, std::string_view key);

    std::vector<Item> m_items;
    std::string m_list;
    std::vector<std::uint64_t> m_starts; // of each item, and the end
};

} // namespace updraft::files
