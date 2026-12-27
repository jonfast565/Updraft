// +--------------------------------------------------------------------------------------------------+
// | File:        FileName.h                                                                          |
// | Description: What the name of a file gives away ("Acme-Notes-2.1.0-x64.msi"), and names made out |
// |              of what people call a product.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager/Export.h"

#include <string>

namespace updraft::packager
{

// What the name of a file gives away ("Acme-Notes-2.1.0-x64.msi"), and names made out of what people call a product.
class UPDRAFT_PACKAGER_EXPORT FileName
{
public:
    struct Parts
    {
        std::string name;    // "Acme Notes"; "" when it only says "setup"
        std::string version; // as written, "" when there is none
        std::string arch;    // x64, arm64, x86 or ""
    };

    static Parts split(const std::string& fileName);

    struct Version
    {
        std::string text; // as releases need it (1.2.0); "" when it cannot be read as a version
        bool cut = false; // something after the third number was left out
    };

    static Version version(const std::string& text);

    static std::string productId(const std::string& name); // "acme-notes"
    static bool isProductId(const std::string& id);
    // Without anything a script, a shell or another system's file names give a meaning to.
    static std::string plain(const std::string& name);

private:
    static std::string withoutEndings(std::string name);
};

} // namespace updraft::packager
