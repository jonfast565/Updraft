// +--------------------------------------------------------------------------------------------------+
// | File:        StuffItWriter.h                                                                     |
// | Description: Writes a StuffIt archive (.sit) in the oldest layout, which every StuffIt Expander  |
// |              opens: files with both of their forks, in folders, stored as they are.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// Writes a StuffIt archive (.sit) in the oldest layout, which every StuffIt Expander opens: files with both of their
// forks, in folders, stored as they are.
class UPDRAFT_STUFFIT_EXPORT StuffItWriter
{
public:
    using Sink = std::function<bool(std::string_view)>; // false to stop

    // One half of a Mac file. Its bytes are asked for twice: what they add up to stands before them.
    struct Fork
    {
        std::uint32_t size = 0;
        std::function<std::string(const Sink&)> read; // "" or why not
    };

    // A file, or a folder with what is in it.
    struct Item
    {
        std::string name; // UTF-8, as a Mac shows it
        bool folder = false;
        std::vector<Item> items;
        std::uint32_t type = 0x3f3f3f3f; // '????': nobody knows
        std::uint32_t creator = 0x3f3f3f3f;
        std::uint16_t finderFlags = 0;
        std::uint32_t modified = 0; // seconds since 1904
        Fork resource;
        Fork data;
    };

    explicit StuffItWriter(Sink to)
        : m_to(std::move(to))
    {}

    std::string write(const std::vector<Item>& items); // "" or why not

    static constexpr std::size_t kLongestName = 31; // of the Finder's

private:
    static std::uint64_t sizeOf(const std::vector<Item>& items);
    static std::string checkName(const std::string& name, std::string* old);
    static std::string sum(const Fork& fork, std::uint16_t* crc);
    static std::string header(unsigned kind, const std::string& name, const Item& item, std::uint16_t resource,
                              std::uint16_t data);
    static std::string big(std::uint32_t value, int bytes);

    std::string writeAll(const std::vector<Item>& items, int depth);
    std::string writeFile(const Item& item, const std::string& name);
    std::string copy(const Fork& fork);
    std::string put(std::string_view bytes);

    Sink m_to;
};

} // namespace updraft::legacy
