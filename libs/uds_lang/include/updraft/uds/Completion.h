// +--------------------------------------------------------------------------------------------------+
// | File:        Completion.h                                                                        |
// | Description: What can go on from what is typed in a script, by where the cursor is: a command,   |
// |              one of its flags, a variable, a page type...                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

class Outline;

// What can go on from what is typed in a script, by where the cursor is: a command, one of its flags, a variable, a
// page type...
class UPDRAFT_UDS_LANG_EXPORT Completion
{
public:
    int length = 0;                 // how much before the cursor a chosen word replaces, in UTF-16 units
    std::vector<std::string> words; // sorted; all start with what is typed

    // `position`: UTF-16 units into `script`, whose lines end in '\n'.
    static Completion at(std::u16string_view script, std::size_t position);

private:
    // `before`: the line up to the cursor, whose last name begins at `at`; `next`: what is behind the cursor.
    // Nothing: it is not a variable or a ${constant}.
    static std::optional<Completion> reference(std::u16string_view before, std::size_t at, char16_t next,
                                               const Outline& outline);
    static Completion word(std::u16string_view before, const Outline& outline);
    static bool nameChar(char16_t c);
    static bool escaped(std::u16string_view s, std::size_t at);
};

} // namespace updraft::uds
