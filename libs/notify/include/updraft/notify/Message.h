// +--------------------------------------------------------------------------------------------------+
// | File:        Message.h                                                                           |
// | Description: A notification to show, with its category, severity, key against repeats and what a |
// |              click opens.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/notify/Export.h"
#include "updraft/notify/Severity.h"

#include <string>

namespace updraft::notify
{

struct Message
{
    std::string category; // a registered category id ("presence", "updates", ...)
    std::string key;      // identity for de-duplication ("offline:<machine>"); empty = the title
    std::string title;
    std::string body;
    Severity severity = Severity::Info;
    std::string action; // opaque string handed back when the user clicks it ("page:machines")
};

} // namespace updraft::notify
