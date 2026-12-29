// +--------------------------------------------------------------------------------------------------+
// | File:        OwnSetup.h                                                                          |
// | Description: Knows a setup program that SetupWriter made, signed since or not, by the list it    |
// |              carries.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"
#include "updraft/plain_setup/SetupList.h"

#include <optional>
#include <string>

namespace updraft::installers
{

// Knows a setup program that SetupWriter made, signed since or not, by the list it carries.
class UPDRAFT_INSTALLERS_EXPORT OwnSetup
{
public:
    static std::optional<plain_setup::SetupList> read(const std::string& path); // nullopt: it is none
    // Where its uninstaller is on a computer that keeps its programs in the usual place.
    static std::string remover(const plain_setup::SetupList& list);
};

} // namespace updraft::installers
