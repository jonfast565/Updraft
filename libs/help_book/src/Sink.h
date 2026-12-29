// +--------------------------------------------------------------------------------------------------+
// | File:        Sink.h                                                                              |
// | Description: md4c is C: it hands over its pieces with a pointer.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <md4c-html.h>
#include <string>

namespace updraft::help_book
{

// md4c is C: it hands over its pieces with a pointer.
struct Sink
{
    static void take(const MD_CHAR* text, MD_SIZE size, void* to) { static_cast<std::string*>(to)->append(text, size); }
};

} // namespace updraft::help_book
