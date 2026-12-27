// +--------------------------------------------------------------------------------------------------+
// | File:        ReadOut.h                                                                           |
// | Description: A key's fingerprint as whoever made the key reads it out, by phone for example, and |
// |              as it is typed where the key is granted.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Export.h"
#include "updraft/certs/Renewal.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::certs
{

// A key's fingerprint as whoever made the key reads it out, by phone for example, and as it is typed where the key is
// granted. A request comes through the server, which could put a key of its own there: so what waits is not shown
// before what was read out fits.
class UPDRAFT_CERTS_EXPORT ReadOut
{
public:
    static constexpr std::size_t kLeast =
        8; // characters. More are compared when more are typed: docs/stolen.md says what eight are worth
    enum class Says
    {
        Nothing,
        NoDigits,
        TooShort,
        TooLong,
        Other,
        Same
    };
    static Says compare(std::string_view typed, std::string_view fingerprint); // capitals and spaces don't matter
    static std::string problem(Says says);                                     // "" for Same
    static bool needed(Renewal::State state); // a renewal that proves itself, and has no rival, does without
    static std::string
    tail(std::string_view fingerprint); // the last few, to tell two that wait apart: they are no help with the first
};

} // namespace updraft::certs
