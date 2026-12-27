// +--------------------------------------------------------------------------------------------------+
// | File:        Message.h                                                                           |
// | Description: One mail in plain text.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/mail/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::mail
{

// One mail in plain text. What comes from machines may be in its subject and text; header() makes sure that it can't
// add a header.
struct UPDRAFT_MAIL_EXPORT Message
{
    std::string from; // MailAddress::valid(), like all of `to`
    std::vector<std::string> to;
    // UTF-8
    std::string subject;
    std::string text;
    std::string id; // "<...@...>", kept when it is sent again so that the receiver can tell
    base::TimePoint date{};
    bool automatic = true; // no "out of office" in return

    static std::string header(std::string_view text); // one line, as RFC 2047 words when it is not plain ASCII
    static std::string dateHeader(base::TimePoint t); // "Fri, 25 Dec 2026 12:00:00 +0000"
    std::vector<std::string> headers() const;         // "Name: value", without those of the text itself
};

} // namespace updraft::mail
