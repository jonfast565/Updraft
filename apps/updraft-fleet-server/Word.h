// +--------------------------------------------------------------------------------------------------+
// | File:        Word.h                                                                              |
// | Description: The words the sign-in pages show for one scope of an access key, and whether it     |
// |              carries a warning.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/KeyScope.h"

struct Word
{
    updraft::accounts::KeyScope scope;
    const char* label;
    const char* hint;
    bool warns;
};
