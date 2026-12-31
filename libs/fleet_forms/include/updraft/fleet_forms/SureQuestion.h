// +--------------------------------------------------------------------------------------------------+
// | File:        SureQuestion.h                                                                      |
// | Description: Yes or no before something is given up.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>

#include <functional>

namespace updraft::fleet_ui
{

// Yes or no before something is given up. `yes` runs only for yes.
struct SureQuestion
{
    QString title;
    QString words;
    QString verb;
    using Ask = std::function<void(const SureQuestion& question, std::function<void()> yes)>;
};

} // namespace updraft::fleet_ui
