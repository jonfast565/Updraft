// +--------------------------------------------------------------------------------------------------+
// | File:        Look.h                                                                              |
// | Description: What somebody wants to see of a folder, and in which order.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::files
{

// What somebody wants to see of a folder, and in which order. The whole of it stays on the machine, which shows a page
// of it at a time: a folder can hold a million names.
struct Look
{
    enum class Order : std::uint8_t
    {
        Name,
        Size,
        Changed,
        Kind,
        Found // as they came: what a search finds later stands at the end
    };

    static constexpr std::size_t kText = 200;

    std::string folder; // "" = where looking around begins
    std::string text;   // only names with this in them
    Order order = Order::Name;
    bool down = false;
    bool hidden = true;   // these, too
    bool folders = false; // nothing else
    bool found = false;   // not the folder: what the last search found (`folders`: the one for these)

    bool operator==(const Look&) const = default;
};

} // namespace updraft::files
