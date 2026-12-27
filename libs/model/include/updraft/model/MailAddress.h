// +--------------------------------------------------------------------------------------------------+
// | File:        MailAddress.h                                                                       |
// | Description: Where mail goes: checked the same way in the form, on the server and before it is   |
// |              sent.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <string>
#include <string_view>

namespace updraft
{

// Where mail goes: checked the same way in the form, on the server and before it is sent.
struct UPDRAFT_MODEL_EXPORT MailAddress
{
    // name@host in ASCII without anything a header or a command of the protocol could take for its own.
    static bool valid(std::string_view address);
    static bool thisComputer(std::string_view host);       // the only one that is spoken to without encryption
    static std::string hostProblem(std::string_view host); // "" = a name or an address a mail server can have

    static bool letter(char c);
};

} // namespace updraft
