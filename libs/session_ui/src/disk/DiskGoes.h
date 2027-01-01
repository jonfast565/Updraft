// +--------------------------------------------------------------------------------------------------+
// | File:        DiskGoes.h                                                                          |
// | Description: Where somebody can go from a folder with one click: the folders above it, and the   |
// |              usual places of a system.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QVariant>

#include <string>

namespace updraft::fleet_ui
{

// Where somebody can go from a folder with one click: the folders above it, and the usual places of a system. Each has
// a text and a path.
class DiskGoes
{
public:
    static QVariantList places(const std::string& system);
    static QVariantList crumbs(std::string path);
};

} // namespace updraft::fleet_ui
