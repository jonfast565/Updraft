// +--------------------------------------------------------------------------------------------------+
// | File:        Verb.h                                                                              |
// | Description: The stored name of a kind of settings change and the word that says it was done.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/settings/SettingsEdit.h"

namespace updraft::settings
{

struct Verb
{
    using Do = SettingsEdit::Do;

    Do what;
    const char* name;
    const char* word;
};

} // namespace updraft::settings
