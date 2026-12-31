// +--------------------------------------------------------------------------------------------------+
// | File:        ShareText.h                                                                         |
// | Description: For old Windows, turns UTF-8 text into the code page that the screen sharing        |
// |              windows can show.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Charset.h"

#include <windows.h>

namespace updraft::win9x
{

class ShareText
{
public:
    static std::string shown(const std::string& text)
    {
        return legacy::Charset::display(text, legacy::Charset::Name::Windows1252);
    }
};

} // namespace updraft::win9x
