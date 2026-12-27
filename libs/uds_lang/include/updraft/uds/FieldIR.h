// +--------------------------------------------------------------------------------------------------+
// | File:        FieldIR.h                                                                           |
// | Description: One input of a `Page custom`: `Field <kind> VAR "label" ["default"] [/required]     |
// |              [/pattern "re"] [/options "a|b"] [/if CHECKVAR]`.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// One input of a `Page custom`: `Field <kind> VAR "label" ["default"] [/required] [/pattern "re"] [/options "a|b"] [/if
// CHECKVAR]`.
struct UPDRAFT_UDS_LANG_EXPORT FieldIR
{
    std::string kind; // text | check | dir | combo | radio
    std::string var;  // declared script variable (UPPERCASE) that receives the value
    std::string label;
    std::string def;                  // default (may use $VARS; expanded when the run starts)
    std::string pattern;              // text: the value must match this regular expression (whole value)
    std::vector<std::string> options; // combo / radio choices
    bool required = false;            // non-empty (checkboxes: must be ticked)
    std::string
        showIf; // a check field earlier on the page: this one applies (is shown, checked) only while it is ticked
};

// Shared by the wizard and the silent runner: returns false with a user-readable reason when `value` is not
// acceptable for `f`. `*normalized` receives the stored form (checkboxes become "1" / "0"). Text is UTF-8.
UPDRAFT_UDS_LANG_EXPORT bool validateField(const FieldIR& f, const std::string& value, std::string* normalized,
                                           std::string* why);

} // namespace updraft::uds
