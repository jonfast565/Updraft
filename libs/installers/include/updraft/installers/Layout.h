// +--------------------------------------------------------------------------------------------------+
// | File:        Layout.h                                                                            |
// | Description: What an installer is about, the same for every kind: a product, its files, where    |
// |              they go and how people find it.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/PackedFile.h"

#include <string>
#include <vector>

namespace updraft::installers
{

// What an installer is about, the same for every kind: a product, its files, where they go and how people find it.
struct Layout
{
    enum class Offer
    {
        Nowhere,
        Menu,    // the Start menu, the applications menu
        Terminal // it can be typed there
    };

    std::string id;   // the same for every version: "acme-notes"
    std::string name; // "Acme Notes"
    std::string version;
    std::string publisher;
    std::string platform;          // of Platforms: "linux-x64"
    std::string folder;            // on the computer it is for: "/opt/Acme Notes"
    std::vector<PackedFile> files; // paths within `folder`: "bin/notes"
    Offer offer = Offer::Nowhere;
    std::string starts; // which of the files is offered
    std::string icon;   // a PNG of 256 by 256, or ""
};

} // namespace updraft::installers
