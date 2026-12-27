// +--------------------------------------------------------------------------------------------------+
// | File:        ChangeWords.h                                                                       |
// | Description: What the console and updraftctl call an item of a machine's history (the server's   |
// |              MachineChanges).                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// What the console and updraftctl call an item of a machine's history (the server's MachineChanges).
class UPDRAFT_FLEET_EXPORT ChangeWords
{
public:
    static std::string name(std::string_view item); // "System", "Firewall", "Disk", or the product's own name
    // "1.2.0 to 1.3.0", "Added: 10.0.0.7", "Removed, was 1.2.0"
    static std::string text(std::string_view item, const std::string& before, const std::string& after);

private:
    static std::string_view listOf(std::string_view item);
    static std::string_view partOf(std::string_view item);

    static std::string value(std::string_view list, std::string_view of, const std::string& v);
};

} // namespace updraft::fleet
