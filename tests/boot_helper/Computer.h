// +--------------------------------------------------------------------------------------------------+
// | File:        Computer.h                                                                          |
// | Description: A computer to install on.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../boot_net/MacProgram.h"
#include "Rig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/boot_helper/HelperSetup.h"

#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::boot_helper;

// A computer to install on. Its launchd only writes down what it is asked.
struct Computer : MacProgram
{
    test::TempDir dir;
    std::set<std::string> open;
    std::set<std::int64_t> readers; // with whose rights files were read
    std::vector<std::string> ran;
    std::vector<std::string> said;
    bool starts = true;
    bool yes = true;
    HelperSetup::System s;
    HelperSetup::Request r;

    Computer();

    std::string install()
    {
        std::string why;

        return HelperSetup(s).install(r, &why) ? std::string() : why;
    }

    bool nothingLeft() const
    {
        return !base::Fs::existsAny(s.places.folder) && !base::Fs::existsAny(s.places.work) &&
               !base::Fs::existsAny(s.places.serviceFile) && !base::Fs::existsAny(dir.filePath("copy"));
    }

    std::string all() const { return base::Text::join(said, "\n"); }
};
