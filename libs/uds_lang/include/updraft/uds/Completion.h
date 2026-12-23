#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds {

// What can go on from what is typed in a script, by where the cursor is: a command, one of its flags, a variable, a page type...
class UPDRAFT_UDS_LANG_EXPORT Completion {
public:
    int length = 0;                   // how much before the cursor a chosen word replaces, in UTF-16 units
    std::vector<std::string> words;   // sorted; all start with what is typed

    // `position`: UTF-16 units into `script`, whose lines end in '\n'.
    static Completion at(std::u16string_view script, std::size_t position);
};

} // namespace updraft::uds
