// +--------------------------------------------------------------------------------------------------+
// | File:        KeyScope.h                                                                          |
// | Description: What a person lets a program do in their name, each on its own.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"

namespace updraft::accounts
{

// What a person lets a program do in their name, each on its own. Never more than the person's role allows at that
// moment.
enum class KeyScope
{
    Read,    // what a viewer sees
    Private, // also what is for operators: script texts, output, install logs, the server's record, hardware addresses
    Change,  // changes that need no signature
    Sign,    // changes the server signs: versions, settings, assigned software
    Run      // commands that automation signs, with nobody looking first
};

} // namespace updraft::accounts
