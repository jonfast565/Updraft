// +--------------------------------------------------------------------------------------------------+
// | File:        BackupKeys.h                                                                        |
// | Description: Works out from a recovery code the keys that a backup of approval keys is sealed    |
// |              to.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/SealedBox.h"

#include <cctype>

namespace updraft::keys
{

class BackupKeys
{
public:
    static std::optional<sealed::SealedBox::Keys> keysOf(const std::string& code);
};

} // namespace updraft::keys
