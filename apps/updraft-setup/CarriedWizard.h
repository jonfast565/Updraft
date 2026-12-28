// +--------------------------------------------------------------------------------------------------+
// | File:        CarriedWizard.h                                                                     |
// | Description: The one-file installer for Linux has no window of its own: its package brings the   |
// |              wizard with the Qt files it needs, in a folder NAME/bin of the payload.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/SetupSession.h"

#include <optional>
#include <string>
#include <vector>

// The one-file installer for Linux has no window of its own: its package brings the wizard with the Qt files it needs,
// in a folder NAME/bin of the payload. This unpacks them into a private folder and runs them from there.
class CarriedWizard
{
public:
    explicit CarriedWizard(const updraft::setup::SetupOptions& options);
    // The wizard's exit code; nothing when this package carries none or there is no screen. *why: what went wrong.
    std::optional<int> run(const std::vector<std::string>& args, std::string* why);

private:
    static bool hasScreen();
    std::string program() const; // in the unpacked payload; "" = none

    updraft::setup::SetupSession m_session;
};
