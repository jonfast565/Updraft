// +--------------------------------------------------------------------------------------------------+
// | File:        LoadedPackage.h                                                                     |
// | Description: What a setup knows of its package once it is opened, checked and unpacked.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/PackageListing.h"
#include "updraft/uds/Program.h"

#include <string>

namespace updraft::setup
{

// What a setup knows of its package once it is opened, checked and unpacked.
struct LoadedPackage
{
    std::string sha256;  // of the private copy that was loaded
    std::string trust;   // "signature", "manifest" (an embedder's trusted hash) or "" (not at all)
    std::string rootKey; // of the publisher's fleet, "" = none known
    uds::Program program;
    uds::Program removal; // from uninstall.udsc when the package has one
    pkg::PackageListing listing;
    std::string payloadDir;

    // The script that removes it: its own, else the installing one.
    const uds::Program& uninstallProgram() const
    {
        const bool none = removal.name.empty() && removal.sections.empty() && removal.functions.empty();

        return none ? program : removal;
    }
};

} // namespace updraft::setup
