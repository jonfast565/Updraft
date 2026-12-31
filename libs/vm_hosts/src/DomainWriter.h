// +--------------------------------------------------------------------------------------------------+
// | File:        DomainWriter.h                                                                      |
// | Description: Builds and edits a <domain>.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/VmCreate.h"

#include <pugixml.hpp>

namespace updraft::vm_hosts
{

// Builds and edits a <domain>.
class DomainWriter
{
public:
    static pugi::xml_node with(pugi::xml_node parent, const char* name,
                               const std::vector<std::pair<const char*, std::string>>& attributes = {},
                               const std::string& text = {});

    static void disk(pugi::xml_node devices, const std::string& file, const char* format, const char* target,
                     const char* bus, const char* order);

    static void network(pugi::xml_node devices, const VmCreate& c, const char* model);

    static std::string text(const pugi::xml_document& doc);

    static bool isHardDisk(const pugi::xml_node& d)
    {
        const std::string device = d.attribute("device").as_string("disk");

        return device == "disk" || device == "lun";
    }
};

} // namespace updraft::vm_hosts
