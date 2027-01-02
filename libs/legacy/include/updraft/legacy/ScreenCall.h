// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenCall.h                                                                        |
// | Description: One question or answer between the client and its helper in the session of whoever  |
// |              is signed in: what it is about, and a text.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/stuffit/Stream.h"

#include <cstddef>
#include <optional>
#include <string>

namespace updraft::legacy
{

// One question or answer between the client and its helper in the session of whoever is signed in: what it is about,
// and a text. Each question gets one answer. The line is a pair of sockets between the two and nobody else.
struct UPDRAFT_LEGACY_EXPORT ScreenCall
{
    enum class About : char
    {
        Problem = 'p',
        Ask = 'a',
        Show = 'b',
        Hide = 'h',
        Idle = 'i',
        Shape = 's',
        Rows = 'r',
        Input = 'e'
    };

    static constexpr std::size_t kLongest = 64 * 1024;

    About about = About::Problem;
    std::string text;

    bool write(Stream& to) const;
    static std::optional<ScreenCall> read(Stream& from); // null: the other side is gone, or sent what nobody should

    static bool all(Stream& from, char* to, std::size_t count);
};

} // namespace updraft::legacy
